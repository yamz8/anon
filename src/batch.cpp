#include "batch.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

using namespace dicom;

namespace {

QString tr(const char *text, int n = -1) { return QCoreApplication::translate("anon", text, nullptr, n); }

// The canonical form of a path that may not exist yet: its nearest existing
// ancestor resolved, with the rest appended.
QString resolved(const QString &path) {
    QFileInfo info(QFileInfo(path).absoluteFilePath());
    QStringList tail;
    while (!info.exists() && info.absoluteFilePath() != QLatin1String("/")) {
        tail.prepend(info.fileName());
        info = QFileInfo(info.absolutePath());
    }
    QString base = info.canonicalFilePath();
    for (const auto &part : tail)
        base += '/' + part;
    return QDir::cleanPath(base);
}

bool inside(const QString &path, const QString &folder) {
    return path == folder || path.startsWith(folder.endsWith('/') ? folder : folder + '/');
}

}

QStringList collectInputs(const QString &path, QStringList *skipped) {
    const QFileInfo info(path);
    if (info.isFile())
        return {info.absoluteFilePath()};
    QStringList files;
    if (!info.isDir())
        return files;
    QDirIterator iterator(info.absoluteFilePath(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        const QFileInfo entry = iterator.nextFileInfo();
        if (entry.isFile())
            files << entry.absoluteFilePath();
        else if (!entry.isReadable() || !entry.isExecutable())
            skipped->append(tr("%1: folder can't be read").arg(entry.absoluteFilePath()));
    }
    std::sort(files.begin(), files.end());

    QStringList dicom;
    for (const auto &file : files) {
        // A file anon can't open may well be DICOM; reading it reports why.
        if (!QFileInfo(file).isReadable()) {
            dicom << file;
            continue;
        }
        if (!looksLikeDicom(file)) {
            skipped->append(tr("%1: not a DICOM file").arg(file));
            continue;
        }
        // A DICOMDIR indexes files by their paths and holds patient details;
        // it would point at nothing once the files are renamed.
        if (QFileInfo(file).fileName().compare(QLatin1String("DICOMDIR"), Qt::CaseInsensitive) == 0) {
            skipped->append(tr("%1: DICOMDIR skipped; build a new one from the output if needed").arg(file));
            continue;
        }
        dicom << file;
    }
    return dicom;
}

QString unsafeDestination(const QString &input, const QString &outputDirectory, const QString &auditPath) {
    if (outputDirectory.isEmpty())
        return tr("Choose an output folder.");
    const QFileInfo in(input);
    const QString source = resolved(in.isDir() ? in.absoluteFilePath() : in.absolutePath());
    const QString output = resolved(outputDirectory);
    if (in.isDir() && (inside(output, source) || inside(source, output)))
        return tr("The output folder must be separate from the input folder.");
    if (!in.isDir() && output == source)
        return tr("The output folder must be separate from the folder the original is in.");
    // Each run makes new UIDs, so a second run's copies of a study wouldn't
    // match the first run's, and the folder would hold both.
    if (QFileInfo(output).isDir() && !QDir(output).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))
        return tr("Choose an empty output folder, so this run's copies don't mix with another run's.");
    if (!auditPath.isEmpty()) {
        const QString audit = resolved(auditPath);
        if (inside(audit, output))
            return tr("Keep the audit file outside the output folder; it links the output back to the patients.");
        if (in.isDir() ? inside(audit, source) : audit == resolved(input))
            return tr("The audit file must not be written over or among the originals.");
    }
    return {};
}

RunResult anonymizeTree(const QString &input, const QString &outputDirectory, const QString &auditPath,
                        const Profile &profile, Anonymizer &anonymizer,
                        const std::function<void(int, int)> &progress) {
    RunResult result;
    if (!QFileInfo::exists(input)) {
        result.error = tr("%1 does not exist.").arg(input);
        return result;
    }
    result.error = unsafeDestination(input, outputDirectory, auditPath);
    if (!result.error.isEmpty())
        return result;

    const QStringList inputs = collectInputs(input, &result.skipped);
    if (inputs.isEmpty()) {
        result.error = tr("No DICOM files found in %1.").arg(input);
        return result;
    }
    if (!QDir().mkpath(outputDirectory)) {
        result.error = tr("Could not create the output folder %1.").arg(outputDirectory);
        return result;
    }

    QSet<QString> originals;
    for (const auto &path : inputs)
        originals.insert(QFileInfo(path).canonicalFilePath());

    const QDir out(outputDirectory);
    QSet<QString> used;
    static const QRegularExpression unsafeName(QStringLiteral("[^0-9A-Za-z._-]"));
    for (int i = 0; i < inputs.size(); ++i) {
        FileResult file;
        file.input = inputs[i];
        File source;
        QString error;
        if (!read(file.input, &source, &error)) {
            file.error = error;
            ++result.failed;
            result.files << file;
            if (progress)
                progress(i + 1, int(inputs.size()));
            continue;
        }
        const QString risk = burnedInRisk(source);
        if (!risk.isEmpty()) {
            file.warnings << risk;
            ++result.risky;
        }

        QList<Row> rows;
        const File anonymized = anonymizer.apply(source, profile, &rows);
        // The output shares the pixel data; letting the source go keeps one copy.
        source = File();
        for (const auto &row : rows)
            file.changes += row.changed;

        QString name = string(anonymized.dataset, makeTag(0x0008, 0x0018)).remove(unsafeName);
        if (name.isEmpty())
            name = QStringLiteral("IMG%1").arg(i + 1, 5, 10, QLatin1Char('0'));
        QString candidate = name;
        for (int n = 2; used.contains(candidate); ++n)
            candidate = QStringLiteral("%1-%2").arg(name).arg(n);
        used.insert(candidate);
        const QString target = out.absoluteFilePath(candidate + QStringLiteral(".dcm"));

        // Never write over an original, whatever the names turn out to be.
        if (originals.contains(QFileInfo(target).canonicalFilePath())) {
            file.error = tr("Refused to write over the original %1.").arg(target);
            ++result.failed;
            result.files << file;
            if (progress)
                progress(i + 1, int(inputs.size()));
            continue;
        }
        QSaveFile save(target);
        save.setDirectWriteFallback(false);
        if (!save.open(QIODevice::WriteOnly) || !write(anonymized, &save) || !save.commit()) {
            file.error = tr("Could not write %1: %2").arg(target, save.errorString());
            ++result.failed;
        } else {
            file.output = target;
            ++result.written;
        }
        result.files << file;
        if (progress)
            progress(i + 1, int(inputs.size()));
    }

    if (!auditPath.isEmpty()) {
        QJsonArray files;
        for (const auto &file : result.files) {
            QJsonObject entry{{"input", file.input}};
            entry.insert("output", file.output.isEmpty() ? QJsonValue() : QJsonValue(file.output));
            if (!file.error.isEmpty())
                entry.insert("error", file.error);
            if (!file.warnings.isEmpty())
                entry.insert("warnings", QJsonArray::fromStringList(file.warnings));
            files << entry;
        }
        const QJsonObject audit{
            {"tool", "anon"},
            {"version", QCoreApplication::applicationVersion()},
            {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
            {"notice", "This file links the anonymized output back to the original patients. "
                       "Keep it private and never share it with the output."},
            {"input", QFileInfo(input).absoluteFilePath()},
            {"output", QFileInfo(outputDirectory).absoluteFilePath()},
            {"profile", profile.toJson()},
            {"files", files},
            {"uids", anonymizer.uidMap()},
            {"dateOffsetDays", anonymizer.dateOffsets()},
        };
        QDir().mkpath(QFileInfo(auditPath).absolutePath());
        QSaveFile save(auditPath);
        save.setDirectWriteFallback(false);
        if (!save.open(QIODevice::WriteOnly) || save.write(QJsonDocument(audit).toJson()) < 0 || !save.commit())
            result.error = tr("Could not write the audit file %1: %2").arg(auditPath, save.errorString());
        else
            result.audit = QFileInfo(auditPath).absoluteFilePath();
    }
    return result;
}

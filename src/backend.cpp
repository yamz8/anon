#include "backend.h"

#include "dictionary.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QPointer>
#include <QtConcurrent>

using namespace dicom;

namespace {

QVariantMap rowMap(const Row &row) {
    return {{"tag", tagString(row.tag)},
            {"name", row.name},
            {"vr", row.vr},
            {"depth", row.depth},
            {"original", row.original},
            {"action", actionKey(row.action)},
            {"value", row.value},
            {"reason", row.reason},
            {"phi", row.phi},
            {"changed", row.changed},
            {"removed", row.removed},
            {"added", row.added}};
}

}

Backend::Backend(FilePicker *picker, QObject *parent) : QObject(parent), m_picker(picker) {
    connect(m_picker, &FilePicker::selected, this, &Backend::handlePicked);
    connect(m_picker, &FilePicker::failed, this, [this](const QString &message) { setStatus(message, true); });
    connect(&m_loading, &QFutureWatcher<LoadResult>::finished, this, &Backend::finishLoad);
    connect(&m_running, &QFutureWatcher<RunResult>::finished, this, &Backend::finishRun);
}

QVariantList Backend::files() const {
    QVariantList list;
    for (const auto &file : m_files)
        list << QVariantMap{{"name", QFileInfo(file.path).fileName()},
                            {"path", file.path},
                            {"error", file.error},
                            {"risk", file.risk}};
    return list;
}

int Backend::errorCount() const {
    return int(std::count_if(m_files.begin(), m_files.end(), [](const Loaded &f) { return !f.error.isEmpty(); }));
}

int Backend::riskCount() const {
    return int(std::count_if(m_files.begin(), m_files.end(), [](const Loaded &f) { return !f.risk.isEmpty(); }));
}

void Backend::setCurrentFile(int index) {
    if (index < 0 || index >= m_files.size() || index == m_current)
        return;
    m_current = index;
    refresh();
}

QVariantList Backend::diffRows() const {
    QVariantList list;
    for (const auto &row : m_rows)
        if (row.toMap().value("changed").toBool())
            list << row;
    return list;
}

QString Backend::fileError() const {
    return m_current >= 0 ? m_files[m_current].error : QString();
}

QString Backend::burnedIn() const {
    return m_current >= 0 ? m_files[m_current].risk : QString();
}

bool Backend::unexported() const {
    return !m_files.isEmpty() && !(m_exported && m_exportedProfile == m_profile);
}

void Backend::setDateMode(const QString &mode) {
    Profile next = m_profile;
    if (dateModeFromKey(mode, &next.dates) && next != m_profile)
        changeProfile(next);
}

void Backend::setRemapUids(bool remap) {
    if (remap == m_profile.remapUids)
        return;
    Profile next = m_profile;
    next.remapUids = remap;
    changeProfile(next);
}

void Backend::setRemovePrivate(bool remove) {
    if (remove == m_profile.removePrivate)
        return;
    Profile next = m_profile;
    next.removePrivate = remove;
    changeProfile(next);
}

void Backend::openFile() {
    if (!m_busy)
        m_picker->request(FilePicker::OpenDicomFile, m_input);
}

void Backend::openFolder() {
    if (!m_busy)
        m_picker->request(FilePicker::OpenDicomFolder, m_input);
}

void Backend::loadPath(const QString &path) {
    if (m_busy)
        return;
    setBusy(true);
    setStatus(tr("Reading %1…").arg(path));
    // Only headers are read here; each file is read in full again when it is
    // anonymized, so a large series doesn't sit in memory.
    m_loading.setFuture(QtConcurrent::run([path] {
        LoadResult result;
        result.input = QFileInfo(path).absoluteFilePath();
        if (!QFileInfo::exists(path)) {
            result.error = tr("%1 does not exist.").arg(path);
            return result;
        }
        for (const auto &file : collectInputs(path, &result.skipped)) {
            Loaded loaded;
            loaded.path = file;
            if (read(file, &loaded.header, &loaded.error, true))
                loaded.risk = burnedInRisk(loaded.header);
            result.files << loaded;
        }
        if (result.files.isEmpty())
            result.error = tr("No DICOM files found in %1.").arg(path);
        return result;
    }));
}

void Backend::finishLoad() {
    const LoadResult result = m_loading.result();
    setBusy(false);
    if (!result.error.isEmpty()) {
        setStatus(result.error, true);
        return;
    }
    m_input = result.input;
    m_files = result.files;
    m_skipped = result.skipped;
    m_current = 0;
    m_exported = false;
    emit filesChanged();
    refresh();
    emit unexportedChanged();

    QStringList parts{tr("Opened %n DICOM files.", "", int(m_files.size()))};
    if (!m_skipped.isEmpty())
        parts << tr("%n other files skipped.", "", int(m_skipped.size()));
    if (errorCount())
        parts << tr("%n files can't be read; see their errors.", "", errorCount());
    setStatus(parts.join(' '), errorCount() > 0);
}

void Backend::refresh() {
    m_rows.clear();
    m_changeCount = 0;
    if (m_current >= 0 && m_files[m_current].error.isEmpty()) {
        for (const auto &row : m_anonymizer.preview(m_files[m_current].header, m_profile)) {
            QVariantMap map = rowMap(row);
            map.insert("index", m_rows.size());
            m_rows << map;
            m_changeCount += row.changed;
        }
    }
    emit rowsChanged();
}

void Backend::changeProfile(const Profile &next) {
    if (m_busy || next == m_profile)
        return;
    m_undo << m_profile;
    m_redo.clear();
    m_profile = next;
    emit profileChanged();
    emit unexportedChanged();
    refresh();
}

void Backend::setAction(int row, const QString &action) {
    if (row < 0 || row >= m_rows.size())
        return;
    const QVariantMap map = m_rows[row].toMap();
    Tag tag;
    Action chosen;
    if (map.value("added").toBool() || !parseTag(map.value("tag").toString(), &tag) || !actionFromKey(action, &chosen))
        return;
    Profile next = m_profile;
    next.actions.insert(tag, chosen);
    changeProfile(next);
}

void Backend::setReplacement(int row, const QString &value) {
    if (row < 0 || row >= m_rows.size())
        return;
    const QVariantMap map = m_rows[row].toMap();
    Tag tag;
    if (map.value("added").toBool() || !parseTag(map.value("tag").toString(), &tag))
        return;
    // DICOM's default character repertoire is ASCII; anything else would
    // need the file's character set changed too.
    for (QChar c : value)
        if (c.unicode() < 0x20 || c.unicode() > 0x7E) {
            setStatus(tr("Replacement values must be plain ASCII text."), true);
            return;
        }
    Profile next = m_profile;
    next.actions.insert(tag, Action::Replace);
    next.values.insert(tag, value);
    changeProfile(next);
}

void Backend::resetTag(int row) {
    if (row < 0 || row >= m_rows.size())
        return;
    Tag tag;
    if (!parseTag(m_rows[row].toMap().value("tag").toString(), &tag))
        return;
    Profile next = m_profile;
    next.actions.remove(tag);
    next.values.remove(tag);
    changeProfile(next);
}

void Backend::undo() {
    if (m_busy || m_undo.isEmpty())
        return;
    m_redo << m_profile;
    m_profile = m_undo.takeLast();
    emit profileChanged();
    emit unexportedChanged();
    refresh();
}

void Backend::redo() {
    if (m_busy || m_redo.isEmpty())
        return;
    m_undo << m_profile;
    m_profile = m_redo.takeLast();
    emit profileChanged();
    emit unexportedChanged();
    refresh();
}

void Backend::anonymize() {
    if (m_busy)
        return;
    if (m_files.isEmpty()) {
        setStatus(tr("Open a DICOM file or folder first."), true);
        return;
    }
    // Both destinations are chosen fresh for every run, so output never lands
    // in a folder picked for some other study.
    m_picker->request(FilePicker::ChooseOutputFolder, QFileInfo(m_input).absolutePath());
}

void Backend::openProfile() {
    if (!m_busy)
        m_picker->request(FilePicker::OpenProfile);
}

void Backend::saveProfile() {
    if (!m_busy)
        m_picker->request(FilePicker::SaveProfile);
}

bool Backend::loadProfileFrom(const QString &path) {
    Profile loaded;
    QString error;
    if (!Profile::load(path, &loaded, &error)) {
        setStatus(error, true);
        return false;
    }
    changeProfile(loaded);
    setStatus(tr("Loaded the profile %1.").arg(QFileInfo(path).fileName()));
    return true;
}

bool Backend::saveProfileTo(const QString &path) {
    QString error;
    if (!m_profile.save(path, &error)) {
        setStatus(error, true);
        return false;
    }
    setStatus(tr("Saved the profile to %1.").arg(path));
    return true;
}

void Backend::handlePicked(int purpose, const QUrl &url) {
    const QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    switch (purpose) {
    case FilePicker::OpenDicomFile:
    case FilePicker::OpenDicomFolder:
        loadPath(path);
        break;
    case FilePicker::ChooseOutputFolder: {
        const QString problem = unsafeDestination(m_input, path, QString());
        if (!problem.isEmpty()) {
            setStatus(problem, true);
            return;
        }
        m_pendingOutput = path;
        m_picker->request(FilePicker::SaveAudit, QFileInfo(path).absolutePath());
        break;
    }
    case FilePicker::SaveAudit:
        if (!m_pendingOutput.isEmpty())
            run(m_pendingOutput, path);
        m_pendingOutput.clear();
        break;
    case FilePicker::OpenProfile:
        loadProfileFrom(path);
        break;
    case FilePicker::SaveProfile:
        saveProfileTo(path);
        break;
    }
}

void Backend::run(const QString &outputDirectory, const QString &auditPath) {
    if (m_busy || m_files.isEmpty())
        return;
    const QString problem = unsafeDestination(m_input, outputDirectory, auditPath);
    if (!problem.isEmpty()) {
        setStatus(problem, true);
        return;
    }
    setBusy(true);
    m_progress = 0;
    emit progressChanged();
    setStatus(tr("Anonymizing…"));
    m_exportedProfile = m_profile;
    // A fresh anonymizer with the same secret: the output matches the
    // preview, and the audit lists only this run's files.
    const QByteArray secret = m_anonymizer.secret();
    const QString input = m_input;
    const Profile profile = m_profile;
    QPointer<Backend> self(this);
    m_running.setFuture(QtConcurrent::run([=] {
        Anonymizer anonymizer(secret);
        return anonymizeTree(input, outputDirectory, auditPath, profile, anonymizer, [self](int done, int total) {
            QMetaObject::invokeMethod(qApp, [self, done, total] {
                if (self) {
                    self->m_progress = double(done) / total;
                    emit self->progressChanged();
                }
            });
        });
    }));
}

void Backend::finishRun() {
    const RunResult result = m_running.result();
    setBusy(false);
    if (!result.error.isEmpty() && result.written == 0) {
        setStatus(result.error, true);
        return;
    }
    m_exported = result.failed == 0 && result.error.isEmpty();
    emit unexportedChanged();

    QStringList parts{tr("Wrote %n anonymized files.", "", result.written)};
    if (result.failed)
        parts << tr("%n files failed.", "", result.failed);
    if (result.risky)
        parts << tr("%n files may show patient details in their pixels; check them before sharing.", "", result.risky);
    if (!result.error.isEmpty())
        parts << result.error;
    setStatus(parts.join(' '), result.failed > 0 || result.risky > 0 || !result.error.isEmpty());
}

void Backend::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void Backend::setStatus(const QString &message, bool error) {
    m_status = message;
    m_statusIsError = error;
    emit statusChanged();
}

void Backend::waitForIdle() {
    m_loading.waitForFinished();
    m_running.waitForFinished();
    QCoreApplication::processEvents();
}

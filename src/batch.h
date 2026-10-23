#pragma once

#include "anonymizer.h"

#include <QStringList>
#include <functional>

struct FileResult {
    QString input;
    QString output;
    QString error;
    QStringList warnings;
    int changes = 0;
};

struct RunResult {
    // Set when nothing could run at all (a bad output folder, no files).
    QString error;
    QList<FileResult> files;
    QStringList skipped;
    QString audit;
    int written = 0;
    int failed = 0;
    int risky = 0;
};

// The DICOM files at a path: the file itself, or every Part 10 file under a
// folder in a stable order. Everything else lands in skipped with a reason.
QStringList collectInputs(const QString &path, QStringList *skipped);

// Why an output folder or audit path is unsafe for this input, or empty.
QString unsafeDestination(const QString &input, const QString &outputDirectory, const QString &auditPath);

// Writes an anonymized copy of every input into outputDirectory, each
// atomically and named by its new SOP Instance UID so no original filename
// (which often holds a patient's name) is carried over. The inputs are only
// ever read. The audit, when asked for, maps original UIDs to new ones.
RunResult anonymizeTree(const QString &input, const QString &outputDirectory, const QString &auditPath,
                        const Profile &profile, Anonymizer &anonymizer,
                        const std::function<void(int done, int total)> &progress = {});

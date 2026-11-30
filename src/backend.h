#pragma once

#include "anonymizer.h"
#include "batch.h"
#include "filepicker.h"

#include <QFutureWatcher>
#include <QObject>
#include <QVariantList>
#include <optional>

// The window's state: the files opened, the profile being edited, and the
// preview of what the profile does to the selected file.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString inputPath READ inputPath NOTIFY filesChanged)
    Q_PROPERTY(QVariantList files READ files NOTIFY filesChanged)
    Q_PROPERTY(int skippedCount READ skippedCount NOTIFY filesChanged)
    Q_PROPERTY(QString skippedNote READ skippedNote NOTIFY filesChanged)
    Q_PROPERTY(int errorCount READ errorCount NOTIFY filesChanged)
    Q_PROPERTY(int riskCount READ riskCount NOTIFY filesChanged)
    Q_PROPERTY(int currentFile READ currentFile WRITE setCurrentFile NOTIFY rowsChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(QVariantList diffRows READ diffRows NOTIFY rowsChanged)
    Q_PROPERTY(int changeCount READ changeCount NOTIFY rowsChanged)
    Q_PROPERTY(QString fileError READ fileError NOTIFY rowsChanged)
    Q_PROPERTY(QString burnedIn READ burnedIn NOTIFY rowsChanged)
    Q_PROPERTY(QString dateMode READ dateMode WRITE setDateMode NOTIFY profileChanged)
    Q_PROPERTY(bool remapUids READ remapUids WRITE setRemapUids NOTIFY profileChanged)
    Q_PROPERTY(bool removePrivate READ removePrivate WRITE setRemovePrivate NOTIFY profileChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY profileChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY profileChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusChanged)
    Q_PROPERTY(QString statusNote READ statusNote NOTIFY statusChanged)
    Q_PROPERTY(QVariantList fileChanges READ fileChanges NOTIFY rowsChanged)
    Q_PROPERTY(bool unexported READ unexported NOTIFY unexportedChanged)

public:
    struct Loaded {
        QString path;
        dicom::File header;
        QString error;
        QString risk;
    };

    explicit Backend(FilePicker *picker, QObject *parent = nullptr);

    QString inputPath() const { return m_input; }
    QVariantList files() const;
    int skippedCount() const { return int(m_skipped.size()); }
    QString skippedNote() const;
    int errorCount() const;
    int riskCount() const;
    int currentFile() const { return m_current; }
    void setCurrentFile(int index);
    QVariantList rows() const { return m_rows; }
    QVariantList diffRows() const { return m_diffRows; }
    int changeCount() const { return m_changeCount; }
    QString fileError() const;
    QString burnedIn() const;
    QString dateMode() const { return dateModeKey(m_profile.dates); }
    void setDateMode(const QString &mode);
    bool remapUids() const { return m_profile.remapUids; }
    void setRemapUids(bool remap);
    bool removePrivate() const { return m_profile.removePrivate; }
    void setRemovePrivate(bool remove);
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString status() const { return m_status; }
    bool statusIsError() const { return m_statusIsError; }
    QString statusNote() const { return m_statusNote; }
    QVariantList fileChanges() const { return m_fileChanges; }
    bool unexported() const;
    const Profile &profile() const { return m_profile; }

    Q_INVOKABLE void openFile();
    Q_INVOKABLE void openFolder();
    Q_INVOKABLE void loadPath(const QString &path);
    Q_INVOKABLE void setAction(int row, const QString &action);
    Q_INVOKABLE void setReplacement(int row, const QString &value);
    Q_INVOKABLE void resetTag(int row);
    Q_INVOKABLE QString replacementHint(int row) const;
    Q_INVOKABLE QString replacementProblem(int row, const QString &value) const;
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void anonymize();
    Q_INVOKABLE void openProfile();
    Q_INVOKABLE void saveProfile();
    bool loadProfileFrom(const QString &path);
    bool saveProfileTo(const QString &path);
    // Runs straight into the given folders, without asking. The window goes
    // through anonymize(), which asks the portal for both.
    void run(const QString &outputDirectory, const QString &auditPath);
    // Blocks until a load or run started from here has finished (tests).
    void waitForIdle();

signals:
    void filesChanged();
    void rowsChanged();
    void profileChanged();
    void busyChanged();
    void progressChanged();
    void statusChanged();
    void unexportedChanged();

private:
    struct LoadResult {
        QString input;
        QList<Loaded> files;
        QStringList skipped;
        QVariantList changes;
        QString error;
    };

    struct CountResult {
        int generation = 0;
        QVariantList counts;
    };

    void handlePicked(int purpose, const QUrl &url);
    void changeProfile(const Profile &next);
    void refresh();
    void setBusy(bool busy);
    // The note is a warning after a message that is itself good news.
    void setStatus(const QString &message, bool error = false, const QString &note = {});
    void finishLoad();
    void finishRun();
    void recount();
    void finishCount();

    FilePicker *m_picker;
    Anonymizer m_anonymizer;
    QString m_input;
    QList<Loaded> m_files;
    QStringList m_skipped;
    int m_current = -1;
    Profile m_profile;
    QList<Profile> m_undo, m_redo;
    QVariantList m_rows;
    QVariantList m_diffRows;
    int m_changeCount = 0;
    bool m_busy = false;
    double m_progress = 0;
    QString m_status;
    bool m_statusIsError = false;
    QString m_statusNote;
    QVariantList m_fileChanges;
    // The profile the per-file counts were made with; they are stale otherwise.
    std::optional<Profile> m_countedProfile;
    QString m_pendingOutput;
    bool m_exported = false;
    Profile m_exportedProfile;
    QFutureWatcher<LoadResult> m_loading;
    QFutureWatcher<RunResult> m_running;
    QFutureWatcher<CountResult> m_counting;
    int m_countGeneration = 0;
};

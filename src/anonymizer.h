#pragma once

#include "dicom.h"

#include <QJsonObject>
#include <QMap>
#include <QStringList>

enum class Action { Keep, Remove, Replace, Hash };
QString actionKey(Action action);
bool actionFromKey(const QString &key, Action *action);

// Clean follows the profile (dates emptied or removed), Keep retains them, and
// Shift moves every date by one random offset per patient, so intervals
// between studies survive but the real dates don't.
enum class DateMode { Clean, Keep, Shift };
QString dateModeKey(DateMode mode);
bool dateModeFromKey(const QString &key, DateMode *mode);

struct Profile {
    DateMode dates = DateMode::Clean;
    bool remapUids = true;
    bool removePrivate = true;
    // Per-tag choices that override the profile, and replacement text.
    QMap<dicom::Tag, Action> actions;
    QMap<dicom::Tag, QString> values;

    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &object, Profile *profile, QString *error);
    bool save(const QString &path, QString *error) const;
    static bool load(const QString &path, Profile *profile, QString *error);
    bool operator==(const Profile &other) const;
    bool operator!=(const Profile &other) const { return !(*this == other); }
};

// One line of the tag table: what an element holds and what will happen to it.
struct Row {
    dicom::Tag tag = 0;
    int depth = 0;
    QString vr;
    QString name;
    QString original;
    Action action = Action::Keep;
    QString value;
    QString reason;
    bool phi = false;
    bool changed = false;
    bool removed = false;
    bool added = false;
    // anon writes this tag itself to record the de-identification.
    bool locked = false;
};

struct Finding {
    dicom::Tag tag = 0;
    QString name;
    QString reason;
};

// Applies a profile. UIDs, pseudonyms, and date offsets are keyed by a secret
// made once per anonymizer, so every file in a run maps the same original to
// the same replacement, and nobody without the audit file can reverse them.
class Anonymizer {
public:
    explicit Anonymizer(const QByteArray &secret = {});

    QByteArray secret() const { return m_secret; }

    // The rows a preview shows; the file itself is not changed or recorded.
    QList<Row> preview(const dicom::File &file, const Profile &profile);
    // The anonymized copy of a fully read file. Records UID mappings and date
    // offsets for the audit.
    dicom::File apply(const dicom::File &file, const Profile &profile, QList<Row> *rows = nullptr);
    // What in the file still identifies someone under the profile.
    QList<Finding> check(const dicom::File &file, const Profile &profile) const;

    QString uid(const QString &original) const;
    QString pseudonym(const QString &value) const;
    int dateOffset(const dicom::Dataset &dataset) const;

    QJsonObject uidMap() const;
    QJsonObject dateOffsets() const;

private:
    struct Decision {
        Action action = Action::Keep;
        QString value;
        QString reason;
        bool phi = false;
        bool date = false;
    };

    Decision decide(const dicom::Element &element, const Profile &profile, int offset) const;
    void process(dicom::Dataset &dataset, const Profile &profile, int offset, int depth, QList<Row> *rows,
                 bool record);
    void checkDataset(const dicom::Dataset &dataset, const Profile &profile, bool datesModified, bool recorded,
                      QList<Finding> *findings) const;
    dicom::File transform(const dicom::File &file, const Profile &profile, QList<Row> *rows, bool record);
    QByteArray digest(const QByteArray &purpose, const QString &value) const;

    QByteArray m_secret;
    QMap<QString, QString> m_uids;
    QMap<QString, int> m_offsets;
};

// Why the pixels may show text a tag edit can't remove, or empty if nothing
// suggests it. When this is set anon never calls the file clean.
QString burnedInRisk(const dicom::File &file);
QString shiftDates(const QString &value, const QByteArray &vr, int days);
// What a replacement for a value of this VR must look like, as a sentence.
QString formatHint(const QByteArray &vr);
// Why a replacement value can't be written, or an empty string if it can.
// Without a VR, only the character repertoire is checked.
QString replacementError(const QString &value, const QByteArray &vr = {});

#include "anonymizer.h"

#include "dictionary.h"

#include <QCoreApplication>
#include <QDate>
#include <QFile>
#include <QJsonDocument>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>

using namespace dicom;

namespace {

constexpr Tag PatientName = makeTag(0x0010, 0x0010);
constexpr Tag PatientID = makeTag(0x0010, 0x0020);
constexpr Tag SOPClassUID = makeTag(0x0008, 0x0016);
constexpr Tag SOPInstanceUID = makeTag(0x0008, 0x0018);
constexpr Tag Modality = makeTag(0x0008, 0x0060);
constexpr Tag ConversionType = makeTag(0x0008, 0x0064);
constexpr Tag BurnedInAnnotation = makeTag(0x0028, 0x0301);
constexpr Tag LongitudinalTemporalInformationModified = makeTag(0x0028, 0x0303);
constexpr Tag PatientIdentityRemoved = makeTag(0x0012, 0x0062);
constexpr Tag DeidentificationMethod = makeTag(0x0012, 0x0063);
constexpr Tag DeidentificationMethodCodeSequence = makeTag(0x0012, 0x0064);
constexpr Tag CodeValue = makeTag(0x0008, 0x0100);
constexpr Tag CodingSchemeDesignator = makeTag(0x0008, 0x0102);
constexpr Tag CodeMeaning = makeTag(0x0008, 0x0104);
constexpr Tag PixelData = makeTag(0x7FE0, 0x0010);

// anon's own implementation class UID, a fixed UUID-derived 2.25 UID.
constexpr const char *ImplementationClassUID = "2.25.151464987344366010310561032049672268971";

QString tr(const char *text) { return QCoreApplication::translate("anon", text); }

// The tags anon writes to record what it did. They are always anon's own,
// whatever a profile says about them.
bool isRecordTag(Tag tag) {
    return tag == PatientIdentityRemoved || tag == DeidentificationMethod ||
           tag == DeidentificationMethodCodeSequence || tag == LongitudinalTemporalInformationModified;
}

bool isDateVr(const QByteArray &vr) { return vr == "DA" || vr == "DT" || vr == "TM"; }

// Free-text VRs a pseudonym fits in. Dates, numbers, and binary values have
// no meaningful hash, so hashing one empties it instead.
bool isPseudonymVr(const QByteArray &vr) {
    static const QList<QByteArray> vrs = {"AE", "CS", "LO", "LT", "PN", "SH", "ST", "UC", "UT"};
    return vrs.contains(vr);
}

QString dummy(const QByteArray &vr) {
    if (vr == "PN") return QStringLiteral("ANONYMOUS");
    if (vr == "DA") return QStringLiteral("19000101");
    if (vr == "TM") return QStringLiteral("000000");
    if (vr == "DT") return QStringLiteral("19000101000000");
    if (vr == "AS") return QStringLiteral("000Y");
    if (vr == "DS" || vr == "IS") return QStringLiteral("0");
    if (isPseudonymVr(vr)) return QStringLiteral("ANONYMIZED");
    return {};
}

// A 128-bit number as decimal digits, for a UUID-derived 2.25 UID (PS3.5 B.2).
QString decimal(QByteArray bytes) {
    QString digits;
    auto isZero = [&] {
        for (char byte : bytes)
            if (byte) return false;
        return true;
    };
    while (!isZero()) {
        int remainder = 0;
        for (auto &byte : bytes) {
            const int current = (remainder << 8) | quint8(byte);
            byte = char(current / 10);
            remainder = current % 10;
        }
        digits.prepend(QChar('0' + remainder));
    }
    return digits.isEmpty() ? QStringLiteral("0") : digits;
}

QString patientKey(const Dataset &dataset) {
    const QString id = string(dataset, PatientID);
    return id.isEmpty() ? string(dataset, PatientName) : id;
}

void codeItem(const QString &value, const QString &meaning, Dataset *item) {
    putString(*item, CodeValue, "SH", value);
    putString(*item, CodingSchemeDesignator, "SH", QStringLiteral("DCM"));
    putString(*item, CodeMeaning, "LO", meaning);
}

}

QString actionKey(Action action) {
    switch (action) {
    case Action::Keep: return QStringLiteral("keep");
    case Action::Remove: return QStringLiteral("remove");
    case Action::Replace: return QStringLiteral("replace");
    case Action::Hash: return QStringLiteral("hash");
    }
    return {};
}

bool actionFromKey(const QString &key, Action *action) {
    for (Action candidate : {Action::Keep, Action::Remove, Action::Replace, Action::Hash})
        if (actionKey(candidate) == key.toLower()) {
            *action = candidate;
            return true;
        }
    return false;
}

QString dateModeKey(DateMode mode) {
    switch (mode) {
    case DateMode::Clean: return QStringLiteral("clean");
    case DateMode::Keep: return QStringLiteral("keep");
    case DateMode::Shift: return QStringLiteral("shift");
    }
    return {};
}

bool dateModeFromKey(const QString &key, DateMode *mode) {
    for (DateMode candidate : {DateMode::Clean, DateMode::Keep, DateMode::Shift})
        if (dateModeKey(candidate) == key.toLower()) {
            *mode = candidate;
            return true;
        }
    return false;
}

QJsonObject Profile::toJson() const {
    QJsonObject tags;
    QList<Tag> keys = actions.keys() + values.keys();
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    for (Tag tag : keys) {
        QJsonObject entry;
        if (actions.contains(tag))
            entry.insert("action", actionKey(actions.value(tag)));
        if (values.contains(tag))
            entry.insert("value", values.value(tag));
        entry.insert("name", dictionary::nameFor(tag));
        tags.insert(tagString(tag), entry);
    }
    return {{"format", "anon-profile"},
            {"version", 1},
            {"dates", dateModeKey(dates)},
            {"remapUids", remapUids},
            {"removePrivate", removePrivate},
            {"tags", tags}};
}

bool Profile::fromJson(const QJsonObject &object, Profile *profile, QString *error) {
    if (object.value("format").toString() != QLatin1String("anon-profile")) {
        *error = tr("This is not an anon profile.");
        return false;
    }
    Profile loaded;
    if (object.contains("dates") && !dateModeFromKey(object.value("dates").toString(), &loaded.dates)) {
        *error = tr("Unknown date mode \"%1\"; use clean, keep, or shift.").arg(object.value("dates").toString());
        return false;
    }
    loaded.remapUids = object.value("remapUids").toBool(true);
    loaded.removePrivate = object.value("removePrivate").toBool(true);
    const QJsonObject tags = object.value("tags").toObject();
    for (auto it = tags.begin(); it != tags.end(); ++it) {
        Tag tag;
        if (!parseTag(it.key(), &tag)) {
            *error = tr("\"%1\" is not a tag; write tags as (0010,0010).").arg(it.key());
            return false;
        }
        const QJsonObject entry = it.value().toObject();
        if (entry.contains("action")) {
            Action action;
            if (!actionFromKey(entry.value("action").toString(), &action)) {
                *error = tr("Unknown action \"%1\" for %2; use keep, remove, replace, or hash.")
                             .arg(entry.value("action").toString(), it.key());
                return false;
            }
            loaded.actions.insert(tag, action);
        }
        if (entry.contains("value")) {
            const QString value = entry.value("value").toString();
            const QString problem = replacementError(value, dictionary::vrFor(tag));
            if (!problem.isEmpty()) {
                *error = tr("The value for %1: %2").arg(it.key(), problem);
                return false;
            }
            loaded.values.insert(tag, value);
        }
    }
    *profile = loaded;
    return true;
}

bool Profile::save(const QString &path, QString *error) const {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(toJson()).toJson()) < 0 || !file.commit()) {
        *error = tr("Could not save %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

bool Profile::load(const QString &path, Profile *profile, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = tr("Could not open %1: %2").arg(path, file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isObject()) {
        *error = tr("%1 is not valid JSON: %2").arg(path, parseError.errorString());
        return false;
    }
    return fromJson(document.object(), profile, error);
}

bool Profile::operator==(const Profile &other) const {
    return dates == other.dates && remapUids == other.remapUids && removePrivate == other.removePrivate &&
           actions == other.actions && values == other.values;
}

QString shiftDates(const QString &value, const QByteArray &vr, int days) {
    QStringList shifted;
    for (const QString &part : value.split('\\')) {
        const QString trimmed = part.trimmed();
        if (trimmed.isEmpty()) {
            shifted << QString();
            continue;
        }
        const QDate date = QDate::fromString(trimmed.left(8), QStringLiteral("yyyyMMdd"));
        // A date that doesn't parse can't be shifted, so it's emptied rather
        // than passed through.
        if (!date.isValid() || (vr == "DA" && trimmed.size() != 8)) {
            shifted << QString();
            continue;
        }
        shifted << date.addDays(days).toString(QStringLiteral("yyyyMMdd")) + (vr == "DT" ? trimmed.mid(8) : QString());
    }
    return shifted.join('\\');
}

QString formatHint(const QByteArray &vr) {
    if (vr == "DA") return tr("Enter a date as YYYYMMDD.");
    if (vr == "TM") return tr("Enter a time as HHMMSS.");
    if (vr == "DT") return tr("Enter a date and time as YYYYMMDDHHMMSS.");
    if (vr == "AS") return tr("Enter an age as three digits and D, W, M, or Y, like 045Y.");
    if (vr == "IS") return tr("Enter a whole number.");
    if (vr == "DS") return tr("Enter a decimal number of up to 16 characters.");
    if (vr == "UI") return tr("Enter a UID of digits and dots, up to 64 characters.");
    if (vr == "CS") return tr("Enter up to 16 capital letters, digits, spaces, or underscores.");
    if (vr == "AE" || vr == "SH") return tr("Enter up to 16 characters.");
    if (vr == "LO" || vr == "PN") return tr("Enter up to 64 characters.");
    if (vr == "ST") return tr("Enter up to 1024 characters.");
    if (vr == "LT") return tr("Enter up to 10240 characters.");
    if (vr.isEmpty() || vr == "UN" || isStringVr(vr)) return {};
    return tr("This tag holds binary data, so it can only be emptied.");
}

QString replacementError(const QString &value, const QByteArray &vr) {
    // DICOM's default character repertoire is ASCII; anything else would need
    // the file's character set changed too. A backslash would split the value
    // into several.
    for (QChar c : value) {
        if (c == QLatin1Char('\\'))
            return tr("Replacement values can't contain a backslash.");
        if (c.unicode() < 0x20 || c.unicode() > 0x7E)
            return tr("Replacement values must be plain ASCII text.");
    }
    if (value.isEmpty() || vr.isEmpty() || vr == "UN")
        return {};

    auto matches = [&](const char *pattern) {
        return QRegularExpression(QString::fromLatin1(pattern)).match(value).hasMatch();
    };
    bool fits = true;
    if (vr == "DA")
        fits = value.size() == 8 && QDate::fromString(value, QStringLiteral("yyyyMMdd")).isValid();
    else if (vr == "TM")
        fits = matches(R"(^([01]\d|2[0-3])([0-5]\d([0-5]\d(\.\d{1,6})?)?)?$)");
    else if (vr == "DT")
        fits = matches(R"(^\d{4}(\d{2}(\d{2}(\d{2}(\d{2}(\d{2}(\.\d{1,6})?)?)?)?)?)?([+-]\d{4})?$)") &&
               (value.size() < 8 || QDate::fromString(value.left(8), QStringLiteral("yyyyMMdd")).isValid());
    else if (vr == "AS")
        fits = matches(R"(^\d{3}[DWMY]$)");
    else if (vr == "IS")
        fits = matches(R"(^[+-]?\d{1,11}$)") && qAbs(value.toLongLong()) <= 2147483647LL;
    else if (vr == "DS")
        fits = value.size() <= 16 && matches(R"(^[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?$)");
    else if (vr == "UI")
        fits = value.size() <= 64 && matches(R"(^(0|[1-9]\d*)(\.(0|[1-9]\d*))*$)");
    else if (vr == "CS")
        fits = matches(R"(^[A-Z0-9 _]{1,16}$)");
    else if (vr == "AE" || vr == "SH")
        fits = value.size() <= 16;
    else if (vr == "LO" || vr == "PN")
        fits = value.size() <= 64;
    else if (vr == "ST")
        fits = value.size() <= 1024;
    else if (vr == "LT")
        fits = value.size() <= 10240;
    else if (!isStringVr(vr))
        fits = false;
    return fits ? QString() : formatHint(vr);
}

QString burnedInRisk(const File &file) {
    const Dataset &dataset = file.dataset;
    if (string(dataset, BurnedInAnnotation).toUpper() == QLatin1String("YES"))
        return tr("BurnedInAnnotation says the pixels contain identifying text.");
    const QString modality = string(dataset, Modality).toUpper();
    const QString sopClass = string(dataset, SOPClassUID);
    if (modality == QLatin1String("US") || sopClass.startsWith(QLatin1String("1.2.840.10008.5.1.4.1.1.6.")) ||
        sopClass.startsWith(QLatin1String("1.2.840.10008.5.1.4.1.1.3.")))
        return tr("Ultrasound images often have patient details burned into the pixels.");
    if (sopClass.startsWith(QLatin1String("1.2.840.10008.5.1.4.1.1.7")) || modality == QLatin1String("OT") ||
        find(dataset, ConversionType))
        return tr("Secondary capture and photographic images often show patient details in the pixels.");
    return {};
}

Anonymizer::Anonymizer(const QByteArray &secret) : m_secret(secret) {
    if (m_secret.isEmpty()) {
        m_secret.resize(32);
        QRandomGenerator::securelySeeded().fillRange(reinterpret_cast<quint32 *>(m_secret.data()), 8);
    }
}

QByteArray Anonymizer::digest(const QByteArray &purpose, const QString &value) const {
    return QMessageAuthenticationCode::hash(purpose + '\0' + value.toUtf8(), m_secret, QCryptographicHash::Sha256);
}

QString Anonymizer::uid(const QString &original) const {
    if (original.isEmpty())
        return {};
    return QStringLiteral("2.25.") + decimal(digest("uid", original).left(16));
}

QString Anonymizer::pseudonym(const QString &value) const {
    if (value.isEmpty())
        return {};
    return QStringLiteral("ANON") + QString::fromLatin1(digest("pseudonym", value).left(6).toHex().toUpper());
}

int Anonymizer::dateOffset(const Dataset &dataset) const {
    // Between one and 3650 days back: far enough to hide the real dates,
    // always earlier so no shifted date lands in the future.
    const QByteArray bytes = digest("date", patientKey(dataset));
    const quint32 number = qFromLittleEndian<quint32>(bytes.constData());
    return -int(1 + number % 3650);
}

QJsonObject Anonymizer::uidMap() const {
    QJsonObject map;
    for (auto it = m_uids.begin(); it != m_uids.end(); ++it)
        map.insert(it.key(), it.value());
    return map;
}

QJsonObject Anonymizer::dateOffsets() const {
    QJsonObject map;
    for (auto it = m_offsets.begin(); it != m_offsets.end(); ++it)
        map.insert(it.key(), it.value());
    return map;
}

Anonymizer::Decision Anonymizer::decide(const Element &element, const Profile &profile, int offset) const {
    Decision decision;
    const Tag tag = element.tag;
    const quint16 group = groupOf(tag), number = elementOf(tag);
    const auto *entry = dictionary::lookup(tag);
    const bool privateTag = group & 1;
    // Every even group 60xx is an overlay plane. Labels and descriptions in
    // there are free text the profile's list never names, so the whole plane
    // goes, the same way retired curves do.
    const bool overlay = (group & 0xFF00) == 0x6000 && !(group & 1);
    Q_UNUSED(number);
    // Retired curves (50xx) can hold text and traces of the patient.
    const bool curve = (group & 0xFF00) == 0x5000;
    // The profile's list can't name every attribute a device writes. Any
    // other date or person name is removed rather than passed through.
    const bool unlisted = !(entry && entry->basic) && !privateTag && !overlay && !curve &&
                          (element.vr == "DA" || element.vr == "DT" || element.vr == "PN");
    const char code = unlisted ? 'X' : entry ? entry->basic : 0;
    const bool userChoice = profile.actions.contains(tag) && !isRecordTag(tag);
    decision.phi = privateTag || overlay || curve || (code && code != 'K');

    if (userChoice) {
        decision.action = profile.actions.value(tag);
        decision.reason = tr("Your choice");
    } else if (privateTag) {
        decision.action = profile.removePrivate ? Action::Remove : Action::Keep;
        decision.reason = tr("Private tag");
    } else if (overlay) {
        decision.action = Action::Remove;
        decision.reason = tr("Overlays can hold text");
    } else if (curve) {
        decision.action = Action::Remove;
        decision.reason = tr("Curves can hold text");
    } else {
        switch (code) {
        case 'X':
            decision.action = Action::Remove;
            decision.reason = unlisted ? tr("Unlisted date or name: remove") : tr("Profile: remove");
            break;
        case 'Z': decision.action = Action::Replace; decision.reason = tr("Profile: empty"); break;
        case 'D': decision.action = Action::Replace; decision.reason = tr("Profile: dummy value"); break;
        case 'U':
            decision.action = profile.remapUids ? Action::Hash : Action::Keep;
            decision.reason = profile.remapUids ? tr("Profile: new UID") : tr("UIDs kept");
            break;
        default: break;
        }
        // Keep and shift are the longitudinal options, which name their own
        // attributes. Birth date is not among them, so it stays emptied, and a
        // birth time the profile removes stays removed. Times of day that the
        // option does list are left as they were: one whole-day offset then
        // keeps intervals, including a study that runs past midnight.
        if (isDateVr(element.vr) && dictionary::longitudinal(tag)) {
            if (profile.dates == DateMode::Keep) {
                decision.date = true;
                decision.action = Action::Keep;
                decision.reason = tr("Dates kept");
            } else if (profile.dates == DateMode::Shift) {
                decision.date = true;
                decision.action = element.vr == "TM" ? Action::Keep : Action::Replace;
                decision.reason = tr("Dates shifted");
            }
        }
    }

    // A UID the profile doesn't list still identifies the instance. Remap it
    // unless it is a DICOM-defined UID (a SOP class, a transfer syntax).
    if (!userChoice && element.vr == "UI" && profile.remapUids && decision.action == Action::Keep) {
        const QString original = stringValue(element);
        bool identifying = false;
        for (const QString &part : original.split('\\')) {
            const QString uidText = part.trimmed();
            if (!uidText.isEmpty() && !uidText.startsWith(QLatin1String("1.2.840.10008.")))
                identifying = true;
        }
        if (identifying) {
            decision.action = Action::Hash;
            decision.phi = true;
            decision.reason = tr("Unlisted UID: new UID");
        }
    }

    const QString original = isStringVr(element.vr) ? stringValue(element) : QString();
    if (decision.action == Action::Hash && (element.vr == "SQ" || (element.vr != "UI" && !isPseudonymVr(element.vr))))
        decision.action = Action::Replace;
    if (decision.action == Action::Replace) {
        if (profile.values.contains(tag))
            decision.value = profile.values.value(tag);
        else if (decision.date && !userChoice && profile.dates == DateMode::Shift)
            decision.value = shiftDates(original, element.vr, offset);
        else if (code == 'D')
            decision.value = dummy(element.vr);
    } else if (decision.action == Action::Hash) {
        if (element.vr == "UI") {
            QStringList uids;
            for (const QString &part : original.split('\\'))
                uids << uid(part.trimmed());
            decision.value = uids.join('\\');
        } else {
            decision.value = pseudonym(original);
        }
    }
    return decision;
}

void Anonymizer::process(Dataset &dataset, const Profile &profile, int offset, int depth, QList<Row> *rows,
                         bool record) {
    for (int i = 0; i < dataset.size();) {
        Element &element = dataset[i];
        const Decision decision = decide(element, profile, offset);
        Row row;
        row.tag = element.tag;
        row.depth = depth;
        row.vr = QString::fromLatin1(element.vr);
        row.name = dictionary::nameFor(element.tag);
        row.original = displayValue(element);
        row.action = decision.action;
        row.reason = decision.reason;
        row.phi = decision.phi;

        if (decision.action == Action::Remove) {
            row.removed = row.changed = true;
            if (rows)
                rows->append(row);
            dataset.removeAt(i);
            continue;
        }

        if (element.vr == "SQ") {
            if (decision.action == Action::Keep) {
                row.value = row.original;
                if (rows)
                    rows->append(row);
                for (auto &item : element.items)
                    process(item, profile, offset, depth + 1, rows, record);
            } else {
                row.changed = !element.items.isEmpty();
                element.items.clear();
                row.value = displayValue(element);
                if (rows)
                    rows->append(row);
            }
            ++i;
            continue;
        }

        if (decision.action == Action::Keep) {
            row.value = row.original;
        } else {
            if (record && decision.action == Action::Hash && element.vr == "UI")
                for (const QString &part : stringValue(element).split('\\'))
                    if (!part.trimmed().isEmpty())
                        m_uids.insert(part.trimmed(), uid(part.trimmed()));
            element.value = isStringVr(element.vr) ? encodeString(decision.value) : QByteArray();
            element.skipped = -1;
            row.value = displayValue(element);
            row.changed = row.value != row.original;
        }
        if (rows)
            rows->append(row);
        ++i;
    }
}

File Anonymizer::transform(const File &file, const Profile &profile, QList<Row> *rows, bool record) {
    File out = file;
    const int offset = dateOffset(file.dataset);
    process(out.dataset, profile, offset, 0, rows, record);
    if (record && profile.dates == DateMode::Shift) {
        // Keyed by the original patient id (or name), not a one-way pseudonym:
        // the audit is already the re-identification file, and without the
        // secret a pseudonym cannot be matched back to a patient.
        const QString key = patientKey(file.dataset);
        m_offsets.insert(key.isEmpty() ? QStringLiteral("(empty)") : key, offset);
    }

    // The file meta names the instance too, and must agree with the dataset.
    // Without an instance UID in the output there is nothing to agree with,
    // so the original in the meta is replaced instead of left behind.
    const Tag MediaStorageSOPInstanceUID = makeTag(0x0002, 0x0003);
    if (const Element *sop = find(out.dataset, SOPInstanceUID)) {
        putString(out.meta, MediaStorageSOPInstanceUID, "UI", stringValue(*sop));
    } else if (profile.remapUids || find(file.dataset, SOPInstanceUID)) {
        const QString original = string(out.meta, MediaStorageSOPInstanceUID);
        if (!original.isEmpty()) {
            if (record)
                m_uids.insert(original, uid(original));
            putString(out.meta, MediaStorageSOPInstanceUID, "UI", uid(original));
        }
    }
    // The AE titles name the machines the file passed through, and the
    // implementation fields must name the program that last wrote the file
    // (PS3.10 7.1), which is now anon rather than the scanner.
    for (Tag tag : {makeTag(0x0002, 0x0016), makeTag(0x0002, 0x0017), makeTag(0x0002, 0x0018),
                    makeTag(0x0002, 0x0026), makeTag(0x0002, 0x0027), makeTag(0x0002, 0x0028),
                    makeTag(0x0002, 0x0035), makeTag(0x0002, 0x0036), makeTag(0x0002, 0x0100),
                    makeTag(0x0002, 0x0102)})
        remove(out.meta, tag);
    // An RTV instance UID in the file meta is not in the dataset, so the
    // dataset pass never remaps it.
    if (profile.remapUids)
        if (const Element *rtv = find(out.meta, makeTag(0x0002, 0x0033))) {
            const QString original = stringValue(*rtv);
            if (!original.isEmpty() && !original.startsWith(QLatin1String("1.2.840.10008."))) {
                if (record)
                    m_uids.insert(original, uid(original));
                putString(out.meta, makeTag(0x0002, 0x0033), "UI", uid(original));
            }
        }
    putString(out.meta, makeTag(0x0002, 0x0012), "UI", ImplementationClassUID);
    const QString version = QCoreApplication::applicationVersion();
    putString(out.meta, makeTag(0x0002, 0x0013), "SH",
              version.isEmpty() ? QStringLiteral("ANON") : QStringLiteral("ANON_") + version);

    // Record what was done in the file itself (PS3.15 E.1.1), and never say
    // the identity is removed while the pixels may still show it.
    auto note = [&](const Element &element) {
        const Element *existing = find(out.dataset, element.tag);
        const QString before = existing ? displayValue(*existing) : QString();
        put(out.dataset, element);
        if (!rows)
            return;
        for (int i = 0; i < rows->size(); ++i) {
            Row &row = (*rows)[i];
            if (row.depth != 0 || row.tag != element.tag)
                continue;
            row.value = displayValue(element);
            row.changed = row.value != row.original;
            row.removed = false;
            row.locked = true;
            row.action = Action::Replace;
            row.reason = tr("Records the de-identification");
            // The old items it held are gone from the output.
            while (i + 1 < rows->size() && (*rows)[i + 1].depth > 0)
                rows->removeAt(i + 1);
            return;
        }
        Row row;
        row.tag = element.tag;
        row.vr = QString::fromLatin1(element.vr);
        row.name = dictionary::nameFor(element.tag);
        row.original = before;
        row.value = displayValue(element);
        row.action = Action::Replace;
        row.reason = tr("Records the de-identification");
        row.changed = row.added = row.locked = true;
        rows->append(row);
    };

    const bool risky = !burnedInRisk(file).isEmpty();
    note({PatientIdentityRemoved, "CS", encodeString(risky ? "NO" : "YES"), {}, -1});

    QStringList methods{QStringLiteral("Basic Application Confidentiality Profile")};
    QList<QPair<QString, QString>> codes{{"113100", "Basic Application Confidentiality Profile"}};
    if (profile.dates == DateMode::Shift) {
        methods << QStringLiteral("Retain Longitudinal Temporal Information Modified Dates Option");
        codes << qMakePair(QStringLiteral("113107"),
                           QStringLiteral("Retain Longitudinal Temporal Information Modified Dates Option"));
    } else if (profile.dates == DateMode::Keep) {
        methods << QStringLiteral("Retain Longitudinal Temporal Information Full Dates Option");
        codes << qMakePair(QStringLiteral("113106"),
                           QStringLiteral("Retain Longitudinal Temporal Information Full Dates Option"));
    }
    if (!profile.remapUids) {
        methods << QStringLiteral("Retain UIDs Option");
        codes << qMakePair(QStringLiteral("113110"), QStringLiteral("Retain UIDs Option"));
    }
    if (!profile.removePrivate)
        methods << QStringLiteral("Private attributes retained");
    if (!profile.actions.isEmpty() || !profile.values.isEmpty())
        methods << QStringLiteral("Adjusted by user (anon)");
    note({DeidentificationMethod, "LO", encodeString(methods.join('\\')), {}, -1});

    Element sequence{DeidentificationMethodCodeSequence, "SQ", {}, {}, -1};
    for (const auto &[value, meaning] : codes) {
        Dataset item;
        codeItem(value, meaning, &item);
        sequence.items << item;
    }
    note(sequence);

    const char *temporal = profile.dates == DateMode::Shift  ? "MODIFIED"
                           : profile.dates == DateMode::Keep ? "UNMODIFIED"
                                                             : "REMOVED";
    note({LongitudinalTemporalInformationModified, "CS", encodeString(temporal), {}, -1});
    return out;
}

QList<Row> Anonymizer::preview(const File &file, const Profile &profile) {
    QList<Row> rows;
    transform(file, profile, &rows, false);
    return rows;
}

File Anonymizer::apply(const File &file, const Profile &profile, QList<Row> *rows) {
    return transform(file, profile, rows, true);
}

void Anonymizer::checkDataset(const Dataset &dataset, const Profile &profile, bool datesModified, bool recorded,
                              QList<Finding> *findings) const {
    static const QRegularExpression pseudonymPattern(QStringLiteral("^ANON[0-9A-F]{12}$"));
    for (const auto &element : dataset) {
        const Decision decision = decide(element, profile, 0);
        auto report = [&](const QString &reason) {
            findings->append({element.tag, dictionary::nameFor(element.tag), reason});
        };
        if (element.vr == "SQ") {
            if (decision.action == Action::Keep) {
                for (const auto &item : element.items)
                    checkDataset(item, profile, datesModified, recorded, findings);
            } else if (!element.items.isEmpty()) {
                report(decision.action == Action::Remove ? tr("Present; the profile removes it")
                                                         : tr("Still has items; the profile empties it"));
            }
            continue;
        }
        const QString value = isStringVr(element.vr) ? stringValue(element) : QString();
        if (isStringVr(element.vr) ? value.isEmpty() : (element.value.isEmpty() && element.skipped < 0))
            continue;
        switch (decision.action) {
        case Action::Keep:
            break;
        case Action::Remove:
            report(tr("Present; the profile removes it"));
            break;
        case Action::Replace:
            if (decision.date) {
                if (!datesModified)
                    report(tr("Holds a date or time that was neither removed nor shifted"));
            } else if (!isStringVr(element.vr) || value != decision.value) {
                report(tr("Still holds a value the profile replaces"));
            }
            break;
        case Action::Hash:
            if (element.vr == "UI") {
                // Devices issue 2.25 UIDs too, so the root alone proves
                // nothing in a file that doesn't record a de-identification.
                for (const QString &part : value.split('\\'))
                    if (!part.trimmed().startsWith(QLatin1String("2.25."))) {
                        report(tr("UID has not been remapped"));
                        break;
                    } else if (!recorded) {
                        report(tr("Can't confirm this UID was remapped: the file has no de-identification record"));
                        break;
                    }
            } else if (!pseudonymPattern.match(value).hasMatch()) {
                report(tr("Value has not been pseudonymized"));
            }
            break;
        }
    }
}

QList<Finding> Anonymizer::check(const File &file, const Profile &profile) const {
    QList<Finding> findings;
    const bool datesModified = string(file.dataset, LongitudinalTemporalInformationModified).toUpper() ==
                               QLatin1String("MODIFIED");
    const bool recorded = find(file.dataset, PatientIdentityRemoved) && find(file.dataset, DeidentificationMethod);
    checkDataset(file.dataset, profile, datesModified, recorded, &findings);
    const QString risk = burnedInRisk(file);
    if (!risk.isEmpty())
        findings.append({PixelData, dictionary::nameFor(PixelData), risk});
    return findings;
}

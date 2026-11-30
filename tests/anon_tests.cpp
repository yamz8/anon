#include <QColor>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include "anonymizer.h"
#include "backend.h"
#include "batch.h"
#include "dicom.h"
#include "dictionary.h"
#include "theme.h"
#include "translator.h"

using namespace dicom;

// Every patient here is made up. Tests never read real patient data.
namespace {

constexpr Tag PatientName = makeTag(0x0010, 0x0010);
constexpr Tag PatientID = makeTag(0x0010, 0x0020);
constexpr Tag StudyDate = makeTag(0x0008, 0x0020);
constexpr Tag StudyTime = makeTag(0x0008, 0x0030);
constexpr Tag SOPInstanceUID = makeTag(0x0008, 0x0018);
constexpr Tag StudyInstanceUID = makeTag(0x0020, 0x000D);
constexpr Tag SeriesInstanceUID = makeTag(0x0020, 0x000E);
constexpr Tag InstitutionName = makeTag(0x0008, 0x0080);
constexpr Tag Modality = makeTag(0x0008, 0x0060);
constexpr Tag ReferencedImageSequence = makeTag(0x0008, 0x1140);
constexpr Tag ReferencedSOPInstanceUID = makeTag(0x0008, 0x1155);
constexpr Tag PrivateCreator = makeTag(0x0009, 0x0010);
constexpr Tag PrivateValue = makeTag(0x0009, 0x1001);
constexpr Tag PatientIdentityRemoved = makeTag(0x0012, 0x0062);
constexpr Tag MediaStorageSOPInstanceUID = makeTag(0x0002, 0x0003);
constexpr Tag PixelData = makeTag(0x7FE0, 0x0010);

struct Spec {
    QString patientId = "SYN-0001";
    QString patientName = "TESTPERSON^ALPHA";
    QString study = "1.2.826.0.1.3680043.9.7777.1";
    QString series = "1.2.826.0.1.3680043.9.7777.1.1";
    QString sop = "1.2.826.0.1.3680043.9.7777.1.1.1";
    QString referenced;
    QString date = "20240110";
    QString modality = "CT";
    QString transferSyntax = ExplicitLittleEndian;
};

Element binary(Tag tag, const QByteArray &vr, const QByteArray &value) {
    return Element{tag, vr, value, {}, -1};
}

QByteArray u16(quint16 value) {
    QByteArray bytes(2, '\0');
    qToLittleEndian(value, bytes.data());
    return bytes;
}

File synthetic(const Spec &spec) {
    File file;
    file.transferSyntax = spec.transferSyntax;
    put(file.meta, binary(makeTag(0x0002, 0x0001), "OB", QByteArray("\0\1", 2)));
    putString(file.meta, makeTag(0x0002, 0x0002), "UI", "1.2.840.10008.5.1.4.1.1.2");
    putString(file.meta, MediaStorageSOPInstanceUID, "UI", spec.sop);
    putString(file.meta, makeTag(0x0002, 0x0010), "UI", spec.transferSyntax);
    putString(file.meta, makeTag(0x0002, 0x0012), "UI", "1.2.826.0.1.3680043.9.7777");

    Dataset &d = file.dataset;
    putString(d, makeTag(0x0008, 0x0016), "UI", "1.2.840.10008.5.1.4.1.1.2");
    putString(d, SOPInstanceUID, "UI", spec.sop);
    putString(d, StudyDate, "DA", spec.date);
    putString(d, StudyTime, "TM", "101500");
    putString(d, Modality, "CS", spec.modality);
    putString(d, InstitutionName, "LO", "Example General Hospital");
    putString(d, PrivateCreator, "LO", "SYNTHETIC");
    putString(d, PrivateValue, "LO", "private note");
    putString(d, PatientName, "PN", spec.patientName);
    putString(d, PatientID, "LO", spec.patientId);
    putString(d, makeTag(0x0010, 0x0030), "DA", "19700101");
    putString(d, StudyInstanceUID, "UI", spec.study);
    putString(d, SeriesInstanceUID, "UI", spec.series);
    if (!spec.referenced.isEmpty()) {
        Dataset item;
        putString(item, makeTag(0x0008, 0x1150), "UI", "1.2.840.10008.5.1.4.1.1.2");
        putString(item, ReferencedSOPInstanceUID, "UI", spec.referenced);
        put(d, Element{ReferencedImageSequence, "SQ", {}, {item}, -1});
    }
    put(d, binary(makeTag(0x0028, 0x0010), "US", u16(2)));
    put(d, binary(makeTag(0x0028, 0x0011), "US", u16(2)));
    put(d, binary(PixelData, "OW", QByteArray::fromHex("0100020003000400")));
    return file;
}

QString write(const QString &path, const File &file) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile out(path);
    if (out.open(QIODevice::WriteOnly))
        out.write(serialize(file));
    return path;
}

void writeText(const QString &path, const QByteArray &contents) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(contents);
}

File load(const QString &path) {
    File file;
    QString error;
    if (!read(path, &file, &error))
        qWarning() << path << error;
    return file;
}

QMap<QString, QByteArray> fingerprints(const QString &folder) {
    QMap<QString, QByteArray> sums;
    QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        QFile file(path);
        if (file.open(QIODevice::ReadOnly))
            sums.insert(path, QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256));
    }
    return sums;
}

File outputFor(const RunResult &result, const QString &input) {
    for (const auto &file : result.files)
        if (file.input.endsWith(input))
            return load(file.output);
    return {};
}

class FakePicker : public FilePicker {
public:
    QList<Purpose> asked;
    QMap<Purpose, QString> answers;
    void request(Purpose purpose, const QString &) override {
        asked << purpose;
        if (answers.contains(purpose))
            emit selected(purpose, QUrl::fromLocalFile(answers.value(purpose)));
    }
};

}

class AnonTests : public QObject {
    Q_OBJECT

private slots:
    void roundTripsBothTransferSyntaxes()
    {
        for (const char *syntax : {ExplicitLittleEndian, ImplicitLittleEndian}) {
            Spec spec;
            spec.transferSyntax = syntax;
            spec.referenced = "1.2.826.0.1.3680043.9.7777.9";
            const QByteArray bytes = serialize(synthetic(spec));
            File parsed;
            QString error;
            QVERIFY2(parse(bytes, &parsed, &error), qPrintable(error));
            QCOMPARE(parsed.transferSyntax, QString(syntax));
            QCOMPARE(string(parsed.dataset, PatientName), QString("TESTPERSON^ALPHA"));
            const Element *sequence = find(parsed.dataset, ReferencedImageSequence);
            QVERIFY(sequence);
            QCOMPARE(sequence->vr, QByteArray("SQ"));
            QCOMPARE(sequence->items.size(), 1);
            QCOMPARE(string(sequence->items[0], ReferencedSOPInstanceUID), spec.referenced);
            QCOMPARE(serialize(parsed), bytes);
        }
    }

    void readsUnknownImplicitSequences()
    {
        // An implicit VR file with a defined-length sequence the dictionary
        // doesn't know, holding a patient name. It must still be cleaned.
        auto element = [](quint16 group, quint16 number, const QByteArray &value) {
            QByteArray bytes = u16(group) + u16(number);
            QByteArray length(4, '\0');
            qToLittleEndian(quint32(value.size()), length.data());
            return bytes + length + value;
        };
        const QByteArray item = element(0xFFFE, 0xE000, element(0x0010, 0x0010, "SECRET^NAME "));
        File file = synthetic(Spec{.transferSyntax = ImplicitLittleEndian});
        QByteArray bytes = serialize(file) + element(0x0018, 0x9999, item);
        File parsed;
        QString error;
        QVERIFY2(parse(bytes, &parsed, &error), qPrintable(error));
        const Element *sequence = find(parsed.dataset, makeTag(0x0018, 0x9999));
        QVERIFY(sequence);
        QCOMPARE(sequence->vr, QByteArray("SQ"));

        Anonymizer anonymizer;
        const File out = anonymizer.apply(parsed, Profile());
        QCOMPARE(string(find(out.dataset, makeTag(0x0018, 0x9999))->items[0], PatientName), QString());
    }

    void reportsUnsupportedTransferSyntaxes()
    {
        QTemporaryDir dir;
        File file = synthetic(Spec{});
        putString(file.meta, makeTag(0x0002, 0x0010), "UI", "1.2.840.10008.1.2.2");
        const QString path = write(dir.filePath("in/big.dcm"), file);

        File parsed;
        QString error;
        QVERIFY(!read(path, &parsed, &error));
        QVERIFY2(error.contains("Explicit VR Big Endian"), qPrintable(error));
        QVERIFY(error.contains("Unsupported transfer syntax"));

        Anonymizer anonymizer;
        const RunResult result = anonymizeTree(dir.filePath("in"), dir.filePath("out"), {}, Profile(), anonymizer);
        QCOMPARE(result.written, 0);
        QCOMPARE(result.failed, 1);
        QVERIFY(result.files[0].error.contains("Unsupported transfer syntax"));
    }

    void copiesCompressedPixelsAndCleansTags()
    {
        File file = synthetic(Spec{});
        file.transferSyntax = "1.2.840.10008.1.2.4.50";
        putString(file.meta, makeTag(0x0002, 0x0010), "UI", file.transferSyntax);
        putString(file.meta, makeTag(0x0002, 0x0026), "UR", "dicom://pacs.example/ae");
        putString(file.meta, makeTag(0x0002, 0x0033), "UI", "1.2.826.0.1.3680043.9.7777.rtv");
        QByteArray fragments = u16(0xFFFE) + u16(0xE000) + QByteArray(4, '\0');
        const QByteArray frame("\xff\xd8 fake frame \xff\xd9");
        QByteArray length(4, '\0');
        qToLittleEndian(quint32(frame.size() + frame.size() % 2), length.data());
        fragments += u16(0xFFFE) + u16(0xE000) + length + frame;
        if (frame.size() % 2)
            fragments.append('\0');
        fragments += u16(0xFFFE) + u16(0xE0DD) + QByteArray(4, '\0');
        Element pixels = binary(PixelData, "OB", fragments);
        pixels.encapsulated = true;
        put(file.dataset, pixels);
        putString(file.dataset, makeTag(0x0010, 0x0033), "LO", "Showa 45.1.15");
        putString(file.dataset, makeTag(0x6000, 0x1500), "LO", "SMITH^JANE");
        putString(file.dataset, makeTag(0x0020, 0x0242), "UI", "1.2.826.0.1.3680043.9.7777.99");

        File parsed;
        QString error;
        QVERIFY2(parse(serialize(file), &parsed, &error), qPrintable(error));
        QVERIFY(find(parsed.dataset, PixelData)->encapsulated);
        QCOMPARE(find(parsed.dataset, PixelData)->value, fragments);

        Anonymizer anonymizer;
        const File out = anonymizer.apply(parsed, Profile());
        QCOMPARE(find(out.dataset, PixelData)->value, fragments);
        QCOMPARE(string(out.dataset, PatientName), QString());
        QVERIFY(!find(out.dataset, makeTag(0x0010, 0x0033)));
        QVERIFY(!find(out.dataset, makeTag(0x6000, 0x1500)));
        QVERIFY(string(out.dataset, makeTag(0x0020, 0x0242)).startsWith("2.25."));
        QVERIFY(!find(out.meta, makeTag(0x0002, 0x0026)));
        QVERIFY(string(out.meta, makeTag(0x0002, 0x0033)).startsWith("2.25."));
        QCOMPARE(out.transferSyntax, file.transferSyntax);
    }

    void removesAndEmptiesTags()
    {
        Anonymizer anonymizer;
        const File out = anonymizer.apply(synthetic(Spec{}), Profile());
        QVERIFY(find(out.dataset, PatientName));
        QCOMPARE(string(out.dataset, PatientName), QString());
        QCOMPARE(string(out.dataset, PatientID), QString());
        QCOMPARE(string(out.dataset, StudyDate), QString());
        QVERIFY(!find(out.dataset, InstitutionName));
        QVERIFY(!find(out.dataset, PrivateCreator));
        QVERIFY(!find(out.dataset, PrivateValue));
        QCOMPARE(string(out.dataset, Modality), QString("CT"));
        QCOMPARE(string(out.dataset, PatientIdentityRemoved), QString("YES"));
        QCOMPARE(find(out.dataset, PixelData)->value, QByteArray::fromHex("0100020003000400"));
    }

    void coversTheWholeProfile()
    {
        // PS3.15 2026d Table E.1-1 lists 653 attributes outside the command
        // and directory groups; every one needs an action.
        QVERIFY(dictionary::profileEntries().size() >= 653);
        QCOMPARE(dictionary::lookup(makeTag(0x3006, 0x0026))->basic, 'Z');  // ROI Name
        QCOMPARE(dictionary::lookup(makeTag(0x0070, 0x0006))->basic, 'D');  // Unformatted Text Value
        QCOMPARE(dictionary::lookup(makeTag(0x0042, 0x0011))->basic, 'D');  // Encapsulated Document
        QCOMPARE(dictionary::lookup(makeTag(0x0008, 0x0055))->basic, 'X');  // Station AE Title
        QCOMPARE(dictionary::lookup(makeTag(0x0062, 0x0021))->basic, 'U');  // Tracking UID
        QCOMPARE(dictionary::lookup(makeTag(0x006A, 0x0003))->basic, 'U');  // Annotation Group UID
    }

    void cleansTheMetaAndCurves()
    {
        File file = synthetic(Spec{});
        putString(file.meta, makeTag(0x0002, 0x0013), "SH", "SCANNER_9");
        putString(file.meta, makeTag(0x0002, 0x0017), "AE", "SENDER");
        putString(file.meta, makeTag(0x0002, 0x0018), "AE", "RECEIVER");
        putString(file.dataset, makeTag(0x5000, 0x2500), "LO", "curve label");
        putString(file.dataset, makeTag(0x0062, 0x0021), "UI", "1.2.826.0.1.3680043.9.7777.42");
        Anonymizer anonymizer;
        const File out = anonymizer.apply(file, Profile());
        QVERIFY(!find(out.meta, makeTag(0x0002, 0x0017)));
        QVERIFY(!find(out.meta, makeTag(0x0002, 0x0018)));
        QVERIFY(string(out.meta, makeTag(0x0002, 0x0012)).startsWith("2.25."));
        QVERIFY(string(out.meta, makeTag(0x0002, 0x0013)).startsWith("ANON"));
        QVERIFY(!find(out.dataset, makeTag(0x5000, 0x2500)));
        QVERIFY(string(out.dataset, makeTag(0x0062, 0x0021)).startsWith("2.25."));
    }

    void namesMalformedSequences()
    {
        // A defined-length sequence that hits a sequence delimiter early.
        QByteArray bytes = serialize(synthetic(Spec{}));
        QByteArray length(4, '\0');
        qToLittleEndian(quint32(16), length.data());
        bytes += u16(0x0040) + u16(0x0275) + "SQ" + u16(0) + length;
        bytes += u16(0xFFFE) + u16(0xE0DD) + QByteArray(4, '\0') + QByteArray(8, '\0');
        File parsed;
        QString error;
        QVERIFY(!parse(bytes, &parsed, &error));
        QVERIFY2(error.contains("(0040,0275)"), qPrintable(error));
    }

    void removesUnlistedDatesAndNames()
    {
        File file = synthetic(Spec{.modality = "MR"});
        putString(file.dataset, makeTag(0x0018, 0x1012), "DA", "20240315");
        putString(file.dataset, makeTag(0x0032, 0x1040), "DA", "20240315");
        putString(file.dataset, makeTag(0x0040, 0xA160), "UT", "Seen by Dr Example");
        // Attributes no table of anon's names, but whose VR gives them away.
        putString(file.dataset, makeTag(0x0018, 0x9998), "PN", "SOMEONE^ELSE");
        putString(file.dataset, makeTag(0x0018, 0x9999), "DT", "20240315101500");

        Anonymizer anonymizer;
        QList<Tag> found;
        for (const auto &finding : anonymizer.check(file, Profile()))
            found << finding.tag;
        const File out = anonymizer.apply(file, Profile());
        for (Tag tag : {makeTag(0x0018, 0x1012), makeTag(0x0032, 0x1040), makeTag(0x0040, 0xA160),
                        makeTag(0x0018, 0x9998), makeTag(0x0018, 0x9999)}) {
            QVERIFY2(found.contains(tag), qPrintable(tagString(tag)));
            QVERIFY2(!find(out.dataset, tag), qPrintable(tagString(tag)));
        }

        Profile shift;
        shift.dates = DateMode::Shift;
        const File shifted = anonymizer.apply(file, shift);
        QCOMPARE(string(shifted.dataset, makeTag(0x0018, 0x1012)),
                 shiftDates("20240315", "DA", anonymizer.dateOffset(file.dataset)));

        // Implicit VR files carry no VR, so a name outside the profile's
        // list is only recognised through the dictionary.
        File implicit = synthetic(Spec{.transferSyntax = ImplicitLittleEndian});
        putString(implicit.dataset, makeTag(0x0014, 0x2006), "PN", "SOMEONE^ELSE");
        File parsed;
        QString error;
        QVERIFY2(parse(serialize(implicit), &parsed, &error), qPrintable(error));
        QCOMPARE(find(parsed.dataset, makeTag(0x0014, 0x2006))->vr, QByteArray("PN"));
        QVERIFY(!find(anonymizer.apply(parsed, Profile()).dataset, makeTag(0x0014, 0x2006)));

        // Explicit VR, defined-length UN, whose items are implicit VR.
        const QByteArray nameValue("SECRET^NAME ");
        QByteArray nameLength(4, '\0');
        qToLittleEndian(quint32(nameValue.size()), nameLength.data());
        const QByteArray name = u16(0x0010) + u16(0x0010) + nameLength + nameValue;
        QByteArray itemLength(4, '\0');
        qToLittleEndian(quint32(name.size()), itemLength.data());
        const QByteArray item = u16(0xFFFE) + u16(0xE000) + itemLength + name;
        QByteArray unLength(4, '\0');
        qToLittleEndian(quint32(item.size()), unLength.data());
        const QByteArray un = u16(0x0018) + u16(0x9999) + QByteArray("UN") + u16(0) + unLength + item;
        QByteArray explicitBytes = serialize(synthetic(Spec{})) + un;
        QVERIFY2(parse(explicitBytes, &parsed, &error), qPrintable(error));
        const Element *unknown = find(parsed.dataset, makeTag(0x0018, 0x9999));
        QVERIFY(unknown);
        QCOMPARE(unknown->vr, QByteArray("SQ"));
        QVERIFY(!serialize(anonymizer.apply(parsed, Profile())).contains("SECRET^NAME"));
    }

    void replacesTheMetaUidWithoutAnInstanceUid()
    {
        const Spec spec;
        Profile profile;
        profile.actions.insert(SOPInstanceUID, Action::Remove);
        Anonymizer anonymizer;
        const File out = anonymizer.apply(synthetic(spec), profile);
        QVERIFY(!find(out.dataset, SOPInstanceUID));
        const QString meta = string(out.meta, MediaStorageSOPInstanceUID);
        QVERIFY(meta.startsWith("2.25."));
        QCOMPARE(meta, anonymizer.uid(spec.sop));
        QCOMPARE(anonymizer.uidMap().value(spec.sop).toString(), meta);
        QVERIFY(!serialize(out).contains(spec.sop.toLatin1()));
    }

    void keepsItsOwnRecordTags()
    {
        File file = synthetic(Spec{});
        Dataset item;
        putString(item, makeTag(0x0008, 0x0100), "SH", "OLDCODE");
        put(file.dataset, Element{makeTag(0x0012, 0x0064), "SQ", {}, {item}, -1});
        putString(file.dataset, makeTag(0x0012, 0x0063), "LO", "Old method");
        Profile profile;
        profile.actions.insert(makeTag(0x0012, 0x0063), Action::Remove);
        profile.actions.insert(makeTag(0x0012, 0x0064), Action::Remove);

        Anonymizer anonymizer;
        QList<Row> rows;
        const File out = anonymizer.apply(file, profile, &rows);
        QVERIFY(string(out.dataset, makeTag(0x0012, 0x0063)).contains("Basic Application"));
        for (int i = 0; i < rows.size(); ++i) {
            if (rows[i].tag != makeTag(0x0012, 0x0063) && rows[i].tag != makeTag(0x0012, 0x0064))
                continue;
            QVERIFY(rows[i].locked);
            QVERIFY(!rows[i].removed);
            QVERIFY(i + 1 == rows.size() || rows[i + 1].depth == 0);
        }
        for (const auto &row : rows)
            QVERIFY(row.original != "OLDCODE");
    }

    void userChoicesOverrideTheProfile()
    {
        Profile profile;
        profile.actions.insert(PatientID, Action::Hash);
        profile.actions.insert(PatientName, Action::Replace);
        profile.values.insert(PatientName, "SUBJECT 01");
        profile.actions.insert(InstitutionName, Action::Keep);
        Anonymizer anonymizer;
        const File a = anonymizer.apply(synthetic(Spec{}), profile);
        const File b = anonymizer.apply(synthetic(Spec{.sop = "1.2.826.0.1.3680043.9.7777.1.1.2"}), profile);
        const File other = anonymizer.apply(synthetic(Spec{.patientId = "SYN-0002"}), profile);
        QVERIFY(QRegularExpression("^ANON[0-9A-F]{12}$").match(string(a.dataset, PatientID)).hasMatch());
        QCOMPARE(string(a.dataset, PatientID), string(b.dataset, PatientID));
        QVERIFY(string(a.dataset, PatientID) != string(other.dataset, PatientID));
        QCOMPARE(string(a.dataset, PatientName), QString("SUBJECT 01"));
        QCOMPARE(string(a.dataset, InstitutionName), QString("Example General Hospital"));
    }

    void remapsUidsConsistently()
    {
        QTemporaryDir dir;
        const Spec first;
        Spec second;
        second.sop = "1.2.826.0.1.3680043.9.7777.1.1.2";
        second.referenced = first.sop;
        write(dir.filePath("in/a.dcm"), synthetic(first));
        write(dir.filePath("in/b.dcm"), synthetic(second));

        Anonymizer anonymizer;
        const RunResult result = anonymizeTree(dir.filePath("in"), dir.filePath("out"), dir.filePath("audit.json"),
                                               Profile(), anonymizer);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.written, 2);
        const File a = outputFor(result, "a.dcm"), b = outputFor(result, "b.dcm");

        const QString study = string(a.dataset, StudyInstanceUID);
        QVERIFY(study.startsWith("2.25."));
        QVERIFY(study != first.study);
        QCOMPARE(string(b.dataset, StudyInstanceUID), study);
        QCOMPARE(string(b.dataset, SeriesInstanceUID), string(a.dataset, SeriesInstanceUID));
        QVERIFY(string(a.dataset, SOPInstanceUID) != string(b.dataset, SOPInstanceUID));
        // A reference inside a sequence follows the instance it points at.
        QCOMPARE(string(find(b.dataset, ReferencedImageSequence)->items[0], ReferencedSOPInstanceUID),
                 string(a.dataset, SOPInstanceUID));
        QCOMPARE(string(a.meta, MediaStorageSOPInstanceUID), string(a.dataset, SOPInstanceUID));
        // Output files are named by their new UID, never their original name.
        QCOMPARE(QFileInfo(result.files[0].output).fileName(), string(a.dataset, SOPInstanceUID) + ".dcm");

        QFile auditFile(dir.filePath("audit.json"));
        QVERIFY(auditFile.open(QIODevice::ReadOnly));
        const QJsonObject uids = QJsonDocument::fromJson(auditFile.readAll()).object().value("uids").toObject();
        QCOMPARE(uids.value(first.study).toString(), study);
        QCOMPARE(uids.value(first.sop).toString(), string(a.dataset, SOPInstanceUID));
    }

    void keepsUidsWhenAsked()
    {
        Profile profile;
        profile.remapUids = false;
        Anonymizer anonymizer;
        const File out = anonymizer.apply(synthetic(Spec{}), profile);
        QCOMPARE(string(out.dataset, StudyInstanceUID), Spec().study);
    }

    void shiftsDatesConsistentlyPerPatient()
    {
        QTemporaryDir dir;
        write(dir.filePath("in/a.dcm"), synthetic(Spec{.date = "20240110"}));
        write(dir.filePath("in/b.dcm"), synthetic(Spec{.sop = "1.2.826.0.1.3680043.9.7777.1.1.2", .date = "20240305"}));

        Profile profile;
        profile.dates = DateMode::Shift;
        Anonymizer anonymizer;
        const RunResult result = anonymizeTree(dir.filePath("in"), dir.filePath("out"), {}, profile, anonymizer);
        QCOMPARE(result.written, 2);
        const File a = outputFor(result, "a.dcm"), b = outputFor(result, "b.dcm");
        const QDate shiftedA = QDate::fromString(string(a.dataset, StudyDate), "yyyyMMdd");
        const QDate shiftedB = QDate::fromString(string(b.dataset, StudyDate), "yyyyMMdd");
        QVERIFY(shiftedA.isValid() && shiftedB.isValid());
        QVERIFY(shiftedA < QDate(2024, 1, 10));
        // One offset per patient keeps the interval between studies.
        QCOMPARE(shiftedA.daysTo(shiftedB), QDate(2024, 1, 10).daysTo(QDate(2024, 3, 5)));
        QCOMPARE(string(a.dataset, StudyTime), QString("101500"));
        QCOMPARE(string(a.dataset, makeTag(0x0028, 0x0303)), QString("MODIFIED"));
        QCOMPARE(QDate(2024, 1, 10).daysTo(shiftedA), anonymizer.dateOffset(synthetic(Spec{}).dataset));
        // The same patient in another run with the same secret shifts the same way.
        Anonymizer again(anonymizer.secret());
        QCOMPARE(again.dateOffset(synthetic(Spec{}).dataset), anonymizer.dateOffset(synthetic(Spec{}).dataset));
        QCOMPARE(shiftDates("20240229", "DA", 1), QString("20240301"));
        QCOMPARE(shiftDates("20240110120000.5", "DT", -10), QString("20231231120000.5"));
        QCOMPARE(shiftDates("not a date", "DA", 3), QString());
    }

    void leavesInputsByteForByteUnchanged()
    {
        QTemporaryDir dir;
        write(dir.filePath("in/series/a.dcm"), synthetic(Spec{}));
        write(dir.filePath("in/series/b"), synthetic(Spec{.sop = "1.2.826.0.1.3680043.9.7777.1.1.2", .transferSyntax = ImplicitLittleEndian}));
        writeText(dir.filePath("in/notes.txt"), "not dicom");
        const auto before = fingerprints(dir.filePath("in"));

        Profile profile;
        profile.dates = DateMode::Shift;
        Anonymizer anonymizer;
        const RunResult result = anonymizeTree(dir.filePath("in"), dir.filePath("out"), dir.filePath("keys/audit.json"),
                                               profile, anonymizer);
        QCOMPARE(result.written, 2);
        QCOMPARE(result.skipped.size(), 1);
        QCOMPARE(fingerprints(dir.filePath("in")), before);
        QCOMPARE(QDir(dir.filePath("out")).entryList(QDir::Files).size(), 2);
    }

    void refusesUnsafeDestinations()
    {
        QTemporaryDir dir;
        write(dir.filePath("in/a.dcm"), synthetic(Spec{}));
        const auto before = fingerprints(dir.filePath("in"));
        Anonymizer anonymizer;
        QVERIFY(!anonymizeTree(dir.filePath("in"), dir.filePath("in"), {}, Profile(), anonymizer).error.isEmpty());
        QVERIFY(!anonymizeTree(dir.filePath("in"), dir.filePath("in/out"), {}, Profile(), anonymizer).error.isEmpty());
        QVERIFY(!anonymizeTree(dir.filePath("in"), dir.path(), {}, Profile(), anonymizer).error.isEmpty());
        QVERIFY(!anonymizeTree(dir.filePath("in/a.dcm"), dir.filePath("in"), {}, Profile(), anonymizer).error.isEmpty());
        QVERIFY(!anonymizeTree(dir.filePath("in"), dir.filePath("out"), dir.filePath("out/audit.json"), Profile(),
                               anonymizer).error.isEmpty());
        QCOMPARE(fingerprints(dir.filePath("in")), before);
        QVERIFY(!QFileInfo::exists(dir.filePath("out")));

        // A second run makes new UIDs, so it must not mix into the first's folder.
        QCOMPARE(anonymizeTree(dir.filePath("in"), dir.filePath("out"), {}, Profile(), anonymizer).written, 1);
        QVERIFY(!anonymizeTree(dir.filePath("in"), dir.filePath("out"), {}, Profile(), anonymizer).error.isEmpty());
        QCOMPARE(QDir(dir.filePath("out")).entryList(QDir::Files).size(), 1);
    }

    void reportsFilesItCannotRead()
    {
        QTemporaryDir dir;
        const QString locked = write(dir.filePath("in/locked.dcm"), synthetic(Spec{}));
        write(dir.filePath("in/b.dcm"), synthetic(Spec{.sop = "1.2.826.0.1.3680043.9.7777.1.1.2"}));
        QFile::setPermissions(locked, QFileDevice::Permissions());
        if (QFileInfo(locked).isReadable())
            QSKIP("Running with permissions that can read any file.");
        Anonymizer anonymizer;
        const RunResult result = anonymizeTree(dir.filePath("in"), dir.filePath("out"), {}, Profile(), anonymizer);
        QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QCOMPARE(result.written, 1);
        QCOMPARE(result.failed, 1);
        QVERIFY(result.files[1].input.endsWith("locked.dcm"));
        QVERIFY2(result.files[1].error.contains("locked.dcm"), qPrintable(result.files[1].error));
    }

    void neverCallsBurnedInFilesClean()
    {
        QTemporaryDir dir;
        write(dir.filePath("in/us.dcm"), synthetic(Spec{.modality = "US"}));
        Anonymizer anonymizer;
        const RunResult result = anonymizeTree(dir.filePath("in"), dir.filePath("out"), {}, Profile(), anonymizer);
        QCOMPARE(result.written, 1);
        QCOMPARE(result.risky, 1);
        const File out = load(result.files[0].output);
        QCOMPARE(string(out.dataset, PatientIdentityRemoved), QString("NO"));
        const auto findings = anonymizer.check(out, Profile());
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].tag, PixelData);

        File flagged = synthetic(Spec{});
        putString(flagged.dataset, makeTag(0x0028, 0x0301), "CS", "YES");
        QVERIFY(!burnedInRisk(flagged).isEmpty());
        QVERIFY(burnedInRisk(synthetic(Spec{})).isEmpty());
    }

    void checkFindsPhiAndPassesTheOutput()
    {
        Anonymizer anonymizer;
        const File original = synthetic(Spec{});
        QList<Tag> found;
        for (const auto &finding : anonymizer.check(original, Profile()))
            found << finding.tag;
        QVERIFY(found.contains(PatientName));
        QVERIFY(found.contains(InstitutionName));
        QVERIFY(found.contains(PrivateValue));
        QVERIFY(found.contains(StudyInstanceUID));

        // Devices issue 2.25 UIDs as well; the root alone isn't proof.
        found.clear();
        for (const auto &finding : anonymizer.check(synthetic(Spec{.study = "2.25.123456789"}), Profile()))
            found << finding.tag;
        QVERIFY(found.contains(StudyInstanceUID));

        Profile clean;
        const File cleaned = anonymizer.apply(original, clean);
        File reread;
        QString error;
        QVERIFY(parse(serialize(cleaned), &reread, &error, true));
        QVERIFY(anonymizer.check(reread, clean).isEmpty());

        // Shift keeps study dates, so the default (clean) profile must still
        // report them. A file that merely claims MODIFIED does not get a pass.
        Profile shift;
        shift.dates = DateMode::Shift;
        const File shifted = anonymizer.apply(original, shift);
        QVERIFY(parse(serialize(shifted), &reread, &error, true));
        QVERIFY(anonymizer.check(reread, shift).isEmpty());
        QList<Tag> flagged;
        for (const auto &finding : anonymizer.check(reread, clean))
            flagged << finding.tag;
        QVERIFY(flagged.contains(StudyDate));

        File forged = original;
        putString(forged.dataset, makeTag(0x0028, 0x0303), "CS", "MODIFIED");
        putString(forged.dataset, makeTag(0x0012, 0x0062), "CS", "YES");
        putString(forged.dataset, makeTag(0x0012, 0x0063), "LO", "Basic Application Confidentiality Profile");
        flagged.clear();
        for (const auto &finding : anonymizer.check(forged, clean))
            flagged << finding.tag;
        QVERIFY(flagged.contains(makeTag(0x0010, 0x0030)));
        QVERIFY(flagged.contains(StudyDate));
    }

    void shiftFollowsTheOptionAndTheAuditNamesThePatient()
    {
        QTemporaryDir dir;
        File file = synthetic(Spec{.date = "20240110"});
        putString(file.dataset, makeTag(0x0010, 0x0032), "TM", "083015");
        putString(file.dataset, makeTag(0x0010, 0x0033), "LO", "Showa 45.1.15");
        write(dir.filePath("in/a.dcm"), file);

        Profile profile;
        profile.dates = DateMode::Shift;
        Anonymizer anonymizer;
        const RunResult result = anonymizeTree(dir.filePath("in"), dir.filePath("out"), dir.filePath("audit.json"),
                                               profile, anonymizer);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        const File out = outputFor(result, "a.dcm");
        QCOMPARE(string(out.dataset, makeTag(0x0010, 0x0030)), QString());
        QVERIFY(!find(out.dataset, makeTag(0x0010, 0x0032)));
        QVERIFY(!find(out.dataset, makeTag(0x0010, 0x0033)));
        const QDate shifted = QDate::fromString(string(out.dataset, StudyDate), "yyyyMMdd");
        QVERIFY(shifted.isValid());
        QVERIFY(shifted < QDate(2024, 1, 10));
        QCOMPARE(string(out.dataset, StudyTime), QString("101500"));

        QFile auditFile(dir.filePath("audit.json"));
        QVERIFY(auditFile.open(QIODevice::ReadOnly));
        const QJsonObject offsets = QJsonDocument::fromJson(auditFile.readAll()).object().value("dateOffsetDays").toObject();
        QCOMPARE(offsets.value("SYN-0001").toInt(), anonymizer.dateOffset(file.dataset));
        QVERIFY(!offsets.contains(""));
    }

    void profilesRoundTrip()
    {
        QTemporaryDir dir;
        Profile profile;
        profile.dates = DateMode::Shift;
        profile.removePrivate = false;
        profile.actions.insert(PatientID, Action::Hash);
        profile.actions.insert(PatientName, Action::Replace);
        profile.values.insert(PatientName, "SUBJECT 01");
        QString error;
        QVERIFY2(profile.save(dir.filePath("p.json"), &error), qPrintable(error));
        Profile loaded;
        QVERIFY2(Profile::load(dir.filePath("p.json"), &loaded, &error), qPrintable(error));
        QVERIFY(loaded == profile);

        writeText(dir.filePath("bad.json"), R"json({"format": "anon-profile", "tags": {"(0010,0010)": {"action": "shred"}}})json");
        QVERIFY(!Profile::load(dir.filePath("bad.json"), &loaded, &error));
        QVERIFY(error.contains("shred"));

        writeText(dir.filePath("latin.json"), R"json({"format": "anon-profile", "tags": {"(0010,0010)": {"action": "replace", "value": "M\u00fcller"}}})json");
        QVERIFY(!Profile::load(dir.filePath("latin.json"), &loaded, &error));
        QVERIFY2(error.contains("(0010,0010)"), qPrintable(error));
        writeText(dir.filePath("split.json"), R"json({"format": "anon-profile", "tags": {"(0010,0010)": {"value": "A\\B"}}})json");
        QVERIFY(!Profile::load(dir.filePath("split.json"), &loaded, &error));
        QVERIFY2(error.contains("backslash"), qPrintable(error));
    }

    void checksReplacementsAgainstTheirVr()
    {
        QVERIFY(replacementError("20240315", "DA").isEmpty());
        QVERIFY(!replacementError("2024031", "DA").isEmpty());
        QVERIFY(!replacementError("20240231", "DA").isEmpty());
        QVERIFY(replacementError("101500", "TM").isEmpty());
        QVERIFY(!replacementError("251500", "TM").isEmpty());
        QVERIFY(replacementError("045Y", "AS").isEmpty());
        QVERIFY(!replacementError("45 years", "AS").isEmpty());
        QVERIFY(replacementError("1.2.3", "UI").isEmpty());
        QVERIFY(!replacementError("1.02.3", "UI").isEmpty());
        QVERIFY(!replacementError("female", "CS").isEmpty());
        QVERIFY(!replacementError(QString(65, 'A'), "LO").isEmpty());
        QVERIFY(!replacementError("1", "OW").isEmpty());
        QVERIFY(replacementError("", "DA").isEmpty());  // Emptying always fits.

        QTemporaryDir dir;
        writeText(dir.filePath("date.json"), R"json({"format": "anon-profile", "tags": {"(0008,0020)": {"action": "replace", "value": "yesterday"}}})json");
        Profile loaded;
        QString error;
        QVERIFY(!Profile::load(dir.filePath("date.json"), &loaded, &error));
        QVERIFY2(error.contains("(0008,0020)"), qPrintable(error));
    }

    void backendPreviewsUndoesAndRuns()
    {
        QTemporaryDir dir;
        write(dir.filePath("in/a.dcm"), synthetic(Spec{}));
        write(dir.filePath("in/b.dcm"), synthetic(Spec{.sop = "1.2.826.0.1.3680043.9.7777.1.1.2", .modality = "US"}));
        FakePicker picker;
        Backend backend(&picker);
        backend.loadPath(dir.filePath("in"));
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.files().size(), 2);
        QCOMPARE(backend.riskCount(), 1);
        QVERIFY(backend.unexported());
        QVERIFY(backend.changeCount() > 5);
        QCOMPARE(backend.fileChanges().size(), 2);
        QCOMPARE(backend.fileChanges()[0].toInt(), backend.changeCount());

        int nameRow = -1;
        for (int i = 0; i < backend.rows().size(); ++i)
            if (backend.rows()[i].toMap().value("name") == "PatientName")
                nameRow = i;
        QVERIFY(nameRow >= 0);
        QCOMPARE(backend.rows()[nameRow].toMap().value("action").toString(), QString("replace"));
        backend.setAction(nameRow, "keep");
        QCOMPARE(backend.rows()[nameRow].toMap().value("action").toString(), QString("keep"));
        backend.undo();
        QCOMPARE(backend.rows()[nameRow].toMap().value("action").toString(), QString("replace"));
        backend.redo();
        QCOMPARE(backend.rows()[nameRow].toMap().value("action").toString(), QString("keep"));
        backend.undo();

        picker.answers.insert(FilePicker::ChooseOutputFolder, dir.filePath("out"));
        picker.answers.insert(FilePicker::SaveAudit, dir.filePath("audit.json"));
        backend.anonymize();
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(picker.asked, (QList<FilePicker::Purpose>{FilePicker::ChooseOutputFolder, FilePicker::SaveAudit}));
        QCOMPARE(QDir(dir.filePath("out")).entryList(QDir::Files).size(), 2);
        QVERIFY(QFileInfo::exists(dir.filePath("audit.json")));
        QVERIFY(!backend.unexported());
        QVERIFY(!backend.statusNote().isEmpty());  // The ultrasound file is flagged.

        backend.setRemapUids(false);
        QVERIFY(backend.unexported());
    }

    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QCOMPARE(theme.background(), QColor("#0e0e10"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.textSize(), 12);
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        writeText(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                     "accent = \"#112233\"\n"
                                                     "bg = #fafafa # paper\n"
                                                     "foreground = '#202020'\n"
                                                     "color1 = \"#aa0000\"\n");
        writeText(dir.path() + "/theme/shell.toml", "[font]\nbase-size = 16\n");
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
        QCOMPARE(theme.textSize(), 16);
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads()
    {
        QTemporaryDir dir, hypr;
        const QString command = hypr.filePath("hyprctl");
        writeText(hypr.filePath("response.json"), "{\"int\":4}");
        writeText(command, "#!/bin/sh\necho >> '" + hypr.filePath("calls").toUtf8() + "'\ncat '" +
                               hypr.filePath("response.json").toUtf8() + "'\n");
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *socket = events.nextPendingConnection();
        QTRY_COMPARE(theme.radius(), 4);

        writeText(hypr.filePath("response.json"), "{\"int\":10}");
        QTest::qWait(300);
        QCOMPARE(theme.radius(), 4);
        socket->write("activewindow>>kitty,~\nconfigrel");
        socket->flush();
        QTest::qWait(100);
        QCOMPARE(theme.radius(), 4);
        socket->write("oaded>>\n");
        socket->flush();
        QTRY_COMPARE(theme.radius(), 10);
    }

    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile()
    {
        QTemporaryDir dir;
        writeText(dir.path() + "/language", "pt-BR\n");
        writeText(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})");
        writeText(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void catalogsCoverTheSources()
    {
        QStringList sources;
        for (const auto &name : QDir(QStringLiteral(SRCDIR "/../src")).entryList({"*.qml", "*.cpp", "*.h"}))
            sources << QStringLiteral(SRCDIR "/../src/") + name;
        QFile english(QStringLiteral(SRCDIR "/../src/i18n/en.json"));
        QVERIFY(english.open(QIODevice::ReadOnly));
        const QJsonObject catalog = QJsonDocument::fromJson(english.readAll()).object();
        const QRegularExpression call(QStringLiteral("\\b(?:qsTr|tr)\\(\\s*\"((?:\\\\.|[^\"\\\\])*)\""));
        QStringList missing;
        for (const auto &path : sources) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(file.readAll());
            for (auto it = call.globalMatch(text); it.hasNext();) {
                QString source = it.next().captured(1);
                source.replace(QStringLiteral("\\\""), QStringLiteral("\""));
                source.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
                if (!catalog.contains(source))
                    missing << QFileInfo(path).fileName() + ": " + source;
            }
        }
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join('\n')));
    }

    void shippedCatalogsAreValid()
    {
        // Every catalog compiled in parses, and keeps the placeholders of the
        // English it translates.
        for (const auto &name : QDir(QStringLiteral(SRCDIR "/../src/i18n")).entryList({"*.json"})) {
            QFile file(QStringLiteral(SRCDIR "/../src/i18n/") + name);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QJsonParseError error;
            const QJsonObject object = QJsonDocument::fromJson(file.readAll(), &error).object();
            QVERIFY2(error.error == QJsonParseError::NoError, qPrintable(name + ": " + error.errorString()));
            for (auto it = object.begin(); it != object.end(); ++it) {
                for (const char *placeholder : {"%1", "%2", "%3", "%4", "%5"}) {
                    if (!it.key().contains(placeholder) || !it.value().isString())
                        continue;
                    QVERIFY2(it.value().toString().contains(placeholder),
                             qPrintable(QStringLiteral("%1: \"%2\" lost %3").arg(name, it.key(), placeholder)));
                }
            }
        }
    }
};

QTEST_MAIN(AnonTests)
#include "anon_tests.moc"

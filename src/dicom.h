#pragma once

#include <QByteArray>
#include <QIODevice>
#include <QList>
#include <QString>

// A minimal DICOM Part 10 reader and writer for the two uncompressed little
// endian transfer syntaxes, which is what nearly every archive exports. Any
// other transfer syntax is refused by name rather than half-read.
namespace dicom {

using Tag = quint32;
constexpr Tag makeTag(quint16 group, quint16 element) { return (Tag(group) << 16) | element; }
constexpr quint16 groupOf(Tag tag) { return quint16(tag >> 16); }
constexpr quint16 elementOf(Tag tag) { return quint16(tag & 0xFFFF); }
QString tagString(Tag tag);
bool parseTag(const QString &text, Tag *tag);

struct Element;
using Dataset = QList<Element>;

struct Element {
    Tag tag = 0;
    QByteArray vr;
    QByteArray value;
    QList<Dataset> items;
    // Set when a header-only read stepped over the pixel data instead of
    // copying it, so a preview of a large series stays small in memory.
    qint64 skipped = -1;
};

inline constexpr char ImplicitLittleEndian[] = "1.2.840.10008.1.2";
inline constexpr char ExplicitLittleEndian[] = "1.2.840.10008.1.2.1";

struct File {
    Dataset meta;
    Dataset dataset;
    QString transferSyntax;
    bool implicitVr() const { return transferSyntax == QLatin1String(ImplicitLittleEndian); }
};

bool parse(const QByteArray &bytes, File *file, QString *error, bool headerOnly = false);
bool read(const QString &path, File *file, QString *error, bool headerOnly = false);
QByteArray serialize(const File &file);
bool write(const File &file, QIODevice *device);
bool looksLikeDicom(const QString &path);
QString transferSyntaxName(const QString &uid);

bool isStringVr(const QByteArray &vr);
bool hasLongLength(const QByteArray &vr);
QString displayValue(const Element &element);
QString stringValue(const Element &element);
QByteArray encodeString(const QString &text);

const Element *find(const Dataset &dataset, Tag tag);
Element *find(Dataset &dataset, Tag tag);
QString string(const Dataset &dataset, Tag tag);
void put(Dataset &dataset, const Element &element);
void putString(Dataset &dataset, Tag tag, const QByteArray &vr, const QString &value);
bool remove(Dataset &dataset, Tag tag);

}

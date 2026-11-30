#include "dicom.h"

#include "dictionary.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QtEndian>
#include <algorithm>

namespace dicom {
namespace {

constexpr Tag Item = makeTag(0xFFFE, 0xE000);
constexpr Tag ItemDelimiter = makeTag(0xFFFE, 0xE00D);
constexpr Tag SequenceDelimiter = makeTag(0xFFFE, 0xE0DD);
constexpr Tag PixelData = makeTag(0x7FE0, 0x0010);
constexpr quint32 Undefined = 0xFFFFFFFF;
// Deeper nesting than this is a damaged or hostile file, not a real dataset.
constexpr int MaximumDepth = 64;

QString tr(const char *text, int n = -1) { return QCoreApplication::translate("anon", text, nullptr, n); }

void appendU16(QByteArray &out, quint16 value) {
    char bytes[2];
    qToLittleEndian(value, bytes);
    out.append(bytes, 2);
}

void appendU32(QByteArray &out, quint32 value) {
    char bytes[4];
    qToLittleEndian(value, bytes);
    out.append(bytes, 4);
}

void appendTag(QByteArray &out, Tag tag) {
    appendU16(out, groupOf(tag));
    appendU16(out, elementOf(tag));
}

bool validVr(const QByteArray &vr) {
    return vr.size() == 2 && vr[0] >= 'A' && vr[0] <= 'Z' && vr[1] >= 'A' && vr[1] <= 'Z';
}

class Reader {
public:
    Reader(const QByteArray &bytes, bool headerOnly)
        : m_bytes(bytes), m_data(bytes.constData()), m_headerOnly(headerOnly) {}

    QString error;
    qint64 pos = 0;

    bool remaining(qint64 count) const { return count >= 0 && pos + count <= m_bytes.size(); }
    qint64 size() const { return m_bytes.size(); }

    Tag peekTag() const {
        const char *at = m_data + pos;
        return makeTag(qFromLittleEndian<quint16>(at), qFromLittleEndian<quint16>(at + 2));
    }

    bool readElement(Element &element, bool implicit, int depth) {
        if (!remaining(8))
            return fail(tr("The file ends in the middle of an element."));
        element.tag = readTag();
        quint32 length = 0;
        bool sequenceIsImplicit = implicit;
        if (implicit) {
            element.vr = dictionary::vrFor(element.tag);
            length = readU32();
        } else {
            element.vr = m_bytes.mid(pos, 2);
            pos += 2;
            if (!validVr(element.vr))
                return fail(tr("Element %1 has an unreadable value representation.").arg(tagString(element.tag)));
            if (hasLongLength(element.vr)) {
                if (!remaining(6))
                    return fail(tr("The file ends in the middle of an element."));
                pos += 2;
                length = readU32();
            } else {
                length = readU16();
            }
            // An undefined-length UN is a sequence encoded in implicit VR
            // (PS3.5 6.2.2), whatever the file's own transfer syntax is.
            sequenceIsImplicit = element.vr == "UN";
        }

        if (length == Undefined) {
            if (element.vr == "OB" || element.vr == "OW")
                return readEncapsulated(element);
            if (element.vr != "SQ" && element.vr != "UN")
                return fail(tr("Element %1 has an undefined length, which is not supported.")
                                .arg(tagString(element.tag)));
            element.vr = "SQ";
            return readSequence(element, -1, sequenceIsImplicit, depth);
        }
        if (!remaining(length))
            return fail(tr("Element %1 runs past the end of the file.").arg(tagString(element.tag)));
        if (element.vr == "SQ")
            return readSequence(element, pos + length, implicit, depth);

        // A sequence a writer didn't know is stored as UN. Implicit VR has no
        // other choice; explicit VR toolkits do it too, with a defined length.
        // Items inside are implicit VR (PS3.5 6.2.2). Read them when they
        // start like a sequence, so names inside are not passed through.
        if (element.vr == "UN" && length >= 8 && readTagAt(pos) == Item) {
            Reader probe(m_bytes, m_headerOnly);
            probe.pos = pos;
            Element candidate = element;
            candidate.vr = "SQ";
            if (probe.readSequence(candidate, pos + length, true, depth)) {
                element = candidate;
                pos = probe.pos;
                return true;
            }
        }

        if (m_headerOnly && element.tag == PixelData) {
            element.skipped = length;
        } else {
            // A deep copy: the source may be a memory-mapped file that is
            // unmapped once reading is done.
            element.value = QByteArray(m_data + pos, length);
        }
        pos += length;
        return true;
    }

    // Reads elements up to the offset end, or up to an item delimiter when
    // end is -1 (an undefined-length item).
    bool readDataset(Dataset &out, qint64 end, bool implicit, int depth) {
        if (depth > MaximumDepth)
            return fail(tr("Sequences are nested too deeply."));
        while (end < 0 || pos < end) {
            if (!remaining(8) || (end >= 0 && pos + 8 > end))
                return fail(end < 0 ? tr("An item ends without its delimiter.")
                                    : tr("The file ends in the middle of an element."));
            if (peekTag() == ItemDelimiter) {
                pos += 8;
                if (end < 0)
                    return true;
                continue;
            }
            Element element;
            if (!readElement(element, implicit, depth))
                return false;
            // Group lengths outside the file meta are retired, and would be
            // wrong as soon as anything in the group changes.
            if (elementOf(element.tag) == 0 && groupOf(element.tag) != 2)
                continue;
            out.append(element);
        }
        if (pos != end)
            return fail(tr("An item's length does not match its contents."));
        return true;
    }

    bool readSequence(Element &sequence, qint64 end, bool implicit, int depth) {
        while (end < 0 || pos < end) {
            if (!remaining(8))
                return fail(tr("Sequence %1 ends without its delimiter.").arg(tagString(sequence.tag)));
            const Tag tag = readTag();
            const quint32 length = readU32();
            if (tag == SequenceDelimiter) {
                if (end < 0 || pos == end)
                    return true;
                return fail(tr("Sequence %1 ends before its stated length.").arg(tagString(sequence.tag)));
            }
            if (tag != Item)
                return fail(tr("Sequence %1 holds something other than items.").arg(tagString(sequence.tag)));
            Dataset item;
            if (length == Undefined) {
                if (!readDataset(item, -1, implicit, depth + 1))
                    return false;
            } else {
                if (!remaining(length) || (end >= 0 && pos + length > end))
                    return fail(tr("An item in sequence %1 runs past its end.").arg(tagString(sequence.tag)));
                if (!readDataset(item, pos + length, implicit, depth + 1))
                    return false;
            }
            sequence.items.append(item);
        }
        if (pos != end)
            return fail(tr("Sequence %1's length does not match its items.").arg(tagString(sequence.tag)));
        return true;
    }

    // Compressed pixel data is a sequence of items, not a dataset. Keep the
    // bytes, delimiter included, so they can be written back unchanged.
    bool readEncapsulated(Element &element) {
        const qint64 start = pos;
        while (true) {
            if (!remaining(8))
                return fail(tr("Element %1 ends in the middle of its compressed data.").arg(tagString(element.tag)));
            const Tag tag = readTag();
            const quint32 length = readU32();
            if (tag == SequenceDelimiter) {
                if (length != 0)
                    return fail(tr("Element %1 has a compressed-data delimiter with a length.").arg(tagString(element.tag)));
                break;
            }
            if (tag != Item)
                return fail(tr("Element %1 holds something other than compressed fragments.").arg(tagString(element.tag)));
            if (length == Undefined || !remaining(length))
                return fail(tr("Element %1 has a compressed fragment that doesn't fit.").arg(tagString(element.tag)));
            pos += length;
        }
        element.encapsulated = true;
        if (m_headerOnly && element.tag == PixelData)
            element.skipped = pos - start;
        else
            element.value = QByteArray(m_data + start, pos - start);
        return true;
    }

private:
    bool fail(const QString &message) {
        if (error.isEmpty())
            error = message;
        return false;
    }
    quint16 readU16() {
        const quint16 value = qFromLittleEndian<quint16>(m_data + pos);
        pos += 2;
        return value;
    }
    quint32 readU32() {
        const quint32 value = qFromLittleEndian<quint32>(m_data + pos);
        pos += 4;
        return value;
    }
    Tag readTag() {
        const quint16 group = readU16();
        return makeTag(group, readU16());
    }
    Tag readTagAt(qint64 at) const {
        const char *p = m_data + at;
        return makeTag(qFromLittleEndian<quint16>(p), qFromLittleEndian<quint16>(p + 2));
    }

    const QByteArray &m_bytes;
    const char *m_data;
    bool m_headerOnly;
};

// The VR and length that precede a non-sequence element's value, with the
// value padded to an even length as the standard requires.
QByteArray valueHeader(const Element &element, bool implicit, QByteArray *value) {
    Q_ASSERT(element.skipped < 0);
    QByteArray out;
    QByteArray vr = validVr(element.vr) ? element.vr : QByteArray("UN");
    *value = element.value;
    if (value->size() % 2)
        value->append(isStringVr(vr) && vr != "UI" ? ' ' : '\0');
    if (implicit) {
        appendU32(out, quint32(value->size()));
    } else {
        // A short-length VR can't hold more than 64 KiB; UN can hold anything.
        if (!hasLongLength(vr) && value->size() > 0xFFFF)
            vr = "UN";
        out.append(vr);
        if (hasLongLength(vr)) {
            appendU16(out, 0);
            appendU32(out, quint32(value->size()));
        } else {
            appendU16(out, quint16(value->size()));
        }
    }
    return out;
}

void writeElement(QByteArray &out, const Element &element, bool implicit) {
    appendTag(out, element.tag);
    if (element.encapsulated) {
        Q_ASSERT(element.skipped < 0);
        if (!implicit) {
            const QByteArray vr = element.vr == "OW" ? element.vr : QByteArray("OB");
            out.append(vr);
            appendU16(out, 0);
        }
        appendU32(out, Undefined);
        out.append(element.value);
        return;
    }
    if (element.vr == "SQ") {
        // Sequences and items are written with undefined lengths, which is
        // valid in both transfer syntaxes and needs no length bookkeeping.
        if (!implicit) {
            out.append("SQ");
            appendU16(out, 0);
        }
        appendU32(out, Undefined);
        for (const auto &item : element.items) {
            appendTag(out, Item);
            appendU32(out, Undefined);
            for (const auto &child : item)
                writeElement(out, child, implicit);
            appendTag(out, ItemDelimiter);
            appendU32(out, 0);
        }
        appendTag(out, SequenceDelimiter);
        appendU32(out, 0);
        return;
    }

    QByteArray value;
    out.append(valueHeader(element, implicit, &value));
    out.append(value);
}

template <typename T>
QString numbers(const QByteArray &bytes) {
    QStringList values;
    const int count = bytes.size() / int(sizeof(T));
    for (int i = 0; i < count && i < 8; ++i)
        values << QString::number(qFromLittleEndian<T>(bytes.constData() + i * sizeof(T)));
    if (count > 8)
        values << QStringLiteral("…");
    return values.join('\\');
}

// Compressed transfer syntaxes still store the dataset as explicit VR little
// endian; only the pixel data is encapsulated. Big endian and deflated are not.
bool littleEndianSyntax(const QString &uid, bool *implicit) {
    if (uid == QLatin1String(ImplicitLittleEndian)) {
        *implicit = true;
        return true;
    }
    if (uid == QLatin1String(ExplicitLittleEndian) || uid.startsWith(QLatin1String("1.2.840.10008.1.2.4")) ||
        uid == QLatin1String("1.2.840.10008.1.2.5") || uid.startsWith(QLatin1String("1.2.840.10008.1.2.5."))) {
        *implicit = false;
        return true;
    }
    return false;
}

}

QString tagString(Tag tag) {
    return QStringLiteral("(%1,%2)")
        .arg(groupOf(tag), 4, 16, QLatin1Char('0'))
        .arg(elementOf(tag), 4, 16, QLatin1Char('0'))
        .toUpper();
}

bool parseTag(const QString &text, Tag *tag) {
    static const QRegularExpression pattern(R"(^\(?\s*([0-9A-Fa-f]{4})\s*,?\s*([0-9A-Fa-f]{4})\s*\)?$)");
    const auto match = pattern.match(text.trimmed());
    if (!match.hasMatch())
        return false;
    *tag = makeTag(match.captured(1).toUShort(nullptr, 16), match.captured(2).toUShort(nullptr, 16));
    return true;
}

bool parse(const QByteArray &bytes, File *file, QString *error, bool headerOnly) {
    *file = File();
    if (bytes.size() < 132 || bytes.mid(128, 4) != "DICM") {
        *error = tr("This is not a DICOM file (there is no DICM marker at byte 128).");
        return false;
    }
    Reader reader(bytes, headerOnly);
    reader.pos = 132;
    // The file meta information is always explicit VR little endian.
    while (reader.remaining(4) && groupOf(reader.peekTag()) == 2) {
        Element element;
        if (!reader.readElement(element, false, 0)) {
            *error = reader.error;
            return false;
        }
        file->meta.append(element);
    }
    file->transferSyntax = string(file->meta, makeTag(0x0002, 0x0010));
    if (file->transferSyntax.isEmpty()) {
        *error = tr("The file meta information names no transfer syntax.");
        return false;
    }
    bool implicit = false;
    if (!littleEndianSyntax(file->transferSyntax, &implicit)) {
        *error = tr("Unsupported transfer syntax: %1 (%2). Big endian and deflated files cannot be anonymized.")
                     .arg(transferSyntaxName(file->transferSyntax), file->transferSyntax);
        return false;
    }
    if (!reader.readDataset(file->dataset, reader.size(), implicit, 0)) {
        *error = reader.error;
        return false;
    }
    return true;
}

bool read(const QString &path, File *file, QString *error, bool headerOnly) {
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) {
        *error = tr("Could not open %1: %2").arg(path, source.errorString());
        return false;
    }
    const qint64 size = source.size();
    if (size <= 0)
        return parse(QByteArray(), file, error, headerOnly);
    // Mapping keeps a header-only read from pulling every slice's pixels in.
    if (uchar *mapped = source.map(0, size)) {
        const QByteArray bytes = QByteArray::fromRawData(reinterpret_cast<const char *>(mapped), size);
        const bool ok = parse(bytes, file, error, headerOnly);
        source.unmap(mapped);
        return ok;
    }
    return parse(source.readAll(), file, error, headerOnly);
}

bool write(const File &file, QIODevice *device) {
    QByteArray meta;
    for (const auto &element : file.meta)
        if (element.tag != makeTag(0x0002, 0x0000))
            writeElement(meta, element, false);

    QByteArray head(128, '\0');
    head.append("DICM");
    Element groupLength{makeTag(0x0002, 0x0000), "UL", {}, {}, -1};
    appendU32(groupLength.value, quint32(meta.size()));
    writeElement(head, groupLength, false);
    head.append(meta);
    if (device->write(head) != head.size())
        return false;
    // Each top-level element goes out on its own, and a value straight from
    // the dataset, so a large pixel data element is never copied again.
    for (const auto &element : file.dataset) {
        QByteArray bytes;
        if (element.vr == "SQ") {
            writeElement(bytes, element, file.implicitVr());
            if (device->write(bytes) != bytes.size())
                return false;
            continue;
        }
        if (element.encapsulated) {
            if (element.skipped >= 0)
                return false;
            writeElement(bytes, element, file.implicitVr());
            if (device->write(bytes) != bytes.size())
                return false;
            continue;
        }
        QByteArray value;
        appendTag(bytes, element.tag);
        bytes.append(valueHeader(element, file.implicitVr(), &value));
        if (device->write(bytes) != bytes.size() || device->write(value) != value.size())
            return false;
    }
    return true;
}

QByteArray serialize(const File &file) {
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    write(file, &buffer);
    return out;
}

bool looksLikeDicom(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = file.read(132);
    return head.size() == 132 && head.mid(128, 4) == "DICM";
}

QString transferSyntaxName(const QString &uid) {
    static const QList<QPair<QString, QString>> names = {
        {"1.2.840.10008.1.2", "Implicit VR Little Endian"},
        {"1.2.840.10008.1.2.1", "Explicit VR Little Endian"},
        {"1.2.840.10008.1.2.1.99", "Deflated Explicit VR Little Endian"},
        {"1.2.840.10008.1.2.2", "Explicit VR Big Endian"},
        {"1.2.840.10008.1.2.4.50", "JPEG Baseline"},
        {"1.2.840.10008.1.2.4.51", "JPEG Extended"},
        {"1.2.840.10008.1.2.4.57", "JPEG Lossless"},
        {"1.2.840.10008.1.2.4.70", "JPEG Lossless SV1"},
        {"1.2.840.10008.1.2.4.80", "JPEG-LS Lossless"},
        {"1.2.840.10008.1.2.4.81", "JPEG-LS Near-Lossless"},
        {"1.2.840.10008.1.2.4.90", "JPEG 2000 Lossless"},
        {"1.2.840.10008.1.2.4.91", "JPEG 2000"},
        {"1.2.840.10008.1.2.4.100", "MPEG-2"},
        {"1.2.840.10008.1.2.4.102", "MPEG-4 AVC/H.264"},
        {"1.2.840.10008.1.2.4.201", "HTJ2K Lossless"},
        {"1.2.840.10008.1.2.4.203", "HTJ2K"},
        {"1.2.840.10008.1.2.5", "RLE Lossless"},
    };
    for (const auto &[known, name] : names)
        if (known == uid)
            return name;
    return tr("Unknown transfer syntax");
}

bool isStringVr(const QByteArray &vr) {
    static const QList<QByteArray> strings = {"AE", "AS", "CS", "DA", "DS", "DT", "IS", "LO", "LT",
                                              "PN", "SH", "ST", "TM", "UC", "UI", "UR", "UT"};
    return strings.contains(vr);
}

bool hasLongLength(const QByteArray &vr) {
    static const QList<QByteArray> longs = {"OB", "OD", "OF", "OL", "OV", "OW", "SQ",
                                            "SV", "UC", "UN", "UR", "UT", "UV"};
    return longs.contains(vr);
}

QString stringValue(const Element &element) {
    QByteArray bytes = element.value;
    while (!bytes.isEmpty() && (bytes.back() == ' ' || bytes.back() == '\0'))
        bytes.chop(1);
    // UTF-8 when it is valid (ISO_IR 192, and plain ASCII); Latin-1 otherwise,
    // which is the most common legacy character set.
    const QString utf8 = QString::fromUtf8(bytes);
    return utf8.contains(QChar::ReplacementCharacter) ? QString::fromLatin1(bytes) : utf8;
}

QByteArray encodeString(const QString &text) {
    return text.toUtf8();
}

QString displayValue(const Element &element) {
    if (element.vr == "SQ")
        return tr("%n items", int(element.items.size()));
    if (element.skipped >= 0)
        return tr("%n bytes", int(qMin<qint64>(element.skipped, INT_MAX)));
    if (isStringVr(element.vr))
        return stringValue(element);
    const QByteArray &vr = element.vr;
    if (vr == "US") return numbers<quint16>(element.value);
    if (vr == "SS") return numbers<qint16>(element.value);
    if (vr == "UL") return numbers<quint32>(element.value);
    if (vr == "SL") return numbers<qint32>(element.value);
    if (vr == "UV") return numbers<quint64>(element.value);
    if (vr == "SV") return numbers<qint64>(element.value);
    if (vr == "FL") return numbers<float>(element.value);
    if (vr == "FD") return numbers<double>(element.value);
    if (vr == "AT" && element.value.size() >= 4) {
        const char *p = element.value.constData();
        return tagString(makeTag(qFromLittleEndian<quint16>(p), qFromLittleEndian<quint16>(p + 2)));
    }
    return tr("%n bytes", int(element.value.size()));
}

const Element *find(const Dataset &dataset, Tag tag) {
    for (const auto &element : dataset)
        if (element.tag == tag)
            return &element;
    return nullptr;
}

Element *find(Dataset &dataset, Tag tag) {
    for (auto &element : dataset)
        if (element.tag == tag)
            return &element;
    return nullptr;
}

QString string(const Dataset &dataset, Tag tag) {
    const Element *element = find(dataset, tag);
    return element ? stringValue(*element) : QString();
}

void put(Dataset &dataset, const Element &element) {
    auto at = std::lower_bound(dataset.begin(), dataset.end(), element.tag,
                               [](const Element &e, Tag tag) { return e.tag < tag; });
    if (at != dataset.end() && at->tag == element.tag)
        *at = element;
    else
        dataset.insert(at, element);
}

void putString(Dataset &dataset, Tag tag, const QByteArray &vr, const QString &value) {
    put(dataset, Element{tag, vr, encodeString(value), {}, -1});
}

bool remove(Dataset &dataset, Tag tag) {
    for (int i = 0; i < dataset.size(); ++i)
        if (dataset[i].tag == tag) {
            dataset.removeAt(i);
            return true;
        }
    return false;
}

}

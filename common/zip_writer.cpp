#include "zip_writer.h"

#include <QDataStream>
#include <QDateTime>

namespace YACReader {

namespace {

// The signatures of the three records this writer produces. Stored little-endian, the way
// every zip is read.
constexpr quint32 localHeaderSignature = 0x04034b50;
constexpr quint32 centralHeaderSignature = 0x02014b50;
constexpr quint32 endOfCentralDirectorySignature = 0x06054b50;

// A name is written as UTF-8 and the general purpose bit 11 says so: without it a reader would
// decode the bytes in the local code page and a page name outside ASCII would not be found.
constexpr quint16 utf8NameFlag = 0x0800;

// The version of the format the entries need: 2.0 is the one that introduced the field set a
// stored entry uses. It is also what the central directory says this writer is.
constexpr quint16 version = 20;

// The CRC-32 of the zip format: reflected polynomial 0xEDB88320, computed one byte at a time.
quint32 crc32(const QByteArray &bytes)
{
    static const auto table = [] {
        QVector<quint32> values(256);
        for (quint32 index = 0; index < 256; ++index) {
            quint32 value = index;
            for (int bit = 0; bit < 8; ++bit)
                value = (value & 1) ? (value >> 1) ^ 0xEDB88320u : value >> 1;
            values[int(index)] = value;
        }
        return values;
    }();

    quint32 crc = 0xFFFFFFFFu;
    for (char byte : bytes)
        crc = table[int((crc ^ quint8(byte)) & 0xFF)] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

// The DOS date and time of the moment the file is written. A zip stores no time zone: this is
// the local time of the machine, which is what every other writer does.
void dosDateTime(quint16 &date, quint16 &time)
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDate day = now.date();
    const QTime clock = now.time();

    const int year = qMax(day.year(), 1980);
    date = quint16(((year - 1980) << 9) | (day.month() << 5) | day.day());
    time = quint16((clock.hour() << 11) | (clock.minute() << 5) | (clock.second() / 2));
}

}

ZipWriter::~ZipWriter()
{
    if (file.isOpen())
        file.close();
}

bool ZipWriter::open(const QString &path)
{
    if (file.isOpen())
        return fail();

    file.setFileName(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return fail();

    entries.clear();
    failed = false;
    return true;
}

bool ZipWriter::fail()
{
    failed = true;
    return false;
}

bool ZipWriter::addFile(const QString &name, const QByteArray &bytes)
{
    if (!file.isOpen() || failed)
        return fail();

    // A stored entry has no way to say "more than 4 GB" without Zip64, and the offset of the
    // next header is a 32-bit number too.
    const quint64 size = quint64(bytes.size());
    const quint64 offset = quint64(file.pos());
    if (size > 0xFFFFFFFFu || offset > 0xFFFFFFFFu || offset + size > 0xFFFFFFFFu)
        return fail();
    if (entries.size() >= 0xFFFF)
        return fail();

    Entry entry;
    entry.name = name.toUtf8();
    entry.crc = crc32(bytes);
    entry.size = quint32(size);
    entry.offset = quint32(offset);

    quint16 date = 0;
    quint16 time = 0;
    dosDateTime(date, time);

    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out << localHeaderSignature
        << version
        << utf8NameFlag
        << quint16(0) // stored
        << time
        << date
        << entry.crc
        << entry.size
        << entry.size // uncompressed size: stored
        << quint16(entry.name.size())
        << quint16(0); // no extra field
    if (out.status() != QDataStream::Ok)
        return fail();

    if (file.write(entry.name) != entry.name.size())
        return fail();
    if (file.write(bytes) != bytes.size())
        return fail();
    if (file.error() != QFileDevice::NoError)
        return fail();

    entries.append(entry);
    return true;
}

bool ZipWriter::close()
{
    if (!file.isOpen() || failed)
        return fail();

    quint16 date = 0;
    quint16 time = 0;
    dosDateTime(date, time);

    const quint64 centralOffset = quint64(file.pos());
    if (centralOffset > 0xFFFFFFFFu)
        return fail();

    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    for (const Entry &entry : entries) {
        out << centralHeaderSignature
            << version // made by
            << version // needed
            << utf8NameFlag
            << quint16(0) // stored
            << time
            << date
            << entry.crc
            << entry.size
            << entry.size
            << quint16(entry.name.size())
            << quint16(0) // extra
            << quint16(0) // comment
            << quint16(0) // disk
            << quint16(0) // internal attributes
            << quint32(0) // external attributes
            << entry.offset;
        if (out.status() != QDataStream::Ok)
            return fail();
        if (file.write(entry.name) != entry.name.size())
            return fail();
    }

    const quint64 centralSize = quint64(file.pos()) - centralOffset;
    if (centralSize > 0xFFFFFFFFu || entries.size() > 0xFFFF)
        return fail();

    out << endOfCentralDirectorySignature
        << quint16(0) // this disk
        << quint16(0) // disk of the central directory
        << quint16(entries.size())
        << quint16(entries.size())
        << quint32(centralSize)
        << quint32(centralOffset)
        << quint16(0); // no comment
    if (out.status() != QDataStream::Ok)
        return fail();

    if (!file.flush() || file.error() != QFileDevice::NoError)
        return fail();

    file.close();
    return true;
}

} // namespace YACReader

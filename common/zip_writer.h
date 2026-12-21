#ifndef YACREADER_ZIP_WRITER_H
#define YACREADER_ZIP_WRITER_H

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QVector>

namespace YACReader {

// A minimal writer for the merged comic: a zip of stored entries, no compression.
//
// The pages of a comic are already compressed images, so deflate would spend time to save
// almost nothing, and this Qt has no QZipWriter to hide the format behind. What is written is
// only what a reader needs to open the file: a local header per entry, the central directory
// and the end record.
//
// The format's limits are checked instead of being written around: no entry may take the file
// past 4 GB and there may be no more than 65535 entries, because Zip64 is not implemented.
class ZipWriter
{
public:
    ZipWriter() = default;
    ~ZipWriter();
    ZipWriter(const ZipWriter &) = delete;
    ZipWriter &operator=(const ZipWriter &) = delete;

    bool open(const QString &path);
    bool addFile(const QString &name, const QByteArray &bytes);
    bool close();

private:
    struct Entry {
        QByteArray name;
        quint32 crc = 0;
        quint32 size = 0;
        quint32 offset = 0;
    };

    bool fail();

    QFile file;
    QVector<Entry> entries;
    bool failed = false;
};

}

#endif // YACREADER_ZIP_WRITER_H

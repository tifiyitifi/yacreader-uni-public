#include "pair_page_reader.h"

#include "comic.h"
#include "compressed_archive.h"

#include <QBuffer>
#include <QFileInfo>
#include <QImageReader>

namespace YACReader {
namespace PageEdit {

PairPageReader::PairPageReader(QObject *parent)
    : QObject(parent)
{
}

PairPageReader::~PairPageReader()
{
    closeSide(left);
    closeSide(right);
}

bool PairPageReader::openSide(Side &side, const QString &path, QString *error)
{
    closeSide(side);

    if (!QFileInfo::exists(path)) {
        *error = tr("The file is no longer where it was saved.");
        return false;
    }

    auto *archive = new CompressedArchive(path);
    if (!archive->isValid()) {
        delete archive;
        *error = tr("%1 could not be opened as a comic.").arg(QFileInfo(path).fileName());
        return false;
    }

    const QList<QString> entries = archive->getFileNames();
    const QVector<quint32> indexes = FileComic::pageArchiveIndexes(entries);
    if (indexes.isEmpty()) {
        delete archive;
        *error = tr("%1 has no pages this reader can show.").arg(QFileInfo(path).fileName());
        return false;
    }

    side.archive = archive;
    side.indexes = indexes;
    side.names.clear();
    side.names.reserve(indexes.size());
    for (const quint32 index : std::as_const(indexes)) {
        side.names.append(index < quint32(entries.size()) ? entries.at(int(index)) : QString());
    }
    return true;
}

void PairPageReader::closeSide(Side &side)
{
    if (side.archive != nullptr) {
        delete side.archive;
        side.archive = nullptr;
    }
    side.indexes.clear();
    side.names.clear();
}

void PairPageReader::open(const QString &leftPath, const QString &rightPath, int token)
{
    closeSide(left);
    closeSide(right);

    QString error;
    if (!openSide(left, leftPath, &error) || !openSide(right, rightPath, &error)) {
        closeSide(left);
        closeSide(right);
        emit opened(token, { }, { }, error);
        return;
    }

    emit opened(token, left.names, right.names, QString());
}

void PairPageReader::readPage(int side, int page, int token)
{
    Side &file = side == 0 ? left : right;
    if (file.archive == nullptr || page < 0 || page >= file.indexes.size()) {
        emit pageFailed(token, side, page);
        return;
    }

    const QByteArray bytes = file.archive->getRawDataAtIndex(int(file.indexes.at(page)));
    if (bytes.isEmpty()) {
        emit pageFailed(token, side, page);
        return;
    }
    emit pageReady(token, side, page, bytes);
}

void PairPageReader::readPageForView(int side, int page, int token)
{
    Side &file = side == 0 ? left : right;
    if (file.archive == nullptr || page < 0 || page >= file.indexes.size()) {
        emit pageFailed(token, side, page);
        return;
    }

    const QByteArray bytes = file.archive->getRawDataAtIndex(int(file.indexes.at(page)));
    if (bytes.isEmpty()) {
        emit pageFailed(token, side, page);
        return;
    }

    // Decoded here, on the worker, so a large page does not stall the window while
    // the reader is turning one.
    QBuffer buffer;
    buffer.setData(bytes);
    QImage image;
    if (buffer.open(QIODevice::ReadOnly)) {
        QImageReader reader(&buffer);
        reader.setAutoTransform(false);
        image = reader.read();
    }

    emit pageReady(token, side, page, bytes);
    emit pageImageReady(token, side, page, image);
}

void PairPageReader::close()
{
    closeSide(left);
    closeSide(right);
}

} // namespace PageEdit
} // namespace YACReader

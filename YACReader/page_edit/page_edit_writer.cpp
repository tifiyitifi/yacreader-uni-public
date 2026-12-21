#include "page_edit_writer.h"

#include "../webtoon/webtoon_transform.h"
#include "comic.h"
#include "compressed_archive.h"
#include "zip_writer.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QStringList>
#include <QTransform>

#include <algorithm>

namespace YACReader {
namespace PageEdit {
namespace {

// The zip writer has no Zip64: one entry may not take the file past 4 GB and
// there may be no more than 65535 of them.
constexpr int MaxEntries = 65535;
constexpr qint64 MaxBytes = 0xFFFFFFFFll;

bool isZipContainer(const QString &suffix)
{
    return suffix.compare(QStringLiteral("cbz"), Qt::CaseInsensitive) == 0 || suffix.compare(QStringLiteral("zip"), Qt::CaseInsensitive) == 0;
}

// The containers the backend reads but cannot write. Their pages are bytes, so
// repacking them is a copy, not a conversion: only the name of the container
// changes.
bool isRepackableContainer(const QString &suffix)
{
    static const QStringList suffixes = {
        QStringLiteral("cbr"),
        QStringLiteral("rar"),
        QStringLiteral("cb7"),
        QStringLiteral("7z"),
        QStringLiteral("cbt"),
        QStringLiteral("tar"),
        QStringLiteral("arj"),
    };
    return suffixes.contains(suffix, Qt::CaseInsensitive);
}

bool wasCancelled(const std::shared_ptr<std::atomic_bool> &cancelled)
{
    return cancelled != nullptr && cancelled->load();
}

bool wasCancelled(const WriteRequest &request)
{
    return wasCancelled(request.cancelled);
}

WriteOutcome fail(WriteResult result, const QString &detail)
{
    WriteOutcome outcome;
    outcome.result = result;
    outcome.detail = detail;
    return outcome;
}

WriteOutcome cancelled()
{
    return fail(WriteResult::Cancelled, QString());
}

} // namespace

SourceKind sourceKindFor(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        return SourceKind::Missing;
    }
    if (info.isDir()) {
        return SourceKind::Folder;
    }

    const QString suffix = info.suffix();
    if (isZipContainer(suffix)) {
        return SourceKind::Zip;
    }
    if (isRepackableContainer(suffix)) {
        return SourceKind::OtherArchive;
    }
    if (suffix.compare(QStringLiteral("pdf"), Qt::CaseInsensitive) == 0) {
        return SourceKind::Pdf;
    }
    if (suffix.compare(QStringLiteral("epub"), Qt::CaseInsensitive) == 0) {
        return SourceKind::Epub;
    }
    return SourceKind::Other;
}

bool sourceKindIsWritable(SourceKind kind)
{
    return kind == SourceKind::Zip || kind == SourceKind::OtherArchive;
}

QString outputSuffixFor(const QString &sourcePath)
{
    const QFileInfo info(sourcePath);
    switch (sourceKindFor(sourcePath)) {
    case SourceKind::Zip:
        // A .cbz stays a .cbz and a .zip stays a .zip: the copy follows the
        // convention of the book it came from.
        return info.suffix().toLower();
    case SourceKind::OtherArchive:
        // A comic, not an archive: every reader opens a .cbz, and a bare .zip
        // would look like something to extract.
        return QStringLiteral("cbz");
    default:
        return QString();
    }
}

namespace {

// The page of a sliced webtoon, in stored orientation: every band is cropped
// out of its source page and the crops are stacked in reading order. The
// orientation is applied to the composed picture, the way the reader's own
// PageRender does it, so a band that was turned is not turned band by band.
QImage composeSliceUnit(const SliceUnit &unit, CompressedArchive &archive,
                        const QVector<quint32> &archiveIndexes,
                        QHash<int, QImage> *pageCache, QString *error)
{
    if (unit.bands.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("empty unit");
        }
        return QImage();
    }

    const auto pageImage = [&](int sourcePage) {
        if (sourcePage < 0 || sourcePage >= archiveIndexes.size()) {
            return QImage();
        }
        if (pageCache->contains(sourcePage)) {
            return pageCache->value(sourcePage);
        }
        // Units read in order, so two pages cover a seam; anything older would
        // only grow with the book.
        if (pageCache->size() > 2) {
            pageCache->clear();
        }
        const quint32 index = archiveIndexes.at(sourcePage);
        const QByteArray bytes = archive.getRawDataAtIndex(int(index));
        QImage image;
        if (!bytes.isEmpty()) {
            image.loadFromData(bytes);
        }
        pageCache->insert(sourcePage, image);
        return image;
    };

    QImage composed;
    if (unit.bands.size() == 1) {
        const Band &band = unit.bands.first();
        QImage page = pageImage(band.sourcePage);
        if (page.isNull()) {
            if (error != nullptr) {
                *error = QStringLiteral("page %1").arg(band.sourcePage);
            }
            return QImage();
        }
        const int top = qBound(0, band.top, page.height() - 1);
        const int bottom = qBound(top + 1, band.bottom, page.height());
        composed = page.copy(0, top, page.width(), bottom - top);
    } else {
        int width = 1;
        int height = 0;
        QVector<QImage> parts;
        for (const Band &band : unit.bands) {
            QImage page = pageImage(band.sourcePage);
            if (page.isNull()) {
                if (error != nullptr) {
                    *error = QStringLiteral("page %1").arg(band.sourcePage);
                }
                return QImage();
            }
            const int top = qBound(0, band.top, page.height() - 1);
            const int bottom = qBound(top + 1, band.bottom, page.height());
            QImage part = page.copy(0, top, page.width(), bottom - top);
            width = qMax(width, part.width());
            height += part.height();
            parts.append(part);
        }
        composed = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
        // The copy is a comic page, not a transparent overlay: flatten any alpha
        // onto paper white so every reader shows the same background.
        composed.fill(Qt::white);
        QPainter painter(&composed);
        int y = 0;
        for (const QImage &part : std::as_const(parts)) {
            painter.drawImage(0, y, part);
            y += part.height();
        }
    }

    if (composed.isNull()) {
        return composed;
    }

    if (unit.transform != 0) {
        QTransform pageTransform;
        const int quarter = Webtoon::transformRotation(unit.transform);
        if (quarter != 0) {
            pageTransform.rotate(quarter * 90);
        }
        if (Webtoon::transformMirrored(unit.transform)) {
            QTransform mirror;
            mirror.scale(-1, 1);
            pageTransform = pageTransform * mirror;
        }
        composed = composed.transformed(pageTransform, Qt::SmoothTransformation);
    }

    return composed;
}

QString sliceEntryName(int position, int count)
{
    const int width = qMax(4, QString::number(qMax(1, count)).size());
    return QStringLiteral("p%1.png").arg(position + 1, width, 10, QLatin1Char('0'));
}

} // namespace

WriteOutcome writeSlicedCopy(const SliceWriteRequest &request)
{
    if (request.units.isEmpty()) {
        return fail(WriteResult::NoPagesKept, QString());
    }
    if (request.units.size() > MaxEntries) {
        return fail(WriteResult::TooManyEntries, QString::number(request.units.size()));
    }

    // The sliced writer still reads the pages from an archive; a folder, a PDF
    // and an EPUB would need the reader's own backends on this thread.
    const SourceKind kind = sourceKindFor(request.sourcePath);
    if (!sourceKindIsWritable(kind)) {
        return fail(WriteResult::UnsupportedSource,
                    kind == SourceKind::Folder ? QStringLiteral("folder comic") : QFileInfo(request.sourcePath).suffix());
    }

    const QString outputSuffix = QFileInfo(request.outputPath).suffix();
    if (!isZipContainer(outputSuffix)) {
        return fail(WriteResult::UnsupportedSource, QStringLiteral("output %1").arg(request.outputPath));
    }

    CompressedArchive archive(request.sourcePath);
    if (!archive.isValid()) {
        return fail(WriteResult::SourceUnreadable, request.sourcePath);
    }
    const QList<QString> names = archive.getFileNames();
    const QVector<quint32> archiveIndexes = FileComic::pageArchiveIndexes(names);
    if (archiveIndexes.isEmpty()) {
        return fail(WriteResult::SourceUnreadable, request.sourcePath);
    }

    const QString temporary = request.outputPath + QStringLiteral(".part");
    QFile::remove(temporary);

    qint64 written = 0;
    {
        ZipWriter writer;
        if (!writer.open(temporary)) {
            return fail(WriteResult::WriteFailed, temporary);
        }

        QHash<int, QImage> pageCache;
        // A long strip asks for the same page many times in a row; one decoded
        // page is all the writer needs to keep, because the units read in order.
        pageCache.reserve(4);
        for (int position = 0; position < request.units.size(); ++position) {
            if (wasCancelled(request.cancelled)) {
                writer.close();
                QFile::remove(temporary);
                return cancelled();
            }

            QString error;
            const QImage image = composeSliceUnit(request.units.at(position), archive, archiveIndexes, &pageCache, &error);
            if (image.isNull()) {
                writer.close();
                QFile::remove(temporary);
                return fail(WriteResult::PageUnreadable, error);
            }

            QByteArray bytes;
            QBuffer buffer(&bytes);
            if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
                writer.close();
                QFile::remove(temporary);
                return fail(WriteResult::WriteFailed, QStringLiteral("page %1").arg(position + 1));
            }
            written += bytes.size();
            if (written > MaxBytes) {
                writer.close();
                QFile::remove(temporary);
                return fail(WriteResult::TooLarge, QString::number(written));
            }

            if (!writer.addFile(sliceEntryName(position, request.units.size()), bytes)) {
                writer.close();
                QFile::remove(temporary);
                return fail(WriteResult::WriteFailed, QStringLiteral("page %1").arg(position + 1));
            }
            if (request.progress) {
                request.progress(position + 1, request.units.size());
            }
        }

        if (!writer.close()) {
            QFile::remove(temporary);
            return fail(WriteResult::WriteFailed, temporary);
        }
    }

    if (request.cancelled != nullptr && request.cancelled->load()) {
        QFile::remove(temporary);
        return cancelled();
    }

    if (request.beforeVerify) {
        request.beforeVerify(temporary);
    }

    // Read every page back and decode it: the entry count alone would accept a
    // corrupt PNG. The copy replaces the name the user saw only after this, and
    // a stop asked for during the check still has to stop it.
    WriteResult verifyResult = WriteResult::Ok;
    QString verifyDetail;
    {
        CompressedArchive check(temporary);
        const QList<QString> checkNames = check.getFileNames();
        if (!check.isValid() || checkNames.size() != request.units.size()) {
            verifyResult = WriteResult::VerifyFailed;
            verifyDetail = temporary;
        } else {
            for (int index = 0; index < checkNames.size(); ++index) {
                if (request.cancelled != nullptr && request.cancelled->load()) {
                    verifyResult = WriteResult::Cancelled;
                    break;
                }
                const QByteArray bytes = check.getRawDataAtIndex(index);
                QImage image;
                if (bytes.isEmpty() || !image.loadFromData(bytes) || image.isNull()) {
                    verifyResult = WriteResult::VerifyFailed;
                    verifyDetail = checkNames.at(index);
                    break;
                }
            }
        }
    }
    // The archive above holds the file open: removing it must wait until the
    // check is destroyed, or Windows keeps the .part behind (S11).
    if (verifyResult == WriteResult::Cancelled) {
        QFile::remove(temporary);
        return cancelled();
    }
    if (verifyResult != WriteResult::Ok) {
        QFile::remove(temporary);
        return fail(verifyResult, verifyDetail);
    }
    if (request.cancelled != nullptr && request.cancelled->load()) {
        QFile::remove(temporary);
        return cancelled();
    }

    if (!QFile::rename(temporary, request.outputPath)) {
        QFile::remove(temporary);
        return fail(WriteResult::RenameFailed, request.outputPath);
    }

    WriteOutcome outcome;
    outcome.outputPath = request.outputPath;
    outcome.writtenPages = request.units.size();
    outcome.writtenBytes = QFileInfo(request.outputPath).size();
    return outcome;
}

WriteOutcome writeEditedCopy(const WriteRequest &request)
{
    const SourceKind kind = sourceKindFor(request.sourcePath);
    if (!sourceKindIsWritable(kind)) {
        return fail(WriteResult::UnsupportedSource,
                    kind == SourceKind::Folder ? QStringLiteral("folder comic") : QFileInfo(request.sourcePath).suffix());
    }

    // The writer only produces a zip, whatever the source was. Refusing another
    // output name here keeps a .cbr copy from being written into a file that
    // claims to be rar.
    const QString outputSuffix = QFileInfo(request.outputPath).suffix();
    if (!isZipContainer(outputSuffix)) {
        return fail(WriteResult::UnsupportedSource, QStringLiteral("output %1").arg(request.outputPath));
    }

    QList<int> keepPages = request.keepPages;
    std::sort(keepPages.begin(), keepPages.end());
    keepPages.erase(std::unique(keepPages.begin(), keepPages.end()), keepPages.end());
    if (keepPages.isEmpty()) {
        return fail(WriteResult::NoPagesKept, QString());
    }
    if (keepPages.size() > MaxEntries) {
        return fail(WriteResult::TooManyEntries, QString::number(keepPages.size()));
    }

    CompressedArchive archive(request.sourcePath);
    if (!archive.isValid()) {
        return fail(WriteResult::SourceUnreadable, request.sourcePath);
    }

    const QList<QString> names = archive.getFileNames();
    const QVector<quint32> archiveIndexes = FileComic::pageArchiveIndexes(names);
    if (keepPages.last() >= archiveIndexes.size()) {
        return fail(WriteResult::SourceUnreadable, QStringLiteral("page %1 of %2").arg(keepPages.last()).arg(archiveIndexes.size()));
    }

    // A leftover from a previous attempt must not be renamed into place.
    const QString temporary = request.outputPath + QStringLiteral(".part");
    QFile::remove(temporary);

    {
        ZipWriter writer;
        if (!writer.open(temporary)) {
            return fail(WriteResult::WriteFailed, temporary);
        }

        qint64 written = 0;
        for (int position = 0; position < keepPages.size(); ++position) {
            if (wasCancelled(request)) {
                writer.close();
                QFile::remove(temporary);
                return cancelled();
            }

            const int page = keepPages.at(position);
            const quint32 archiveIndex = archiveIndexes.at(page);
            if (archiveIndex >= quint32(names.size())) {
                writer.close();
                QFile::remove(temporary);
                return fail(WriteResult::SourceUnreadable, QStringLiteral("page %1").arg(page));
            }

            const QByteArray bytes = archive.getRawDataAtIndex(int(archiveIndex));
            if (bytes.isEmpty()) {
                writer.close();
                QFile::remove(temporary);
                return fail(WriteResult::PageUnreadable, QStringLiteral("page %1").arg(page));
            }
            written += bytes.size();
            if (written > MaxBytes) {
                writer.close();
                QFile::remove(temporary);
                return fail(WriteResult::TooLarge, QString::number(written));
            }
            // The entry keeps the name it had inside the source archive, so the
            // page order of the copy is the page order of the original.
            if (!writer.addFile(names.at(int(archiveIndex)), bytes)) {
                writer.close();
                QFile::remove(temporary);
                return fail(WriteResult::WriteFailed, names.at(int(archiveIndex)));
            }
            if (request.progress) {
                request.progress(position + 1, keepPages.size());
            }
        }

        if (!writer.close()) {
            QFile::remove(temporary);
            return fail(WriteResult::WriteFailed, temporary);
        }
    }

    if (wasCancelled(request)) {
        QFile::remove(temporary);
        return cancelled();
    }
    if (request.beforeVerify)
        request.beforeVerify(temporary);
    if (wasCancelled(request)) {
        QFile::remove(temporary);
        return cancelled();
    }

    // Read the copy back before it replaces the name the user saw: a writer bug
    // or a full disk must not leave a file the reader cannot open. The archive
    // holds the file open until it is destroyed, so a Windows remove has to wait
    // for the check's scope to end (S11).
    bool verified = false;
    {
        CompressedArchive check(temporary);
        verified = check.isValid() && check.getFileNames().size() == keepPages.size();
    }
    if (!verified) {
        QFile::remove(temporary);
        return fail(WriteResult::VerifyFailed, temporary);
    }
    if (wasCancelled(request)) {
        QFile::remove(temporary);
        return cancelled();
    }

    if (!QFile::rename(temporary, request.outputPath)) {
        QFile::remove(temporary);
        return fail(WriteResult::RenameFailed, request.outputPath);
    }

    WriteOutcome outcome;
    outcome.outputPath = request.outputPath;
    outcome.writtenPages = keepPages.size();
    outcome.writtenBytes = QFileInfo(request.outputPath).size();
    return outcome;
}

} // namespace PageEdit
} // namespace YACReader

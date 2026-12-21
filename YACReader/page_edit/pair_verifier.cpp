#include "pair_verifier.h"

#include "comic.h"
#include "compressed_archive.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>

#include <memory>

namespace YACReader {
namespace PageEdit {
namespace {

bool openArchive(const QString &path, std::unique_ptr<CompressedArchive> &archive,
                 QVector<quint32> &indexes, QString *error)
{
    if (!QFileInfo::exists(path)) {
        *error = QCoreApplication::translate("YACReader::PageEdit::PairCompareWindow",
                                             "The file is no longer where it was saved.");
        return false;
    }

    archive = std::make_unique<CompressedArchive>(path);
    if (!archive->isValid()) {
        archive.reset();
        *error = QCoreApplication::translate("YACReader::PageEdit::PairCompareWindow",
                                             "%1 could not be opened as a comic.")
                         .arg(QFileInfo(path).fileName());
        return false;
    }

    const QList<QString> entries = archive->getFileNames();
    indexes = FileComic::pageArchiveIndexes(entries);
    if (indexes.isEmpty()) {
        archive.reset();
        *error = QCoreApplication::translate("YACReader::PageEdit::PairCompareWindow",
                                             "%1 has no pages this reader can show.")
                         .arg(QFileInfo(path).fileName());
        return false;
    }
    return true;
}

bool readPage(CompressedArchive &archive, const QVector<quint32> &indexes, int page, QByteArray *bytes)
{
    if (page < 0 || page >= indexes.size()) {
        return false;
    }
    *bytes = archive.getRawDataAtIndex(int(indexes.at(page)));
    return !bytes->isEmpty();
}

} // namespace

PairVerifyResult verifyPairContent(const QString &leftPath,
                                   const QString &rightPath,
                                   const QVector<PairVerifyEntry> &pairs,
                                   const std::atomic_bool *cancelled,
                                   const std::function<void(int, int)> &progress)
{
    PairVerifyResult result;
    const int total = pairs.size();
    if (progress) {
        progress(0, total);
    }

    std::unique_ptr<CompressedArchive> left;
    std::unique_ptr<CompressedArchive> right;
    QVector<quint32> leftIndexes;
    QVector<quint32> rightIndexes;
    if (!openArchive(leftPath, left, leftIndexes, &result.error) ||
        !openArchive(rightPath, right, rightIndexes, &result.error)) {
        return result;
    }

    QElapsedTimer sinceProgress;
    sinceProgress.start();
    int done = 0;
    for (const PairVerifyEntry &pair : pairs) {
        if (cancelled != nullptr && cancelled->load()) {
            result.cancelled = true;
            break;
        }

        QByteArray leftBytes;
        QByteArray rightBytes;
        if (!readPage(*left, leftIndexes, pair.left, &leftBytes) ||
            !readPage(*right, rightIndexes, pair.right, &rightBytes)) {
            result.error = QCoreApplication::translate("YACReader::PageEdit::PairCompareWindow",
                                                       "A page that should be in the comparison could not be read.");
            break;
        }

        if (leftBytes == rightBytes) {
            ++result.identical;
        } else {
            if (result.firstDifferentStep < 0) {
                result.firstDifferentStep = pair.step;
            }
            ++result.different;
        }

        ++done;
        if (progress && (done % 10 == 0 || sinceProgress.elapsed() >= 250)) {
            sinceProgress.restart();
            progress(done, total);
        }
    }

    if (result.error.isEmpty() && !result.cancelled && progress) {
        progress(done, total);
    }
    return result;
}

} // namespace PageEdit
} // namespace YACReader

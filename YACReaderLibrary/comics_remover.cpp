#include "comics_remover.h"

#include "QsLog.h"

#include <QDir>

ComicsRemover::ComicsRemover(const QModelIndexList &il,
                             const QList<qulonglong> &ids,
                             const QList<QString> &paths,
                             qulonglong parentId,
                             YACReader::DeletePolicy policy,
                             QObject *parent)
    : QObject(parent), indexList(il), comicIds(ids), libraryPaths(paths), parentId(parentId), policy(policy)
{
}

void ComicsRemover::process()
{
    // Rows are dropped from the end, so the indexes of the rows before them stay valid.
    for (int i = indexList.size() - 1; i >= 0; --i) {
        QString error;
        // a row without a library is refused by the service, which keeps the failure local
        if (YACReader::deleteComicFromLibrary(libraryPaths.value(i), comicIds.at(i), policy, YACReader::DeleteMode::Normal, &error)) {
            emit remove(indexList.at(i).row());
        } else {
            QLOG_ERROR() << "Comic deletion failed:" << error;
            emit removeError();
        }
    }

    emit finished();
    if (parentId != 0)
        emit removedItemsFromFolder(parentId);
}

namespace {

// Removes the empty folders of a subtree, deepest first, and returns whether `path` itself is
// gone. A folder that still holds files the library does not own is left alone.
bool removeEmptyTree(const QString &path)
{
    QDir directory(path);
    if (!directory.exists())
        return true;

    const auto entries = directory.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto &entry : entries)
        removeEmptyTree(entry.absoluteFilePath());

    return directory.isEmpty() && QDir().rmdir(path);
}

}

FoldersRemover::FoldersRemover(const QModelIndexList &il,
                               const QList<QString> &ps,
                               const QList<qulonglong> &ids,
                               const QString &libraryPath,
                               YACReader::DeletePolicy policy,
                               QObject *parent)
    : QObject(parent), indexList(il), paths(ps), folderIds(ids), libraryPath(libraryPath), policy(policy)
{
}

void FoldersRemover::process()
{
    for (int i = indexList.size() - 1; i >= 0; --i) {
        const auto folderPath = paths.at(i);
        QLOG_DEBUG() << "Deleting folder" << folderPath;

        QStringList failed;
        QString error;
        if (!YACReader::deleteComicsInFolderFromLibrary(libraryPath, folderIds.at(i), policy, &failed, &error)) {
            QLOG_ERROR() << "Folder deletion failed:" << error << failed;
            emit removeError();
            continue;
        }

        // Only the comics were moved out. A folder that still holds files the library does
        // not own stays on disk; its row is removed like before.
        QDir directory(folderPath);
        if (directory.exists() && !removeEmptyTree(folderPath)) {
            QLOG_DEBUG() << "Folder kept because it still holds files:" << folderPath;
        }

        emit remove(indexList.at(i));
    }

    emit finished();
}

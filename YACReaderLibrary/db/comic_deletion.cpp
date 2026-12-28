#include "comic_deletion.h"

#include "comic_db.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "folder.h"
#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>

#include <filesystem>
#include <optional>
#include <utility>

namespace YACReader {

namespace {

bool fail(QString *error, const QString &message)
{
    if (error != nullptr)
        *error = message;
    return false;
}

QString tr(const char *text)
{
    return QCoreApplication::translate("YACReader", text);
}

// A reader registers a copy and deletes the original right after; the registration
// scans in another thread under the maintenance lock. Giving the deletion a short
// wait lets that scan finish first instead of racing the file and the database.
constexpr int kDeletionLockWaitMs = 3000;

// Opens the library database for one operation and closes it again, also when an early
// return skips the explicit cleanup.
class LibraryDatabase
{
public:
    explicit LibraryDatabase(const QString &dataPath)
        : db(DataBaseManagement::loadDatabase(dataPath))
    {
        if (db.isValid())
            connectionName = db.connectionName();
    }

    ~LibraryDatabase()
    {
        if (db.isValid())
            db.close();
        db = QSqlDatabase();
        if (!connectionName.isEmpty())
            QSqlDatabase::removeDatabase(connectionName);
    }

    LibraryDatabase(const LibraryDatabase &) = delete;
    LibraryDatabase &operator=(const LibraryDatabase &) = delete;

    bool isValid() const { return db.isValid() && db.isOpen(); }
    QSqlDatabase &database() { return db; }

private:
    QSqlDatabase db;
    QString connectionName;
};

QString normalizedRelativePath(const QString &path)
{
    if (path.isEmpty())
        return QStringLiteral("/");
    return path.startsWith('/') ? path : '/' + path;
}

QString relativePathToLibrary(const QString &libraryPath, const QString &absolutePath)
{
    auto relative = QDir(libraryPath).relativeFilePath(absolutePath);
    if (!relative.startsWith('/'))
        relative.prepend('/');
    return relative;
}

// The real path of a file, with every link and junction resolved. `QFileInfo`
// resolves symbolic links but not a Windows junction, and a junction under
// `trash` (or under the library) is how a stored path is made to name a file
// outside. Empty when the path does not exist or cannot be read.
QString realPath(const QString &path)
{
#ifdef Q_OS_WIN
    std::error_code error;
    const auto resolved = std::filesystem::canonical(std::filesystem::path(path.toStdWString()), error);
    if (error)
        return { };
    return QDir::cleanPath(QString::fromStdWString(resolved.wstring()));
#else
    return QFileInfo(path).canonicalFilePath();
#endif
}

// The trash row stores a path under the library, but a damaged row or a link
// under `trash` can still name a file somewhere else. Every operation that
// moves or deletes through the row resolves it here, the same way the unified
// Trash page resolves what it shows. The trash folder itself is never a comic.
QString trashAbsolutePath(const QString &libraryPath, const QString &storedPath)
{
    if (storedPath.isEmpty())
        return { };

    const auto trashRoot = QDir::cleanPath(LibraryPaths::libraryTrashFolderPath(libraryPath));
    const auto path = QDir::cleanPath(libraryPath + normalizedRelativePath(storedPath));
    if (path == trashRoot || !path.startsWith(trashRoot + QLatin1Char('/')))
        return { };

    // The text can stay under `trash` while the file it names is elsewhere: a
    // link or junction resolves to its target. Compare the real paths when both
    // exist.
    const auto canonicalRoot = realPath(trashRoot);
    const auto canonicalPath = realPath(path);
    if (!canonicalRoot.isEmpty() && !canonicalPath.isEmpty() && !canonicalPath.startsWith(canonicalRoot + QLatin1Char('/')))
        return { };

    return path;
}

// The target of a restore is a library path the row remembered: it must stay
// inside the library before the file is moved to it. The parent folder is
// resolved too, because a junction under the library can hold a folder outside.
QString libraryAbsolutePath(const QString &libraryPath, const QString &relativePath)
{
    const auto root = QDir::cleanPath(libraryPath);
    const auto path = QDir::cleanPath(libraryPath + normalizedRelativePath(relativePath));
    if (path == root || !path.startsWith(root + QLatin1Char('/')))
        return { };

    const auto canonicalRoot = realPath(root);
    const auto canonicalParent = realPath(QFileInfo(path).absolutePath());
    if (!canonicalRoot.isEmpty() && !canonicalParent.isEmpty() && canonicalParent != canonicalRoot &&
        !canonicalParent.startsWith(canonicalRoot + QLatin1Char('/')))
        return { };

    return path;
}

// A directory in the shape `trashRestoreDirectory()` promises: a leading slash, no trailing
// one, and empty for the library root.
QString normalizedDirectory(const QString &path)
{
    auto directory = QDir::cleanPath(path);
    if (directory == QStringLiteral("/") || directory == QStringLiteral("."))
        return { };
    return directory;
}

// `desired` when it is free, otherwise "name (marker 2).ext", "name (marker 3).ext", ...
QString uniquePath(const QString &desired, const QString &marker)
{
    if (!QFile::exists(desired))
        return desired;

    const QFileInfo info(desired);
    const auto directory = info.absolutePath();
    const auto base = info.completeBaseName();
    const auto suffix = info.suffix();

    for (int i = 2;; ++i) {
        const auto name = suffix.isEmpty()
                ? QStringLiteral("%1 (%2 %3)").arg(base, marker).arg(i)
                : QStringLiteral("%1 (%2 %3).%4").arg(base, marker).arg(i).arg(suffix);
        const auto candidate = QDir(directory).filePath(name);
        if (!QFile::exists(candidate))
            return candidate;
    }
}

bool moveFile(const QString &from, const QString &to, QString *error)
{
    if (!QDir().mkpath(QFileInfo(to).absolutePath()))
        return fail(error, tr("The destination folder could not be created."));

    if (!QFile::rename(from, to))
        return fail(error, tr("The comic file could not be moved. Close any program using it and try again."));

    return true;
}

// The folders under `trash` only exist because a comic was moved there, so the ones left
// empty can go. The folder itself is kept.
void removeEmptyParents(const QString &path, const QString &stopAt)
{
    auto current = QDir(path).absolutePath();
    const auto stop = QDir(stopAt).absolutePath();

    while (current != stop && current.startsWith(stop)) {
        if (!QDir(current).isEmpty() || !QDir().rmdir(current))
            return;
        current = QFileInfo(current).absolutePath();
    }
}

void removeCovers(const QString &libraryPath, const QStringList &hashes)
{
    for (const auto &hash : hashes) {
        if (!hash.isEmpty())
            QFile::remove(LibraryPaths::coverPath(libraryPath, hash));
    }
}

std::optional<TrashComic> loadTrashComic(QSqlDatabase &db, qulonglong trashId)
{
    QSqlQuery query(db);
    query.prepare("SELECT id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size "
                  "FROM trash_comic WHERE id = :id");
    query.bindValue(":id", trashId);
    if (!query.exec() || !query.next())
        return std::nullopt;

    TrashComic removed;
    removed.id = query.value(0).toULongLong();
    removed.comicInfoId = query.value(1).toULongLong();
    removed.originalPath = query.value(2).toString();
    removed.storedPath = query.value(3).toString();
    removed.originalFolderId = query.value(4).toULongLong();
    removed.originalName = query.value(5).toString();
    removed.trashedAt = query.value(6).toLongLong();
    removed.size = query.value(7).toLongLong();
    return removed;
}

bool insertTrashRow(QSqlDatabase &db, const ComicDB &comic, const QString &originalPath, const QString &storedPath, qint64 size)
{
    QSqlQuery query(db);
    query.prepare("INSERT INTO trash_comic (comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                  "VALUES (:comicInfoId, :originalPath, :storedPath, :originalFolderId, :originalName, :trashedAt, :size)");
    query.bindValue(":comicInfoId", comic.info.id.value());
    query.bindValue(":originalPath", originalPath);
    query.bindValue(":storedPath", storedPath);
    query.bindValue(":originalFolderId", comic.file.folderId.value() == 0 ? QVariant() : QVariant(comic.file.folderId.value()));
    query.bindValue(":originalName", comic.file.fileName);
    query.bindValue(":trashedAt", QDateTime::currentSecsSinceEpoch());
    query.bindValue(":size", size);
    return query.exec();
}

bool deleteComicRow(QSqlDatabase &db, qulonglong comicId)
{
    QSqlQuery query(db);
    query.prepare("DELETE FROM comic WHERE id = :id");
    query.bindValue(":id", comicId);
    return query.exec();
}

bool deleteTrashRow(QSqlDatabase &db, qulonglong trashId)
{
    QSqlQuery query(db);
    query.prepare("DELETE FROM trash_comic WHERE id = :id");
    query.bindValue(":id", trashId);
    return query.exec();
}

// Drops the waiting entry and the metadata nothing references any more, covers included.
bool forgetTrashComic(const QString &libraryPath, QSqlDatabase &db, qulonglong trashId, QString *error)
{
    if (!db.transaction())
        return fail(error, tr("The comic could not be removed from the trash."));
    if (!deleteTrashRow(db, trashId)) {
        db.rollback();
        return fail(error, tr("The comic could not be removed from the trash."));
    }

    const auto hashes = DBHelper::removeUnusedComicInfo(db);
    if (!db.commit()) {
        db.rollback();
        return fail(error, tr("The comic could not be removed from the trash."));
    }

    removeCovers(libraryPath, hashes);
    return true;
}

}

QString trashRestoreDirectory(const QString &folderPath, const QString &originalPath)
{
    // The folder the row points at is where restore goes, even when it was renamed after the
    // deletion; `originalPath` is only the fallback for a folder that no longer exists.
    if (!folderPath.isEmpty())
        return normalizedDirectory(folderPath);

    if (originalPath.isEmpty())
        return { };
    return normalizedDirectory(QFileInfo(originalPath).path());
}

QString trashRestorePath(const QString &folderPath, const QString &originalPath, const QString &originalName)
{
    const auto directory = trashRestoreDirectory(folderPath, originalPath);
    if (directory.isEmpty())
        return QLatin1Char('/') + originalName;
    return directory + QLatin1Char('/') + originalName;
}

static bool deleteComicFromLibraryUnlocked(const QString &libraryPath, qulonglong comicId, DeletePolicy policy, DeleteMode mode, QString *error)
{
    LibraryDatabase database(LibraryPaths::libraryDataPath(libraryPath));
    if (!database.isValid())
        return fail(error, tr("The library database could not be opened."));

    bool found = false;
    auto comic = DBHelper::loadComic(comicId, database.database(), found);
    if (!found)
        return fail(error, tr("The comic is not part of this library any more."));

    const auto filePath = libraryAbsolutePath(libraryPath, comic.file.path);
    if (filePath.isEmpty())
        return fail(error, tr("The comic is not inside the library."));

    // A comic of the library is never erased directly: `DeleteMode::Permanent` is
    // only for comics that already wait in `trash`, through
    // `deleteTrashComicFromLibrary()`.
    if (mode == DeleteMode::Permanent)
        return fail(error, tr("A comic can only be deleted permanently from the Trash."));

    if (policy == DeletePolicy::RecycleBin) {
        if (!QFile::moveToTrash(filePath))
            return fail(error, tr("The comic file could not be moved to the recycle bin. Close any program using it and try again."));

        bool removed = false;
        if (!database.database().transaction())
            return fail(error, tr("The comic could not be removed from the library."));
        removed = deleteComicRow(database.database(), comicId) && database.database().commit();
        if (!removed) {
            database.database().rollback();
            return fail(error, tr("The file was deleted, but the library could not forget the comic."));
        }
        return true;
    }

    if (!QFile::exists(filePath))
        return fail(error, tr("The comic file could not be moved. Close any program using it and try again."));

    const auto removedFolder = LibraryPaths::libraryTrashFolderPath(libraryPath);
    const auto desired = QDir::cleanPath(removedFolder + normalizedRelativePath(comic.file.path));
    const auto storedAbsolutePath = uniquePath(desired, tr("deleted"));
    const auto storedPath = relativePathToLibrary(libraryPath, storedAbsolutePath);
    const auto size = QFileInfo(filePath).size();

    if (!moveFile(filePath, storedAbsolutePath, error))
        return false;

    bool stored = false;
    if (!database.database().transaction()) {
        // The file is already in the trash: put it back before reporting, or the
        // row stays in the library with no file next to it.
        QFile::rename(storedAbsolutePath, filePath);
        return fail(error, tr("The comic could not be moved to the trash. The file was put back."));
    }
    stored = insertTrashRow(database.database(), comic, normalizedRelativePath(comic.file.path), storedPath, size) && deleteComicRow(database.database(), comicId) && database.database().commit();
    if (!stored) {
        database.database().rollback();
        QFile::rename(storedAbsolutePath, filePath);
        return fail(error, tr("The comic could not be moved to the trash. The file was put back."));
    }

    return true;
}

bool deleteComicFromLibrary(const QString &libraryPath, qulonglong comicId, DeletePolicy policy, DeleteMode mode, QString *error)
{
    if (libraryPath.isEmpty())
        return fail(error, tr("The library is not configured."));

    LibraryMaintenanceLock maintenanceLock(libraryPath);
    if (!maintenanceLock.tryLockFor(kDeletionLockWaitMs))
        return fail(error, maintenanceLock.errorString());

    return deleteComicFromLibraryUnlocked(libraryPath, comicId, policy, mode, error);
}

bool deleteComicFromLibrary(const QString &libraryPath, qulonglong comicId, QString *error)
{
    return deleteComicFromLibrary(libraryPath, comicId, DeletePolicy::Trash, DeleteMode::Normal, error);
}

namespace {

bool deleteTrashComicUnlocked(const QString &libraryPath, qulonglong trashId, QString *error)
{
    LibraryDatabase database(LibraryPaths::libraryDataPath(libraryPath));
    if (!database.isValid())
        return fail(error, tr("The library database could not be opened."));

    const auto removed = loadTrashComic(database.database(), trashId);
    if (!removed)
        return fail(error, tr("The comic is not in the trash any more."));

    const auto filePath = trashAbsolutePath(libraryPath, removed->storedPath);
    if (filePath.isEmpty())
        return fail(error, tr("The comic is not in the trash any more."));

    // The file leaves its stored name only once the row is gone, and it comes back if the
    // row cannot be dropped: erasing it first turned a failed database write into a trash
    // entry whose file was already gone. Renaming inside the same folder is the reversible
    // half of the deletion, and the name is temporary: no row ever points to it.
    QString stagedPath;
    if (QFile::exists(filePath)) {
        stagedPath = uniquePath(filePath + QStringLiteral(".deleting"), tr("deleting"));
        if (!QFile::rename(filePath, stagedPath))
            return fail(error, tr("The comic file could not be deleted. Close any program using it and try again."));
    }

    if (!forgetTrashComic(libraryPath, database.database(), trashId, error)) {
        if (!stagedPath.isEmpty() && !QFile::rename(stagedPath, filePath))
            qWarning() << "the trashed comic file could not be put back after the row was kept:" << stagedPath;
        return false;
    }

    if (!stagedPath.isEmpty() && !QFile::remove(stagedPath))
        qWarning() << "the deleted comic file could not be removed:" << stagedPath;

    removeEmptyParents(QFileInfo(filePath).absolutePath(), LibraryPaths::libraryTrashFolderPath(libraryPath));
    return true;
}

}

bool deleteTrashComicFromLibrary(const QString &libraryPath, qulonglong trashId, DeleteMode mode, QString *error)
{
    if (mode != DeleteMode::Permanent)
        return fail(error, tr("The comic is already in the trash. Delete it permanently with Shift+Delete."));

    if (libraryPath.isEmpty())
        return fail(error, tr("The library is not configured."));

    LibraryMaintenanceLock maintenanceLock(libraryPath);
    if (!maintenanceLock.tryLockFor(kDeletionLockWaitMs))
        return fail(error, maintenanceLock.errorString());

    return deleteTrashComicUnlocked(libraryPath, trashId, error);
}

bool deleteTrashComicsFromLibrary(const QString &libraryPath, const QList<qulonglong> &trashIds, QStringList *errors)
{
    if (libraryPath.isEmpty()) {
        if (errors != nullptr)
            errors->append(tr("The library is not configured."));
        return false;
    }
    if (trashIds.isEmpty())
        return false;

    LibraryMaintenanceLock maintenanceLock(libraryPath);
    if (!maintenanceLock.tryLockFor(kDeletionLockWaitMs)) {
        if (errors != nullptr)
            errors->append(maintenanceLock.errorString());
        return false;
    }

    bool changed = false;
    for (const qulonglong trashId : trashIds) {
        QString error;
        if (deleteTrashComicUnlocked(libraryPath, trashId, &error))
            changed = true;
        else if (errors != nullptr)
            errors->append(error);
    }
    return changed;
}

namespace {

bool recycleTrashComicUnlocked(const QString &libraryPath, qulonglong trashId, QString *error)
{
    LibraryDatabase database(LibraryPaths::libraryDataPath(libraryPath));
    if (!database.isValid())
        return fail(error, tr("The library database could not be opened."));

    const auto removed = loadTrashComic(database.database(), trashId);
    if (!removed)
        return fail(error, tr("The comic is not in the trash any more."));

    const auto filePath = trashAbsolutePath(libraryPath, removed->storedPath);
    if (filePath.isEmpty())
        return fail(error, tr("The comic is not in the trash any more."));
    if (!QFile::moveToTrash(filePath))
        return fail(error, tr("The comic file could not be moved to the recycle bin. Close any program using it and try again."));

    if (!forgetTrashComic(libraryPath, database.database(), trashId, error)) {
        // The file is already in the system recycle bin and cannot be moved back
        // portably; say exactly that instead of the generic store error.
        fail(error, tr("The file was moved to the recycle bin, but the library could not forget the comic."));
        return false;
    }

    removeEmptyParents(QFileInfo(filePath).absolutePath(), LibraryPaths::libraryTrashFolderPath(libraryPath));
    return true;
}

}

bool recycleTrashComicFromLibrary(const QString &libraryPath, qulonglong trashId, QString *error)
{
    if (libraryPath.isEmpty())
        return fail(error, tr("The library is not configured."));

    LibraryMaintenanceLock maintenanceLock(libraryPath);
    if (!maintenanceLock.tryLockFor(kDeletionLockWaitMs))
        return fail(error, maintenanceLock.errorString());

    return recycleTrashComicUnlocked(libraryPath, trashId, error);
}

bool recycleTrashComicsFromLibrary(const QString &libraryPath, const QList<qulonglong> &trashIds, QStringList *errors)
{
    if (libraryPath.isEmpty()) {
        if (errors != nullptr)
            errors->append(tr("The library is not configured."));
        return false;
    }
    if (trashIds.isEmpty())
        return false;

    LibraryMaintenanceLock maintenanceLock(libraryPath);
    if (!maintenanceLock.tryLockFor(kDeletionLockWaitMs)) {
        if (errors != nullptr)
            errors->append(maintenanceLock.errorString());
        return false;
    }

    bool changed = false;
    for (const qulonglong trashId : trashIds) {
        QString error;
        if (recycleTrashComicUnlocked(libraryPath, trashId, &error))
            changed = true;
        else if (errors != nullptr)
            errors->append(error);
    }
    return changed;
}

namespace {

bool restoreTrashComicUnlocked(const QString &libraryPath, qulonglong trashId, QString *error)
{
    LibraryDatabase database(LibraryPaths::libraryDataPath(libraryPath));
    if (!database.isValid())
        return fail(error, tr("The library database could not be opened."));

    const auto removed = loadTrashComic(database.database(), trashId);
    if (!removed)
        return fail(error, tr("The comic is not in the trash any more."));

    const auto info = DBHelper::loadComicInfo(ComicInfoId(removed->comicInfoId), database.database());
    if (!info)
        return fail(error, tr("The metadata of this comic is not in the library any more."));

    // The folder may have been renamed or moved while the comic waited, so the folder it
    // points at wins over the path recorded at deletion time. The page reads the same rule
    // through trashRestorePath(), so the tree and the restore cannot disagree.
    qulonglong targetFolderId = removed->originalFolderId;
    QString targetFolderPath;
    if (targetFolderId != 0) {
        if (const auto folder = DBHelper::loadFolder(targetFolderId, database.database()))
            targetFolderPath = folder->path;
        else
            targetFolderId = 0;
    }
    QString targetPath = trashRestorePath(targetFolderPath, removed->originalPath, removed->originalName);

    const auto storedAbsolutePath = trashAbsolutePath(libraryPath, removed->storedPath);
    if (storedAbsolutePath.isEmpty() || !QFile::exists(storedAbsolutePath))
        return fail(error, tr("The file of this comic is not in the trash any more."));

    const auto targetRootPath = libraryAbsolutePath(libraryPath, targetPath);
    if (targetRootPath.isEmpty())
        return fail(error, tr("The comic file could not be moved. Close any program using it and try again."));
    auto targetAbsolutePath = uniquePath(targetRootPath, tr("restored"));
    targetPath = relativePathToLibrary(libraryPath, targetAbsolutePath);

    if (!database.database().transaction())
        return fail(error, tr("The comic could not be restored. The file was left in the trash."));
    if (!moveFile(storedAbsolutePath, targetAbsolutePath, error)) {
        database.database().rollback();
        return false;
    }

    bool restored = false;
    {
        if (targetFolderId == 0 || !DBHelper::loadFolder(targetFolderId, database.database()))
            targetFolderId = DBHelper::ensureFolderPath(QFileInfo(targetPath).path(), database.database());

        if (targetFolderId != 0) {
            ComicDB comic;
            comic.info = *info;
            comic.file.folderId = FolderId(targetFolderId);
            comic.file.fileName = QFileInfo(targetAbsolutePath).fileName();
            comic.file.path = targetPath;

            const auto comicId = DBHelper::insert(&comic, database.database(), false);
            restored = comicId != 0 && deleteTrashRow(database.database(), trashId);
        }
    }

    if (!restored || !database.database().commit()) {
        database.database().rollback();
        QFile::rename(targetAbsolutePath, storedAbsolutePath);
        return fail(error, tr("The comic could not be restored. The file was left in the trash."));
    }

    removeEmptyParents(QFileInfo(storedAbsolutePath).absolutePath(), LibraryPaths::libraryTrashFolderPath(libraryPath));
    return true;
}

}

bool restoreTrashComic(const QString &libraryPath, qulonglong trashId, QString *error)
{
    if (libraryPath.isEmpty())
        return fail(error, tr("The library is not configured."));

    LibraryMaintenanceLock maintenanceLock(libraryPath);
    if (!maintenanceLock.tryLockFor(kDeletionLockWaitMs))
        return fail(error, maintenanceLock.errorString());

    return restoreTrashComicUnlocked(libraryPath, trashId, error);
}

bool restoreTrashComics(const QString &libraryPath, const QList<qulonglong> &trashIds, QStringList *errors)
{
    if (libraryPath.isEmpty()) {
        if (errors != nullptr)
            errors->append(tr("The library is not configured."));
        return false;
    }
    if (trashIds.isEmpty())
        return false;

    LibraryMaintenanceLock maintenanceLock(libraryPath);
    if (!maintenanceLock.tryLockFor(kDeletionLockWaitMs)) {
        if (errors != nullptr)
            errors->append(maintenanceLock.errorString());
        return false;
    }

    bool changed = false;
    for (const qulonglong trashId : trashIds) {
        QString error;
        if (restoreTrashComicUnlocked(libraryPath, trashId, &error))
            changed = true;
        else if (errors != nullptr)
            errors->append(error);
    }
    return changed;
}

QList<TrashComic> trashedComics(const QString &libraryPath, QString *error)
{
    QList<TrashComic> comics;

    if (libraryPath.isEmpty()) {
        fail(error, tr("The library is not configured."));
        return comics;
    }

    LibraryDatabase database(LibraryPaths::libraryDataPath(libraryPath));
    if (!database.isValid()) {
        fail(error, tr("The library database could not be opened."));
        return comics;
    }

    QSqlQuery query(database.database());
    query.setForwardOnly(true);
    if (!query.exec("SELECT id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size "
                    "FROM trash_comic ORDER BY trashedAt DESC, id DESC")) {
        fail(error, tr("The trash could not be read."));
        return comics;
    }

    while (query.next()) {
        TrashComic removed;
        removed.id = query.value(0).toULongLong();
        removed.comicInfoId = query.value(1).toULongLong();
        removed.originalPath = query.value(2).toString();
        removed.storedPath = query.value(3).toString();
        removed.originalFolderId = query.value(4).toULongLong();
        removed.originalName = query.value(5).toString();
        removed.trashedAt = query.value(6).toLongLong();
        removed.size = query.value(7).toLongLong();
        comics.append(removed);
    }

    return comics;
}

bool deleteComicsInFolderFromLibrary(const QString &libraryPath, qulonglong folderId, DeletePolicy policy, QStringList *failed, QString *error)
{
    if (libraryPath.isEmpty())
        return fail(error, tr("The library is not configured."));

    LibraryMaintenanceLock maintenanceLock(libraryPath);
    if (!maintenanceLock.tryLockFor(kDeletionLockWaitMs))
        return fail(error, maintenanceLock.errorString());

    QList<qulonglong> comicIds;
    {
        LibraryDatabase database(LibraryPaths::libraryDataPath(libraryPath));
        if (!database.isValid())
            return fail(error, tr("The library database could not be opened."));

        QSqlQuery query(database.database());
        query.setForwardOnly(true);
        // UNION, not UNION ALL: the root folder is its own parent, and a query that keeps the
        // duplicate row would walk that one row for ever. Every other folder id is unique, so
        // deduplication costs nothing and turns the self-reference into one extra row.
        query.prepare("WITH RECURSIVE subtree(id) AS ("
                      "SELECT id FROM folder WHERE id = :id "
                      "UNION "
                      "SELECT f.id FROM folder f INNER JOIN subtree s ON f.parentId = s.id) "
                      "SELECT c.id FROM comic c INNER JOIN subtree s ON c.parentId = s.id");
        query.bindValue(":id", folderId);
        if (!query.exec())
            return fail(error, tr("The comics of this folder could not be read."));

        while (query.next())
            comicIds.append(query.value(0).toULongLong());
    }

    bool success = true;
    for (const auto comicId : std::as_const(comicIds)) {
        QString comicError;
        if (!deleteComicFromLibraryUnlocked(libraryPath, comicId, policy, DeleteMode::Normal, &comicError)) {
            success = false;
            if (failed != nullptr)
                failed->append(comicError);
        }
    }

    if (!success && error != nullptr)
        *error = tr("Some comics of this folder could not be deleted.");

    return success;
}

}

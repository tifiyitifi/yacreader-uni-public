#include "data_base_management.h"

#include "QsLog.h"
#include "db_helper.h"
#include "descriptive_comic_metadata.h"
#include "initial_comic_info_extractor.h"

#include <QImageReader>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QtCore>

#include <atomic>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

using namespace YACReader;

namespace {
const auto backupTimestampFormat = QStringLiteral("yyyyMMdd-HHmmss");

// QLockFile keeps a native lock on its file for as long as its owner runs
bool lockFileIsHeld(const QString &path)
{
#ifdef Q_OS_WIN
    const auto handle = CreateFileW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_SHARING_VIOLATION;
    CloseHandle(handle);
    return false;
#else
    const auto fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    const auto held = ::flock(fd, LOCK_SH | LOCK_NB) == -1 && errno == EWOULDBLOCK;
    ::close(fd);
    return held;
#endif
}

QString backupReasonName(DatabaseBackupReason reason)
{
    switch (reason) {
    case DatabaseBackupReason::AutoUpdate:
        return "auto-update";
    case DatabaseBackupReason::BeforeUpgrade:
        return "before-upgrade";
    case DatabaseBackupReason::BeforeRepair:
        return "before-repair";
    case DatabaseBackupReason::BeforeRestore:
        return "before-restore";
    case DatabaseBackupReason::Manual:
        return "manual";
    }
    return { };
}

bool validateDatabase(const QString &path, QString *error, QString *versionOut = nullptr)
{
    QString connectionName;
    bool valid = false;
    {
        auto db = DataBaseManagement::loadDatabaseFromFile(path);
        connectionName = db.connectionName();
        if (!db.isOpen()) {
            if (error)
                *error = QString("Unable to open database: %1").arg(path);
        } else {
            QSqlQuery versionQuery(db);
            QSqlQuery check(db);
            valid = versionQuery.exec("SELECT version FROM db_info") && versionQuery.next() && check.exec("PRAGMA quick_check") && check.next() && check.value(0).toString() == "ok";
            if (valid && versionOut)
                *versionOut = versionQuery.value(0).toString();
            if (!valid && error)
                *error = QString("Database validation failed: %1").arg(path);
        }
    }
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);
    return valid;
}

bool vacuumDatabaseInto(const QString &sourcePath, const QString &destinationPath, QString *error)
{
    QString connectionName;
    bool created = false;
    {
        auto db = DataBaseManagement::loadDatabaseFromFile(sourcePath);
        connectionName = db.connectionName();
        if (!db.isOpen()) {
            if (error)
                *error = QString("Unable to open database: %1").arg(sourcePath);
        } else {
            QString escapedPath = QDir::toNativeSeparators(destinationPath);
            escapedPath.replace('\'', "''");
            QSqlQuery vacuum(db);
            created = vacuum.exec(QString("VACUUM main INTO '%1'").arg(escapedPath));
            if (!created && error)
                *error = vacuum.lastError().text();
        }
    }
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);
    return created;
}

QFileInfoList backupsForReason(const QDir &directory, const QString &reason)
{
    return directory.entryInfoList({ QString("library-*-*-%1.ydb").arg(reason) }, QDir::Files, QDir::Name | QDir::Reversed);
}

QDateTime backupDateTime(const QFileInfo &backup)
{
    constexpr qsizetype prefixLength = 8; // "library-"
    constexpr qsizetype timestampLength = 15;
    return QDateTime::fromString(backup.completeBaseName().mid(prefixLength, timestampLength), backupTimestampFormat);
}

void removeOldBackups(const QDir &directory, DatabaseBackupReason reason, const QString &newBackup, const QString &protectedBackup = { })
{
    const auto name = backupReasonName(reason);
    const auto backups = backupsForReason(directory, name);
    QSet<QString> keep;
    keep.insert(QFileInfo(newBackup).absoluteFilePath());
    if (!protectedBackup.isEmpty())
        keep.insert(QFileInfo(protectedBackup).absoluteFilePath());

    if (reason == DatabaseBackupReason::AutoUpdate) {
        const auto now = QDateTime::currentDateTime();
        QSet<QString> olderMonths;
        for (const auto &backup : backups) {
            const auto created = backupDateTime(backup);
            if (!created.isValid())
                continue;
            const auto age = created.daysTo(now);
            if (age < 14) {
                keep.insert(backup.absoluteFilePath());
            } else if (age < 14 + 366) {
                const auto month = created.toString("yyyy-MM");
                if (!olderMonths.contains(month)) {
                    olderMonths.insert(month);
                    keep.insert(backup.absoluteFilePath());
                }
            }
        }
    } else {
        int limit = reason == DatabaseBackupReason::Manual ? 10 : 3;
        for (int i = 0; i < qMin(limit, backups.size()); ++i)
            keep.insert(backups.at(i).absoluteFilePath());
    }

    for (const auto &backup : backups) {
        if (!keep.contains(backup.absoluteFilePath())) {
            QLOG_INFO() << "Removing old database backup" << backup.absoluteFilePath();
            QFile::remove(backup.absoluteFilePath());
        }
    }
}

const QStringList sqliteSidecarSuffixes { "-journal", "-wal", "-shm" };

QString restoreMarkerPath(const QString &databasePath)
{
    return databasePath + ".restore";
}

QString stagedDatabasePath(const QString &databasePath)
{
    return databasePath + ".staged";
}

QString rollbackDatabasePath(const QString &databasePath)
{
    return databasePath + ".rollback";
}

QString salvageDatabasePath(const QString &databasePath)
{
    return databasePath + ".salvage";
}

QString damagedDatabasePath(const QString &libraryPath)
{
    const auto recoveryDirectory = QDir(LibraryPaths::libraryDataPath(libraryPath)).filePath("recovery");
    return QDir(recoveryDirectory).filePath(QString("library-%1-damaged.ydb").arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz")));
}

bool removeDatabaseUnit(const QString &databasePath)
{
    bool success = !QFile::exists(databasePath) || QFile::remove(databasePath);
    for (const auto &suffix : sqliteSidecarSuffixes) {
        const auto path = databasePath + suffix;
        success = (!QFile::exists(path) || QFile::remove(path)) && success;
    }
    return success;
}

bool moveDatabaseUnit(const QString &source, const QString &destination, QString *error)
{
    QStringList movedSuffixes;
    const QStringList suffixes = { QString(), "-journal", "-wal", "-shm" };
    for (const auto &suffix : suffixes) {
        const auto sourcePath = source + suffix;
        if (!QFile::exists(sourcePath))
            continue;

        const auto destinationPath = destination + suffix;
        if (QFile::exists(destinationPath) || !QFile::rename(sourcePath, destinationPath)) {
            for (auto it = movedSuffixes.crbegin(); it != movedSuffixes.crend(); ++it)
                QFile::rename(destination + *it, source + *it);
            if (error)
                *error = QString("Unable to move %1 to %2").arg(sourcePath, destinationPath);
            return false;
        }
        movedSuffixes.append(suffix);
    }
    return true;
}

bool copyDatabaseUnit(const QString &source, const QString &destination, QString *error)
{
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())) {
        if (error)
            *error = QString("Unable to create recovery folder: %1").arg(QFileInfo(destination).absolutePath());
        return false;
    }

    const QStringList suffixes = { QString(), "-journal", "-wal", "-shm" };
    for (const auto &suffix : suffixes) {
        const auto sourcePath = source + suffix;
        if (!QFile::exists(sourcePath))
            continue;
        if (!QFile::copy(sourcePath, destination + suffix)) {
            removeDatabaseUnit(destination);
            if (error)
                *error = QString("Unable to preserve damaged database: %1").arg(sourcePath);
            return false;
        }
    }
    return true;
}

bool copyDirectoryContents(const QString &source, const QString &destination, QString *error)
{
    QDir sourceDirectory(source);
    if (!sourceDirectory.exists())
        return true;
    if (!QDir().mkpath(destination)) {
        if (error)
            *error = QString("Unable to create folder: %1").arg(destination);
        return false;
    }

    const auto entries = sourceDirectory.entryInfoList(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const auto &entry : entries) {
        const auto target = QDir(destination).filePath(entry.fileName());
        if (entry.isDir()) {
            if (!copyDirectoryContents(entry.absoluteFilePath(), target, error))
                return false;
        } else if (!QFile::copy(entry.absoluteFilePath(), target)) {
            if (error)
                *error = QString("Unable to copy %1 to %2").arg(entry.absoluteFilePath(), target);
            return false;
        }
    }
    return true;
}

bool tableExists(QSqlDatabase &db, const QString &name)
{
    QSqlQuery query(db);
    query.prepare("SELECT name FROM sqlite_master WHERE type = 'table' AND name = :name");
    query.bindValue(":name", name);
    return query.exec() && query.next();
}

// `trash_comic.storedPath` is relative to the library root, so it names the metadata folder it was
// written under. A copy that keeps the old name would read the original folder's files.
bool rewriteTrashComicPaths(const QString &databasePath, QString *error)
{
    QString connectionName;
    bool success = true;
    {
        auto db = DataBaseManagement::loadDatabaseFromFile(databasePath);
        connectionName = db.connectionName();
        if (!db.isOpen()) {
            if (error)
                *error = QString("Unable to open database: %1").arg(databasePath);
            success = false;
        } else {
            // A library copied before 10.7.1 still names the old table; both are rewritten the
            // same way, so the copy is usable before and after its own upgrade.
            const auto table = tableExists(db, QStringLiteral("trash_comic"))
                    ? QStringLiteral("trash_comic")
                    : (tableExists(db, QStringLiteral("removed_comic")) ? QStringLiteral("removed_comic") : QString());
            if (!table.isEmpty()) {
                const auto foreignFolder = '/' + LibraryPaths::foreignLibraryDataDirectoryName() + '/';
                const auto ownFolder = '/' + LibraryPaths::libraryDataDirectoryName() + '/';
                QSqlQuery update(db);
                update.prepare(QStringLiteral("UPDATE %1 SET storedPath = replace(storedPath, :foreign, :own) WHERE storedPath LIKE :prefix").arg(table));
                update.bindValue(":foreign", foreignFolder);
                update.bindValue(":own", ownFolder);
                update.bindValue(":prefix", foreignFolder + '%');
                success = update.exec();
                if (!success && error)
                    *error = update.lastError().text();
            }
        }
    }
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);
    return success;
}

// The 10.7.1 upgrade renamed `to_remove` to `trash`. The rows name their folder, so the folder
// moves before the transaction and is put back when the upgrade fails; a library is never left
// with the new rows and the old folder. A run that stopped between the move and the commit finds
// only `trash` and carries on, which is why no state file is needed.
bool moveTrashFolderForUpgrade(const QString &libraryPath, bool *moved, QString *error)
{
    *moved = false;

    const auto dataPath = LibraryPaths::libraryDataPath(libraryPath);
    const auto oldPath = QDir(dataPath).filePath(QStringLiteral("to_remove"));
    const auto newPath = LibraryPaths::trashFolderPathFromDataPath(dataPath);

    if (!QDir(oldPath).exists())
        return true;
    if (QDir(newPath).exists()) {
        if (error)
            *error = QString("Both %1 and %2 exist; one of them has to be moved away by hand").arg(oldPath, newPath);
        return false;
    }
    if (!QDir().rename(oldPath, newPath)) {
        if (error)
            *error = QString("Unable to rename %1 to %2").arg(oldPath, newPath);
        return false;
    }

    *moved = true;
    return true;
}

// The table, the column and the indexes of the trash, renamed inside the upgrade transaction.
// `storedPath` is rewritten right after, because the folder moved before the transaction.
bool renameTrashForUpgrade(QSqlDatabase &db, QString *error)
{
    const bool hasOldTable = tableExists(db, QStringLiteral("removed_comic"));
    const bool hasNewTable = tableExists(db, QStringLiteral("trash_comic"));

    if (hasOldTable && hasNewTable) {
        if (error)
            *error = QString("Both removed_comic and trash_comic exist");
        QLOG_ERROR() << "Database upgrade blocked: both the old and the new trash table exist";
        return false;
    }

    if (hasOldTable) {
        QSqlQuery query(db);
        const bool renamed = query.exec("ALTER TABLE removed_comic RENAME TO trash_comic") &&
                query.exec("ALTER TABLE trash_comic RENAME COLUMN deletedAt TO trashedAt") &&
                // SQLite follows the table rename in the indexes but keeps their names.
                query.exec("DROP INDEX IF EXISTS removed_comic_comic_info_index") &&
                query.exec("DROP INDEX IF EXISTS removed_comic_stored_path_index") &&
                query.exec("CREATE INDEX IF NOT EXISTS trash_comic_comic_info_index ON trash_comic (comicInfoId)") &&
                query.exec("CREATE UNIQUE INDEX IF NOT EXISTS trash_comic_stored_path_index ON trash_comic (storedPath)");
        if (!renamed) {
            if (error)
                *error = query.lastError().text();
            return false;
        }
    }

    if (!hasOldTable && !hasNewTable)
        return true;

    const QList<QPair<QString, QString>> folderNames = {
        // the folder of this library, as 10.7.0 wrote it
        { '/' + LibraryPaths::libraryDataDirectoryName() + "/to_remove/", '/' + LibraryPaths::libraryDataDirectoryName() + "/trash/" },
        // a copy of an official library kept the official data folder in its rows
        { '/' + LibraryPaths::foreignLibraryDataDirectoryName() + "/to_remove/", '/' + LibraryPaths::libraryDataDirectoryName() + "/trash/" },
    };

    for (const auto &[from, to] : folderNames) {
        QSqlQuery update(db);
        update.prepare("UPDATE trash_comic SET storedPath = replace(storedPath, :from, :to) WHERE storedPath LIKE :prefix");
        update.bindValue(":from", from);
        update.bindValue(":to", to);
        update.bindValue(":prefix", from + '%');
        if (!update.exec()) {
            if (error)
                *error = update.lastError().text();
            return false;
        }
    }

    return true;
}

bool writeRestoreMarker(const QString &path, bool hadOriginal, const QString &stage, QString *error)
{
    QSaveFile marker(path);
    if (!marker.open(QIODevice::WriteOnly)) {
        if (error)
            *error = marker.errorString();
        return false;
    }
    marker.write(hadOriginal ? "original=1\n" : "original=0\n");
    marker.write("stage=" + stage.toUtf8() + "\n");
    if (!marker.commit()) {
        if (error)
            *error = marker.errorString();
        return false;
    }
    return true;
}

bool markerHadOriginal(const QString &path)
{
    QFile marker(path);
    return marker.open(QIODevice::ReadOnly) && marker.readAll().contains("original=1\n");
}

bool replaceFileAtomically(const QString &source, const QString &destination, QString *error)
{
#ifdef Q_OS_WIN
    const bool replaced = MoveFileExW(reinterpret_cast<LPCWSTR>(source.utf16()), reinterpret_cast<LPCWSTR>(destination.utf16()), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    const auto sourceName = QFile::encodeName(source);
    const auto destinationName = QFile::encodeName(destination);
    const bool replaced = std::rename(sourceName.constData(), destinationName.constData()) == 0;
#endif
    if (!replaced && error)
        *error = QString("Unable to replace destination file: %1").arg(destination);
    return replaced;
}

// A connection used to be named after the database path and the thread, so opening the same
// library a second time on that thread made QSqlDatabase::addDatabase() replace (close) the
// connection the first caller still held. Every caller keeps the name it was given and removes
// the connection by it, so the name only has to be unique, not predictable.
QString uniqueConnectionName(const QString &databasePath)
{
    static std::atomic<quint64> nextConnection { 0 };
    const auto threadId = QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId()), 16);
    return QStringLiteral("%1%2#%3").arg(databasePath, threadId).arg(nextConnection.fetch_add(1));
}
}

LibraryMaintenanceLock::LibraryMaintenanceLock(const QString &libraryPath)
    : maintenanceLock(std::make_unique<QLockFile>(QDir(LibraryPaths::libraryDataPath(libraryPath)).filePath("maintenance.lock"))), legacyRepairLock(std::make_unique<QLockFile>(QDir(LibraryPaths::libraryDataPath(libraryPath)).filePath("repair.lock")))
{
    maintenanceLock->setStaleLockTime(0);
    legacyRepairLock->setStaleLockTime(0);
}

LibraryMaintenanceLock::~LibraryMaintenanceLock() = default;

bool LibraryMaintenanceLock::tryLockFile(QLockFile &lock, bool removeStaleLock, int timeoutMs)
{
    const auto path = lock.fileName();
    // recovery cannot remove a folder, so it must never be reported as contention
    if (QFileInfo(path).isDir()) {
        lastError = QLockFile::UnknownError;
        failedLockPath = path;
        return false;
    }
    const bool locked = timeoutMs > 0 ? lock.tryLock(timeoutMs) : lock.tryLock();
    if (locked)
        return true;
    lastError = lock.error();
    failedLockPath = path;
    if (lastError != QLockFile::LockFailedError)
        return false;
    const auto record = captureLockInfo(lock);
    if (!removeStaleLock || currentHolderIsRunning)
        return false;
    if (expectedLocks.contains(path) && expectedLocks.value(path) != record) {
        recoveryError = QCoreApplication::translate("LibraryMaintenanceLock", "The library lock owner changed. Retry the operation and review the new owner before recovering it.");
        return false;
    }
    if (!lock.removeStaleLockFile()) {
        recoveryError = QCoreApplication::translate("LibraryMaintenanceLock", "Unable to remove the maintenance lock: %1. Make sure the file is not read-only and that you can write to the library data folder, then retry.").arg(path);
        return false;
    }
    if (lock.tryLock()) {
        lastError = QLockFile::NoError;
        failedLockPath.clear();
        return true;
    }
    lastError = lock.error();
    if (lastError == QLockFile::LockFailedError)
        captureLockInfo(lock);
    return false;
}

bool LibraryMaintenanceLock::tryLock(bool removeStaleLock)
{
    expectedLocks = removeStaleLock ? observedLocks : QHash<QString, QByteArray>();
    observedLocks.clear();
    recoveryError.clear();
    failedLockPath.clear();
    lastError = QLockFile::NoError;
    currentHolderInfo.clear();
    currentHolderIsRunning = false;
    if (!tryLockFile(*maintenanceLock, removeStaleLock))
        return false;
    if (!tryLockFile(*legacyRepairLock, removeStaleLock)) {
        maintenanceLock->unlock();
        return false;
    }
    return true;
}

bool LibraryMaintenanceLock::tryLockFor(int timeoutMs)
{
    expectedLocks.clear();
    observedLocks.clear();
    recoveryError.clear();
    failedLockPath.clear();
    lastError = QLockFile::NoError;
    currentHolderInfo.clear();
    currentHolderIsRunning = false;
    if (!tryLockFile(*maintenanceLock, false, timeoutMs))
        return false;
    if (!tryLockFile(*legacyRepairLock, false)) {
        maintenanceLock->unlock();
        return false;
    }
    return true;
}

QByteArray LibraryMaintenanceLock::captureLockInfo(QLockFile &lock)
{
    QFile file(lock.fileName());
    const auto record = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    observedLocks.insert(lock.fileName(), record);
    currentHolderInfo.clear();
    // a record without its native lock is stale, even if QLockFile could not remove it
    currentHolderIsRunning = lockFileIsHeld(lock.fileName());

    qint64 pid = 0;
    QString hostname;
    QString appname;
    if (lock.getLockInfo(&pid, &hostname, &appname))
        currentHolderInfo = QString("%1 (PID %2) on %3").arg(appname).arg(pid).arg(hostname.isEmpty() ? QString("unknown host") : hostname);
    return record;
}

QString LibraryMaintenanceLock::errorString() const
{
    if (!recoveryError.isEmpty())
        return recoveryError;
    if (lastError == QLockFile::NoError)
        return { };
    if (QFileInfo(failedLockPath).isDir())
        return QCoreApplication::translate("LibraryMaintenanceLock", "A folder is occupying the maintenance lock file path: %1. Rename or move that folder before retrying.").arg(failedLockPath);
    if (lastError == QLockFile::PermissionError)
        return QCoreApplication::translate("LibraryMaintenanceLock", "Unable to create the library lock file: %1. Check write permissions for the library data folder.").arg(failedLockPath);
    if (!QFileInfo(failedLockPath).absoluteDir().exists())
        return QCoreApplication::translate("LibraryMaintenanceLock", "The library data folder is missing: %1. Restore the folder or recreate the library before updating it.")
                .arg(QFileInfo(failedLockPath).absolutePath());
    if (lastError != QLockFile::LockFailedError)
        return QCoreApplication::translate("LibraryMaintenanceLock", "Unable to create the library lock file: %1. Check available disk space and access to the library data folder.").arg(failedLockPath);
    const auto holder = currentHolderInfo.isEmpty() ? QString() : QString(": %1").arg(currentHolderInfo);
    if (!currentHolderIsRunning)
        return QCoreApplication::translate("LibraryMaintenanceLock", "The library has a maintenance lock whose owner could not be verified (%1)%2").arg(failedLockPath, holder);
    return QCoreApplication::translate("LibraryMaintenanceLock", "Another maintenance operation is using this library (%1)%2").arg(failedLockPath, holder);
}

QLockFile::LockError LibraryMaintenanceLock::error() const
{
    return lastError;
}

QString LibraryMaintenanceLock::holderInfo() const
{
    return currentHolderInfo;
}

bool LibraryMaintenanceLock::holderIsRunning() const
{
    return currentHolderIsRunning;
}

QString LibraryMaintenanceLock::recoveryToken() const
{
    if (lastError != QLockFile::LockFailedError || observedLocks.isEmpty())
        return { };
    QStringList paths = observedLocks.keys();
    paths.sort();
    QByteArray serialized;
    QDataStream stream(&serialized, QIODevice::WriteOnly);
    for (const auto &path : paths)
        stream << path << observedLocks.value(path);
    return QString::fromLatin1(QCryptographicHash::hash(serialized, QCryptographicHash::Sha256).toHex());
}

LibraryMaintenanceLockFailure LibraryMaintenanceLock::failure() const
{
    return { lastError, currentHolderIsRunning, currentHolderInfo, recoveryToken() };
}

static QString fields = "title,"

                        "coverPage,"
                        "numPages,"

                        "number,"
                        "isBis,"
                        "count,"

                        "volume,"
                        "storyArc,"
                        "arcNumber,"
                        "arcCount,"

                        "genere,"

                        "writer,"
                        "penciller,"
                        "inker,"
                        "colorist,"
                        "letterer,"
                        "coverArtist,"

                        "date,"
                        "publisher,"
                        "format,"
                        "color,"
                        "ageRating,"

                        "synopsis,"
                        "characters,"
                        "notes,"

                        "hash,"
                        "edited,"
                        "read,"

                        "hasBeenOpened,"
                        "rating,"
                        "currentPage,"
                        "bookmark1,"
                        "bookmark2,"
                        "bookmark3,"
                        "brightness,"
                        "contrast,"
                        "gamma,"
                        // new 7.1 fields
                        "comicVineID,"
                        // new 9.5 fields
                        "lastTimeOpened,"
                        //"coverSizeRatio," cover may have changed since the info was exported...
                        //"originalCoverSize," // h/w
                        // new 9.8 fields
                        // "manga," //removed in 9.13
                        // new 9.13 fields
                        "added,"
                        "type,"
                        "editor,"
                        "imprint,"
                        "teams,"
                        "locations,"
                        "series,"
                        "alternateSeries,"
                        "alternateNumber,"
                        "alternateCount,"
                        "languageISO,"
                        "seriesGroup,"
                        "mainCharacterOrTeam,"
                        "review,"
                        "tags,"
                        // new 9.16 fields
                        "imageFiltersJson,"
                        "lastTimeImageFiltersSet,"
                        "lastTimeCoverSet,"
                        "usesExternalCover,"
                        "lastTimeMetadataSet";

DataBaseManagement::DataBaseManagement()
    : QObject(), dataBasesList()
{
}

QSqlDatabase DataBaseManagement::createDatabase(QString name, QString path)
{
    return createDatabase(QDir::cleanPath(path) + "/" + name + ".ydb");
}

QSqlDatabase DataBaseManagement::createDatabase(QString dest)
{
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", uniqueConnectionName(dest));
    db.setDatabaseName(dest);
    if (!db.open())
        qDebug() << db.lastError();
    else {
        qDebug() << db.tables();
    }

    {
        QSqlQuery pragma("PRAGMA foreign_keys = ON", db);
        // pragma.finish();
        DataBaseManagement::createTables(db);

        QSqlQuery insertRootQuery(db);
        insertRootQuery.prepare("INSERT INTO folder (parentId, name, path, added) "
                                "VALUES (1, 'root', '/', :added)");
        insertRootQuery.bindValue(":added", QDateTime::currentSecsSinceEpoch());
        insertRootQuery.exec();
    }

    return db;
}

QSqlDatabase DataBaseManagement::loadDatabase(QString libraryDataPath)
{
    const QString dbPath = QDir::cleanPath(libraryDataPath + "/library.ydb");
    if (!QFile::exists(dbPath)) {
        return QSqlDatabase();
    }

    const QString connectionName = uniqueConnectionName(dbPath);

    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
    db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=2000");
    db.setDatabaseName(dbPath);
    if (!db.open()) {
        const QString error = db.lastError().text();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(connectionName);
        QLOG_ERROR() << "loadDatabase: failed to open" << dbPath << error;
        return QSqlDatabase();
    }
    QSqlQuery pragmaFK(db);
    if (!pragmaFK.exec("PRAGMA foreign_keys = ON")) {
        QLOG_ERROR() << "loadDatabase: failed to enable foreign keys for" << dbPath << pragmaFK.lastError().text();
    }

    return db;
}

QSqlDatabase DataBaseManagement::loadDatabaseFromFile(QString filePath)
{
    const QString dbPath = QDir::cleanPath(filePath);
    if (!QFile::exists(dbPath)) {
        return QSqlDatabase();
    }

    const QString connectionName = uniqueConnectionName(dbPath);
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
    db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=2000");
    db.setDatabaseName(dbPath);
    if (!db.open()) {
        // se devuelve una base de datos vacía e inválida

        const QString error = db.lastError().text();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(connectionName);
        QLOG_ERROR() << "loadDatabaseFromFile: failed to open" << dbPath << error;
        return QSqlDatabase();
    }
    QSqlQuery pragmaFK(db);
    if (!pragmaFK.exec("PRAGMA foreign_keys = ON")) {
        QLOG_ERROR() << "loadDatabaseFromFile: failed to enable foreign keys for" << dbPath << pragmaFK.lastError().text();
    }

    return db;
}

bool DataBaseManagement::createTables(QSqlDatabase &database)
{
    bool success = true;

    {
        // COMIC INFO (representa la información de un cómic, cada cómic tendrá un idéntificador único formado por un hash sha1'de los primeros 512kb' + su tamaño en bytes)
        success = success && DataBaseManagement::createComicInfoTable(database, "comic_info");
        success = success && DataBaseManagement::ensureHistoryIndex(database);

        // FOLDER (representa una carpeta en disco)
        QSqlQuery queryFolder(database);
        queryFolder.prepare("CREATE TABLE folder ("
                            "id INTEGER PRIMARY KEY,"
                            "parentId INTEGER NOT NULL,"
                            "name TEXT NOT NULL,"
                            "path TEXT NOT NULL,"
                            // new 7.1 fields
                            "finished BOOLEAN DEFAULT 0," // reading
                            "completed BOOLEAN DEFAULT 1," // collecting
                            // new 9.5 fields
                            "numChildren INTEGER,"
                            "firstChildHash TEXT,"
                            "customImage TEXT,"
                            // new 9.8 fields
                            "manga BOOLEAN DEFAULT 0," // deprecated 9.13
                            // new 9.13 fields
                            "type INTEGER DEFAULT 0," // 0 = comic, 1 = manga, 2 = manga left to right, 3 = webcomic, 4 = 4koma
                            "added INTEGER,"
                            "updated INTEGER," // updated when the folder gets new content
                            "FOREIGN KEY(parentId) REFERENCES folder(id) ON DELETE CASCADE)");
        success = success && queryFolder.exec();

        // COMIC (representa un cómic en disco, contiene el nombre de fichero)
        QSqlQuery queryComic(database);
        queryComic.prepare("CREATE TABLE comic (id INTEGER PRIMARY KEY, parentId INTEGER NOT NULL, comicInfoId INTEGER NOT NULL,  fileName TEXT NOT NULL, path TEXT, FOREIGN KEY(parentId) REFERENCES folder(id) ON DELETE CASCADE, FOREIGN KEY(comicInfoId) REFERENCES comic_info(id))");
        success = success && queryComic.exec();
        // queryComic.finish();
        // DB INFO
        QSqlQuery queryDBInfo(database);
        queryDBInfo.prepare("CREATE TABLE db_info (version TEXT NOT NULL)");
        success = success && queryDBInfo.exec();
        // queryDBInfo.finish();

        QSqlQuery query("INSERT INTO db_info (version) "
                        "VALUES ('" DB_VERSION "')",
                        database);
        // query.finish();

        // 8.0> tables
        success = success && DataBaseManagement::createV8Tables(database);

        // One schema change for entries, placeholders, smart lists, and list folders.
        success = success && DataBaseManagement::createV10_5Tables(database);

        // Deleted comics that are still on disk, under `.yacreaderunilibrary/trash`.
        success = success && DataBaseManagement::createTrashComicTable(database);

        // webtoon: what the reader measured about a comic, and where it was.
        success = success && DataBaseManagement::createWebtoonStateTable(database);

        // page-edit: the cut plan of a comic and the copies it produced.
        success = success && DataBaseManagement::createCutPlanTables(database);

        // page-ops: the orientation of each page of a comic.
        success = success && DataBaseManagement::createPageTransformTable(database);

        // spread-join: the automatic scan of a page manga and the manual verdicts.
        success = success && DataBaseManagement::createSpreadTables(database);

        // The parent lookups of folders and comics and the added date of comics.
        success = success && DataBaseManagement::createV10_5_3Indexes(database);
    }

    return success;
}

bool DataBaseManagement::createComicInfoTable(QSqlDatabase &database, QString tableName)
{
    QSqlQuery queryComicInfo(database);
    queryComicInfo.prepare("CREATE TABLE " + tableName + " ("
                                                         "id INTEGER PRIMARY KEY,"
                                                         "title TEXT,"

                                                         "coverPage INTEGER DEFAULT 1,"
                                                         "numPages INTEGER,"

                                                         "number TEXT," // changed to text from INTEGER (9.13)
                                                         "isBis BOOLEAN,"
                                                         "count INTEGER,"

                                                         "volume TEXT,"
                                                         "storyArc TEXT,"
                                                         "arcNumber TEXT," // changed to text from INTEGER (9.13)
                                                         "arcCount INTEGER,"

                                                         "genere TEXT,"

                                                         "writer TEXT,"
                                                         "penciller TEXT,"
                                                         "inker TEXT,"
                                                         "colorist TEXT,"
                                                         "letterer TEXT,"
                                                         "coverArtist TEXT,"

                                                         "date TEXT," // publication date dd/mm/yyyy --> se mostrará en 3 campos diferentes
                                                         "publisher TEXT,"
                                                         "format TEXT,"
                                                         "color BOOLEAN,"
                                                         "ageRating TEXT,"

                                                         "synopsis TEXT,"
                                                         "characters TEXT,"
                                                         "notes TEXT,"

                                                         "hash TEXT UNIQUE NOT NULL,"
                                                         "edited BOOLEAN DEFAULT 0,"
                                                         "read BOOLEAN DEFAULT 0,"
                                                         // new 7.0 fields

                                                         "hasBeenOpened BOOLEAN DEFAULT 0,"
                                                         "rating REAL DEFAULT 0," // changed to REAL from INTEGER (9.13)
                                                         "currentPage INTEGER DEFAULT 1, "
                                                         "bookmark1 INTEGER DEFAULT -1, "
                                                         "bookmark2 INTEGER DEFAULT -1, "
                                                         "bookmark3 INTEGER DEFAULT -1, "
                                                         "brightness INTEGER DEFAULT -1, "
                                                         "contrast INTEGER DEFAULT -1, "
                                                         "gamma INTEGER DEFAULT -1, "
                                                         // new 7.1 fields
                                                         "comicVineID TEXT,"
                                                         // new 9.5 fields
                                                         "lastTimeOpened INTEGER,"
                                                         "coverSizeRatio REAL,"
                                                         "originalCoverSize STRING," // h/w
                                                         // new 9.8 fields
                                                         "manga BOOLEAN DEFAULT 0," // deprecated 9.13
                                                         // new 9.13 fields
                                                         "added INTEGER,"
                                                         "type INTEGER DEFAULT 0," // 0 = comic, 1 = manga, 2 = manga left to right, 3 = webcomic, 4 = 4koma
                                                         "editor TEXT,"
                                                         "imprint TEXT,"
                                                         "teams TEXT,"
                                                         "locations TEXT,"
                                                         "series TEXT,"
                                                         "alternateSeries TEXT,"
                                                         "alternateNumber TEXT,"
                                                         "alternateCount INTEGER,"
                                                         "languageISO TEXT,"
                                                         "seriesGroup TEXT,"
                                                         "mainCharacterOrTeam TEXT,"
                                                         "review TEXT,"
                                                         "tags TEXT,"
                                                         // new 9.16 fields
                                                         "imageFiltersJson TEXT,"
                                                         "lastTimeImageFiltersSet INTEGER DEFAULT 0,"
                                                         "lastTimeCoverSet INTEGER DEFAULT 0,"
                                                         "usesExternalCover BOOLEAN DEFAULT 0,"
                                                         "lastTimeMetadataSet INTEGER DEFAULT 0"
                                                         ")");

    return queryComicInfo.exec();
}

bool DataBaseManagement::createComicInfoTable9_14(QSqlDatabase &database, QString tableName)
{
    QSqlQuery queryComicInfo(database);
    queryComicInfo.prepare("CREATE TABLE " + tableName + " ("
                                                         "id INTEGER PRIMARY KEY,"
                                                         "title TEXT,"

                                                         "coverPage INTEGER DEFAULT 1,"
                                                         "numPages INTEGER,"

                                                         "number TEXT," // changed to text from INTEGER (9.13)
                                                         "isBis BOOLEAN,"
                                                         "count INTEGER,"

                                                         "volume TEXT,"
                                                         "storyArc TEXT,"
                                                         "arcNumber TEXT," // changed to text from INTEGER (9.13)
                                                         "arcCount INTEGER,"

                                                         "genere TEXT,"

                                                         "writer TEXT,"
                                                         "penciller TEXT,"
                                                         "inker TEXT,"
                                                         "colorist TEXT,"
                                                         "letterer TEXT,"
                                                         "coverArtist TEXT,"

                                                         "date TEXT," // publication date dd/mm/yyyy --> se mostrará en 3 campos diferentes
                                                         "publisher TEXT,"
                                                         "format TEXT,"
                                                         "color BOOLEAN,"
                                                         "ageRating TEXT,"

                                                         "synopsis TEXT,"
                                                         "characters TEXT,"
                                                         "notes TEXT,"

                                                         "hash TEXT UNIQUE NOT NULL,"
                                                         "edited BOOLEAN DEFAULT 0,"
                                                         "read BOOLEAN DEFAULT 0,"
                                                         // new 7.0 fields

                                                         "hasBeenOpened BOOLEAN DEFAULT 0,"
                                                         "rating REAL DEFAULT 0," // changed to REAL from INTEGER (9.13)
                                                         "currentPage INTEGER DEFAULT 1, "
                                                         "bookmark1 INTEGER DEFAULT -1, "
                                                         "bookmark2 INTEGER DEFAULT -1, "
                                                         "bookmark3 INTEGER DEFAULT -1, "
                                                         "brightness INTEGER DEFAULT -1, "
                                                         "contrast INTEGER DEFAULT -1, "
                                                         "gamma INTEGER DEFAULT -1, "
                                                         // new 7.1 fields
                                                         "comicVineID TEXT,"
                                                         // new 9.5 fields
                                                         "lastTimeOpened INTEGER,"
                                                         "coverSizeRatio REAL,"
                                                         "originalCoverSize STRING," // h/w
                                                         // new 9.8 fields
                                                         "manga BOOLEAN DEFAULT 0," // deprecated 9.13
                                                         // new 9.13 fields
                                                         "added INTEGER,"
                                                         "type INTEGER DEFAULT 0," // 0 = comic, 1 = manga, 2 = manga left to right, 3 = webcomic, 4 = 4koma
                                                         "editor TEXT,"
                                                         "imprint TEXT,"
                                                         "teams TEXT,"
                                                         "locations TEXT,"
                                                         "series TEXT,"
                                                         "alternateSeries TEXT,"
                                                         "alternateNumber TEXT,"
                                                         "alternateCount INTEGER,"
                                                         "languageISO TEXT,"
                                                         "seriesGroup TEXT,"
                                                         "mainCharacterOrTeam TEXT,"
                                                         "review TEXT,"
                                                         "tags TEXT"
                                                         ")");

    return queryComicInfo.exec();
}

bool DataBaseManagement::createV8Tables(QSqlDatabase &database)
{
    bool success = true;
    {
        // 8.0> tables
        // LABEL
        QSqlQuery queryLabel(database);
        success = success && queryLabel.exec("CREATE TABLE label (id INTEGER PRIMARY KEY, "
                                             "name TEXT NOT NULL, "
                                             "color TEXT NOT NULL, "
                                             "ordering INTEGER NOT NULL); "); // order depends on the color

        QSqlQuery queryIndexLabel(database);
        success = success && queryIndexLabel.exec("CREATE INDEX label_ordering_index ON label (ordering)");

        // COMIC LABEL
        QSqlQuery queryComicLabel(database);
        success = success && queryComicLabel.exec("CREATE TABLE comic_label ("
                                                  "comic_id INTEGER, "
                                                  "label_id INTEGER, "
                                                  "ordering INTEGER, " // TODO order????
                                                  "FOREIGN KEY(label_id) REFERENCES label(id) ON DELETE CASCADE, "
                                                  "FOREIGN KEY(comic_id) REFERENCES comic(id) ON DELETE CASCADE, "
                                                  "PRIMARY KEY(label_id, comic_id))");

        // READING LIST
        QSqlQuery queryReadingList(database);
        success = success && queryReadingList.exec("CREATE TABLE reading_list ("
                                                   "id INTEGER PRIMARY KEY, "
                                                   "parentId INTEGER, "
                                                   "ordering INTEGER DEFAULT 0, " // only use it if the parentId is NULL
                                                   "name TEXT NOT NULL, "
                                                   "finished BOOLEAN DEFAULT 0, "
                                                   "completed BOOLEAN DEFAULT 1, "
                                                   "manga BOOLEAN DEFAULT 0, " // TODO never used, replace with `type`
                                                   "FOREIGN KEY(parentId) REFERENCES reading_list(id) ON DELETE CASCADE)");

        // COMIC READING LIST
        QSqlQuery queryComicReadingList(database);
        success = success && queryComicReadingList.exec("CREATE TABLE comic_reading_list ("
                                                        "reading_list_id INTEGER, "
                                                        "comic_id INTEGER, "
                                                        "ordering INTEGER, "
                                                        "FOREIGN KEY(reading_list_id) REFERENCES reading_list(id) ON DELETE CASCADE, "
                                                        "FOREIGN KEY(comic_id) REFERENCES comic(id) ON DELETE CASCADE, "
                                                        "PRIMARY KEY(reading_list_id, comic_id))");

        // DEFAULT READING LISTS
        QSqlQuery queryDefaultReadingList(database);
        success = success && queryDefaultReadingList.exec("CREATE TABLE default_reading_list ("
                                                          "id INTEGER PRIMARY KEY, "
                                                          "name TEXT NOT NULL"
                                                          // TODO icon????
                                                          ")");

        // COMIC DEFAULT READING LISTS
        QSqlQuery queryComicDefaultReadingList(database);
        success = success && queryComicDefaultReadingList.exec("CREATE TABLE comic_default_reading_list ("
                                                               "comic_id INTEGER, "
                                                               "default_reading_list_id INTEGER, "
                                                               "ordering INTEGER, " // order????
                                                               "FOREIGN KEY(default_reading_list_id) REFERENCES default_reading_list(id) ON DELETE CASCADE, "
                                                               "FOREIGN KEY(comic_id) REFERENCES comic(id) ON DELETE CASCADE,"
                                                               "PRIMARY KEY(default_reading_list_id, comic_id))");

        // INSERT DEFAULT READING LISTS
        QSqlQuery queryInsertDefaultReadingList(database);
        // if(!queryInsertDefaultReadingList.prepare())

        // 1 Favorites
        // queryInsertDefaultReadingList.bindValue(":name", "Favorites");
        success = success && queryInsertDefaultReadingList.exec("INSERT INTO default_reading_list (name) VALUES ('Favorites')");

        // Reading doesn't need its onw list
    }
    return success;
}

bool DataBaseManagement::createPlaceholderTable(QSqlDatabase &database)
{
    QStringList columns = { "id INTEGER PRIMARY KEY AUTOINCREMENT" };
    for (const auto &column : DescriptiveComicMetadata::columns()) {
        columns.append(QString::fromLatin1(column.name) + " " + QString::fromLatin1(column.sqlType));
    }
    columns.append("coverKey TEXT");

    QSqlQuery queryPlaceholder(database);
    return queryPlaceholder.exec("CREATE TABLE placeholder (" + columns.join(", ") + ")");
}

bool DataBaseManagement::createReadingListEntryTable(QSqlDatabase &database)
{
    bool success = true;
    {
        QSqlQuery queryReadingListEntry(database);
        success = success && queryReadingListEntry.exec("CREATE TABLE reading_list_entry ("
                                                        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                                                        "reading_list_id INTEGER NOT NULL, "
                                                        "ordering INTEGER NOT NULL, "
                                                        "comic_info_id INTEGER, "
                                                        "placeholder_id INTEGER, "
                                                        "last_known_name TEXT, "
                                                        "last_known_path TEXT, "
                                                        // the CBL book of an imported entry, as in the file, and its format (xml or json)
                                                        "source TEXT, "
                                                        "source_format TEXT, "
                                                        "FOREIGN KEY(reading_list_id) REFERENCES reading_list(id) ON DELETE CASCADE, "
                                                        "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE RESTRICT, "
                                                        "FOREIGN KEY(placeholder_id) REFERENCES placeholder(id) ON DELETE RESTRICT, "
                                                        "CHECK ((comic_info_id IS NOT NULL AND placeholder_id IS NULL) "
                                                        "OR (comic_info_id IS NULL AND placeholder_id IS NOT NULL)))");

        QSqlQuery queryIndexReadingListEntry(database);
        success = success && queryIndexReadingListEntry.exec("CREATE INDEX reading_list_entry_ordering_index ON reading_list_entry (reading_list_id, ordering)");
        success = success && queryIndexReadingListEntry.exec("CREATE INDEX reading_list_entry_comic_info_index ON reading_list_entry (comic_info_id)");
        success = success && queryIndexReadingListEntry.exec("CREATE INDEX reading_list_entry_placeholder_index ON reading_list_entry (placeholder_id)");
    }
    return success;
}

bool DataBaseManagement::createLabelEntryTable(QSqlDatabase &database)
{
    bool success = true;
    {
        QSqlQuery queryLabelEntry(database);
        success = success && queryLabelEntry.exec("CREATE TABLE label_entry ("
                                                  "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                                                  "label_id INTEGER NOT NULL, "
                                                  "ordering INTEGER NOT NULL, "
                                                  "comic_info_id INTEGER, "
                                                  "placeholder_id INTEGER, "
                                                  "last_known_name TEXT, "
                                                  "last_known_path TEXT, "
                                                  "FOREIGN KEY(label_id) REFERENCES label(id) ON DELETE CASCADE, "
                                                  "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE RESTRICT, "
                                                  "FOREIGN KEY(placeholder_id) REFERENCES placeholder(id) ON DELETE RESTRICT, "
                                                  "CHECK ((comic_info_id IS NOT NULL AND placeholder_id IS NULL) "
                                                  "OR (comic_info_id IS NULL AND placeholder_id IS NOT NULL)))");

        QSqlQuery queryIndexLabelEntry(database);
        success = success && queryIndexLabelEntry.exec("CREATE INDEX label_entry_ordering_index ON label_entry (label_id, ordering)");
        success = success && queryIndexLabelEntry.exec("CREATE INDEX label_entry_comic_info_index ON label_entry (comic_info_id)");
        success = success && queryIndexLabelEntry.exec("CREATE INDEX label_entry_placeholder_index ON label_entry (placeholder_id)");
    }
    return success;
}

bool DataBaseManagement::createSmartListTable(QSqlDatabase &database)
{
    QSqlQuery query(database);
    return query.exec("CREATE TABLE smart_list ("
                      "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                      "name TEXT NOT NULL, "
                      "query TEXT NOT NULL, "
                      "ordering INTEGER NOT NULL)");
}

// deleting a folder deletes its folders and lists, and so the child lists and entries of its reading lists
bool DataBaseManagement::createListFolderTables(QSqlDatabase &database)
{
    bool success = true;
    for (const auto &[folderTable, listTable] : { std::pair { "reading_list_folder", "reading_list" }, std::pair { "smart_list_folder", "smart_list" } }) {
        QSqlQuery query(database);
        success = success && query.exec(QString("CREATE TABLE %1 ("
                                                "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                                                "parent_id INTEGER, "
                                                "name TEXT NOT NULL, "
                                                "ordering INTEGER NOT NULL DEFAULT 0, "
                                                "FOREIGN KEY(parent_id) REFERENCES %1(id) ON DELETE CASCADE)")
                                                .arg(folderTable));
        success = success && query.exec(QString("CREATE INDEX %1_parent_index ON %1 (parent_id)").arg(folderTable));
        success = success && addColumns(listTable, { QString("folder_id INTEGER REFERENCES %1(id) ON DELETE CASCADE").arg(folderTable) }, database);
        success = success && query.exec(QString("CREATE INDEX %1_folder_index ON %1 (folder_id)").arg(listTable));
    }
    return success;
}

bool DataBaseManagement::createFolderPlaceholderTable(QSqlDatabase &database)
{
    QSqlQuery query(database);
    return query.exec("CREATE TABLE folder_placeholder ("
                      "folder_id INTEGER NOT NULL, "
                      "placeholder_id INTEGER NOT NULL, "
                      "FOREIGN KEY(folder_id) REFERENCES folder(id) ON DELETE CASCADE, "
                      "FOREIGN KEY(placeholder_id) REFERENCES placeholder(id) ON DELETE RESTRICT, "
                      "PRIMARY KEY(folder_id, placeholder_id))") &&
            query.exec("CREATE INDEX folder_placeholder_placeholder_index ON folder_placeholder (placeholder_id)");
}

bool DataBaseManagement::createComicDeleteTrigger(QSqlDatabase &database)
{
    QSqlQuery queryComicDeleteTrigger(database);
    return queryComicDeleteTrigger.exec("CREATE TRIGGER comic_delete_last_known_file AFTER DELETE ON comic "
                                        "BEGIN "
                                        "UPDATE reading_list_entry SET last_known_name = OLD.fileName, last_known_path = OLD.path "
                                        "WHERE comic_info_id = OLD.comicInfoId; "
                                        "UPDATE label_entry SET last_known_name = OLD.fileName, last_known_path = OLD.path "
                                        "WHERE comic_info_id = OLD.comicInfoId; "
                                        "END");
}

bool DataBaseManagement::createV10_5_3Indexes(QSqlDatabase &database)
{
    QSqlQuery query(database);
    // The step runs on both the 10.5.3 boundary and the fork's own boundary: an
    // official 10.5.3 library already has them, and a library older than 10.5.3
    // reaches both boundaries in one upgrade.
    return query.exec("CREATE INDEX IF NOT EXISTS folder_parent_index ON folder (parentId)") &&
            query.exec("CREATE INDEX IF NOT EXISTS comic_parent_index ON comic (parentId)") &&
            query.exec("CREATE INDEX IF NOT EXISTS comic_info_added_index ON comic_info (added)");
}

bool DataBaseManagement::createV10_5Tables(QSqlDatabase &database)
{
    bool success = true;
    {
        success = success && createPlaceholderTable(database);
        success = success && createReadingListEntryTable(database);
        success = success && createLabelEntryTable(database);

        // Rows whose list, label, comic or comic_info no longer exists are not copied.
        QSqlQuery copyReadingListEntries(database);
        success = success && copyReadingListEntries.exec("INSERT INTO reading_list_entry (reading_list_id, ordering, comic_info_id) "
                                                         "SELECT crl.reading_list_id, "
                                                         "ROW_NUMBER() OVER (PARTITION BY crl.reading_list_id ORDER BY crl.ordering IS NULL, crl.ordering, crl.rowid) - 1, "
                                                         "c.comicInfoId "
                                                         "FROM comic_reading_list crl "
                                                         "INNER JOIN reading_list rl ON rl.id = crl.reading_list_id "
                                                         "INNER JOIN comic c ON c.id = crl.comic_id "
                                                         "INNER JOIN comic_info ci ON ci.id = c.comicInfoId "
                                                         "ORDER BY crl.reading_list_id, crl.ordering IS NULL, crl.ordering, crl.rowid");

        QSqlQuery copyLabelEntries(database);
        success = success && copyLabelEntries.exec("INSERT INTO label_entry (label_id, ordering, comic_info_id) "
                                                   "SELECT cl.label_id, "
                                                   "ROW_NUMBER() OVER (PARTITION BY cl.label_id ORDER BY cl.ordering IS NULL, cl.ordering, cl.rowid) - 1, "
                                                   "c.comicInfoId "
                                                   "FROM comic_label cl "
                                                   "INNER JOIN label l ON l.id = cl.label_id "
                                                   "INNER JOIN comic c ON c.id = cl.comic_id "
                                                   "INNER JOIN comic_info ci ON ci.id = c.comicInfoId "
                                                   "ORDER BY cl.label_id, cl.ordering IS NULL, cl.ordering, cl.rowid");

        QSqlQuery dropOldTables(database);
        success = success && dropOldTables.exec("DROP TABLE comic_reading_list");
        success = success && dropOldTables.exec("DROP TABLE comic_label");

        QSqlQuery queryIndexComicInfoId(database);
        success = success && queryIndexComicInfoId.exec("CREATE INDEX comic_comic_info_id_index ON comic (comicInfoId)");

        success = success && createComicDeleteTrigger(database);

        success = success && createSmartListTable(database);
        success = success && createListFolderTables(database);
        success = success && createFolderPlaceholderTable(database);

        // Upgrades run with foreign keys off, so the new constraints are checked here.
        QSqlQuery checkReadingListEntries(database);
        success = success && checkReadingListEntries.exec("PRAGMA foreign_key_check(reading_list_entry)") && !checkReadingListEntries.next();

        QSqlQuery checkLabelEntries(database);
        success = success && checkLabelEntries.exec("PRAGMA foreign_key_check(label_entry)") && !checkLabelEntries.next();
    }
    return success;
}

bool DataBaseManagement::createWebtoonStateTable(QSqlDatabase &database)
{
    // webtoon: what the reader measured about a comic, so a comic that is a long
    // vertical strip is cut into pages at once next time instead of being read
    // through. `page_sizes` is a compact list of the size of each page; the
    // slices are derived from it and from `aspect`.
    QSqlQuery query(database);
    if (!query.exec("CREATE TABLE IF NOT EXISTS webtoon_state ("
                    "comic_info_id INTEGER PRIMARY KEY, "
                    "decided INTEGER NOT NULL DEFAULT 0, "
                    "is_webtoon INTEGER NOT NULL DEFAULT 0, "
                    "complete INTEGER NOT NULL DEFAULT 0, "
                    "aspect REAL NOT NULL DEFAULT 1.4, "
                    "page_sizes BLOB, "
                    // the seam between consecutive pages, one byte per pair: 1
                    // continues, 0 does not, 2 one side is blank, -1 never
                    // sampled. A run of joined pages is read as one strip, so a
                    // slice may show the bottom of a page above the top of the
                    // next one.
                    "page_joins BLOB, "
                    // the content measurement of every page: its blank bands and
                    // a quietness profile, so a page is cut between drawings
                    // instead of on a fixed grid.
                    "page_content BLOB, "
                    // the slices the reader turned sideways, as (page, row) marks
                    "rotated_points BLOB, "
                    // the page boundaries the reader marked by hand, as
                    // (page, row) marks; the slicer never joins across them
                    "forced_splits BLOB, "
                    // the colour profile of every page and the background colours
                    // the reader counts as paper: blank bands are derived from it
                    // when the background changes, without measuring again
                    "background_palette BLOB, "
                    // the reader's own cut layer: the lines it drew and the ranges
                    // it asked to drop, applied after the automatic table. The blob
                    // has its own version, so a change of the cutting rules keeps it.
                    "user_cuts BLOB, "
                    // which rule sampled the seams: a stored seam of another
                    // version is measured again instead of trusted
                    "analysis_version INTEGER NOT NULL DEFAULT 0, "
                    // the position inside the page the reader was on
                    "slice_index INTEGER NOT NULL DEFAULT 0, "
                    // exact virtual page, NULL until every page has been measured
                    "virtual_page INTEGER, "
                    "updated INTEGER, "
                    "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)")) {
        return false;
    }

    // The exact slice of a sliced webtoon the reader was on, apart from the
    // measurement row: it is written on every close and debounced turn, while
    // the measurement is written only when it changes (W135). The versions name
    // the cut table the numbers belong to; another table falls back to the file
    // page. Both stores are independent, so the position is stored even when
    // the measurement lives next to the comic.
    QSqlQuery position(database);
    if (!position.exec("CREATE TABLE IF NOT EXISTS webtoon_position ("
                       "comic_info_id INTEGER PRIMARY KEY, "
                       "source_page INTEGER NOT NULL DEFAULT 0, "
                       "slice_index INTEGER NOT NULL DEFAULT 0, "
                       "virtual_page INTEGER NOT NULL DEFAULT -1, "
                       "analysis_version INTEGER NOT NULL DEFAULT 0, "
                       "slicing_version INTEGER NOT NULL DEFAULT 0, "
                       "updated INTEGER, "
                       "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)")) {
        return false;
    }

    return true;
}

bool DataBaseManagement::createCutPlanTables(QSqlDatabase &database)
{
    // page-edit: the cut plan of a comic (its in/out ranges and the pages marked
    // for removal) and the copies that plan produced. Keyed by comic_info like the
    // reading progress: the marks belong to the content, so replacing the file
    // does not lose them, and the row goes when the comic_info does.
    QSqlQuery plan(database);
    if (!plan.exec("CREATE TABLE IF NOT EXISTS cut_plan ("
                   "comic_info_id INTEGER PRIMARY KEY, "
                   "ranges TEXT, "
                   "removed TEXT, "
                   "last_rule INTEGER NOT NULL DEFAULT 1, "
                   "updated INTEGER, "
                   "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)"))
        return false;

    QSqlQuery copy(database);
    if (!copy.exec("CREATE TABLE IF NOT EXISTS cut_copy ("
                   "id INTEGER PRIMARY KEY, "
                   "comic_info_id INTEGER NOT NULL, "
                   "path TEXT NOT NULL, "
                   "rule INTEGER NOT NULL DEFAULT 0, "
                   "kept_pages INTEGER NOT NULL DEFAULT 0, "
                   "source_pages INTEGER NOT NULL DEFAULT 0, "
                   "saved_at INTEGER NOT NULL, "
                   "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)"))
        return false;

    // One row per file: saving over the same name again updates its rule and page
    // count instead of listing the same copy twice.
    return copy.exec("CREATE UNIQUE INDEX IF NOT EXISTS cut_copy_path_index ON cut_copy (comic_info_id, path)");
}

bool DataBaseManagement::createPageTransformTable(QSqlDatabase &database)
{
    // page-ops: the orientation of a file page, keyed by comic_info like the
    // reading progress. The transform is the 0..7 bit encoding of
    // `webtoon_transform.h`; a page without a row is upright. The row goes when
    // the comic_info does.
    QSqlQuery query(database);
    return query.exec("CREATE TABLE IF NOT EXISTS page_transform ("
                      "comic_info_id INTEGER NOT NULL, "
                      "page INTEGER NOT NULL, "
                      "transform INTEGER NOT NULL, "
                      "PRIMARY KEY (comic_info_id, page), "
                      "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)");
}

bool DataBaseManagement::createSpreadTables(QSqlDatabase &database)
{
    // spread-join: the automatic scan of a page manga, so a book is not decoded
    // from the first page on every open. The blob holds the page shapes and the
    // verdict of every adjacent pair; the columns mirror the fields that decide
    // whether the row is still the same measurement, so a row can be inspected
    // without decoding it. The blob stays the authority the reader checks.
    QSqlQuery state(database);
    if (!state.exec("CREATE TABLE IF NOT EXISTS spread_state ("
                    "comic_info_id INTEGER PRIMARY KEY, "
                    "detector_version INTEGER NOT NULL DEFAULT 0, "
                    "sensitivity INTEGER NOT NULL DEFAULT 0, "
                    "max_overlap INTEGER NOT NULL DEFAULT 0, "
                    "page_count INTEGER NOT NULL DEFAULT 0, "
                    "scanned_through INTEGER NOT NULL DEFAULT -1, "
                    "aborted INTEGER NOT NULL DEFAULT 0, "
                    "state BLOB, "
                    "updated INTEGER, "
                    "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)"))
        return false;

    // spread-join: the reader's manual verdicts, a sparse map kept as the same
    // blob the file fallback writes. A verdict is never dropped by a rescan.
    QSqlQuery overrides(database);
    return overrides.exec("CREATE TABLE IF NOT EXISTS spread_override ("
                          "comic_info_id INTEGER PRIMARY KEY, "
                          "verdicts BLOB, "
                          "updated INTEGER, "
                          "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)");
}

bool DataBaseManagement::createTrashComicTable(QSqlDatabase &database)
{
    QSqlQuery query(database);
    if (!query.exec("CREATE TABLE IF NOT EXISTS trash_comic ("
                    "id INTEGER PRIMARY KEY, "
                    "comicInfoId INTEGER NOT NULL, "
                    // the path the comic had inside the library, so a restore puts it back there
                    "originalPath TEXT NOT NULL, "
                    // the path it has now, inside `.yacreaderunilibrary/trash`
                    "storedPath TEXT NOT NULL, "
                    // the folder it belonged to, kept as a hint for the restore
                    "originalFolderId INTEGER, "
                    "originalName TEXT NOT NULL, "
                    "trashedAt INTEGER NOT NULL, "
                    "size INTEGER NOT NULL DEFAULT 0, "
                    "FOREIGN KEY(comicInfoId) REFERENCES comic_info(id) ON DELETE RESTRICT)"))
        return false;

    if (!query.exec("CREATE INDEX IF NOT EXISTS trash_comic_comic_info_index ON trash_comic (comicInfoId)"))
        return false;

    return query.exec("CREATE UNIQUE INDEX IF NOT EXISTS trash_comic_stored_path_index ON trash_comic (storedPath)");
}

// The index was added by the pre-9.5 upgrade only, so a library created after 9.5 never got it
// even though it has the column. The history list and "continue reading" both order by
// `lastTimeOpened`; without the index that is a full scan plus a sort of every comic_info row,
// which on a million-row library takes most of a second. `IF NOT EXISTS` keeps libraries that
// already have it from failing the upgrade.
bool DataBaseManagement::ensureHistoryIndex(QSqlDatabase &database)
{
    QSqlQuery queryIndexLastTimeOpened(database);
    return queryIndexLastTimeOpened.exec("CREATE INDEX IF NOT EXISTS last_time_opened_index ON comic_info (lastTimeOpened)");
}

void DataBaseManagement::exportComicsInfo(QString source, QString dest)
{
    QString connectionName = "";
    {
        QFile::remove(dest);

        QString threadId = QString::number((quintptr)QThread::currentThreadId(), 16);
        connectionName = dest + threadId;
        QSqlDatabase destDB = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        destDB.setDatabaseName(dest);
        bool success = true;
        if (!destDB.open()) {
            QLOG_ERROR() << "exportComicsInfo: failed to create export database" << dest << destDB.lastError().text();
            success = false;
        }

        QSqlQuery attach(destDB);
        attach.prepare("ATTACH DATABASE '" + QDir::toNativeSeparators(source) + "' AS source;");
        if (success && !attach.exec()) {
            QLOG_ERROR() << "exportComicsInfo: failed to attach source database" << source << attach.lastError().text();
            success = false;
        }

        QSqlQuery queryDBInfo(destDB);
        queryDBInfo.prepare("CREATE TABLE db_info (version TEXT NOT NULL)");
        if (success && !queryDBInfo.exec()) {
            QLOG_ERROR() << "exportComicsInfo: failed to create db_info table" << queryDBInfo.lastError().text();
            success = false;
        }

        QSqlQuery query("INSERT INTO db_info (version) "
                        "VALUES ('" DB_VERSION "')",
                        destDB);
        if (success && !query.exec()) {
            QLOG_ERROR() << "exportComicsInfo: failed to write db_info" << query.lastError().text();
            success = false;
        }

        QSqlQuery exportData(destDB);
        exportData.prepare("CREATE TABLE comic_info AS SELECT " + fields +
                           " FROM source.comic_info WHERE source.comic_info.edited = 1 OR source.comic_info.comicVineID IS NOT NULL");
        if (success && !exportData.exec()) {
            QLOG_ERROR() << "exportComicsInfo: failed to export comic_info" << exportData.lastError().text();
        }
    }

    QSqlDatabase::removeDatabase(connectionName);
}

// TODO_METADATA: validate imported info
bool DataBaseManagement::importComicsInfo(QString source, QString dest)
{
    QStringList hashes;

    bool b = false;

    QString sourceDBconnection = "";
    QString destDBconnection = "";

    {
        QSqlDatabase sourceDB = loadDatabaseFromFile(source);
        QSqlDatabase destDB = loadDatabaseFromFile(dest);

        QSqlQuery pragma("PRAGMA synchronous=OFF", destDB);

        QSqlQuery newInfo(sourceDB);
        newInfo.prepare("SELECT * FROM comic_info");
        newInfo.exec();
        destDB.transaction();
        int cp;
        while (newInfo.next()) // cada tupla deberá ser insertada o actualizada
        {
            QSqlQuery update(destDB);
            update.prepare("UPDATE comic_info SET "
                           "title = :title,"

                           "coverPage = :coverPage,"
                           "numPages = :numPages,"

                           "number = :number,"
                           "isBis = :isBis,"
                           "count = :count,"

                           "volume = :volume,"
                           "storyArc = :storyArc,"
                           "arcNumber = :arcNumber,"
                           "arcCount = :arcCount,"

                           "genere = :genere,"

                           "writer = :writer,"
                           "penciller = :penciller,"
                           "inker = :inker,"
                           "colorist = :colorist,"
                           "letterer = :letterer,"
                           "coverArtist = :coverArtist,"

                           "date = :date,"
                           "publisher = :publisher,"
                           "format = :format,"
                           "color = :color,"
                           "ageRating = :ageRating,"

                           "synopsis = :synopsis,"
                           "characters = :characters,"
                           "notes = :notes,"

                           "read = :read,"
                           "edited = :edited,"
                           // new 7.0 fields
                           "hasBeenOpened = :hasBeenOpened,"

                           "currentPage = :currentPage,"
                           "bookmark1 = :bookmark1,"
                           "bookmark2 = :bookmark2,"
                           "bookmark3 = :bookmark3,"
                           "brightness = :brightness,"
                           "contrast = :contrast, "
                           "gamma = :gamma,"
                           "rating = :rating,"

                           // new 7.1 fields
                           "comicVineID = :comicVineID,"

                           // new 9.5 fields
                           "lastTimeOpened = :lastTimeOpened,"
                           "imageFiltersJson = :imageFiltersJson,"
                           "lastTimeImageFiltersSet = :lastTimeImageFiltersSet,"
                           "lastTimeCoverSet = :lastTimeCoverSet,"
                           "usesExternalCover = :usesExternalCover,"
                           "lastTimeMetadataSet = :lastTimeMetadataSet,"

                           //"coverSizeRatio = :coverSizeRatio,"
                           //"originalCoverSize = :originalCoverSize,"
                           //--

                           // new 9.8 fields
                           // "manga = :manga," //removed in 9.13

                           // new 9.13 fields
                           "added = :added,"
                           "type = :type," // 0 = comic, 1 = manga, 2 = manga left to right, 3 = webcomic,
                           "editor = :editor,"
                           "imprint = :imprint,"
                           "teams = :teams,"
                           "locations = :locations,"
                           "series = :series,"
                           "alternateSeries = :alternateSeries,"
                           "alternateNumber = :alternateNumber,"
                           "alternateCount = :alternateCount,"
                           "languageISO = :languageISO,"
                           "seriesGroup = :seriesGroup,"
                           "mainCharacterOrTeam = :mainCharacterOrTeam,"
                           "review = :review,"
                           "tags = :tags"

                           //--
                           " WHERE hash = :hash ");

            QSqlQuery insert(destDB);
            insert.prepare("INSERT INTO comic_info "
                           "(title,"
                           "coverPage,"
                           "numPages,"
                           "number,"
                           "isBis,"
                           "count,"
                           "volume,"
                           "storyArc,"
                           "arcNumber,"
                           "arcCount,"
                           "genere,"
                           "writer,"
                           "penciller,"
                           "inker,"
                           "colorist,"
                           "letterer,"
                           "coverArtist,"
                           "date,"
                           "publisher,"
                           "format,"
                           "color,"
                           "ageRating,"
                           "synopsis,"
                           "characters,"
                           "notes,"
                           "read,"
                           "edited,"
                           "comicVineID,"
                           "lastTimeOpened,"
                           "imageFiltersJson,"
                           "lastTimeImageFiltersSet,"
                           "lastTimeCoverSet,"
                           "usesExternalCover,"
                           "lastTimeMetadataSet,"
                           "coverSizeRatio,"
                           "originalCoverSize,"
                           "added,"
                           "type,"
                           "editor,"
                           "imprint,"
                           "teams,"
                           "locations,"
                           "series,"
                           "alternateSeries,"
                           "alternateNumber,"
                           "alternateCount,"
                           "languageISO,"
                           "seriesGroup,"
                           "mainCharacterOrTeam,"
                           "review,"
                           "tags,"
                           "hash)"

                           "VALUES (:title,"
                           ":coverPage,"
                           ":numPages,"
                           ":number,"
                           ":isBis,"
                           ":count,"

                           ":volume,"
                           ":storyArc,"
                           ":arcNumber,"
                           ":arcCount,"

                           ":genere,"

                           ":writer,"
                           ":penciller,"
                           ":inker,"
                           ":colorist,"
                           ":letterer,"
                           ":coverArtist,"

                           ":date,"
                           ":publisher,"
                           ":format,"
                           ":color,"
                           ":ageRating,"

                           ":synopsis,"
                           ":characters,"
                           ":notes,"

                           ":read,"
                           ":edited,"
                           ":comicVineID,"

                           ":lastTimeOpened,"
                           ":imageFiltersJson,"
                           ":lastTimeImageFiltersSet,"
                           ":lastTimeCoverSet,"
                           ":usesExternalCover,"
                           ":lastTimeMetadataSet,"

                           ":coverSizeRatio,"
                           ":originalCoverSize,"

                           ":added,"
                           ":type,"
                           ":editor,"
                           ":imprint,"
                           ":teams,"
                           ":locations,"
                           ":series,"
                           ":alternateSeries,"
                           ":alternateNumber,"
                           ":alternateCount,"
                           ":languageISO,"
                           ":seriesGroup,"
                           ":mainCharacterOrTeam,"
                           ":review,"
                           ":tags,"

                           ":hash )");

            QSqlRecord record = newInfo.record();
            cp = record.value("coverPage").toInt();
            if (cp > 1) {
                QSqlQuery checkCoverPage(destDB);
                checkCoverPage.prepare("SELECT coverPage FROM comic_info where hash = :hash");
                checkCoverPage.bindValue(":hash", record.value("hash").toString());
                checkCoverPage.exec();
                bool extract = false;
                if (checkCoverPage.next()) {
                    extract = checkCoverPage.record().value("coverPage").toInt() != cp;
                }
                if (extract)
                    hashes.append(record.value("hash").toString());
            }

            bindValuesFromRecord(record, update);

            update.bindValue(":edited", 1);

            update.exec();

            if (update.numRowsAffected() == 0) {

                bindValuesFromRecord(record, insert);
                insert.bindValue(":edited", 1);
                insert.bindValue(":read", 0);

                insert.exec();
            }
        }

        destDB.commit();
        b = true;
        for (const auto &hash : hashes) {
            QSqlQuery getComic(destDB);
            getComic.prepare("SELECT c.path,ci.coverPage FROM comic c INNER JOIN comic_info ci ON (c.comicInfoId = ci.id) where ci.hash = :hash");
            getComic.bindValue(":hash", hash);
            getComic.exec();
            if (getComic.next()) {
                QString basePath = LibraryPaths::libraryRootFromPath(dest);
                QString path = basePath + getComic.record().value("path").toString();
                int coverPage = getComic.record().value("coverPage").toInt();
                auto coverPath = LibraryPaths::coverPath(basePath, hash);
                InitialComicInfoExtractor ie(path, coverPath, coverPage);
                ie.extract();
            }
        }
        sourceDBconnection = sourceDB.connectionName();
        destDBconnection = destDB.connectionName();
    }

    QSqlDatabase::removeDatabase(sourceDBconnection);
    QSqlDatabase::removeDatabase(destDBconnection);

    return b;
}

// TODO: update fields
// TODO fix these bindings
void DataBaseManagement::bindValuesFromRecord(const QSqlRecord &record, QSqlQuery &query)
{
    bindValue("title", record, query);

    bindValue("coverPage", record, query);
    bindValue("numPages", record, query);

    bindValue("number", record, query);
    bindValue("isBis", record, query);
    bindValue("count", record, query);

    bindValue("volume", record, query);
    bindValue("storyArc", record, query);
    bindValue("arcNumber", record, query);
    bindValue("arcCount", record, query);

    bindValue("genere", record, query);

    bindValue("writer", record, query);
    bindValue("penciller", record, query);
    bindValue("inker", record, query);
    bindValue("colorist", record, query);
    bindValue("letterer", record, query);
    bindValue("coverArtist", record, query);

    bindValue("date", record, query);
    bindValue("publisher", record, query);
    bindValue("format", record, query);
    bindValue("color", record, query);
    bindValue("ageRating", record, query);

    bindValue("synopsis", record, query);
    bindValue("characters", record, query);
    bindValue("notes", record, query);

    bindValue("read", record, query);
    bindValue("edited", record, query);

    bindValue("hasBeenOpened", record, query);
    bindValue("currentPage", record, query);
    bindValue("publisher", record, query);
    bindValue("bookmark1", record, query);
    bindValue("bookmark2", record, query);
    bindValue("bookmark3", record, query);
    bindValue("brightness", record, query);
    bindValue("contrast", record, query);
    bindValue("gamma", record, query);
    bindValue("rating", record, query);

    bindValue("comicVineID", record, query);

    bindValue("lastTimeOpened", record, query);
    bindValue("imageFiltersJson", record, query);
    bindValue("lastTimeImageFiltersSet", record, query);
    bindValue("lastTimeCoverSet", record, query);
    bindValue("usesExternalCover", record, query);
    bindValue("lastTimeMetadataSet", record, query);

    bindValue("coverSizeRatio", record, query);
    bindValue("originalCoverSize", record, query);

    bindValue("added", record, query);
    bindValue("type", record, query);
    bindValue("editor", record, query);
    bindValue("imprint", record, query);
    bindValue("teams", record, query);
    bindValue("locations", record, query);
    bindValue("series", record, query);
    bindValue("alternateSeries", record, query);
    bindValue("alternateNumber", record, query);
    bindValue("alternateCount", record, query);
    bindValue("languageISO", record, query);
    bindValue("seriesGroup", record, query);
    bindValue("mainCharacterOrTeam", record, query);
    bindValue("review", record, query);
    bindValue("tags", record, query);

    bindValue("hash", record, query);
}

bool DataBaseManagement::addColumns(const QString &tableName, const QStringList &columnDefs, const QSqlDatabase &db)
{
    QString sql = "ALTER TABLE %1 ADD COLUMN %2";
    bool returnValue = true;

    for (const auto &columnDef : columnDefs) {
        QSqlQuery alterTable(db);
        alterTable.prepare(sql.arg(tableName).arg(columnDef));
        // alterTableComicInfo.bindValue(":column_def",columnDef);
        bool exec = alterTable.exec();
        returnValue = returnValue && exec;
        if (!exec) {
            QLOG_ERROR() << alterTable.lastError().text();
        }
        // returnValue = returnValue && (alterTable.numRowsAffected() > 0);
    }

    return returnValue;
}

bool DataBaseManagement::addConstraint(const QString &tableName, const QString &constraint, const QSqlDatabase &db)
{
    QString sql = "ALTER TABLE %1 ADD %2";
    bool returnValue = true;

    QSqlQuery alterTable(db);
    alterTable.prepare(sql.arg(tableName).arg(constraint));
    alterTable.exec();
    returnValue = returnValue && (alterTable.numRowsAffected() > 0);

    return returnValue;
}

void DataBaseManagement::bindValue(const QString &name, const QSqlRecord &record, QSqlQuery &query)
{
    if (!record.value(name).isNull()) {
        query.bindValue(":" + name, record.value(name));
    }
}

QString DataBaseManagement::checkValidDB(const QString &fullPath)
{
    QString versionString = "";
    QString connectionName = "";
    {
        QSqlDatabase db = loadDatabaseFromFile(fullPath);

        if (db.isValid() && db.isOpen()) {
            QSqlQuery version(db);
            version.prepare("SELECT * FROM db_info");
            version.exec();

            if (version.next())
                versionString = version.record().value("version").toString();
        }
        connectionName = db.connectionName();
    }

    QSqlDatabase::removeDatabase(connectionName);

    return versionString;
}

int DataBaseManagement::compareVersions(const QString &v1, const QString v2)
{
    QStringList v1l = v1.split('.');
    QStringList v2l = v2.split('.');
    QList<int> v1il;
    QList<int> v2il;

    for (const auto &s : std::as_const(v1l))
        v1il.append(s.toInt());

    for (const auto &s : std::as_const(v2l))
        v2il.append(s.toInt());

    for (int i = 0; i < qMin(v1il.length(), v2il.length()); i++) {
        if (v1il[i] < v2il[i])
            return -1;
        if (v1il[i] > v2il[i])
            return 1;
    }

    if (v1il.length() < v2il.length())
        return -1;
    if (v1il.length() == v2il.length())
        return 0;
    if (v1il.length() > v2il.length())
        return 1;

    return 0;
}

bool DataBaseManagement::updateToCurrentVersion(const QString &libraryPath, bool maintenanceLockHeld)
{
    std::unique_ptr<LibraryMaintenanceLock> lock;
    if (!maintenanceLockHeld) {
        lock = std::make_unique<LibraryMaintenanceLock>(libraryPath);
        if (!lock->tryLock()) {
            QLOG_ERROR() << "Database upgrade blocked:" << lock->errorString();
            return false;
        }
    }

    QString recoveryError;
    if (!recoverInterruptedRestore(libraryPath, &recoveryError, true)) {
        QLOG_ERROR() << "Database upgrade recovery failed:" << recoveryError;
        return false;
    }
    QString libraryDatabasePath = LibraryPaths::libraryDatabasePath(libraryPath);
    QString backupError;
    if (!backupLibrary(libraryPath, DatabaseBackupReason::BeforeUpgrade, &backupError)) {
        QLOG_ERROR() << "Database upgrade blocked:" << backupError;
        return false;
    }

    const auto oldVersion = DataBaseManagement::checkValidDB(libraryDatabasePath);
    const bool pre7 = compareVersions(oldVersion, "7.0.0") < 0;
    const bool pre7_1 = compareVersions(oldVersion, "7.0.3") < 0;
    const bool pre8 = compareVersions(oldVersion, "8.0.0") < 0;
    const bool pre9_5 = compareVersions(oldVersion, "9.5.0") < 0;
    const bool pre9_8 = compareVersions(oldVersion, "9.8.0") < 0;
    const bool pre9_13 = compareVersions(oldVersion, "9.13.0") < 0;
    const bool pre9_14 = compareVersions(oldVersion, "9.14.0") < 0;
    const bool pre9_16 = compareVersions(oldVersion, "9.16.0") < 0;
    const bool pre10_5 = compareVersions(oldVersion, "10.5.0") < 0;
    const bool pre10_5_3 = compareVersions(oldVersion, "10.5.3") < 0;
    const bool pre10_6 = compareVersions(oldVersion, "10.6.0") < 0;
    const bool pre10_7 = compareVersions(oldVersion, "10.7.0") < 0;
    const bool pre10_7_1 = compareVersions(oldVersion, "10.7.1") < 0;
    const bool pre10_8 = compareVersions(oldVersion, "10.8.0") < 0;
    const bool pre10_9 = compareVersions(oldVersion, "10.9.0") < 0;
    const bool pre10_10 = compareVersions(oldVersion, "10.10.0") < 0;
    // The manual page splits and the version of the seam analysis arrived during
    // the 10.10 work, so they share its second component: only the third one
    // moved while the release was in development.
    const bool pre10_10_1 = compareVersions(oldVersion, "10.10.1") < 0;
    // The background palette of a webtoon arrived next, still inside the same
    // second component.
    const bool pre10_10_2 = compareVersions(oldVersion, "10.10.2") < 0;
    // The cut plan of a comic and the copies it produced moved from the reader's
    // migration folder into the library database.
    const bool pre10_10_3 = compareVersions(oldVersion, "10.10.3") < 0;
    // The reader's own cut layer arrived next, still inside the same second
    // component: its rows name the drawing, so it outlives a change of the rules.
    const bool pre10_10_4 = compareVersions(oldVersion, "10.10.4") < 0;
    // The orientation of a page that is not a webtoon slice arrived next, still
    // inside the same second component.
    const bool pre10_10_5 = compareVersions(oldVersion, "10.10.5") < 0;
    // The automatic spread scan and the manual verdicts are kept with the comic.
    const bool pre10_10_6 = compareVersions(oldVersion, "10.10.6") < 0;
    // The parent lookups of folders and comics and the added date of comics arrived
    // with upstream's 10.5.3 schema, after this fork was already stamped 10.10.6:
    // they need their own boundary for the libraries of this fork.
    const bool pre10_10_7 = compareVersions(oldVersion, "10.10.7") < 0;
    // The exact reading position of a sliced webtoon is kept in its own table
    // beside the measurement, so a measurement save never moves it (W135).
    const bool pre10_10_8 = compareVersions(oldVersion, "10.10.8") < 0;

    // The rows of the trash name their folder, so the folder moves before the transaction. It
    // is put back below when anything fails, so the library never points at a folder that is
    // not there.
    bool movedTrashFolder = false;
    if (pre10_7_1) {
        QString trashFolderError;
        if (!moveTrashFolderForUpgrade(libraryPath, &movedTrashFolder, &trashFolderError)) {
            QLOG_ERROR() << "Database upgrade blocked:" << trashFolderError;
            return false;
        }
    }

    QString connectionName = "";
    bool returnValue = true;

    {
        QSqlDatabase db = loadDatabaseFromFile(libraryDatabasePath);
        if (db.isValid() && db.isOpen()) {

            QSqlQuery pragmaFKOFF("PRAGMA foreign_keys = OFF", db);

            if (!db.transaction()) {
                QLOG_ERROR() << "Failed to start transaction for database update";
                returnValue = false;
            } else {
                if (pre7) {
                    // new 7.0 fields
                    QStringList columnDefs;
                    columnDefs << "hasBeenOpened BOOLEAN DEFAULT 0"
                               << "rating INTEGER DEFAULT 0"
                               << "currentPage INTEGER DEFAULT 1"
                               << "bookmark1 INTEGER DEFAULT -1"
                               << "bookmark2 INTEGER DEFAULT -1"
                               << "bookmark3 INTEGER DEFAULT -1"
                               << "brightness INTEGER DEFAULT -1"
                               << "contrast INTEGER DEFAULT -1"
                               << "gamma INTEGER DEFAULT -1";

                    bool successAddingColumns = addColumns("comic_info", columnDefs, db);
                    returnValue = returnValue && successAddingColumns;
                }

                if (pre7_1) {
                    {
                        QStringList columnDefs;
                        columnDefs << "finished BOOLEAN DEFAULT 0"
                                   << "completed BOOLEAN DEFAULT 1";
                        bool successAddingColumns = addColumns("folder", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;
                    }

                    { // comic_info
                        QStringList columnDefs;
                        columnDefs << "comicVineID TEXT DEFAULT NULL";
                        bool successAddingColumns = addColumns("comic_info", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;
                    }
                }

                if (pre8) {
                    bool successCreatingNewTables = createV8Tables(db);
                    returnValue = returnValue && successCreatingNewTables;
                }

                if (pre9_5) {
                    { // folder
                        QStringList columnDefs;
                        // a full library update is needed after updating the table
                        columnDefs << "numChildren INTEGER";
                        columnDefs << "firstChildHash TEXT";
                        columnDefs << "customImage TEXT";
                        bool successAddingColumns = addColumns("folder", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;
                    }

                    { // comic_info
                        QStringList columnDefs;
                        columnDefs << "lastTimeOpened INTEGER";
                        columnDefs << "coverSizeRatio REAL";
                        columnDefs << "originalCoverSize TEXT";
                        bool successAddingColumns = addColumns("comic_info", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;

                        QSqlQuery queryIndexLastTimeOpened(db);
                        bool successCreatingIndex = queryIndexLastTimeOpened.exec("CREATE INDEX last_time_opened_index ON comic_info (lastTimeOpened)");
                        returnValue = returnValue && successCreatingIndex;
                    }

                    // update folders info
                    {
                        DBHelper::updateChildrenInfo(db);
                    }

                    {
                        QSqlQuery selectQuery(db);
                        selectQuery.prepare("SELECT id, hash FROM comic_info");
                        selectQuery.exec();

                        QSqlQuery updateCoverInfo(db);
                        updateCoverInfo.prepare("UPDATE comic_info SET coverSizeRatio = :coverSizeRatio WHERE id = :id");

                        QImageReader thumbnail;
                        while (selectQuery.next()) {
                            auto coverPath = LibraryPaths::coverPath(libraryPath, selectQuery.value(1).toString());
                            thumbnail.setFileName(coverPath);

                            float coverSizeRatio = static_cast<float>(thumbnail.size().width()) / thumbnail.size().height();
                            updateCoverInfo.bindValue(":coverSizeRatio", coverSizeRatio);
                            updateCoverInfo.bindValue(":id", selectQuery.value(0));

                            updateCoverInfo.exec();
                        }
                    }
                }

                if (pre9_8) {
                    { // comic_info
                        QStringList columnDefs;
                        columnDefs << "manga BOOLEAN DEFAULT 0";
                        bool successAddingColumns = addColumns("comic_info", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;
                    }
                    { // folder
                        QStringList columnDefs;
                        columnDefs << "manga BOOLEAN DEFAULT 0";
                        bool successAddingColumns = addColumns("folder", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;
                    }
                }

                if (pre9_13) {
                    { // comic_info
                        QStringList columnDefs;
                        columnDefs << "added INTEGER";
                        columnDefs << "type INTEGER DEFAULT 0"; // 0 = comic, 1 = manga, 2 = manga left to right, 3 = webcomic,
                        columnDefs << "editor TEXT";
                        columnDefs << "imprint TEXT";
                        columnDefs << "teams TEXT";
                        columnDefs << "locations TEXT";
                        columnDefs << "series TEXT";
                        columnDefs << "alternateSeries TEXT";
                        columnDefs << "alternateNumber TEXT";
                        columnDefs << "alternateCount INTEGER";
                        columnDefs << "languageISO TEXT";
                        columnDefs << "seriesGroup TEXT";
                        columnDefs << "mainCharacterOrTeam TEXT";
                        columnDefs << "review TEXT";
                        columnDefs << "tags TEXT";
                        bool successAddingColumns = addColumns("comic_info", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;

                        QSqlQuery updateTypeQueryToManga(db);
                        updateTypeQueryToManga.prepare("UPDATE comic_info SET type = manga");
                        bool successMigratingManga = updateTypeQueryToManga.exec();
                        returnValue = returnValue && successMigratingManga;

                        QSqlQuery updateNumberQueryToBis(db);
                        updateNumberQueryToBis.prepare("UPDATE comic_info SET number = number + 0.5 WHERE isBis = 1");
                        bool successMigratingBis = updateNumberQueryToBis.exec();
                        returnValue = returnValue && successMigratingBis;
                    }
                    { // folder
                        QStringList columnDefs;
                        columnDefs << "added INTEGER";
                        columnDefs << "updated INTEGER";
                        columnDefs << "type INTEGER DEFAULT 0";

                        bool successAddingColumns = addColumns("folder", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;

                        QSqlQuery updateTypeQueryToManga(db);
                        updateTypeQueryToManga.prepare("UPDATE folder SET type = manga");
                        bool successMigratingManga = updateTypeQueryToManga.exec();
                        returnValue = returnValue && successMigratingManga;
                    }
                }

                // ensure that INTEGER types migrated to TEXT are actually changed in the table definition to avoid internal type castings, this happened in 9.13 but a migration wasn't shipped with that version.
                if (pre9_14) {
                    {
                        bool pre9_14_successfulMigration = true;

                        pre9_14_successfulMigration = pre9_14_successfulMigration && pragmaFKOFF.exec();

                        pre9_14_successfulMigration = pre9_14_successfulMigration && createComicInfoTable9_14(db, "comic_info_migration");

                        QSqlQuery copyComicInfoToComicInfoMigration(db);
                        copyComicInfoToComicInfoMigration.prepare("INSERT INTO comic_info_migration SELECT * FROM comic_info");

                        pre9_14_successfulMigration = pre9_14_successfulMigration && copyComicInfoToComicInfoMigration.exec();

                        QSqlQuery dropComicInfo(db);
                        dropComicInfo.prepare("DROP TABLE comic_info");
                        pre9_14_successfulMigration = pre9_14_successfulMigration && dropComicInfo.exec();

                        QLOG_ERROR() << "Migration failed1:" << dropComicInfo.lastError().text();

                        QSqlQuery renameComicInfoMigrationToComicInfo(db);
                        renameComicInfoMigrationToComicInfo.prepare("ALTER TABLE comic_info_migration RENAME TO comic_info");
                        pre9_14_successfulMigration = pre9_14_successfulMigration && renameComicInfoMigrationToComicInfo.exec();

                        QLOG_ERROR() << "Migration failed2:" << renameComicInfoMigrationToComicInfo.lastError().text();

                        returnValue = returnValue && pre9_14_successfulMigration;
                    }
                }

                if (pre9_16) {
                    { // comic_info
                        QStringList columnDefs;
                        columnDefs << "imageFiltersJson TEXT";
                        columnDefs << "lastTimeImageFiltersSet INTEGER DEFAULT 0";

                        columnDefs << "lastTimeCoverSet INTEGER DEFAULT 0";
                        columnDefs << "usesExternalCover BOOLEAN DEFAULT 0";

                        columnDefs << "lastTimeMetadataSet INTEGER DEFAULT 0";

                        bool successAddingColumns = addColumns("comic_info", columnDefs, db);
                        returnValue = returnValue && successAddingColumns;
                    }
                }

                if (pre10_5) {
                    returnValue = returnValue && createV10_5Tables(db);

                    // Libraries created before 10.5 have these ON label (ordering), duplicates of label_ordering_index.
                    QSqlQuery dropWrongIndexes(db);
                    for (const auto index : { "comic_label_ordering_index", "reading_list_ordering_index", "comic_reading_list_ordering_index", "comic_default_reading_list_ordering_index" }) {
                        returnValue = returnValue && dropWrongIndexes.exec(QString("DROP INDEX IF EXISTS %1").arg(index));
                    }
                }

                // Runs after the pre-9.14 rebuild of comic_info, which drops the indexes of
                // the table it replaces.
                if (pre10_6) {
                    returnValue = returnValue && ensureHistoryIndex(db);
                }

                if (pre10_7) {
                    returnValue = returnValue && createTrashComicTable(db);
                }

                if (pre10_7_1) {
                    QString trashError;
                    const bool renamed = renameTrashForUpgrade(db, &trashError);
                    if (!renamed)
                        QLOG_ERROR() << "Failed to rename the trash of" << libraryPath << ':' << trashError;
                    returnValue = returnValue && renamed;
                }

                if (pre10_8) {
                    returnValue = returnValue && createWebtoonStateTable(db);
                }

                if (pre10_9) {
                    // A 10.8.0 library already has the table, without the seams.
                    // Every older version has just created it with the column, so
                    // only an existing table needs the ALTER.
                    bool hasJoins = false;
                    QSqlQuery columns(db);
                    if (columns.exec("SELECT name FROM pragma_table_info('webtoon_state')")) {
                        while (columns.next()) {
                            if (columns.value(0).toString() == "page_joins") {
                                hasJoins = true;
                            }
                        }
                    }
                    if (!hasJoins) {
                        QSqlQuery addJoins(db);
                        if (!addJoins.exec("ALTER TABLE webtoon_state ADD COLUMN page_joins BLOB")) {
                            QLOG_ERROR() << addJoins.lastError().text();
                            returnValue = false;
                        }
                    }
                }

                if (pre10_10) {
                    // A 10.9.0 library has the table and the seams; the content
                    // measurement and the rotation marks arrived later. Every
                    // older version has just created the table with them, so
                    // only an existing table needs the ALTER.
                    QStringList existing;
                    QSqlQuery columns(db);
                    if (columns.exec("SELECT name FROM pragma_table_info('webtoon_state')")) {
                        while (columns.next()) {
                            existing << columns.value(0).toString();
                        }
                    }
                    for (const QString &column : { "page_content", "rotated_points" }) {
                        if (existing.contains(column)) {
                            continue;
                        }
                        QSqlQuery addColumn(db);
                        if (!addColumn.exec("ALTER TABLE webtoon_state ADD COLUMN " + column + " BLOB")) {
                            QLOG_ERROR() << addColumn.lastError().text();
                            returnValue = false;
                        }
                    }
                }

                if (pre10_10_1) {
                    // A 10.10.0 library has the content measurement and the
                    // rotations but not the manual page splits, and its seams were
                    // sampled by the first rule. Every older version has just
                    // created the table with both columns, so only an existing
                    // table needs the ALTER.
                    QStringList existing;
                    QSqlQuery columns(db);
                    if (columns.exec("SELECT name FROM pragma_table_info('webtoon_state')")) {
                        while (columns.next()) {
                            existing << columns.value(0).toString();
                        }
                    }
                    if (!existing.contains("forced_splits")) {
                        QSqlQuery addColumn(db);
                        if (!addColumn.exec("ALTER TABLE webtoon_state ADD COLUMN forced_splits BLOB")) {
                            QLOG_ERROR() << addColumn.lastError().text();
                            returnValue = false;
                        }
                    }
                    if (!existing.contains("analysis_version")) {
                        QSqlQuery addColumn(db);
                        if (!addColumn.exec("ALTER TABLE webtoon_state ADD COLUMN analysis_version INTEGER NOT NULL DEFAULT 0")) {
                            QLOG_ERROR() << addColumn.lastError().text();
                            returnValue = false;
                        }
                    }
                }

                if (pre10_10_2) {
                    // A 10.10.1 library measured the content by flatness alone;
                    // the background palette and the colour profile arrived with
                    // the colour-aware rule. Every older version has just created
                    // the table with the column, so only an existing table needs
                    // the ALTER.
                    bool hasBackground = false;
                    QSqlQuery columns(db);
                    if (columns.exec("SELECT name FROM pragma_table_info('webtoon_state')")) {
                        while (columns.next()) {
                            if (columns.value(0).toString() == "background_palette") {
                                hasBackground = true;
                            }
                        }
                    }
                    if (!hasBackground) {
                        QSqlQuery addBackground(db);
                        if (!addBackground.exec("ALTER TABLE webtoon_state ADD COLUMN background_palette BLOB")) {
                            QLOG_ERROR() << addBackground.lastError().text();
                            returnValue = false;
                        }
                    }
                }

                if (pre10_10_3) {
                    // The cut plan used to live in a JSON file next to the reader's
                    // settings. The table is created empty: the reader moves a plan
                    // into it the first time it opens a comic that still has one.
                    returnValue = returnValue && createCutPlanTables(db);
                }

                if (pre10_10_4) {
                    // The reader's own cuts. Every older version has just created
                    // the table with the column, so only an existing table needs
                    // the ALTER. A 10.10.x library that never measured a webtoon
                    // has no table here: nothing to add, and the next measurement
                    // creates it with the column.
                    bool hasTable = false;
                    QSqlQuery tables(db);
                    if (tables.exec("SELECT name FROM sqlite_master WHERE type = 'table' AND name = 'webtoon_state'")) {
                        hasTable = tables.next();
                    }
                    if (hasTable) {
                        bool hasUserCuts = false;
                        QSqlQuery columns(db);
                        if (columns.exec("SELECT name FROM pragma_table_info('webtoon_state')")) {
                            while (columns.next()) {
                                if (columns.value(0).toString() == "user_cuts") {
                                    hasUserCuts = true;
                                }
                            }
                        }
                        if (!hasUserCuts) {
                            QSqlQuery addUserCuts(db);
                            if (!addUserCuts.exec("ALTER TABLE webtoon_state ADD COLUMN user_cuts BLOB")) {
                                QLOG_ERROR() << addUserCuts.lastError().text();
                                returnValue = false;
                            }
                        }
                    }
                }

                if (pre10_10_5) {
                    // The orientation of a page manga or a spread. Every library
                    // gets the table, whether it ever held one or not.
                    returnValue = returnValue && createPageTransformTable(db);
                }

                if (pre10_10_6) {
                    // The automatic scan of a page manga and the manual verdicts.
                    // Every library gets both tables, whether it ever held one or
                    // not; a reader that wrote a file while the table was missing
                    // moves it in on the next open.
                    returnValue = returnValue && createSpreadTables(db);
                }

                if (pre10_5_3) {
                    returnValue = returnValue && createV10_5_3Indexes(db);
                }

                if (pre10_10_7) {
                    returnValue = returnValue && createV10_5_3Indexes(db);
                }

                if (pre10_10_8) {
                    returnValue = returnValue && createWebtoonStateTable(db);
                }

                if (returnValue) {
                    QSqlQuery updateVersion(db);
                    updateVersion.prepare("UPDATE db_info SET "
                                          "version = :version");
                    updateVersion.bindValue(":version", DB_VERSION);
                    updateVersion.exec();

                    returnValue = updateVersion.numRowsAffected() > 0;
                }
            }

            if (returnValue) {
                if (!db.commit()) {
                    QLOG_ERROR() << "Failed to commit transaction for database update";
                    returnValue = false;
                }
            } else {
                db.rollback();
            }

            QSqlQuery pragmaFKON("PRAGMA foreign_keys = ON", db);
        }

        connectionName = db.connectionName();
    }

    QSqlDatabase::removeDatabase(connectionName);

    // The upgrade did not commit, so the rows still name the old folder: put the name back.
    if (!returnValue && movedTrashFolder) {
        const auto dataPath = LibraryPaths::libraryDataPath(libraryPath);
        const auto oldPath = QDir(dataPath).filePath(QStringLiteral("to_remove"));
        const auto newPath = LibraryPaths::trashFolderPathFromDataPath(dataPath);
        if (!QDir().rename(newPath, oldPath))
            QLOG_ERROR() << "The trash folder could not be moved back to" << oldPath;
    }

    return returnValue;
}

bool DataBaseManagement::backupLibrary(const QString &libraryPath, DatabaseBackupReason reason, QString *error, const QString &destinationPath, const QString &protectedBackup)
{
    const auto databasePath = LibraryPaths::libraryDatabasePath(libraryPath);
    const auto dataPath = LibraryPaths::libraryDataPath(libraryPath);
    QDir backupsDirectory(QDir(dataPath).filePath("backups"));
    if (destinationPath.isEmpty() && !backupsDirectory.exists() && !QDir().mkpath(backupsDirectory.path())) {
        if (error)
            *error = QString("Unable to create backup directory: %1").arg(backupsDirectory.path());
        return false;
    }

    if (destinationPath.isEmpty() && (reason == DatabaseBackupReason::AutoUpdate || reason == DatabaseBackupReason::BeforeRepair)) {
        const auto automatic = backupsForReason(backupsDirectory, "auto-update");
        const auto maximumAge = reason == DatabaseBackupReason::AutoUpdate ? 24 * 60 * 60 : 60 * 60;
        for (const auto &backup : automatic) {
            const auto created = backupDateTime(backup);
            if (!created.isValid())
                continue;
            if (created.secsTo(QDateTime::currentDateTime()) >= maximumAge)
                break;
            QLOG_INFO() << "Skipping database backup: a recent automatic backup exists" << backup.absoluteFilePath();
            return true;
        }
    }

    QString sourceVersion;
    if (!validateDatabase(databasePath, error, &sourceVersion)) {
        QLOG_ERROR() << "Database backup blocked: source database is invalid" << databasePath;
        return false;
    }

    const auto reasonName = backupReasonName(reason);
    const auto timestamp = QDateTime::currentDateTime().toString(backupTimestampFormat);
    auto finalPath = destinationPath.isEmpty()
            ? backupsDirectory.filePath(QString("library-%1-db-%2-%3.ydb").arg(timestamp, sourceVersion, reasonName))
            : QDir::cleanPath(destinationPath);
    if (QFileInfo(finalPath).absoluteFilePath() == QFileInfo(databasePath).absoluteFilePath()) {
        if (error)
            *error = "The backup destination cannot be the live library database";
        return false;
    }

    // VACUUM writes a private staging file. A failed/concurrent attempt must
    // never remove a completed backup that happens to share its timestamp.
    QTemporaryFile temporary(finalPath + ".XXXXXX.tmp");
    temporary.setAutoRemove(false);
    if (!temporary.open()) {
        if (error)
            *error = temporary.errorString();
        return false;
    }
    const auto backupPath = temporary.fileName();
    temporary.close();
    temporary.remove();
    if (QFile::exists(backupPath)) {
        if (error)
            *error = QString("Backup file already exists: %1").arg(backupPath);
        return false;
    }
    if (!vacuumDatabaseInto(databasePath, backupPath, error)) {
        QFile::remove(backupPath);
        QLOG_ERROR() << "Database backup failed" << backupPath << (error ? *error : QString());
        return false;
    }
    if (!validateDatabase(backupPath, error)) {
        QFile::remove(backupPath);
        QLOG_ERROR() << "Database backup failed" << backupPath << (error ? *error : QString());
        return false;
    }

    if (!destinationPath.isEmpty() && !replaceFileAtomically(backupPath, finalPath, error)) {
        QFile::remove(backupPath);
        QLOG_ERROR() << "Database backup replacement failed" << finalPath << (error ? *error : QString());
        return false;
    }
    if (destinationPath.isEmpty()) {
        quint64 collision = 0;
        while (!QFile::rename(backupPath, finalPath)) {
            if (!QFile::exists(finalPath)) {
                if (error)
                    *error = QString("Unable to install database backup: %1").arg(finalPath);
                QFile::remove(backupPath);
                return false;
            }
            finalPath = backupsDirectory.filePath(QString("library-%1-%2-db-%3-%4.ydb").arg(timestamp).arg(++collision, 6, 10, QLatin1Char('0')).arg(sourceVersion, reasonName));
        }
    }

    QLOG_INFO() << "Database backup created" << finalPath;
    if (destinationPath.isEmpty())
        removeOldBackups(backupsDirectory, reason, finalPath, protectedBackup);
    return true;
}

bool DataBaseManagement::copyLibraryToOwnDataFolder(const QString &libraryPath, QString *error)
{
    const auto sourceDataPath = LibraryPaths::foreignLibraryDataPath(libraryPath);
    const auto destinationDataPath = LibraryPaths::libraryDataPath(libraryPath);

    if (!QDir(sourceDataPath).exists()) {
        if (error)
            *error = QString("The library has no database to copy: %1").arg(sourceDataPath);
        return false;
    }
    if (QDir(destinationDataPath).exists()) {
        if (error)
            *error = QString("YACReader Uni already has a library in this folder: %1").arg(destinationDataPath);
        return false;
    }
    if (!QDir().mkpath(destinationDataPath)) {
        if (error)
            *error = QString("Unable to create the library folder: %1").arg(destinationDataPath);
        return false;
    }

    const auto failure = [&](const QString &message) {
        QLOG_ERROR() << "Unable to copy the library into" << destinationDataPath << message;
        QDir(destinationDataPath).removeRecursively();
        if (error && error->isEmpty())
            *error = message;
        return false;
    };

    const auto sourceDatabasePath = QDir(sourceDataPath).filePath("library.ydb");
    if (!vacuumDatabaseInto(sourceDatabasePath, QDir(destinationDataPath).filePath("library.ydb"), error))
        return failure(error ? *error : QString());

    if (!copyDirectoryContents(QDir(sourceDataPath).filePath("covers"), QDir(destinationDataPath).filePath("covers"), error))
        return failure(error ? *error : QString());

    // The OCR captures live beside the database, the same way the covers do, so a copy
    // that left them behind would ask the reader to recognize those pages again.
    if (!copyDirectoryContents(QDir(sourceDataPath).filePath("img"), QDir(destinationDataPath).filePath("img"), error))
        return failure(error ? *error : QString());

    // Keeping the library id means the reader's last opened library still resolves.
    const auto sourceIdPath = QDir(sourceDataPath).filePath("id");
    if (QFile::exists(sourceIdPath) && !QFile::copy(sourceIdPath, QDir(destinationDataPath).filePath("id")))
        return failure(QString("Unable to copy %1").arg(sourceIdPath));

    // A library left at 10.7.0 still keeps its comics in `to_remove`. The copy keeps the name
    // its rows use and the upgrade of the copy moves the folder, so nothing has to be renamed
    // here twice.
    const auto trashFolderName = QDir(QDir(sourceDataPath).filePath(QStringLiteral("trash"))).exists()
            ? QStringLiteral("trash")
            : QStringLiteral("to_remove");
    const auto sourceTrashPath = QDir(sourceDataPath).filePath(trashFolderName);
    if (QDir(sourceTrashPath).exists()) {
        if (!copyDirectoryContents(sourceTrashPath, QDir(destinationDataPath).filePath(trashFolderName), error))
            return failure(error ? *error : QString());
        if (!rewriteTrashComicPaths(QDir(destinationDataPath).filePath("library.ydb"), error))
            return failure(error ? *error : QString());
    }

    // `backups` is deliberately left out: the copy creates its own on its first upgrade.
    QLOG_INFO() << "Library copied into" << destinationDataPath;
    return true;
}

DatabaseRestoreResult DataBaseManagement::restoreLibrary(const QString &libraryPath, const QString &backupPath, bool allowInvalidCurrent, bool removeStaleLock)
{
    return restoreLibraryImpl(libraryPath, backupPath, allowInvalidCurrent, removeStaleLock, false);
}

DatabaseRestoreResult DataBaseManagement::restoreLibraryImpl(const QString &libraryPath, const QString &backupPath, bool allowInvalidCurrent, bool removeStaleLock, bool maintenanceLockHeld)
{
    DatabaseRestoreResult result;
    QString selectedVersion;
    if (!validateDatabase(backupPath, &result.error, &selectedVersion)) {
        result.status = DatabaseRestoreStatus::InvalidBackup;
        return result;
    }
    if (compareVersions(selectedVersion, DB_VERSION) > 0) {
        result.status = DatabaseRestoreStatus::NewerBackup;
        result.error = QString("The backup database version %1 is newer than supported version %2").arg(selectedVersion, DB_VERSION);
        return result;
    }

    if (!QDir(libraryPath).exists()) {
        result.status = DatabaseRestoreStatus::Failed;
        result.error = QString("Library folder does not exist: %1").arg(libraryPath);
        return result;
    }
    if (!QDir().mkpath(LibraryPaths::libraryDataPath(libraryPath))) {
        result.status = DatabaseRestoreStatus::Failed;
        result.error = QString("Unable to create library metadata folder: %1").arg(LibraryPaths::libraryDataPath(libraryPath));
        return result;
    }

    std::unique_ptr<LibraryMaintenanceLock> lock;
    if (!maintenanceLockHeld) {
        lock = std::make_unique<LibraryMaintenanceLock>(libraryPath);
        if (!lock->tryLock(removeStaleLock)) {
            result.status = lock->error() == QLockFile::LockFailedError ? DatabaseRestoreStatus::LockFailed : DatabaseRestoreStatus::Failed;
            result.error = lock->errorString();
            result.lockHolderInfo = lock->holderInfo();
            result.lockHolderIsRunningLocally = lock->holderIsRunning();
            return result;
        }
    }

    if (!recoverInterruptedRestore(libraryPath, &result.error, true)) {
        result.status = DatabaseRestoreStatus::Failed;
        return result;
    }

    const auto databasePath = LibraryPaths::libraryDatabasePath(libraryPath);
    const auto stagedPath = stagedDatabasePath(databasePath);
    const auto rollbackPath = rollbackDatabasePath(databasePath);
    const auto markerPath = restoreMarkerPath(databasePath);
    const bool hadOriginal = QFile::exists(databasePath);

    QString currentVersion;
    const bool currentValid = hadOriginal && validateDatabase(databasePath, nullptr, &currentVersion);
    if (hadOriginal && !currentValid && !allowInvalidCurrent) {
        result.status = DatabaseRestoreStatus::InvalidCurrentDatabase;
        result.error = "The current library database is invalid; confirmation is required before replacing it";
        return result;
    }

    if (currentValid && !backupLibrary(libraryPath, DatabaseBackupReason::BeforeRestore, &result.error, { }, backupPath)) {
        result.status = DatabaseRestoreStatus::Failed;
        return result;
    }

    removeDatabaseUnit(stagedPath);
    removeDatabaseUnit(rollbackPath);
    QFile::remove(markerPath);
    if (!QFile::copy(backupPath, stagedPath)) {
        result.status = DatabaseRestoreStatus::Failed;
        result.error = QString("Unable to stage backup: %1").arg(backupPath);
        return result;
    }

    QString stagedVersion;
    if (!validateDatabase(stagedPath, &result.error, &stagedVersion)) {
        removeDatabaseUnit(stagedPath);
        result.status = DatabaseRestoreStatus::InvalidBackup;
        return result;
    }
    if (compareVersions(stagedVersion, DB_VERSION) > 0) {
        removeDatabaseUnit(stagedPath);
        result.status = DatabaseRestoreStatus::NewerBackup;
        result.error = QString("The staged database version %1 is newer than supported version %2").arg(stagedVersion, DB_VERSION);
        return result;
    }

    if (!writeRestoreMarker(markerPath, hadOriginal, "prepared", &result.error)) {
        removeDatabaseUnit(stagedPath);
        result.status = DatabaseRestoreStatus::Failed;
        return result;
    }

    auto rollBack = [&]() {
        if (!removeDatabaseUnit(databasePath))
            return false;
        if (hadOriginal && !moveDatabaseUnit(rollbackPath, databasePath, &result.error))
            return false;
        if (!removeDatabaseUnit(stagedPath) || !removeDatabaseUnit(rollbackPath)) {
            result.error = "The original database was restored, but restore cleanup failed";
            return false;
        }
        if (!QFile::remove(markerPath)) {
            result.error = "The original database was restored, but the restore marker could not be removed";
            return false;
        }
        return true;
    };

    if (hadOriginal && !moveDatabaseUnit(databasePath, rollbackPath, &result.error)) {
        removeDatabaseUnit(stagedPath);
        QFile::remove(markerPath);
        result.status = DatabaseRestoreStatus::Failed;
        return result;
    }
    if (!writeRestoreMarker(markerPath, hadOriginal, "original-moved", &result.error)) {
        result.status = rollBack() ? DatabaseRestoreStatus::Failed : DatabaseRestoreStatus::RollbackFailed;
        return result;
    }
    if (!moveDatabaseUnit(stagedPath, databasePath, &result.error)) {
        result.status = rollBack() ? DatabaseRestoreStatus::Failed : DatabaseRestoreStatus::RollbackFailed;
        return result;
    }
    if (!writeRestoreMarker(markerPath, hadOriginal, "installed", &result.error)) {
        result.status = rollBack() ? DatabaseRestoreStatus::Failed : DatabaseRestoreStatus::RollbackFailed;
        return result;
    }

    if (compareVersions(stagedVersion, DB_VERSION) < 0) {
        if (!updateToCurrentVersion(libraryPath, true)) {
            result.error = "Unable to upgrade the restored database";
            result.status = rollBack() ? DatabaseRestoreStatus::Failed : DatabaseRestoreStatus::RollbackFailed;
            return result;
        }
        result.upgraded = true;
        result.restoredVersion = DB_VERSION;
    } else {
        result.restoredVersion = stagedVersion;
    }

    QFile::remove(markerPath);
    removeDatabaseUnit(rollbackPath);
    removeDatabaseUnit(stagedPath);
    result.status = DatabaseRestoreStatus::Success;
    return result;
}

bool DataBaseManagement::recoverInterruptedRestore(const QString &libraryPath, QString *error, bool maintenanceLockHeld, QLockFile::LockError *lockError)
{
    if (lockError)
        *lockError = QLockFile::NoError;
    const auto databasePath = LibraryPaths::libraryDatabasePath(libraryPath);
    const auto stagedPath = stagedDatabasePath(databasePath);
    const auto rollbackPath = rollbackDatabasePath(databasePath);
    const auto markerPath = restoreMarkerPath(databasePath);
    if (!QFile::exists(markerPath) && !QFile::exists(stagedPath) && !QFile::exists(rollbackPath))
        return true;

    std::unique_ptr<LibraryMaintenanceLock> lock;
    if (!maintenanceLockHeld) {
        lock = std::make_unique<LibraryMaintenanceLock>(libraryPath);
        if (!lock->tryLock()) {
            if (lockError)
                *lockError = lock->error();
            if (error)
                *error = lock->errorString();
            return false;
        }
    }

    if (!QFile::exists(markerPath)) {
        removeDatabaseUnit(stagedPath);
        if (QFile::exists(databasePath))
            removeDatabaseUnit(rollbackPath);
        else if (QFile::exists(rollbackPath) && !moveDatabaseUnit(rollbackPath, databasePath, error))
            return false;
        return true;
    }

    const bool hadOriginal = markerHadOriginal(markerPath);
    if (QFile::exists(rollbackPath)) {
        if (!removeDatabaseUnit(databasePath) || !moveDatabaseUnit(rollbackPath, databasePath, error))
            return false;
    } else if (!hadOriginal) {
        if (!QFile::exists(databasePath)) {
            removeDatabaseUnit(stagedPath);
            QFile::remove(markerPath);
            if (error)
                *error = "Interrupted restore did not install a database; retry the restore";
            return false;
        }
        QString ignoredVersion;
        if (!validateDatabase(databasePath, error, &ignoredVersion)) {
            removeDatabaseUnit(stagedPath);
            removeDatabaseUnit(rollbackPath);
            QFile::remove(markerPath);
            if (error)
                error->clear();
            return true;
        }
    } else if (hadOriginal && !QFile::exists(databasePath)) {
        removeDatabaseUnit(stagedPath);
        QFile::remove(markerPath);
        if (error)
            error->clear();
        return true;
    }

    removeDatabaseUnit(stagedPath);
    removeDatabaseUnit(rollbackPath);
    QFile::remove(markerPath);
    return true;
}

bool DataBaseManagement::prepareForRecreation(const QString &libraryPath, QString *error, bool maintenanceLockHeld)
{
    std::unique_ptr<LibraryMaintenanceLock> lock;
    if (!maintenanceLockHeld) {
        lock = std::make_unique<LibraryMaintenanceLock>(libraryPath);
        if (!lock->tryLock()) {
            if (error)
                *error = lock->errorString();
            return false;
        }
    }
    if (!recoverInterruptedRestore(libraryPath, error, true))
        return false;

    const auto databasePath = LibraryPaths::libraryDatabasePath(libraryPath);
    bool success = removeDatabaseUnit(databasePath);
    success = removeDatabaseUnit(stagedDatabasePath(databasePath)) && success;
    success = removeDatabaseUnit(rollbackDatabasePath(databasePath)) && success;
    success = removeDatabaseUnit(salvageDatabasePath(databasePath)) && success;
    success = (!QFile::exists(restoreMarkerPath(databasePath)) || QFile::remove(restoreMarkerPath(databasePath))) && success;

    QDir covers(LibraryPaths::libraryCoversFolderPath(libraryPath));
    success = (!covers.exists() || covers.removeRecursively()) && success;
    const auto idPath = LibraryPaths::idPath(libraryPath);
    success = (!QFile::exists(idPath) || QFile::remove(idPath)) && success;
    if (!success && error)
        *error = QString("Unable to prepare library metadata for recreation: %1").arg(LibraryPaths::libraryDataPath(libraryPath));
    return success;
}

QFileInfoList DataBaseManagement::libraryBackups(const QString &libraryPath)
{
    return QDir(QDir(LibraryPaths::libraryDataPath(libraryPath)).filePath("backups"))
            .entryInfoList({ "library-*.ydb" }, QDir::Files, QDir::Name | QDir::Reversed);
}

bool DataBaseManagement::isLibraryDatabaseValid(const QString &libraryPath)
{
    return validateDatabase(LibraryPaths::libraryDatabasePath(libraryPath), nullptr);
}

DatabaseSalvageResult DataBaseManagement::salvageLibrary(const QString &libraryPath, bool removeStaleLock)
{
    DatabaseSalvageResult result;
    LibraryMaintenanceLock lock(libraryPath);
    if (!lock.tryLock(removeStaleLock)) {
        result.status = lock.error() == QLockFile::LockFailedError ? DatabaseSalvageStatus::LockFailed : DatabaseSalvageStatus::Failed;
        result.error = lock.errorString();
        result.lockHolderInfo = lock.holderInfo();
        result.lockHolderIsRunningLocally = lock.holderIsRunning();
        return result;
    }
    if (!recoverInterruptedRestore(libraryPath, &result.error, true))
        return result;
    const auto databasePath = LibraryPaths::libraryDatabasePath(libraryPath);
    if (!QFile::exists(databasePath)) {
        result.error = QString("Library database not found: %1").arg(databasePath);
        return result;
    }
    if (validateDatabase(databasePath, nullptr)) {
        result.status = DatabaseSalvageStatus::AlreadyValid;
        return result;
    }

    const auto salvagePath = salvageDatabasePath(databasePath);
    {
        result.preservedDatabasePath = damagedDatabasePath(libraryPath);
        if (!copyDatabaseUnit(databasePath, result.preservedDatabasePath, &result.error)) {
            result.preservedDatabasePath.clear();
            return result;
        }

        // index corruption can be repaired in place without losing anything
        QString connectionName;
        {
            auto db = loadDatabaseFromFile(databasePath);
            connectionName = db.connectionName();
            if (db.isOpen()) {
                QSqlQuery reindex(db);
                if (!reindex.exec("REINDEX")) {
                    QLOG_INFO() << "REINDEX did not complete during salvage:" << reindex.lastError().text();
                }
            }
        }
        if (!connectionName.isEmpty())
            QSqlDatabase::removeDatabase(connectionName);

        if (validateDatabase(databasePath, nullptr)) {
            QLOG_INFO() << "Library database salvaged with REINDEX" << databasePath;
            result.status = DatabaseSalvageStatus::Reindexed;
            return result;
        }

        // rebuild the reachable logical content into a fresh file; this fails if
        // table pages themselves are unreadable, in which case only restoring a
        // backup or recreating the library can help
        QFile::remove(salvagePath);
        QString rebuildError;
        if (!vacuumDatabaseInto(databasePath, salvagePath, &rebuildError) || !validateDatabase(salvagePath, &rebuildError)) {
            QFile::remove(salvagePath);
            result.error = QString("The library database could not be repaired: %1").arg(rebuildError);
            QLOG_ERROR() << "Library database salvage failed" << databasePath << rebuildError;
            return result;
        }
    }

    // the rebuilt database is installed through the restore machinery to get its
    // staging, rollback, and crash-recovery guarantees. Keep the same lock:
    // another update must not enter between rebuilding and installing it.
    const auto restoreResult = restoreLibraryImpl(libraryPath, salvagePath, true, false, true);
    QFile::remove(salvagePath);
    if (!restoreResult.success()) {
        result.error = restoreResult.error;
        return result;
    }
    QLOG_INFO() << "Library database salvaged by rebuilding it" << databasePath;
    result.status = DatabaseSalvageStatus::Rebuilt;
    return result;
}

DatabaseAccess DataBaseManagement::getDatabaseAccess(const QString &libraryPath)
{
    DatabaseAccess access = { false, false, false, false };

    auto libraryDataPath = LibraryPaths::libraryDataPath(libraryPath);
    auto libraryDatabasePath = LibraryPaths::libraryDatabasePath(libraryPath);

    QFile libraryDatabase(libraryDatabasePath);
    if (!libraryDatabase.exists()) {
        return access;
    }

    access.libraryExists = true;

    QDir libraryData(libraryDataPath);
    QFile testFile(libraryData.filePath("test"));
    if (testFile.open(QIODevice::WriteOnly)) {
        access.canWriteToFolder = true;
        testFile.close();
        testFile.remove();
    }

    QString connectionName = "test";
    {
        QSqlDatabase db = DataBaseManagement::loadDatabaseFromFile(libraryDatabasePath);

        QSqlQuery versionQuery(db);
        bool read = versionQuery.exec("SELECT version FROM db_info");

        read = read && versionQuery.next();
        read = read && !versionQuery.record().value(0).toString().isEmpty();

        access.canRead = read;

        QSqlQuery writeQuery(db);
        bool write = db.transaction();
        write = write && writeQuery.exec("CREATE TABLE test_write (id INTEGER);");
        write = write && db.rollback();

        access.canWrite = write;
    }
    QSqlDatabase::removeDatabase(connectionName);

    return access;
}

// COMICS_INFO_EXPORTER
ComicsInfoExporter::ComicsInfoExporter()
    : QThread()
{
}

void ComicsInfoExporter::exportComicsInfo(QSqlDatabase &source, QSqlDatabase &dest)
{
    Q_UNUSED(source)
    Q_UNUSED(dest)
    // TODO check this method
}

void ComicsInfoExporter::run()
{
}

// COMICS_INFO_IMPORTER
ComicsInfoImporter::ComicsInfoImporter()
    : QThread()
{
}

void ComicsInfoImporter::importComicsInfo(QSqlDatabase &source, QSqlDatabase &dest)
{
    Q_UNUSED(source)
    Q_UNUSED(dest)
    // TODO check this method
}

void ComicsInfoImporter::run()
{
}

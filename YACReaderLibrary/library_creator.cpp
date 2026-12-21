#include "library_creator.h"

#include "QsLog.h"
#include "comic.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "initial_comic_info_extractor.h"
#include "library_comic_match.h"
#include "library_item_types.h"
#include "overloaded.h"
#include "pdf_comic.h"
#include "qnaturalsorting.h"
#include "xml_info_parser.h"
#include "yacreader_global.h"

#include <QCoreApplication>
#include <QDebug>
#include <QLibrary>
#include <QMutex>
#include <QScopeGuard>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

#include <algorithm>
#include <utility>
#include <variant>

using namespace std;
using namespace YACReader;

namespace {

int updateNameCompare(const QString &left, const QString &right)
{
    int comparison = naturalCompare(left, right, Qt::CaseInsensitive);
    if (comparison == 0) {
        comparison = naturalCompare(left, right, Qt::CaseSensitive);
    }
    if (comparison == 0) {
        comparison = QString::localeAwareCompare(left, right);
    }
    return comparison;
}

bool updateNameLessThan(const QString &left, const QString &right)
{
    return updateNameCompare(left, right) < 0;
}

bool updateNameLessThanFileInfo(const QFileInfo &left, const QFileInfo &right)
{
    return updateNameLessThan(left.fileName(), right.fileName());
}

}

Folder rootFolder(QSqlDatabase &db)
{
    QSqlQuery selectQuery(db);
    selectQuery.prepare("SELECT * FROM folder WHERE id = 1");
    selectQuery.exec();

    Folder root;
    root.id = FolderId(1);
    root.parentId = FolderId(1);
    root.name = "root";
    root.path = "/";

    if (!selectQuery.next()) {

        root.type = YACReader::FileType::Comic;
        return root;
    }

    root.type = selectQuery.value("type").value<YACReader::FileType>();

    return root;
}

Folder newFolder(const QString &name, const QString &path)
{
    Folder folder;
    folder.name = name;
    folder.path = path;
    return folder;
}

//--------------------------------------------------------------------------------
LibraryCreator::LibraryCreator(QSettings *settings)
    : creation(false), partialUpdate(false), settings(settings)
{
    _nameFilter = Comic::comicExtensions;
}

void LibraryCreator::createLibrary(const QString &source, const QString &target)
{
    stopRunning = false;
    canceled = false;
    creation = true;
    partialUpdate = false;
    folderUpdateRefused = false;
    emptySource = false;
    purgeMetadataOnEmpty = false;
    checkModifiedDatesOnUpdate = settings->value(COMPARE_MODIFIED_DATE_ON_LIBRARY_UPDATES, false).toBool();
    processLibrary(source, target);
}

void LibraryCreator::updateLibrary(const QString &source, const QString &target)
{
    stopRunning = false;
    canceled = false;
    creation = false;
    checkModifiedDatesOnUpdate = settings->value(COMPARE_MODIFIED_DATE_ON_LIBRARY_UPDATES, false).toBool();
    partialUpdate = false;
    folderUpdateRefused = false;
    emptySource = false;
    purgeMetadataOnEmpty = false;
    _source = source;
    _target = target;
    _mode = UPDATER;
}

void LibraryCreator::emptyLibrary(const QString &source, const QString &target, bool purgeMetadata)
{
    // The ordinary update path with two answers changed: the empty root is
    // accepted, and the entries of the lists that point at the removed comics
    // are deleted (the scan itself never touches them).
    updateLibrary(source, target);
    emptySource = true;
    purgeMetadataOnEmpty = purgeMetadata;
}

bool LibraryCreator::updateFolder(const QString &source, const QString &target, qulonglong folderId,
                                  const CopyInheritance &inherit)
{
    stopRunning = false;
    canceled = false;
    creation = false;
    checkModifiedDatesOnUpdate = settings->value(COMPARE_MODIFIED_DATE_ON_LIBRARY_UPDATES, false).toBool();
    partialUpdate = true;
    folderUpdateRefused = false;
    emptySource = false;
    purgeMetadataOnEmpty = false;
    _inherit = inherit;
    _folderDestinationId = folderId;

    // The folder is resolved by id inside this library, not by a path string the caller built:
    // a folder id is only unique in its own library, and a page that has no folder at all (the
    // all-items list) must not turn the update into one of the whole library, or of the
    // working directory. Only the id is checked here; the chain is built in the worker thread
    // by prepareFolderUpdate(), after the maintenance lock is taken.
    QString failure;
    bool known = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(target);
        connectionName = db.connectionName();

        if (!db.isValid() || !db.isOpen()) {
            failure = QStringLiteral("The library database is missing: %1. Restore a backup or recreate the library before updating.").arg(target);
        } else if (const auto destination = DBHelper::loadFolder(folderId, db);
                   !destination || destination->id.value() == 0) {
            failure = QStringLiteral("The folder %1 does not belong to the library: %2").arg(folderId).arg(source);
        } else {
            known = true;
        }
        db.close();
    }
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);

    if (!known) {
        QLOG_ERROR() << failure;
        folderUpdateRefused = true;
        emit failedOpeningDB(failure);
        return false;
    }

    processLibrary(source, target);
    return true;
}

bool LibraryCreator::prepareFolderUpdate()
{
    _currentPathFolders.clear();

    // The folder is resolved by id inside this library, not by a path string the caller built:
    // a folder id is only unique in its own library, and a page that has no folder at all (the
    // all-items list) must not turn the update into one of the whole library, or of the
    // working directory.
    QString failure;
    bool resolved = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(_target);
        connectionName = db.connectionName();

        if (!db.isValid() || !db.isOpen()) {
            failure = QStringLiteral("Unable to find database at: %1").arg(_target);
        } else if (const auto destination = DBHelper::loadFolder(_folderDestinationId, db);
                   !destination || destination->id.value() == 0) {
            failure = QStringLiteral("The folder %1 does not belong to the library: %2").arg(_folderDestinationId).arg(_source);
        } else {
            // The chain root -> folder, in the order the scan walks it. The names give the
            // folder its place on disk, which is where the scan starts.
            QList<Folder> chain;
            QSet<qulonglong> visited;
            auto folder = *destination;
            bool broken = false;
            while (true) {
                if (visited.contains(folder.id.value())) {
                    broken = true;
                    break;
                }
                visited.insert(folder.id.value());
                chain.prepend(folder);
                if (folder.id.value() == 1) // the root is its own parent
                    break;
                const auto parent = DBHelper::loadFolder(folder.parentId.value(), db);
                if (!parent || parent->id.value() == 0) {
                    broken = true;
                    break;
                }
                folder = *parent;
            }

            if (broken) {
                failure = QStringLiteral("The folder %1 has no path to the root of the library: %2").arg(_folderDestinationId).arg(_source);
            } else {
                QStringList names;
                for (const auto &entry : std::as_const(chain)) {
                    _currentPathFolders.append({ entry, true });
                    if (entry.id.value() != 1)
                        names.append(entry.name);
                }
                const auto relativePath = names.isEmpty() ? QStringLiteral("/") : QStringLiteral("/") + names.join('/');
                _sourceFolder = QDir::cleanPath(_source + relativePath);
                resolved = true;
                QLOG_DEBUG() << "Folder to update : " << _folderDestinationId << relativePath;
            }
        }
        db.close();
    }
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);

    if (!resolved) {
        QLOG_ERROR() << failure;
        emit failedOpeningDB(failure);
        return false;
    }

    return true;
}

void LibraryCreator::processLibrary(const QString &source, const QString &target)
{
    _source = source;
    _target = target;
    _mode = creation ? CREATOR : UPDATER;
}

//
void LibraryCreator::run()
{
    lastMaintenanceFailure = { };
    _currentCanonicalPaths.clear();
    // updateFolder() already refused this request and told its caller why.
    if (folderUpdateRefused)
        return;
    if (creation) {
        if (!QDir().mkpath(_target)) {
            emit failedCreatingDB(tr("Unable to create the library data folder: %1. Check folder access and available disk space.").arg(_target));
            return;
        }
    } else {
        if (!QDir(_target).exists()) {
            emit failedOpeningDB(tr("The library data folder is missing: %1. Restore it or recreate the library before updating.").arg(_target));
            return;
        }
        // An interrupted restore can legitimately leave the database absent.
        // Recovery must run under the maintenance lock before checking it.
    }
#if !defined use_unarr && !defined use_libarchive
    auto sevenzLib = YACReader::load7zLibrary();

    if (!sevenzLib->load()) {
        QLOG_ERROR() << "Loading 7z.dll : " + sevenzLib->errorString() << Qt::endl;
        QCoreApplication::exit(YACReader::SevenZNotFound);
        exit();
    }
    sevenzLib->deleteLater();
#endif
    LibraryMaintenanceLock maintenanceLock(_source);
    if (!maintenanceLock.tryLock()) {
        lastMaintenanceFailure = maintenanceLock.failure();
        const auto error = maintenanceLock.errorString();
        QLOG_ERROR() << error;
        if (creation)
            emit failedCreatingDB(error);
        else
            emit failedOpeningDB(error);
        return;
    }
    _databaseConnection.clear();
    const auto removeConnection = qScopeGuard([this] {
        if (!_databaseConnection.isEmpty())
            QSqlDatabase::removeDatabase(_databaseConnection);
    });

    QString recoveryError;
    if (!DataBaseManagement::recoverInterruptedRestore(_source, &recoveryError, true)) {
        QLOG_ERROR() << recoveryError;
        if (creation)
            emit failedCreatingDB(recoveryError);
        else
            emit failedOpeningDB(recoveryError);
        return;
    }
    // Recovery (or the previous owner) may have installed a database since
    // this request was prepared. Decide only while holding the lock, on every
    // run, so retrying creation never recreates a recovered valid library.
    _mode = creation && DataBaseManagement::checkValidDB(LibraryPaths::libraryDatabasePath(_source)).isEmpty() ? CREATOR : UPDATER;
    if (_mode == UPDATER) {
        if (!QFile::exists(LibraryPaths::libraryDatabasePath(_source))) {
            emit failedOpeningDB(tr("The library database is missing: %1. Restore a backup or recreate the library before updating.").arg(LibraryPaths::libraryDatabasePath(_source)));
            return;
        }
        if (partialUpdate && !prepareFolderUpdate())
            return;
        // A root that holds nothing but its own metadata folder is not a library whose
        // comics were deleted: it is a library whose files are away for a moment (an
        // unplugged drive, an unmounted share, a folder being moved). The scan would take
        // every row it cannot see with it, so it refuses and leaves the database alone.
        // A creation is asked for on purpose, and retrying one after a recovery may run
        // in update mode with a recovered database: an empty source there means an empty
        // library, not a lost one. emptyLibrary() is the reader's explicit answer to the
        // same question, so it is the one update that may run on an empty root.
        if (!creation && !emptySource && !YACReader::LibraryPaths::libraryRootHasContent(_source)) {
            emit failedOpeningDB(tr("The library folder is empty: %1. Nothing was changed. Restore the library files (an external drive or network location may be disconnected) and try again.").arg(_source));
            return;
        }
    }

    if (_mode == CREATOR) {
        QLOG_INFO() << "Starting to create new library ( " << _source << "," << _target << ")";
        QString cleanupError;
        if (!DataBaseManagement::prepareForRecreation(_source, &cleanupError, true)) {
            QLOG_ERROR() << cleanupError;
            emit failedCreatingDB(cleanupError);
            return;
        }
        _currentPathFolders.clear();
        // se crean los directorios .yacreaderunilibrary y .yacreaderunilibrary/covers
        QDir dir;
        dir.mkpath(LibraryPaths::libraryCoversPathFromLibraryDataPath(_target));

        // se crea la base de datos .yacreaderunilibrary/library.ydb
        bool committed = false;
        QString commitError;
        {
            auto _database = DataBaseManagement::createDatabase("library", _target); //
            _databaseConnection = _database.connectionName();
            if (!_database.isOpen()) {
                QLOG_ERROR() << "Unable to create data base" << _database.lastError().databaseText() + "-" + _database.lastError().driverText();
                emit failedCreatingDB(_database.lastError().databaseText() + "-" + _database.lastError().driverText());
                creation = false;
                return;
            }

            _currentPathFolders.append({ rootFolder(_database), true });

            /*QSqlQuery pragma("PRAGMA foreign_keys = ON",_database);*/
            if (!_database.transaction()) {
                emit failedCreatingDB(tr("Unable to start a library database transaction: %1").arg(_database.lastError().text()));
                return;
            }
            // se crea la librería
            create(QDir(_source));

            DBHelper::updateChildrenInfo(_database);

            if (!canceled)
                committed = _database.commit();
            if (!committed) {
                commitError = _database.lastError().text();
                _database.rollback();
            }
            _database.close();
        }
        if (!committed) {
            if (!canceled)
                emit failedCreatingDB(tr("Unable to commit the library database: %1").arg(commitError));
            return;
        }
        emit created();
        QLOG_INFO() << "Create library END";
    } else {
        QLOG_INFO() << "Starting to update folder" << _sourceFolder << "in library ( " << _source << "," << _target << ")";
        QString backupError;
        if (!DataBaseManagement::backupLibrary(_source, DatabaseBackupReason::AutoUpdate, &backupError)) {
            const auto error = QString("Unable to back up library database: %1").arg(backupError);
            QLOG_ERROR() << error;
            emit failedOpeningDB(error);
            return;
        }
        bool committed = false;
        {
            auto _database = DataBaseManagement::loadDatabase(_target);

            if (!_database.isValid()) {
                QString error = "Unable to find database at: " + _target;
                QLOG_ERROR() << error;
                emit failedOpeningDB(error);
                return;
            }

            _databaseConnection = _database.connectionName();

            //_database.setDatabaseName(_target+"/library.ydb");
            if (!_database.open()) {
                QLOG_ERROR() << "Unable to open database" << _database.lastError().databaseText() + "-" + _database.lastError().driverText();
                emit failedOpeningDB(_database.lastError().databaseText() + "-" + _database.lastError().driverText());
                creation = false;
                return;
            }

            if (!partialUpdate) {
                _currentPathFolders.clear();
                _currentPathFolders.append({ rootFolder(_database), true });
                QLOG_DEBUG() << "update whole library";
            }

            QSqlQuery pragma("PRAGMA foreign_keys = ON", _database);
            pragma.exec();
            if (!_database.transaction()) {
                emit failedOpeningDB(tr("Unable to start a library database transaction: %1").arg(_database.lastError().text()));
                return;
            }
            missingComicMatchFiles = { };
            missingComicMatcher = { };

            if (partialUpdate) {
                const auto source = QDir::cleanPath(_source);
                auto folder = QDir::cleanPath(_sourceFolder);
                while (folder.startsWith(source + "/")) {
                    folder = folder.left(folder.lastIndexOf('/'));
                    enterFolder(QDir(folder));
                }
                update(QDir(_sourceFolder));
            } else {
                update(QDir(_source));
            }

            // The reader asked for the library to be emptied: the entries that point
            // at the comics the scan just removed go with them. A normal scan never
            // reaches this, so a list keeps the entry of a file deleted on purpose.
            if (emptySource && !canceled)
                DBHelper::removeListEntriesOfRemovedComics(_database);

            QStringList unusedCoverHashes;
            QStringList unusedPlaceholderCoverKeys;
            if (!canceled) {
                if (partialUpdate) {
                    auto folder = DBHelper::updateChildrenInfo(_folderDestinationId, _database);
                    DBHelper::propagateFolderUpdatesToParent(folder, _database);
                } else {
                    DBHelper::updateChildrenInfo(_database);
                    // Without the metadata the comic info is kept on purpose: it is
                    // what the files find when they come back, covers included.
                    if (!emptySource || purgeMetadataOnEmpty)
                        unusedCoverHashes = cleanup(_database);
                }
                // removed folders took their placements with them
                unusedPlaceholderCoverKeys = DBHelper::removeUnusedPlaceholders(_database).value_or(QStringList());
            }

            committed = !canceled && _database.commit();
            if (!committed) {
                const auto error = _database.lastError().text();
                _database.rollback();
                if (!canceled)
                    emit failedOpeningDB(tr("Unable to commit the library database: %1").arg(error));
            }
            if (committed) {
                for (const auto &hash : std::as_const(unusedCoverHashes)) {
                    QFile::remove(LibraryPaths::coverPathFromLibraryDataPath(_target, hash));
                }
                DBHelper::removePlaceholderCovers(_target, unusedPlaceholderCoverKeys);
            }
            finishComicMatchFiles(_target, missingComicMatchFiles, committed);
            _database.close();
        }

        if (!committed)
            return;

        // si estabamos en modo creación, se está añadiendo una librería que ya existía y se ha actualizado antes de añadirse.
        if (!partialUpdate) {
            if (!creation) {
                emit updated();
            } else {
                emit created();
            }
        }
        QLOG_INFO() << "Update library END";
    }

    if (partialUpdate) {
        emit updatedCurrentFolder(_folderDestinationId);
    }

    creation = false;
}

void LibraryCreator::stop()
{
    stopRunning = true;
}

void LibraryCreator::cancel()
{
    canceled = true;
    stopRunning = true;
}

QStringList LibraryCreator::cleanup(QSqlDatabase &db)
{
    // Every unused comic info goes, even when there is no cover folder: a library
    // without covers still has rows to purge. Removing a missing cover is a no-op.
    return DBHelper::removeUnusedComicInfo(db);
}

// retorna el id del ultimo de los folders
qulonglong LibraryCreator::insertFolders()
{
    auto _database = QSqlDatabase::database(_databaseConnection);
    QList<ScanFolder>::iterator i;
    int currentId = 0;
    Folder currentParent;
    for (i = _currentPathFolders.begin(); i != _currentPathFolders.end(); ++i) {
        if (!i->inDatabase) {
            i->folder.parentId = FolderId(currentId);
            i->folder.type = currentParent.type;
            currentId = DBHelper::insert(&i->folder, _database); // insertFolder(currentId,*i);
            i->folder.id = FolderId(currentId);
            i->inDatabase = true;
        } else {
            currentId = i->folder.id.value();
        }

        currentParent = i->folder;
    }
    return currentId;
}

bool LibraryCreator::enterFolder(const QDir &dir)
{
    // QDir::canonicalPath does not resolve a junction on Windows
    std::error_code error;
    auto canonicalPath = std::filesystem::canonical(dir.filesystemAbsolutePath(), error);
    if (error) {
        QLOG_WARN() << "Unable to resolve the links of" << dir.absolutePath() << ":" << QString::fromStdString(error.message());
        canonicalPath = dir.filesystemAbsolutePath();
    }
    if (std::find(_currentCanonicalPaths.begin(), _currentCanonicalPaths.end(), canonicalPath) != _currentCanonicalPaths.end()) {
        QLOG_WARN() << "Skipping a folder inside a loop of links:" << dir.absolutePath();
        return false;
    }
    _currentCanonicalPaths.push_back(canonicalPath);
    return true;
}

void LibraryCreator::create(QDir dir)
{
    if (!enterFolder(dir))
        return;
    const auto leaveFolder = qScopeGuard([this] { _currentCanonicalPaths.pop_back(); });

    dir.setNameFilters(_nameFilter);
    dir.setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
    QFileInfoList list = dir.entryInfoList();
    for (int i = 0; i < list.size(); ++i) {
        if (stopRunning)
            return;
        QFileInfo fileInfo = list.at(i);
#ifdef Q_OS_MACOS
        QStringList src = _source.split("/");
        QString filePath = fileInfo.absoluteFilePath();
        QStringList fp = filePath.split("/");
        for (int i = 0; i < src.count(); i++) {
            fp.removeFirst();
        }
        QString relativePath = "/" + fp.join("/");
#else
        QString relativePath = QDir::cleanPath(fileInfo.absoluteFilePath()).remove(_source);
#endif
        if (fileInfo.isDir()) {
            QLOG_TRACE() << "Parsing folder" << fileInfo.canonicalPath();
            // se añade al path actual el folder, aún no se sabe si habrá que añadirlo a la base de datos
            _currentPathFolders.append({ newFolder(fileInfo.fileName(), relativePath), false });
            create(QDir(fileInfo.absoluteFilePath()));
            // una vez importada la información del folder, se retira del path actual ya que no volverá a ser visitado
            _currentPathFolders.pop_back();
        } else {
            QLOG_TRACE() << "Parsing file" << fileInfo.filePath();
            insertComic(relativePath, fileInfo);
        }
    }
}

bool LibraryCreator::checkCover(const QString &hash)
{
    return QFile::exists(LibraryPaths::coverPathFromLibraryDataPath(_target, hash));
}

QString pseudoHash(const QFileInfo &fileInfo)
{
    QCryptographicHash crypto(QCryptographicHash::Sha1);
    QFile file(fileInfo.absoluteFilePath());
    file.open(QFile::ReadOnly);
    crypto.addData(file.read(524288));
    file.close();
    // hash Sha1 del primer 0.5MB + filesize
    return QString(crypto.result().toHex().constData()) + QString::number(fileInfo.size());
}

bool LibraryCreator::insertComic(const QString &relativePath, const QFileInfo &fileInfo, bool matchMissingComics)
{
    auto _database = QSqlDatabase::database(_databaseConnection);

    QString hash = pseudoHash(fileInfo);

    ComicDB comic = DBHelper::loadComic(fileInfo.fileName(), relativePath, hash, _database);
    int numPages = 0;
    QPair<int, int> originalCoverSize = { 0, 0 };
    bool exists = checkCover(hash);

    auto coverPath = LibraryPaths::coverPathFromLibraryDataPath(_target, hash);
    YACReader::InitialComicInfoExtractor ie(QDir::cleanPath(fileInfo.absoluteFilePath()), coverPath, comic.info.coverPage.toInt(), settings->value(IMPORT_COMIC_INFO_XML_METADATA, false).toBool());

    // A comic_info row without pages describes a file that never produced a comic, so it
    // is no proof that the file is one: check it again instead of taking the shortcut.
    const bool knownComic = comic.info.id != ComicInfoId() && comic.info.numPages.toInt() > 0;

    if (!(knownComic && exists)) {
        ie.extract();
        if (!ie.isFileSupported()) {
            // Not a comic YACReader can show, so it does not belong to the library. It
            // leaves no cover behind either, otherwise the next scan would take that
            // cover as proof that the file had been imported before.
            return false;
        }
        numPages = ie.getNumPages();
        originalCoverSize = ie.getOriginalCoverSize();
        if (numPages > 0) {
            emit comicAdded(relativePath, coverPath);
        }
    }

    if (numPages > 0 || exists) {
        // en este punto sabemos que todos los folders que hay en _currentPath, deberían estar añadidos a la base de datos
        insertFolders();

        bool parsed = YACReader::parseXMLIntoInfo(ie.getXMLInfoRawData(), comic.info);

        comic.info.numPages = numPages;
        if (originalCoverSize.second > 0) {
            comic.info.originalCoverSize = QString("%1x%2").arg(originalCoverSize.first).arg(originalCoverSize.second);
            comic.info.coverSizeRatio = static_cast<float>(originalCoverSize.first) / originalCoverSize.second;
        }

        comic.file.folderId = _currentPathFolders.last().folder.id;
        comic.info.type = QVariant::fromValue(_currentPathFolders.last().folder.type);

        const auto comicId = DBHelper::insert(&comic, _database, parsed);
        if (comicId == 0)
            return false;
        // page-edit: the file the reader registered is the copy it just wrote.
        // The scan holds the connection, so the record is in place before any
        // model reads the folder again.
        if (_inherit.valid() && QDir::cleanPath(QDir::fromNativeSeparators(relativePath)) == _inherit.copyRelativePath) {
            DBHelper::inheritComicMetadata(ComicInfoId(_inherit.sourceComicInfoId), comic.info.id, _inherit.lists, _database);
        }
        if (matchMissingComics) {
            comic.file.id = ComicId(comicId);
            missingComicMatcher.match(comic, _target, _database, missingComicMatchFiles);
        }
        return true;
    }

    return false;
}

ReplaceComicResult classifyReplaceComic(ComicInfoId oldComicInfoId,
                                        std::optional<ComicInfoId> newComicInfoId,
                                        bool newComicInfoExisted)
{
    if (!newComicInfoId) {
        return ReplaceComicResult::NotInserted;
    }

    if (*newComicInfoId == oldComicInfoId) {
        return ReplaceComicResult::SameComicInfo;
    }

    return newComicInfoExisted ? ReplaceComicResult::KnownComicInfo : ReplaceComicResult::NewComicInfo;
}

void LibraryCreator::replaceComic(const QString &relativePath, const QFileInfo &fileInfo, ComicDB *comic)
{
    auto _database = QSqlDatabase::database(_databaseConnection);

    const auto oldComicInfoId = comic->info.id;
    const auto hash = pseudoHash(fileInfo);
    const bool newComicInfoExisted = DBHelper::loadComicInfo(hash, _database).has_value();

    QSqlQuery savepoint(_database);
    if (!savepoint.exec("SAVEPOINT replace_comic")) {
        QLOG_ERROR() << "Unable to replace" << relativePath << ":" << savepoint.lastError().text();
        return;
    }

    DBHelper::removeFromDB(comic, _database);

    std::optional<ComicInfo> newInfo;
    if (insertComic(relativePath, fileInfo)) {
        newInfo = DBHelper::loadComicInfo(hash, _database);
    }

    bool keepChanges = true;
    switch (classifyReplaceComic(oldComicInfoId, newInfo ? std::optional(newInfo->id) : std::nullopt, newComicInfoExisted)) {
    case ReplaceComicResult::NotInserted:
        keepChanges = false;
        break;
    case ReplaceComicResult::SameComicInfo:
        comic->info.added = fileInfo.lastModified().toSecsSinceEpoch();
        keepChanges = DBHelper::updateAdded(&comic->info, _database);
        break;
    case ReplaceComicResult::NewComicInfo:
        keepChanges = copyReplacedComicInfo(comic->info, *newInfo, fileInfo) && DBHelper::moveEntriesToComicInfo(oldComicInfoId, newInfo->id, _database);
        break;
    case ReplaceComicResult::KnownComicInfo:
        keepChanges = DBHelper::moveEntriesToComicInfo(oldComicInfoId, newInfo->id, _database);
        break;
    }

    if (!keepChanges) {
        savepoint.exec("ROLLBACK TO replace_comic");
    }
    savepoint.exec("RELEASE replace_comic");
}

// the new comic_info takes the values of the old one, except what comes from the new file
bool LibraryCreator::copyReplacedComicInfo(const ComicInfo &oldInfo, ComicInfo newInfo, const QFileInfo &fileInfo)
{
    if (newInfo.coverSizeRatio.isNull()) {
        return true;
    }

    auto _database = QSqlDatabase::database(_databaseConnection);

    const auto numPages = newInfo.numPages;
    const auto coverSize = newInfo.originalCoverSize;
    const auto coverRatio = newInfo.coverSizeRatio;
    const auto id = newInfo.id;

    newInfo = oldInfo;

    newInfo.numPages = numPages;
    newInfo.originalCoverSize = coverSize;
    newInfo.coverSizeRatio = coverRatio;
    newInfo.id = id;
    newInfo.coverPage = 1;
    newInfo.added = fileInfo.lastModified().toSecsSinceEpoch();

    return DBHelper::update(&newInfo, _database);
}

void LibraryCreator::update(QDir dirS)
{
    if (stopRunning) {
        return;
    }
    if (!enterFolder(dirS))
        return;
    const auto leaveFolder = qScopeGuard([this] { _currentCanonicalPaths.pop_back(); });

    auto _database = QSqlDatabase::database(_databaseConnection);
    // QLOG_TRACE() << "Updating" << dirS.absolutePath();
    // QLOG_TRACE() << "Getting info from dir" << dirS.absolutePath();
    dirS.setNameFilters(_nameFilter);
    dirS.setFilter(QDir::AllDirs | QDir::NoDotAndDotDot);
    dirS.setSorting(QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    QFileInfoList listSFolders = dirS.entryInfoList();
    dirS.setFilter(QDir::Files | QDir::NoDotAndDotDot);
    dirS.setSorting(QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    QFileInfoList listSFiles = dirS.entryInfoList();

    std::sort(listSFolders.begin(), listSFolders.end(), updateNameLessThanFileInfo);
    std::sort(listSFiles.begin(), listSFiles.end(), updateNameLessThanFileInfo);

    QFileInfoList listS;
    listS.append(listSFolders);
    listS.append(listSFiles);
    // QLOG_DEBUG() << "---------------------------------------------------------";
    // for (const QFileInfo &info : listS)
    //	QLOG_DEBUG() << info.fileName();

    // QLOG_TRACE() << "END Getting info from dir" << dirS.absolutePath();

    // QLOG_TRACE() << "Getting info from DB" << dirS.absolutePath();
    QList<Folder> folders = DBHelper::getFoldersFromParent(_currentPathFolders.last().folder.id.value(), _database);
    QList<ComicDB> comics = DBHelper::getComicsFromParent(_currentPathFolders.last().folder.id.value(), _database);
    // QLOG_TRACE() << "END Getting info from DB" << dirS.absolutePath();

    QList<DiskItem> listD;
    std::sort(folders.begin(), folders.end(), [](const Folder &left, const Folder &right) {
        return updateNameLessThan(left.name, right.name);
    });
    std::sort(comics.begin(), comics.end(), [](const ComicDB &left, const ComicDB &right) {
        return updateNameLessThan(left.file.fileName, right.file.fileName);
    });
    for (const auto &folder : folders)
        listD.append(folder);
    for (const auto &comic : comics)
        listD.append(comic);
    // QLOG_DEBUG() << "---------------------------------------------------------";
    // for (auto *info : listD)
    //	QLOG_DEBUG() << info->name;
    // QLOG_DEBUG() << "---------------------------------------------------------";
    int lenghtS = listS.size();
    int lenghtD = listD.size();
    // QLOG_DEBUG() << "S len" << lenghtS << "D len" << lenghtD;
    // QLOG_DEBUG() << "---------------------------------------------------------";

    bool updated;
    int i, j;
    for (i = 0, j = 0; (i < lenghtS) || (j < lenghtD);) {
        if (stopRunning) {
            return;
        }
        updated = false;
        if (i >= lenghtS) // finished source files/dirs
        {
            // QLOG_WARN() << "finished source files/dirs" << dirS.absolutePath();
            // delete listD //from j
            for (; j < lenghtD; j++) {
                if (stopRunning) {
                    return;
                }
                DBHelper::removeFromDB(listD[j], (_database));
            }
            updated = true;
        }
        if (j >= lenghtD) // finished library files/dirs
        {
            // QLOG_WARN() << "finished library files/dirs" << dirS.absolutePath();
            // create listS //from i
            for (; i < lenghtS; i++) {
                if (stopRunning) {
                    return;
                }
                QFileInfo fileInfoS = listS.at(i);
                if (fileInfoS.isDir()) // create folder
                {
#ifdef Q_OS_MACOS
                    QStringList src = _source.split("/");
                    QString filePath = fileInfoS.absoluteFilePath();
                    QStringList fp = filePath.split("/");
                    for (int i = 0; i < src.count(); i++) {
                        fp.removeFirst();
                    }
                    QString path = "/" + fp.join("/");
#else
                    QString path = QDir::cleanPath(fileInfoS.absoluteFilePath()).remove(_source);
#endif
                    _currentPathFolders.append({ newFolder(fileInfoS.fileName(), path), false }); // folder actual no está en la BD
                    create(QDir(fileInfoS.absoluteFilePath()));
                    _currentPathFolders.pop_back();
                } else // create comic
                {
#ifdef Q_OS_MACOS
                    QStringList src = _source.split("/");
                    QString filePath = fileInfoS.absoluteFilePath();
                    QStringList fp = filePath.split("/");
                    for (int i = 0; i < src.count(); i++) {
                        fp.removeFirst();
                    }
                    QString path = "/" + fp.join("/");
#else

                    QString path = QDir::cleanPath(fileInfoS.absoluteFilePath()).remove(_source);
#endif
                    insertComic(path, fileInfoS, true);
                }
            }
            updated = true;
        }
        if (!updated) {
            QFileInfo fileInfoS = listS.at(i);
            DiskItem &fileInfoD = listD[j];
            QString nameS = QDir::cleanPath(fileInfoS.absoluteFilePath()).remove(QDir::cleanPath(fileInfoS.absolutePath())); // remove source
            QString nameD = "/" + std::visit(overloaded {
                                                     [](const Folder &folder) { return folder.name; },
                                                     [](const ComicDB &comic) { return comic.file.fileName; },
                                             },
                                             fileInfoD);
            const bool isFolderD = std::holds_alternative<Folder>(fileInfoD);

            int comparation = updateNameCompare(nameS, nameD);
            if (fileInfoS.isDir() && isFolderD)
                if (comparation == 0) // same folder, update
                {
                    _currentPathFolders.append({ std::get<Folder>(fileInfoD), true }); // fileInfoD conoce su padre y su id
                    update(QDir(fileInfoS.absoluteFilePath()));
                    _currentPathFolders.pop_back();
                    i++;
                    j++;
                } else if (comparation < 0) // nameS doesn't exist on DB
                {

                    if (!LibraryPaths::isLibraryDataDirectoryName(nameS.section('/', -1))) {
                    // QLOG_WARN() << "dir source < dest" << nameS << nameD;
#ifdef Q_OS_MACOS
                        QStringList src = _source.split("/");
                        QString filePath = fileInfoS.absoluteFilePath();
                        QStringList fp = filePath.split("/");
                        for (int i = 0; i < src.count(); i++) {
                            fp.removeFirst();
                        }
                        QString path = "/" + fp.join("/");
#else
                        QString path = QDir::cleanPath(fileInfoS.absoluteFilePath()).remove(_source);
#endif
                        _currentPathFolders.append({ newFolder(fileInfoS.fileName(), path), false });
                        create(QDir(fileInfoS.absoluteFilePath()));
                        _currentPathFolders.pop_back();
                    }
                    i++;
                } else // nameD no longer available on Source folder...
                {
                    if (!LibraryPaths::isLibraryDataDirectoryName(nameS.section('/', -1))) {
                        // QLOG_WARN() << "dir source > dest" << nameS << nameD;
                        DBHelper::removeFromDB(fileInfoD, _database);
                        j++;
                    } else
                        i++; // skip library directory
                }
            else // one of them(or both) is a file
                if (fileInfoS.isDir()) // this folder doesn't exist on library
                {
                    if (!LibraryPaths::isLibraryDataDirectoryName(nameS.section('/', -1))) // skip the metadata folder of either version
                    {
                        // QLOG_WARN() << "one of them(or both) is a file" << nameS << nameD;
#ifdef Q_OS_MACOS
                        QStringList src = _source.split("/");
                        QString filePath = fileInfoS.absoluteFilePath();
                        QStringList fp = filePath.split("/");
                        for (int i = 0; i < src.count(); i++) {
                            fp.removeFirst();
                        }
                        QString path = "/" + fp.join("/");
#else
                        QString path = QDir::cleanPath(fileInfoS.absoluteFilePath()).remove(_source);
#endif
                        _currentPathFolders.append({ newFolder(fileInfoS.fileName(), path), false });
                        create(QDir(fileInfoS.absoluteFilePath()));
                        _currentPathFolders.pop_back();
                    }
                    i++;
                } else if (isFolderD) // delete this folder from library
                {
                    DBHelper::removeFromDB(fileInfoD, _database);
                    j++;
                } else // both are files  //BUG on windows (no case sensitive)
                {
                    // nameD.remove(nameD.size()-4,4);
                    int comparation = updateNameCompare(nameS, nameD);
                    if (comparation < 0) // create new thumbnail
                    {
#ifdef Q_OS_MACOS
                        QStringList src = _source.split("/");
                        QString filePath = fileInfoS.absoluteFilePath();
                        QStringList fp = filePath.split("/");
                        for (int i = 0; i < src.count(); i++) {
                            fp.removeFirst();
                        }
                        QString path = "/" + fp.join("/");
#else
                        QString path = QDir::cleanPath(fileInfoS.absoluteFilePath()).remove(_source);
#endif
                        insertComic(path, fileInfoS, true);
                        i++;
                    } else {
                        if (comparation > 0) // delete thumbnail
                        {
                            DBHelper::removeFromDB(fileInfoD, _database);
                            j++;
                        } else // file with the same name
                        {
                            if (fileInfoS.isFile() && !isFolderD) {
                                auto comicDB = std::get_if<ComicDB>(&fileInfoD);
                                auto lastModified = fileInfoS.lastModified().toSecsSinceEpoch();
                                auto added = comicDB->info.added.toULongLong();

                                auto sizeHasChanged = comicDB->getFileSize() != fileInfoS.size();
                                auto hasBeenModified = added > 0 && added < lastModified && checkModifiedDatesOnUpdate;

                                if (sizeHasChanged || hasBeenModified) {
#ifdef Q_OS_MACOS
                                    QStringList src = _source.split("/");
                                    QString filePath = fileInfoS.absoluteFilePath();
                                    QStringList fp = filePath.split("/");
                                    for (int i = 0; i < src.count(); i++) {
                                        fp.removeFirst();
                                    }
                                    QString path = "/" + fp.join("/");
#else
                                    QString path = QDir::cleanPath(fileInfoS.absoluteFilePath()).remove(_source);
#endif
                                    replaceComic(path, fileInfoS, comicDB);
                                    QLOG_INFO() << "Repaced" << QDir::cleanPath(fileInfoS.absoluteFilePath()).remove(_source) << " last modified:  " << fileInfoS.lastModified() << " added: " << QDateTime::fromSecsSinceEpoch(added);
                                } else if (added == 0) { // this file was added before `added` existed on the db, `added` will be updated to match the modified date so future modifications can be detected.
                                    if (lastModified > 0) {
                                        comicDB->info.added = lastModified;
                                        DBHelper::updateAdded(&(comicDB->info), _database);
                                    }
                                }
                            }
                            i++;
                            j++;
                        }
                    }
                }
        }
    }
}

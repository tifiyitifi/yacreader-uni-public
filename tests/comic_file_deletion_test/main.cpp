// The reader and the library delete a comic through this service; these are its semantics.

#include "comic_deletion.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "yacreader_global.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>
#include <thread>

class ComicDeletionTest : public QObject
{
    Q_OBJECT

private slots:
    void movesTheComicIntoTheTrash();
    void keepsTheComicWhenTheFileCannotBeMoved();
    void refusesAComicThatIsNotInTheLibrary();
    void recycleBinDoesNotFallBackToAPlainRemove();
    void keepsTheMetadataWhileTheComicWaits();
    void restoresATrashedComic();
    void restoreUsesTheCurrentFolderPath();
    void restoreRecreatesAMissingFolder();
    void renamingAFolderKeepsTheRecordedTrashPath();
    void givesAStoredNameItsOwnPath();
    void refusesANormalDeleteOfATrashedComic();
    void deletingTheRootFolderDoesNotRecurseForever();
    void permanentlyDeletesATrashedComic();
    void refusesATrashPathOutsideTheTrash();
    void refusesATrashPathThroughALink();
    void refusesTheTrashFolderItself();
    void refusesAComicPathOutsideTheLibrary();
    void aTrashedComicKeepsItsFileWhenTheRowCannotBeForgotten();
    void refusesAPermanentDeleteOfAAvailableComic();
    void aDeletionWaitsForTheFolderScanToFinish();
    void aDeletionRefusesWhileAnotherOperationHoldsTheLibraryLock();
    void aTrashBatchTakesTheLibraryLockOnce();
};

namespace {

// A real library on disk: the service resolves the file from the library path and the row
// from its database.
class Library
{
public:
    Library()
    {
        dataPath = YACReader::LibraryPaths::libraryDataPath(root.path());
        QDir().mkpath(dataPath);

        QString connectionName;
        {
            auto db = DataBaseManagement::createDatabase(YACReader::LibraryPaths::libraryDatabasePath(root.path()));
            connectionName = db.connectionName();
            db.close();
        }
        QSqlDatabase::removeDatabase(connectionName);
    }

    QString path() const { return root.path(); }
    QString trashPath() const { return YACReader::LibraryPaths::libraryTrashFolderPath(root.path()); }

    QTemporaryDir root;
    QString dataPath;
};

bool insertComicInfo(const QString &dataPath, qint64 infoId)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();

        QSqlQuery info(db);
        info.prepare("INSERT INTO comic_info (id, hash, title, numPages, currentPage, read, hasBeenOpened) "
                     "VALUES (:id, :hash, 'Title', 20, 3, 0, 1)");
        info.bindValue(":id", infoId);
        info.bindValue(":hash", QString("hash-%1").arg(infoId));
        ok = info.exec();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

bool insertComic(const QString &dataPath, qint64 comicId, qint64 infoId, const QString &relativePath, qint64 folderId = 1)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();

        QSqlQuery comic(db);
        comic.prepare("INSERT INTO comic (id, parentId, comicInfoId, fileName, path) VALUES (:id, :parent, :info, :name, :path)");
        comic.bindValue(":id", comicId);
        comic.bindValue(":parent", folderId);
        comic.bindValue(":info", infoId);
        comic.bindValue(":name", QFileInfo(relativePath).fileName());
        comic.bindValue(":path", relativePath);
        ok = comic.exec();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

bool insertFolder(const QString &dataPath, qint64 folderId, qint64 parentId, const QString &name, const QString &path)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();

        QSqlQuery folder(db);
        folder.prepare("INSERT INTO folder (id, parentId, name, path) VALUES (:id, :parent, :name, :path)");
        folder.bindValue(":id", folderId);
        folder.bindValue(":parent", parentId);
        folder.bindValue(":name", name);
        folder.bindValue(":path", path);
        ok = folder.exec();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

bool removeFolder(const QString &dataPath, qint64 folderId)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();

        QSqlQuery folder(db);
        folder.prepare("DELETE FROM folder WHERE id = :id");
        folder.bindValue(":id", folderId);
        ok = folder.exec();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

int countRows(const QString &dataPath, const QString &table, qint64 id)
{
    int count = -1;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();
        QSqlQuery query(db);
        query.prepare(QString("SELECT COUNT(*) FROM %1 WHERE id = :id").arg(table));
        query.bindValue(":id", id);
        if (query.exec() && query.next())
            count = query.value(0).toInt();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return count;
}

bool execSql(const QString &dataPath, const QString &sql)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();
        QSqlQuery query(db);
        ok = query.exec(sql);
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

QStringList strings(const QString &dataPath, const QString &sql)
{
    QStringList values;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();
        QSqlQuery query(db);
        if (query.exec(sql)) {
            while (query.next())
                values.append(query.value(0).toString());
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return values;
}

QString writeFile(const QString &libraryPath, const QString &relativePath)
{
    const auto path = QDir::cleanPath(libraryPath + relativePath);
    QDir().mkpath(QFileInfo(path).absolutePath());

    QFile file(path);
    (void)file.open(QIODevice::WriteOnly);
    (void)file.write("not really a comic");
    file.close();

    return path;
}

// A directory link under the trash, so a row's stored path can stay inside it while the
// file it names lives outside. Windows junctions need no privilege, unlike symbolic links.
bool createDirectoryLink(const QString &link, const QString &target)
{
#ifdef Q_OS_WIN
    QProcess process;
    process.setProgram(QStringLiteral("cmd"));
    process.setNativeArguments(QStringLiteral("/c mklink /J \"%1\" \"%2\"")
                                       .arg(QDir::toNativeSeparators(link), QDir::toNativeSeparators(target)));
    process.start();
    if (!process.waitForFinished(30000))
        return false;
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
#else
    return QFile::link(target, link);
#endif
}

bool insertTrashRow(const QString &dataPath, qint64 trashId, qint64 infoId, const QString &storedPath)
{
    return execSql(dataPath,
                   QString("INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                           "VALUES (%1, %2, '/comics/one.cbz', '%3', 1, 'one.cbz', 0, 16)")
                           .arg(trashId)
                           .arg(infoId)
                           .arg(storedPath));
}

}

void ComicDeletionTest::movesTheComicIntoTheTrash()
{
    Library library;
    QVERIFY(library.root.isValid());

    const auto filePath = writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(QFile::exists(filePath));

    // The same metadata backs two comic rows, as two files with the same hash would.
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));
    QVERIFY(insertComic(library.dataPath, 11, 100, "/comics/one copy.cbz"));

    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error), qPrintable(error));

    QVERIFY(!QFile::exists(filePath));
    QCOMPARE(countRows(library.dataPath, "comic", 10), 0);
    // the other row and the metadata stay, but now only the waiting entry references it
    QCOMPARE(countRows(library.dataPath, "comic", 11), 1);
    QCOMPARE(countRows(library.dataPath, "comic_info", 100), 1);

    const auto removed = YACReader::trashedComics(library.path(), &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(removed.size(), 1);
    QCOMPARE(removed.first().comicInfoId, 100u);
    QCOMPARE(removed.first().originalPath, QString("/comics/one.cbz"));
    QCOMPARE(removed.first().storedPath, QString("/.yacreaderunilibrary/trash/comics/one.cbz"));
    QCOMPARE(removed.first().originalFolderId, 1u);
    QCOMPARE(removed.first().originalName, QString("one.cbz"));
    QVERIFY(removed.first().size > 0);
    QVERIFY(QFile::exists(QDir::cleanPath(library.path() + removed.first().storedPath)));
}

void ComicDeletionTest::keepsTheComicWhenTheFileCannotBeMoved()
{
    Library library;
    QVERIFY(library.root.isValid());

    // the row exists but the file is gone, so there is nothing to move
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));

    QString error;
    QVERIFY(!YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error));
    QVERIFY(!error.isEmpty());

    QCOMPARE(countRows(library.dataPath, "comic", 10), 1);
    QCOMPARE(countRows(library.dataPath, "comic_info", 100), 1);
    QVERIFY(YACReader::trashedComics(library.path()).isEmpty());
}

void ComicDeletionTest::refusesAComicThatIsNotInTheLibrary()
{
    Library library;
    QVERIFY(library.root.isValid());

    QString error;
    QVERIFY(!YACReader::deleteComicFromLibrary(library.path(), 999, &error));
    QVERIFY(!error.isEmpty());
}

void ComicDeletionTest::recycleBinDoesNotFallBackToAPlainRemove()
{
    Library library;
    QVERIFY(library.root.isValid());

    // The file is gone, so the trash cannot take it. The old code removed it anyway and forgot
    // the row; the row has to stay, because nothing was deleted.
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));

    QString error;
    QVERIFY(!YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::RecycleBin, YACReader::DeleteMode::Normal, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(countRows(library.dataPath, "comic", 10), 1);
}

void ComicDeletionTest::keepsTheMetadataWhileTheComicWaits()
{
    Library library;
    QVERIFY(library.root.isValid());

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));

    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error), qPrintable(error));

    // The library cleanup must not take the metadata or the cover of a waiting comic.
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(library.dataPath);
        connectionName = db.connectionName();
        const auto hashes = DBHelper::removeUnusedComicInfo(db);
        QVERIFY(hashes.isEmpty());

        QSqlQuery query(db);
        QVERIFY(query.exec("SELECT COUNT(*) FROM comic_info WHERE id = 100"));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
    }
    QSqlDatabase::removeDatabase(connectionName);
}

void ComicDeletionTest::restoresATrashedComic()
{
    Library library;
    QVERIFY(library.root.isValid());

    const auto filePath = writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertFolder(library.dataPath, 2, 1, "comics", "/comics"));
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz", 2));

    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error), qPrintable(error));
    const auto removed = YACReader::trashedComics(library.path(), &error);
    QCOMPARE(removed.size(), 1);

    QVERIFY2(YACReader::restoreTrashComic(library.path(), removed.first().id, &error), qPrintable(error));

    QVERIFY(QFile::exists(filePath));
    QVERIFY(YACReader::trashedComics(library.path()).isEmpty());

    const auto rows = strings(library.dataPath, "SELECT comicInfoId || ':' || fileName || ':' || path FROM comic WHERE path = '/comics/one.cbz'");
    QCOMPARE(rows, QStringList({ "100:one.cbz:/comics/one.cbz" }));
    // the reading progress survived the round trip
    QCOMPARE(strings(library.dataPath, "SELECT currentPage FROM comic_info WHERE id = 100"), QStringList({ "3" }));
}

void ComicDeletionTest::restoreUsesTheCurrentFolderPath()
{
    Library library;
    QVERIFY(library.root.isValid());

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertFolder(library.dataPath, 2, 1, "moved", "/moved"));
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz", 2));

    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error), qPrintable(error));
    const auto removed = YACReader::trashedComics(library.path(), &error);
    QCOMPARE(removed.size(), 1);

    QVERIFY2(YACReader::restoreTrashComic(library.path(), removed.first().id, &error), qPrintable(error));

    // The folder moved while the comic was deleted: the file goes to where the folder is now.
    QVERIFY(QFile::exists(QDir(library.path()).filePath("moved/one.cbz")));
    QVERIFY(!QFile::exists(QDir(library.path()).filePath("comics/one.cbz")));
    QCOMPARE(strings(library.dataPath, "SELECT path FROM comic WHERE fileName = 'one.cbz'"), QStringList({ "/moved/one.cbz" }));
}

void ComicDeletionTest::restoreRecreatesAMissingFolder()
{
    Library library;
    QVERIFY(library.root.isValid());

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertFolder(library.dataPath, 2, 1, "comics", "/comics"));
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz", 2));

    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error), qPrintable(error));
    // Nothing references the folder any more: the comic is only in `trash_comic`.
    QVERIFY(removeFolder(library.dataPath, 2));

    const auto removed = YACReader::trashedComics(library.path(), &error);
    QCOMPARE(removed.size(), 1);
    QVERIFY2(YACReader::restoreTrashComic(library.path(), removed.first().id, &error), qPrintable(error));

    QVERIFY(QFile::exists(QDir(library.path()).filePath("comics/one.cbz")));
    QCOMPARE(strings(library.dataPath, "SELECT path FROM folder WHERE name = 'comics'"), QStringList({ "/comics" }));
    QCOMPARE(strings(library.dataPath, "SELECT f.path FROM comic c INNER JOIN folder f ON f.id = c.parentId WHERE c.fileName = 'one.cbz'"),
             QStringList({ "/comics" }));
}

void ComicDeletionTest::renamingAFolderKeepsTheRecordedTrashPath()
{
    Library library;
    QVERIFY(library.root.isValid());

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertFolder(library.dataPath, 2, 1, "comics", "/comics"));
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz", 2));

    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error), qPrintable(error));

    // Given the folder is renamed while the comic waits, When the library renames it,
    // Then the trash row follows the folder, like restore does.
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(library.dataPath);
        connectionName = db.connectionName();
        QVERIFY(DBHelper::renameFolder(2, "moved", "/comics", "/moved", db, &error));
    }
    QSqlDatabase::removeDatabase(connectionName);

    const auto removed = YACReader::trashedComics(library.path(), &error);
    QCOMPARE(removed.size(), 1);
    QCOMPARE(removed.first().originalPath, QString("/moved/one.cbz"));
    QCOMPARE(YACReader::trashRestoreDirectory(QString(), removed.first().originalPath), QString("/moved"));

    // The folder is gone from the database: restore recreates the path the row now records.
    QVERIFY(removeFolder(library.dataPath, 2));
    QVERIFY2(YACReader::restoreTrashComic(library.path(), removed.first().id, &error), qPrintable(error));
    QVERIFY(QFile::exists(QDir(library.path()).filePath("moved/one.cbz")));
}

void ComicDeletionTest::givesAStoredNameItsOwnPath()
{
    Library library;
    QVERIFY(library.root.isValid());

    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComicInfo(library.dataPath, 101));

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));
    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error), qPrintable(error));

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComic(library.dataPath, 11, 101, "/comics/one.cbz"));
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 11, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal, &error), qPrintable(error));

    const auto removed = YACReader::trashedComics(library.path());
    QCOMPARE(removed.size(), 2);
    QCOMPARE(removed.at(0).storedPath, QString("/.yacreaderunilibrary/trash/comics/one (deleted 2).cbz"));
    QCOMPARE(removed.at(1).storedPath, QString("/.yacreaderunilibrary/trash/comics/one.cbz"));
    QVERIFY(QFile::exists(QDir::cleanPath(library.path() + removed.at(0).storedPath)));
}

void ComicDeletionTest::refusesANormalDeleteOfATrashedComic()
{
    Library library;
    QVERIFY(library.root.isValid());

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));
    QVERIFY(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal));

    const auto removed = YACReader::trashedComics(library.path());
    QCOMPARE(removed.size(), 1);

    QString error;
    QVERIFY(!YACReader::deleteTrashComicFromLibrary(library.path(), removed.first().id, YACReader::DeleteMode::Normal, &error));
    QVERIFY(error.contains("Shift+Delete"));
    QCOMPARE(YACReader::trashedComics(library.path()).size(), 1);
}

void ComicDeletionTest::refusesAPermanentDeleteOfAAvailableComic()
{
    Library library;
    QVERIFY(library.root.isValid());

    const auto filePath = writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));

    QString error;
    QVERIFY(!YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Permanent, &error));
    QVERIFY(!error.isEmpty());

    QVERIFY(QFile::exists(filePath));
    QCOMPARE(countRows(library.dataPath, "comic", 10), 1);
    QCOMPARE(countRows(library.dataPath, "comic_info", 100), 1);
    QVERIFY(YACReader::trashedComics(library.path()).isEmpty());
}

// A folder delete walks the subtree with a recursive CTE. The root folder is its own parent,
// so a query that keeps duplicates follows that one row forever and never answers. The root
// is also the widest delete a caller can ask for: every comic of the library, nested or not.
void ComicDeletionTest::deletingTheRootFolderDoesNotRecurseForever()
{
    Library library;
    QVERIFY(library.root.isValid());

    const auto rootFile = writeFile(library.path(), "/root.cbz");
    const auto nestedFile = writeFile(library.path(), "/comics/nested.cbz");
    QVERIFY(insertFolder(library.dataPath, 2, 1, "comics", "/comics"));
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComicInfo(library.dataPath, 101));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/root.cbz", 1));
    QVERIFY(insertComic(library.dataPath, 11, 101, "/comics/nested.cbz", 2));

    QStringList failed;
    QString error;
    QVERIFY2(YACReader::deleteComicsInFolderFromLibrary(library.path(), 1, YACReader::DeletePolicy::Trash, &failed, &error),
             qPrintable(error));
    QVERIFY2(failed.isEmpty(), qPrintable(failed.join(QStringLiteral(", "))));

    QVERIFY(!QFile::exists(rootFile));
    QVERIFY(!QFile::exists(nestedFile));
    QCOMPARE(countRows(library.dataPath, "comic", 10), 0);
    QCOMPARE(countRows(library.dataPath, "comic", 11), 0);
}

void ComicDeletionTest::permanentlyDeletesATrashedComic()
{
    Library library;
    QVERIFY(library.root.isValid());

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));
    QVERIFY(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal));

    const auto removed = YACReader::trashedComics(library.path());
    QCOMPARE(removed.size(), 1);

    QString error;
    QVERIFY2(YACReader::deleteTrashComicFromLibrary(library.path(), removed.first().id, YACReader::DeleteMode::Permanent, &error), qPrintable(error));

    QVERIFY(!QFile::exists(QDir::cleanPath(library.path() + removed.first().storedPath)));
    QVERIFY(YACReader::trashedComics(library.path()).isEmpty());
    // no comic and no list references it, so the metadata goes with it
    QCOMPARE(countRows(library.dataPath, "comic_info", 100), 0);
}

void ComicDeletionTest::refusesATrashPathOutsideTheTrash()
{
    // Given a damaged row whose stored path climbs out of `trash`,
    // When the reader asks to delete it permanently or restore it,
    // Then the file outside the trash is left alone and the row is kept.
    Library library;
    QVERIFY(library.root.isValid());

    const auto outside = writeFile(library.path(), "/../outside.cbz");
    QVERIFY(QFile::exists(outside));
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(execSql(library.dataPath,
                    "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                    "VALUES (900, 100, '/comics/one.cbz', '/../outside.cbz', 1, 'one.cbz', 0, 16)"));

    QString error;
    QVERIFY(!YACReader::deleteTrashComicFromLibrary(library.path(), 900, YACReader::DeleteMode::Permanent, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFile::exists(outside));
    QCOMPARE(countRows(library.dataPath, "trash_comic", 900), 1);

    QVERIFY(!YACReader::restoreTrashComic(library.path(), 900, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFile::exists(outside));
    QCOMPARE(countRows(library.dataPath, "trash_comic", 900), 1);
}

void ComicDeletionTest::refusesATrashPathThroughALink()
{
    // Given a folder link under the trash that points outside the library,
    Library library;
    QVERIFY(library.root.isValid());
    QTemporaryDir outside;
    QVERIFY(outside.isValid());
    const auto outsideFile = QDir(outside.path()).filePath("book.cbz");
    {
        QFile file(outsideFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("outside") > 0);
    }

    QVERIFY(QDir().mkpath(library.trashPath()));
    const auto link = QDir(library.trashPath()).filePath("escape");
    if (!createDirectoryLink(link, outside.path()))
        QSKIP("this machine cannot create a directory link for the test");

    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertTrashRow(library.dataPath, 901, 100,
                           QStringLiteral("/.yacreaderunilibrary/trash/escape/book.cbz")));

    // When every operation resolves the row, the link resolves outside the trash, so
    // nothing outside is touched and the row stays.
    QString error;
    QVERIFY(!YACReader::deleteTrashComicFromLibrary(library.path(), 901, YACReader::DeleteMode::Permanent, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFile::exists(outsideFile));
    QCOMPARE(countRows(library.dataPath, "trash_comic", 901), 1);

    error.clear();
    QVERIFY(!YACReader::recycleTrashComicFromLibrary(library.path(), 901, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFile::exists(outsideFile));
    QCOMPARE(countRows(library.dataPath, "trash_comic", 901), 1);

    error.clear();
    QVERIFY(!YACReader::restoreTrashComic(library.path(), 901, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFile::exists(outsideFile));
    QCOMPARE(countRows(library.dataPath, "trash_comic", 901), 1);
}

void ComicDeletionTest::refusesTheTrashFolderItself()
{
    // Given a damaged row whose stored path is the trash folder itself,
    Library library;
    QVERIFY(library.root.isValid());
    QVERIFY(QDir().mkpath(library.trashPath()));
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertTrashRow(library.dataPath, 902, 100, QStringLiteral("/.yacreaderunilibrary/trash")));

    // When it is permanently deleted, Then the trash folder is not renamed or erased.
    QString error;
    QVERIFY(!YACReader::deleteTrashComicFromLibrary(library.path(), 902, YACReader::DeleteMode::Permanent, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QDir(library.trashPath()).exists());
    QCOMPARE(countRows(library.dataPath, "trash_comic", 902), 1);
}

void ComicDeletionTest::refusesAComicPathOutsideTheLibrary()
{
    // Given a damaged comic row whose path climbs out of the library,
    Library library;
    QVERIFY(library.root.isValid());
    const auto outside = writeFile(library.path(), "/../outside.cbz");
    QVERIFY(QFile::exists(outside));
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/../outside.cbz"));

    // When it is deleted with either policy, Then the file outside is untouched
    // and the row stays.
    QString error;
    QVERIFY(!YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFile::exists(outside));
    QCOMPARE(countRows(library.dataPath, "comic", 10), 1);

    error.clear();
    QVERIFY(!YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::RecycleBin,
                                               YACReader::DeleteMode::Normal, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFile::exists(outside));
    QCOMPARE(countRows(library.dataPath, "comic", 10), 1);
}

void ComicDeletionTest::aTrashedComicKeepsItsFileWhenTheRowCannotBeForgotten()
{
    // Given a comic waiting in the trash,
    Library library;
    QVERIFY(library.root.isValid());

    writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));
    QVERIFY(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash, YACReader::DeleteMode::Normal));

    const auto removed = YACReader::trashedComics(library.path());
    QCOMPARE(removed.size(), 1);
    const auto storedFile = QDir::cleanPath(library.path() + removed.first().storedPath);
    QVERIFY(QFile::exists(storedFile));

    // and a database that refuses to drop its trash row,
    QVERIFY(execSql(library.dataPath,
                    "CREATE TRIGGER no_trash_delete BEFORE DELETE ON trash_comic "
                    "BEGIN SELECT RAISE(ABORT, 'no'); END"));

    // When the deletion is attempted, the file must still be where its row says it is:
    // erasing it first left the trash with a row no file could ever satisfy.
    QString error;
    QVERIFY(!YACReader::deleteTrashComicFromLibrary(library.path(), removed.first().id, YACReader::DeleteMode::Permanent, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFile::exists(storedFile));
    QCOMPARE(YACReader::trashedComics(library.path()).size(), 1);
    // nothing half-deleted is left behind either
    QVERIFY(QDir(QFileInfo(storedFile).absolutePath()).entryList(QDir::Files | QDir::Hidden | QDir::System).size() == 1);
}

// Given a folder scan is holding the library lock,
// When a comic is deleted, Then the deletion waits for the scan to end and succeeds.
void ComicDeletionTest::aDeletionWaitsForTheFolderScanToFinish()
{
    Library library;
    QVERIFY(library.root.isValid());
    const auto filePath = writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));

    std::atomic<int> holderState { 0 };
    std::atomic<bool> releaseHolder { false };
    std::thread holder([&] {
        LibraryMaintenanceLock lock(library.path());
        holderState = lock.tryLock() ? 1 : -1;
        while (!releaseHolder.load())
            QThread::msleep(5);
    });
    const auto stopHolder = qScopeGuard([&] {
        releaseHolder.store(true);
        if (holder.joinable())
            holder.join();
    });
    QTRY_COMPARE_WITH_TIMEOUT(holderState.load(), 1, 5000);

    std::atomic<bool> started { false };
    std::atomic<bool> finished { false };
    bool deleted = false;
    QString error;
    std::thread deleter([&] {
        started.store(true);
        deleted = YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash,
                                                    YACReader::DeleteMode::Normal, &error);
        finished.store(true);
    });
    const auto joinDeleter = qScopeGuard([&] {
        if (deleter.joinable())
            deleter.join();
    });
    QTRY_VERIFY_WITH_TIMEOUT(started.load(), 5000);
    QThread::msleep(200);
    const bool finishedWhileHeld = finished.load();

    releaseHolder.store(true);
    holder.join();
    deleter.join();

    QVERIFY2(!finishedWhileHeld, "the deletion ran while the folder scan still held the library lock");
    QVERIFY2(deleted, qPrintable(error));
    QVERIFY(!QFile::exists(filePath));
    QCOMPARE(countRows(library.dataPath, "comic", 10), 0);
    QCOMPARE(YACReader::trashedComics(library.path()).size(), 1);
}

// Given another maintenance operation keeps holding the library lock,
// When a comic is deleted, Then nothing moves or is forgotten and the error names the lock.
void ComicDeletionTest::aDeletionRefusesWhileAnotherOperationHoldsTheLibraryLock()
{
    Library library;
    QVERIFY(library.root.isValid());
    const auto filePath = writeFile(library.path(), "/comics/one.cbz");
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));

    std::atomic<int> holderState { 0 };
    std::atomic<bool> releaseHolder { false };
    std::thread holder([&] {
        LibraryMaintenanceLock lock(library.path());
        holderState = lock.tryLock() ? 1 : -1;
        while (!releaseHolder.load())
            QThread::msleep(5);
    });
    const auto stopHolder = qScopeGuard([&] {
        releaseHolder.store(true);
        if (holder.joinable())
            holder.join();
    });
    QTRY_COMPARE_WITH_TIMEOUT(holderState.load(), 1, 5000);

    QString error;
    const bool deleted = YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash,
                                                           YACReader::DeleteMode::Normal, &error);

    releaseHolder.store(true);
    holder.join();

    QVERIFY(!deleted);
    QVERIFY(!error.isEmpty());
    QVERIFY2(QFile::exists(filePath), "the held deletion moved the comic file");
    QCOMPARE(countRows(library.dataPath, "comic", 10), 1);
    QVERIFY(YACReader::trashedComics(library.path()).isEmpty());
}

// Given a locked library and two waiting comics, When a batch restore/recycle/delete runs,
// Then it waits for the lock once for the whole batch instead of once per comic, and the next
// attempt after the lock is released restores both.
void ComicDeletionTest::aTrashBatchTakesTheLibraryLockOnce()
{
    Library library;
    QVERIFY(library.root.isValid());
    writeFile(library.path(), "/comics/one.cbz");
    writeFile(library.path(), "/comics/two.cbz");
    QVERIFY(insertComicInfo(library.dataPath, 100));
    QVERIFY(insertComicInfo(library.dataPath, 101));
    QVERIFY(insertComic(library.dataPath, 10, 100, "/comics/one.cbz"));
    QVERIFY(insertComic(library.dataPath, 11, 101, "/comics/two.cbz"));
    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 10, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));
    error.clear();
    QVERIFY2(YACReader::deleteComicFromLibrary(library.path(), 11, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));
    const auto waiting = YACReader::trashedComics(library.path());
    QCOMPARE(waiting.size(), 2);
    QList<qulonglong> ids;
    for (const auto &comic : waiting)
        ids.append(comic.id);

    std::atomic<int> holderState { 0 };
    std::atomic<bool> releaseHolder { false };
    std::thread holder([&] {
        LibraryMaintenanceLock lock(library.path());
        holderState = lock.tryLock() ? 1 : -1;
        while (!releaseHolder.load())
            QThread::msleep(5);
    });
    const auto stopHolder = qScopeGuard([&] {
        releaseHolder.store(true);
        if (holder.joinable())
            holder.join();
    });
    QTRY_COMPARE_WITH_TIMEOUT(holderState.load(), 1, 5000);

    QElapsedTimer timer;
    timer.start();
    QStringList errors;
    const bool changed = YACReader::restoreTrashComics(library.path(), ids, &errors);
    const qint64 elapsed = timer.elapsed();
    releaseHolder.store(true);
    holder.join();

    QVERIFY(!changed);
    QCOMPARE(errors.size(), 1);
    QVERIFY2(elapsed < 5500, "the batch waited for the library lock once per comic");
    QCOMPARE(YACReader::trashedComics(library.path()).size(), 2);

    errors.clear();
    QVERIFY(YACReader::restoreTrashComics(library.path(), ids, &errors));
    QVERIFY(errors.isEmpty());
    QVERIFY(YACReader::trashedComics(library.path()).isEmpty());
    QStringList restoredNames = strings(library.dataPath, "SELECT fileName FROM comic ORDER BY fileName");
    QCOMPARE(restoredNames, (QStringList { QStringLiteral("one.cbz"), QStringLiteral("two.cbz") }));
}

QTEST_GUILESS_MAIN(ComicDeletionTest)

#include "main.moc"

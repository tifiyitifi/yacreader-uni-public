#include "data_base_management.h"
#include "page_ops/page_transform_store.h"
#include "yacreader_global.h"

#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

using YACReader::PageOps::PageTransformKey;
using YACReader::PageOps::PageTransformStore;

class PageTransformStoreTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void init();
    void aPageOrientationIsReadBackFromTheFile();
    void twoComicsKeepTheirOwnOrientation();
    void aLibraryComicKeepsTheOrientationWithItsComicInfo();
    void aFileIsMovedIntoTheDatabaseWhenItCanTakeIt();
    void savingAnEmptyMapForgetsTheComic();
};

namespace {
QTemporaryDir profile;
}

void PageTransformStoreTest::initTestCase()
{
    QVERIFY(profile.isValid());
    PageTransformStore::setDirectoryForTesting(QDir(profile.path()).filePath(QStringLiteral("settings")));
}

void PageTransformStoreTest::init()
{
    QDir(QDir(profile.path()).filePath(QStringLiteral("settings"))).removeRecursively();
}

void PageTransformStoreTest::aPageOrientationIsReadBackFromTheFile()
{
    const PageTransformKey key { QDir(profile.path()).filePath(QStringLiteral("a.cbz")), QString(), 0 };
    QVERIFY(PageTransformStore::save(key, { { 0, 1 }, { 2, 3 } }));

    const QHash<int, quint8> loaded = PageTransformStore::load(key);
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded.value(0), quint8(1));
    QCOMPARE(loaded.value(2), quint8(3));
    QCOMPARE(loaded.value(1), quint8(0));
}

void PageTransformStoreTest::twoComicsKeepTheirOwnOrientation()
{
    const PageTransformKey first { QDir(profile.path()).filePath(QStringLiteral("first.cbz")), QString(), 0 };
    const PageTransformKey second { QDir(profile.path()).filePath(QStringLiteral("second.cbz")), QString(), 0 };
    QVERIFY(PageTransformStore::save(first, { { 0, 1 } }));
    QVERIFY(PageTransformStore::save(second, { { 0, 3 } }));

    QCOMPARE(PageTransformStore::load(first).value(0), quint8(1));
    QCOMPARE(PageTransformStore::load(second).value(0), quint8(3));
    QVERIFY(PageTransformStore::load(PageTransformKey { QDir(profile.path()).filePath(QStringLiteral("third.cbz")), QString(), 0 }).isEmpty());
}

void PageTransformStoreTest::aLibraryComicKeepsTheOrientationWithItsComicInfo()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QDir().mkpath(YACReader::LibraryPaths::libraryDataPath(library.path()));

    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::createDatabase(YACReader::LibraryPaths::libraryDatabasePath(library.path()));
        connectionName = db.connectionName();
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("INSERT INTO comic_info (id, hash) VALUES (7, 'hash7')")));
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    PageTransformKey key;
    key.comicPath = QDir(library.path()).filePath(QStringLiteral("a.cbz"));
    key.libraryRoot = library.path();
    key.comicInfoId = 7;
    QVERIFY(PageTransformStore::save(key, { { 0, 1 }, { 4, 3 } }));

    // The rows are 1-based, as the reader counts a file page.
    QString verifyName;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("verify_transforms"));
        verifyName = db.connectionName();
        db.setDatabaseName(YACReader::LibraryPaths::libraryDatabasePath(library.path()));
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("SELECT page, transform FROM page_transform WHERE comic_info_id = 7 ORDER BY page")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QCOMPARE(query.value(1).toInt(), 1);
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 5);
        QCOMPARE(query.value(1).toInt(), 3);
        QVERIFY(!query.next());
        db.close();
    }
    QSqlDatabase::removeDatabase(verifyName);

    const QHash<int, quint8> loaded = PageTransformStore::load(key);
    QCOMPARE(loaded.value(0), quint8(1));
    QCOMPARE(loaded.value(4), quint8(3));
}

void PageTransformStoreTest::aFileIsMovedIntoTheDatabaseWhenItCanTakeIt()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QDir().mkpath(YACReader::LibraryPaths::libraryDataPath(library.path()));

    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::createDatabase(YACReader::LibraryPaths::libraryDatabasePath(library.path()));
        connectionName = db.connectionName();
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("INSERT INTO comic_info (id, hash) VALUES (8, 'hash8')")));
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    // Written while the database was not there: the file is the newest write.
    PageTransformKey withoutDatabase;
    withoutDatabase.comicPath = QDir(library.path()).filePath(QStringLiteral("b.cbz"));
    QVERIFY(PageTransformStore::save(withoutDatabase, { { 1, 2 } }));

    PageTransformKey withDatabase = withoutDatabase;
    withDatabase.libraryRoot = library.path();
    withDatabase.comicInfoId = 8;
    const QHash<int, quint8> loaded = PageTransformStore::load(withDatabase);
    QCOMPARE(loaded.value(1), quint8(2));

    // The next load reads the row instead of the file, which is gone.
    QCOMPARE(PageTransformStore::load(withDatabase).value(1), quint8(2));
}

void PageTransformStoreTest::savingAnEmptyMapForgetsTheComic()
{
    const PageTransformKey key { QDir(profile.path()).filePath(QStringLiteral("forget.cbz")), QString(), 0 };
    QVERIFY(PageTransformStore::save(key, { { 0, 1 } }));
    QVERIFY(!PageTransformStore::load(key).isEmpty());
    PageTransformStore::clear(key);
    QVERIFY(PageTransformStore::load(key).isEmpty());
}

QTEST_MAIN(PageTransformStoreTest)
#include "main.moc"

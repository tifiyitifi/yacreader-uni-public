#include "data_base_management.h"
#include "spread_join/spread_override_store.h"
#include "yacreader_global.h"

#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace SpreadJoin;

namespace {

void writeComic(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(data), qint64(data.size()));
}

SpreadStoreKey standaloneKey(const QString &comic)
{
    SpreadStoreKey key;
    key.comicPath = comic;
    return key;
}

SpreadStoreKey libraryKey(const QString &comic, const QString &libraryRoot, qint64 comicInfoId)
{
    SpreadStoreKey key;
    key.comicPath = comic;
    key.libraryRoot = libraryRoot;
    key.comicInfoId = comicInfoId;
    return key;
}

bool createLibrary(const QString &path, qint64 comicInfoId = 7)
{
    QDir().mkpath(YACReader::LibraryPaths::libraryDataPath(path));
    bool created = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::createDatabase(YACReader::LibraryPaths::libraryDatabasePath(path));
        connectionName = db.connectionName();
        QSqlQuery query(db);
        created = query.exec(QStringLiteral("INSERT INTO comic_info (id, hash) VALUES (%1, 'hash%1')").arg(comicInfoId));
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return created;
}

QTemporaryDir profile;

} // namespace

class SpreadOverrideStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Keep the test out of the developer's real cache.
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(profile.isValid());
        SpreadOverrideStore::setDirectoryForTesting(QDir(profile.path()).filePath(QStringLiteral("spreadjoin")));
        SpreadOverrideStore::clear();
    }

    void init()
    {
        SpreadOverrideStore::clear();
    }

    void cleanup()
    {
        SpreadOverrideStore::clear();
    }

    void roundTrip()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(64, 'a'));

        QHash<int, SpreadAnalysis> overrides;
        SpreadAnalysis joined;
        joined.continuous = true;
        joined.seamSide = SeamSide::BOnLeft;
        joined.trimA = 11;
        joined.trimB = 7;
        joined.overlap = 3;
        overrides.insert(4, joined);

        SpreadAnalysis split;
        split.continuous = false;
        split.seamSide = SeamSide::None;
        overrides.insert(9, split);

        QVERIFY(SpreadOverrideStore::save(standaloneKey(comic), overrides));

        QHash<int, SpreadAnalysis> loaded;
        QVERIFY(SpreadOverrideStore::load(standaloneKey(comic), &loaded));
        QCOMPARE(loaded.size(), 2);

        const SpreadAnalysis loadedJoined = loaded.value(4);
        QVERIFY(loadedJoined.continuous);
        QCOMPARE(loadedJoined.seamSide, SeamSide::BOnLeft);
        QCOMPARE(loadedJoined.trimA, 11);
        QCOMPARE(loadedJoined.trimB, 7);
        QCOMPARE(loadedJoined.overlap, 3);

        const SpreadAnalysis loadedSplit = loaded.value(9);
        QVERIFY(!loadedSplit.continuous);
        QCOMPARE(loadedSplit.seamSide, SeamSide::None);
    }

    void clearReportsWhenTheFileStays()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'd'));

        // A directory where the verdict file should be cannot be removed as a
        // file: "clear all" must report the failure, not the next load's answer.
        const QString path = QDir(SpreadOverrideStore::directory())
                                     .filePath(SpreadOverrideStore::keyFor(comic) + QStringLiteral(".bin"));
        QDir().mkpath(path);
        QVERIFY(QFileInfo(path).isDir());

        QVERIFY(!SpreadOverrideStore::save(standaloneKey(comic), QHash<int, SpreadAnalysis>()));
        QVERIFY(QFileInfo(path).isDir());
        QDir().rmdir(path);
    }

    void emptyMapRemovesTheFile()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'b'));

        QHash<int, SpreadAnalysis> overrides;
        overrides.insert(1, SpreadAnalysis());
        QVERIFY(SpreadOverrideStore::save(standaloneKey(comic), overrides));

        const QString key = SpreadOverrideStore::keyFor(comic);
        const QString path = QDir(SpreadOverrideStore::directory()).filePath(key + QStringLiteral(".bin"));
        QVERIFY(QFile::exists(path));

        QVERIFY(SpreadOverrideStore::save(standaloneKey(comic), QHash<int, SpreadAnalysis>()));
        QVERIFY(!QFile::exists(path));

        QHash<int, SpreadAnalysis> loaded;
        QVERIFY(!SpreadOverrideStore::load(standaloneKey(comic), &loaded));
        QVERIFY(loaded.isEmpty());
    }

    void identityChangeMissesTheCache()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'c'));

        QHash<int, SpreadAnalysis> overrides;
        overrides.insert(2, SpreadAnalysis());
        QVERIFY(SpreadOverrideStore::save(standaloneKey(comic), overrides));
        const QString before = SpreadOverrideStore::keyFor(comic);

        // A different size (and modification time) is a different comic as far
        // as the cache is concerned: the pages may have changed.
        writeComic(comic, QByteArray(48, 'c'));
        QVERIFY(SpreadOverrideStore::keyFor(comic) != before);

        QHash<int, SpreadAnalysis> loaded;
        QVERIFY(!SpreadOverrideStore::load(standaloneKey(comic), &loaded));
        QVERIFY(loaded.isEmpty());
    }

    void corruptFileIsIgnoredAndClearsTheResult()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(16, 'd'));

        const QString key = SpreadOverrideStore::keyFor(comic);
        QDir().mkpath(SpreadOverrideStore::directory());
        QFile file(QDir(SpreadOverrideStore::directory()).filePath(key + QStringLiteral(".bin")));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("not a verdict file");
        file.close();

        QHash<int, SpreadAnalysis> loaded;
        loaded.insert(5, SpreadAnalysis());
        QVERIFY(!SpreadOverrideStore::load(standaloneKey(comic), &loaded));
        QVERIFY(loaded.isEmpty());
    }

    void missingFileIsNotAnError()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(8, 'e'));

        QHash<int, SpreadAnalysis> loaded;
        loaded.insert(3, SpreadAnalysis());
        QVERIFY(!SpreadOverrideStore::load(standaloneKey(comic), &loaded));
        QVERIFY(loaded.isEmpty());
    }

    void aLibraryComicKeepsItsVerdictsInTheDatabase()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'f'));

        QTemporaryDir library;
        QVERIFY(library.isValid());
        QVERIFY(createLibrary(library.path()));

        QHash<int, SpreadAnalysis> overrides;
        SpreadAnalysis joined;
        joined.continuous = true;
        joined.seamSide = SeamSide::AOnLeft;
        joined.trimA = 5;
        joined.trimB = 9;
        joined.overlap = 2;
        overrides.insert(6, joined);

        const SpreadStoreKey key = libraryKey(comic, library.path(), 7);
        QVERIFY(SpreadOverrideStore::save(key, overrides));

        // The file fallback is gone: the database is the place of record.
        const QString file = QDir(SpreadOverrideStore::directory())
                                     .filePath(SpreadOverrideStore::keyFor(comic) + QStringLiteral(".bin"));
        QVERIFY(!QFile::exists(file));

        QHash<int, SpreadAnalysis> loaded;
        QVERIFY(SpreadOverrideStore::load(key, &loaded));
        QCOMPARE(loaded.size(), 1);
        QVERIFY(loaded.value(6).continuous);
        QCOMPARE(loaded.value(6).seamSide, SeamSide::AOnLeft);
        QCOMPARE(loaded.value(6).trimA, 5);
        QCOMPARE(loaded.value(6).trimB, 9);
        QCOMPARE(loaded.value(6).overlap, 2);

        // Another comic_info row of the same library does not see them.
        QVERIFY(!SpreadOverrideStore::load(libraryKey(comic, library.path(), 8), &loaded));
        QVERIFY(loaded.isEmpty());
    }

    void aVerdictFileMovesIntoTheDatabase()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'g'));

        QHash<int, SpreadAnalysis> overrides;
        SpreadAnalysis split;
        split.continuous = false;
        overrides.insert(3, split);
        // Written by a build that only had the file fallback.
        QVERIFY(SpreadOverrideStore::save(standaloneKey(comic), overrides));
        const QString file = QDir(SpreadOverrideStore::directory())
                                     .filePath(SpreadOverrideStore::keyFor(comic) + QStringLiteral(".bin"));
        QVERIFY(QFile::exists(file));

        QTemporaryDir library;
        QVERIFY(library.isValid());
        QVERIFY(createLibrary(library.path()));

        QHash<int, SpreadAnalysis> loaded;
        QVERIFY(SpreadOverrideStore::load(libraryKey(comic, library.path(), 7), &loaded));
        QCOMPARE(loaded.size(), 1);
        QVERIFY(!loaded.value(3).continuous);
        // The file is not left behind: the database now holds the answer.
        QVERIFY(!QFile::exists(file));
    }
};

QTEST_GUILESS_MAIN(SpreadOverrideStoreTest)

#include "main.moc"

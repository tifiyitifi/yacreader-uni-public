#include "data_base_management.h"
#include "spread_join/spread_state_store.h"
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

ScanState makeState(int pageCount, int scannedThrough, int sensitivity = 1, int maxOverlap = 12)
{
    ScanState state;
    state.pageCount = pageCount;
    state.scannedThrough = scannedThrough;
    state.sensitivity = sensitivity;
    state.maxOverlap = maxOverlap;
    state.detectorVersion = kSpreadAnalysisVersion;
    state.shapes = QVector<PageShape>(pageCount);
    state.pairs = QVector<PairState>(qMax(0, pageCount - 1), PairState::Unknown);
    state.analyses = QVector<SpreadAnalysis>(qMax(0, pageCount - 1));
    for (int page = 0; page < pageCount; ++page) {
        state.shapes[page].width = 1000;
        state.shapes[page].height = 1500;
        state.shapes[page].known = true;
    }
    if (pageCount > 1) {
        SpreadAnalysis joined;
        joined.continuous = true;
        joined.seamSide = SeamSide::AOnLeft;
        joined.trimA = 3;
        joined.trimB = 4;
        joined.overlap = 5;
        state.pairs[0] = PairState::Spread;
        state.analyses[0] = joined;
    }
    return state;
}

QTemporaryDir profile;

} // namespace

class SpreadStateStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(profile.isValid());
        SpreadStateStore::setDirectoryForTesting(QDir(profile.path()).filePath(QStringLiteral("spreadjoin")));
    }

    void init()
    {
        QDir(SpreadStateStore::directory()).removeRecursively();
    }

    void aCompleteScanIsReadBackFromTheLibrary()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(64, 'a'));

        QTemporaryDir library;
        QVERIFY(library.isValid());
        QVERIFY(createLibrary(library.path()));

        const SpreadStoreKey key = libraryKey(comic, library.path(), 7);
        QVERIFY(SpreadStateStore::save(key, makeState(3, 2)));

        ScanState loaded;
        QVERIFY(SpreadStateStore::load(key, &loaded));
        QCOMPARE(loaded.pageCount, 3);
        QCOMPARE(loaded.scannedThrough, 2);
        QCOMPARE(loaded.detectorVersion, kSpreadAnalysisVersion);
        QCOMPARE(loaded.shapes.size(), 3);
        QCOMPARE(loaded.pairs.size(), 2);
        QCOMPARE(loaded.pairs.at(0), PairState::Spread);
        QCOMPARE(loaded.pairs.at(1), PairState::Unknown);
        QVERIFY(loaded.analyses.at(0).continuous);
        QCOMPARE(loaded.analyses.at(0).seamSide, SeamSide::AOnLeft);
        QCOMPARE(loaded.analyses.at(0).trimA, 3);
        QCOMPARE(loaded.analyses.at(0).trimB, 4);
        QCOMPARE(loaded.analyses.at(0).overlap, 5);
        QVERIFY(loaded.isValidFor(3, 1, 12));
    }

    void aPartialScanIsReadBackWithItsPrefix()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'b'));

        QTemporaryDir library;
        QVERIFY(library.isValid());
        QVERIFY(createLibrary(library.path()));

        const SpreadStoreKey key = libraryKey(comic, library.path(), 7);
        QVERIFY(SpreadStateStore::save(key, makeState(6, 1)));

        ScanState loaded;
        QVERIFY(SpreadStateStore::load(key, &loaded));
        QCOMPARE(loaded.scannedThrough, 1);
        // The pages after the measured prefix are unknown, not "not a spread".
        QCOMPARE(loaded.pairs.at(0), PairState::Spread);
        for (int pair = 1; pair < loaded.pairs.size(); ++pair) {
            QCOMPARE(loaded.pairs.at(pair), PairState::Unknown);
        }
        QVERIFY(loaded.isValidFor(6, 1, 12));
    }

    void aChangedDetectorVersionMissesTheStoredScan()
    {
        ScanState state = makeState(4, 3);
        state.detectorVersion = kSpreadAnalysisVersion + 1;
        QVERIFY(!state.isValidFor(4, 1, 12));
    }

    void aChangedSensitivityMissesTheStoredScan()
    {
        const ScanState state = makeState(4, 3);
        QVERIFY(state.isValidFor(4, 1, 12));
        QVERIFY(!state.isValidFor(4, 0, 12));
        QVERIFY(!state.isValidFor(4, 2, 12));
    }

    void aChangedOverlapMissesTheStoredScan()
    {
        const ScanState state = makeState(4, 3);
        QVERIFY(state.isValidFor(4, 1, 12));
        QVERIFY(!state.isValidFor(4, 1, 20));
        QVERIFY(!state.isValidFor(4, 1, 0));
    }

    void aBookOfAnotherPageCountMissesTheStoredScan()
    {
        const ScanState state = makeState(4, 3);
        QVERIFY(state.isValidFor(4, 1, 12));
        QVERIFY(!state.isValidFor(5, 1, 12));
        QVERIFY(!state.isValidFor(3, 1, 12));
    }

    void aComicOpenedOnItsOwnKeepsItsScanInTheDataFolder()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'c'));

        const SpreadStoreKey key = standaloneKey(comic);
        QVERIFY(SpreadStateStore::save(key, makeState(3, 2)));
        // The file is the store when there is no library row.
        QVERIFY(QFile::exists(SpreadStateStore::filePathFor(comic)));

        ScanState loaded;
        QVERIFY(SpreadStateStore::load(key, &loaded));
        QCOMPARE(loaded.pageCount, 3);
        QCOMPARE(loaded.scannedThrough, 2);
    }

    void aStoredFileMovesIntoTheDatabase()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'd'));

        QVERIFY(SpreadStateStore::save(standaloneKey(comic), makeState(3, 2)));
        QVERIFY(QFile::exists(SpreadStateStore::filePathFor(comic)));

        QTemporaryDir library;
        QVERIFY(library.isValid());
        QVERIFY(createLibrary(library.path()));

        ScanState loaded;
        QVERIFY(SpreadStateStore::load(libraryKey(comic, library.path(), 7), &loaded));
        QCOMPARE(loaded.scannedThrough, 2);
        // The database now holds it; the file is not left behind.
        QVERIFY(!QFile::exists(SpreadStateStore::filePathFor(comic)));
    }

    void aCorruptStateIsIgnored()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(16, 'e'));

        QDir().mkpath(SpreadStateStore::directory());
        QFile file(SpreadStateStore::filePathFor(comic));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("not a scan state");
        file.close();

        ScanState loaded;
        loaded = makeState(2, 1);
        QVERIFY(!SpreadStateStore::load(standaloneKey(comic), &loaded));
        QVERIFY(loaded.isEmpty());
    }

    void clearingForgetsTheStoredScan()
    {
        QTemporaryDir dir;
        const QString comic = dir.filePath(QStringLiteral("book.cbz"));
        writeComic(comic, QByteArray(32, 'f'));

        QTemporaryDir library;
        QVERIFY(library.isValid());
        QVERIFY(createLibrary(library.path()));

        const SpreadStoreKey key = libraryKey(comic, library.path(), 7);
        QVERIFY(SpreadStateStore::save(key, makeState(3, 2)));
        SpreadStateStore::clear(key);

        ScanState loaded;
        QVERIFY(!SpreadStateStore::load(key, &loaded));
    }
};

QTEST_GUILESS_MAIN(SpreadStateStoreTest)

#include "main.moc"

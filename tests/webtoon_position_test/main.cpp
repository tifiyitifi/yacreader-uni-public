#include "data_base_management.h"
#include "webtoon/webtoon_detector.h"
#include "webtoon/webtoon_position.h"
#include "webtoon/webtoon_store.h"
#include "yacreader_global.h"

#include <QDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace Webtoon;

namespace {

ReadingPosition makePosition(int sourcePage, int sliceIndex, int virtualPage)
{
    ReadingPosition position;
    position.sourcePage = sourcePage;
    position.sliceIndex = sliceIndex;
    position.virtualPage = virtualPage;
    position.analysisVersion = kAnalysisVersion;
    position.slicingVersion = kSlicingVersion;
    return position;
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

}

class WebtoonPositionTest : public QObject
{
    Q_OBJECT
private slots:
    void aPositionNeedsTheSameCutVersionsAndVirtualPage();
    void aSavedPositionRoundTripsTheLibraryStore();
    void aSecondPositionReplacesTheFirst();
    void aClearedPositionIsNotRestored();
    void aPositionWithoutTheTableFailsQuietly();
};

void WebtoonPositionTest::aPositionNeedsTheSameCutVersionsAndVirtualPage()
{
    const ReadingPosition saved = makePosition(12, 3, 47);
    QVERIFY(readingPositionFits(saved, kAnalysisVersion, kSlicingVersion, 47, true));

    // the same file page and slice in a re-cut table: the virtual page moved
    QVERIFY(!readingPositionFits(saved, kAnalysisVersion, kSlicingVersion, 49, true));
    // a cut or measurement made by another rule is not trusted
    QVERIFY(!readingPositionFits(saved, kAnalysisVersion + 1, kSlicingVersion, 47, true));
    QVERIFY(!readingPositionFits(saved, kAnalysisVersion, kSlicingVersion + 1, 47, true));
    // while the numbering is still provisional the source page and slice decide
    QVERIFY(readingPositionFits(saved, kAnalysisVersion, kSlicingVersion, 47, false));

    ReadingPosition invalid = saved;
    invalid.sourcePage = -1;
    QVERIFY(!readingPositionFits(invalid, kAnalysisVersion, kSlicingVersion, 47, false));
    invalid = saved;
    invalid.virtualPage = -1;
    QVERIFY(!readingPositionFits(invalid, kAnalysisVersion, kSlicingVersion, 47, false));
}

void WebtoonPositionTest::aSavedPositionRoundTripsTheLibraryStore()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createLibrary(library.path()));

    const ReadingPosition saved = makePosition(31, 4, 89);
    QVERIFY(WebtoonStore::savePosition(library.path(), 7, saved));

    ReadingPosition loaded;
    QVERIFY(WebtoonStore::loadPosition(library.path(), 7, &loaded));
    QCOMPARE(loaded.sourcePage, 31);
    QCOMPARE(loaded.sliceIndex, 4);
    QCOMPARE(loaded.virtualPage, 89);
    QCOMPARE(loaded.analysisVersion, kAnalysisVersion);
    QCOMPARE(loaded.slicingVersion, kSlicingVersion);
}

void WebtoonPositionTest::aSecondPositionReplacesTheFirst()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createLibrary(library.path()));

    QVERIFY(WebtoonStore::savePosition(library.path(), 7, makePosition(31, 4, 89)));
    QVERIFY(WebtoonStore::savePosition(library.path(), 7, makePosition(32, 0, 90)));

    ReadingPosition loaded;
    QVERIFY(WebtoonStore::loadPosition(library.path(), 7, &loaded));
    QCOMPARE(loaded.sourcePage, 32);
    QCOMPARE(loaded.sliceIndex, 0);
    QCOMPARE(loaded.virtualPage, 90);
}

void WebtoonPositionTest::aClearedPositionIsNotRestored()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createLibrary(library.path()));

    QVERIFY(WebtoonStore::savePosition(library.path(), 7, makePosition(31, 4, 89)));
    WebtoonStore::clearPosition(library.path(), 7);

    ReadingPosition loaded;
    QVERIFY(!WebtoonStore::loadPosition(library.path(), 7, &loaded));
}

void WebtoonPositionTest::aPositionWithoutTheTableFailsQuietly()
{
    // A library the manager has not upgraded yet has no position table: the
    // reader must open it without losing the measurement or crashing.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QDir().mkpath(YACReader::LibraryPaths::libraryDataPath(library.path()));
    const QString libraryRoot = library.path();

    QVERIFY(!WebtoonStore::savePosition(libraryRoot, 7, makePosition(31, 4, 89)));
    ReadingPosition loaded;
    QVERIFY(!WebtoonStore::loadPosition(libraryRoot, 7, &loaded));
    WebtoonStore::clearPosition(libraryRoot, 7);
}

QTEST_GUILESS_MAIN(WebtoonPositionTest)
#include "main.moc"

#include "comic_item.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "search_query.h"
#include "unified_comic_model.h"
#include "unified_directory_model.h"
#include "unified_library_order.h"
#include "unified_library_pager.h"
#include "unified_library_random.h"
#include "unified_library_search.h"
#include "unified_library_session.h"
#include "unified_library_sources.h"
#include "unified_panel_plan.h"
#include "yacreader_global.h"

#include <QAbstractItemModel>
#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QProcess>
#include <QRandomGenerator>
#include <QSet>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>

using namespace UnifiedLibrary;
using namespace YACReader;

namespace {

struct RootRow {
    QString series;
    QString volume;
    std::optional<QString> number;
    QString fileName;
};

void createLibrary(const QString &libraryPath)
{
    QDir().mkpath(LibraryPaths::libraryDataPath(libraryPath));

    QString connectionName;
    {
        auto db = DataBaseManagement::createDatabase(LibraryPaths::libraryDatabasePath(libraryPath));
        connectionName = db.connectionName();
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
}

bool execInLibrary(const QString &dataPath, const QString &sql)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();
        QSqlQuery query(db);
        ok = query.exec(sql);
        if (!ok)
            qWarning() << query.lastError().text() << sql;
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

// A scalar read of one library's database: the tests that write a database ask how many rows
// it has left.
int countInLibrary(const QString &dataPath, const QString &sql)
{
    int count = -1;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();
        QSqlQuery query(db);
        if (query.exec(sql) && query.next())
            count = query.value(0).toInt();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return count;
}

// The Deleted page lists the files that wait in `trash`, so a fixture has to write them:
// a `trash_comic` row alone is not a deleted comic.
bool writeTrashComicFile(const LibraryRef &library, const QString &storedPath)
{
    const auto path = QDir::cleanPath(library.path + QLatin1Char('/') + storedPath);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("x") > 0;
}

// A directory link, so a fixture can put a folder of its own under `trash` without copying
// it there. Windows junctions need no privilege, unlike symbolic links.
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

// The comic_info id is the comic id: each library has its own database, so both are unique
// enough for a test and make the assertions easier to follow.
bool insertComic(const QString &dataPath, qint64 comicId, qint64 folderId,
                 const QString &series, const QString &volume,
                 const std::optional<QString> &number, const QString &fileName)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();

        QSqlQuery info(db);
        info.prepare("INSERT INTO comic_info (id, hash, series, volume, number, numPages, currentPage, read, hasBeenOpened, rating) "
                     "VALUES (:id, :hash, :series, :volume, :number, 20, 3, 0, 1, 0)");
        info.bindValue(":id", comicId);
        info.bindValue(":hash", QString("hash-%1").arg(comicId));
        info.bindValue(":series", series);
        info.bindValue(":volume", volume);
        info.bindValue(":number", number ? QVariant(*number) : QVariant());
        ok = info.exec();
        if (!ok) {
            qWarning() << info.lastError().text();
        } else {
            QSqlQuery comic(db);
            comic.prepare("INSERT INTO comic (id, parentId, comicInfoId, fileName, path) "
                          "VALUES (:id, :parent, :info, :name, :path)");
            comic.bindValue(":id", comicId);
            comic.bindValue(":parent", folderId);
            comic.bindValue(":info", comicId);
            comic.bindValue(":name", fileName);
            comic.bindValue(":path", "/Folder/" + fileName);
            ok = comic.exec();
            if (!ok)
                qWarning() << comic.lastError().text();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

// A placeholder is an expected issue: metadata but no file, linked to the folder it is
// expected in. The same placeholder can be linked to more than one folder.
bool linkPlaceholder(const QString &dataPath, qint64 folderId, qint64 placeholderId)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();

        QSqlQuery link(db);
        link.prepare("INSERT INTO folder_placeholder (folder_id, placeholder_id) VALUES (:folder, :placeholder)");
        link.bindValue(":folder", folderId);
        link.bindValue(":placeholder", placeholderId);
        ok = link.exec();
        if (!ok)
            qWarning() << link.lastError().text();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

bool insertPlaceholder(const QString &dataPath, qint64 placeholderId, qint64 folderId,
                       const QString &series, const QString &volume, const QString &number)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();

        QSqlQuery insert(db);
        insert.prepare("INSERT INTO placeholder (id, series, volume, number) VALUES (:id, :series, :volume, :number)");
        insert.bindValue(":id", placeholderId);
        insert.bindValue(":series", series.isEmpty() ? QVariant() : QVariant(series));
        insert.bindValue(":volume", volume.isEmpty() ? QVariant() : QVariant(volume));
        insert.bindValue(":number", number.isEmpty() ? QVariant() : QVariant(number));
        ok = insert.exec();
        if (!ok) {
            qWarning() << insert.lastError().text();
        } else {
            QSqlQuery link(db);
            link.prepare("INSERT INTO folder_placeholder (folder_id, placeholder_id) VALUES (:folder, :placeholder)");
            link.bindValue(":folder", folderId);
            link.bindValue(":placeholder", placeholderId);
            ok = link.exec();
            if (!ok)
                qWarning() << link.lastError().text();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

// The file names of the built order, in order, so the assertions read like the list the
// user sees instead of a list of ids.
QStringList fileNamesOf(const OrderBuilder::Result &result, const QList<LibraryRef> &libraries)
{
    QList<QHash<qint64, QString>> names;
    names.reserve(libraries.size());

    for (const auto &library : libraries) {
        QHash<qint64, QString> libraryNames;
        QString connectionName;
        {
            QSqlDatabase db = DataBaseManagement::loadDatabase(library.dataPath);
            connectionName = db.connectionName();
            QSqlQuery query(db);
            if (query.exec("SELECT id, fileName FROM comic")) {
                while (query.next())
                    libraryNames.insert(query.value(0).toLongLong(), query.value(1).toString());
            }
        }
        QSqlDatabase::removeDatabase(connectionName);
        names.append(libraryNames);
    }

    QStringList ordered;
    ordered.reserve(result.rows.size());
    for (const auto &row : result.rows) {
        if (row.kind == RowKind::Placeholder) {
            ordered.append(QStringLiteral("placeholder:%1").arg(row.comicId));
            continue;
        }
        ordered.append(names.at(row.libraryIndex).value(row.comicId));
    }
    return ordered;
}

ComicItem makeItem(const RootRow &row)
{
    ComicDB comic;
    comic.file.fileName = row.fileName;
    comic.file.path = "/Folder/" + row.fileName;
    comic.info.series = row.series;
    comic.info.volume = row.volume;
    if (row.number)
        comic.info.number = *row.number;
    return ComicItemCase::Comic { comic };
}

SortKey makeKey(const RootRow &row)
{
    SortKey key;
    key.series = row.series.trimmed();
    key.volume = row.volume.trimmed();
    key.number = row.number;
    key.fileName = row.fileName;
    return key;
}

// Rows whose comic ids are 1..count, so a page can be recognised by its first id.
QList<RowRef> makeRows(int count, quint32 libraryIndex = 0)
{
    QList<RowRef> result;
    result.reserve(count);
    for (int id = 1; id <= count; ++id)
        result.append(RowRef { libraryIndex, id });
    return result;
}

// Runs a build on the event loop and reports whether it finished, so each test reads one
// line per step instead of repeating the spy dance.
bool buildAndWait(Session &session)
{
    QSignalSpy finished(&session, &Session::finished);
    if (!session.build())
        return false;
    return finished.wait(30000);
}

// Runs a search and returns the result that reached the caller.
SearchResult searchAndWait(Session &session, const QString &filter)
{
    QSignalSpy finished(&session, &Session::searchFinished);
    session.search(filter);
    if (!finished.wait(30000) || finished.isEmpty())
        return { };

    return finished.last().at(0).value<SearchResult>();
}

// The row of a model whose comic has that file name, so a test does not depend on the
// order the fixture happened to produce.
int indexOfFileName(const UnifiedComicModel &model, const QString &fileName)
{
    for (int row = 0; row < model.rowCount(); ++row) {
        if (model.index(row, 0).data(ComicModel::FileNameRole).toString() == fileName)
            return row;
    }
    return -1;
}

// The stored metadata of one comic_info, read from the library it belongs to.
std::optional<ComicInfo> comicInfoIn(const QString &dataPath, qint64 id)
{
    std::optional<ComicInfo> info;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();
        info = DBHelper::loadComicInfo(ComicInfoId(static_cast<qulonglong>(id)), db);
    }
    QSqlDatabase::removeDatabase(connectionName);
    return info;
}

// The type of one folder, read through a new connection so a write in another one cannot be
// mistaken for a value still held in memory.
std::optional<YACReader::FileType> folderTypeIn(const QString &dataPath, qint64 folderId)
{
    std::optional<YACReader::FileType> type;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        connectionName = db.connectionName();
        QSqlQuery query(db);
        query.prepare("SELECT type FROM folder WHERE id = :id");
        query.bindValue(":id", folderId);
        if (query.exec() && query.next())
            type = static_cast<YACReader::FileType>(query.value(0).toInt());
        else
            qWarning() << query.lastError().text();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return type;
}

std::optional<YACReader::FileType> rootTypeIn(const QString &dataPath)
{
    return folderTypeIn(dataPath, 1);
}

}

// The two-library fixture the order and the sources tests read from.
class UnifiedLibraryFixture : public QObject
{
    Q_OBJECT
private slots:
    void init();
    void cleanup();

protected:
    LibraryRef makeRef(const QString &name, const QString &path);
    std::unique_ptr<QTemporaryDir> root;
    QList<LibraryRef> libraries;
};

class UnifiedLibraryOrderTest : public UnifiedLibraryFixture
{
    Q_OBJECT
private slots:
    void interleavesTheSameSeriesAcrossLibraries();
    void aWriteInTheSameMillisecondChangesTheStamp();
    void matchesTheSearchOrder();
    void keepsTheFolderOrderOfOneSeries();
    void sameInputGivesTheSameOrder();
    void reportsALibraryThatCannotBeRead();
    void cancellationKeepsNoRows();
    void progressReportsEveryLibrary();
    void keepsPlaceholdersBetweenTheIssues();
    void fillsEmptyPlaceholderMetadataFromItsFolder();
    void showsOnePlaceholderPerFolder();
    void picksRandomComicsAndNeverTheCurrentOne();
    void neverPicksAPlaceholder();
    void hasNothingToPickFromASingleComic();
    void weightedPickFavoursUnreadFromTheLibrary();
    void uniformModeIgnoresWeightsFromTheLibrary();
    void aLibraryThatCannotBeReadStillTakesPartAsUnread();
    void recentUpdateAndRandomHistoryWeightsChangeThePick();
    void leavesOutDeletedComicsWhoseFileIsGone();
    void trashRowsReadTheDirectoryTheyWillBeRestoredInto();
};

class UnifiedLibrarySourcesTest : public UnifiedLibraryFixture
{
    Q_OBJECT
private slots:
    void loadsAPageInTheRequestedOrder();
    void skipsARowThatDisappeared();
    void anUnreadableLibraryLoadsNothing();
    void loadsPlaceholdersWithTheirFolder();
    void loadsDeletedComics();
    void aLinkOutOfTheTrashIsNotATrashComic();
};

class UnifiedLibrarySessionTest : public UnifiedLibraryFixture
{
    Q_OBJECT
private slots:
    void buildsTheOrderAndShowsTheFirstPage();
    void reusesTheOrderUntilALibraryChanges();
    void keepsThePageAcrossABuild();
    void appliesANewPageSize();
    void jumpsToTheFirstAndLastPage();
    void dropsTheOrderWhenTheLibrariesChange();
    void switchingContentRebuildsTheOrder();
    void aRebuildForAnotherPageStopsTheBuildInFlight();
    void reportsALibraryThatCannotBeRead();
    void forgetsALibraryThatWasFixed();
    void reportsProgress();
    void rebuildRunsAgain();
    void anInvalidatedBuildIsNotTheCurrentOrder();
    void cancelWithoutABuildKeepsTheOrder();
    void anEmptyLibraryHasAnEmptyPage();
    void searchFindsRowsInEveryLibrary();
    void onlyTheLastSearchIsDelivered();
    void aLibraryChangeDropsTheSearchThatWasRunning();
    void aSearchCancelledAfterItFinishedIsNotDelivered();
    void searchReportsAnInvalidFilter();
    void limitsTheOrderToOneLibrary();
    void goesBackToEveryLibraryAfterAFilter();
    void narrowsToARestoreDirectoryAndItsSubdirectories();
};

class UnifiedDirectoryModelTest : public UnifiedLibraryFixture
{
    Q_OBJECT
private slots:
    void everyLibraryStartsWithItsRootRow();
    void aLibraryHoldsTheFolderTreeOfItsLibrary();
    void theModelIsATreeOfLibrariesAndFolders();
    void findsTheRowOfAFolderByItsLibraryPath();
    void listsOnlyTheFoldersThatHoldComics();
    void readsTheCoverOfEachFolder();
    void theAllItemsRowIsNotAFolder();
    void readsOneLibraryWithoutNamingItAgain();
    void readsOneLibraryWithoutItsRootWhenTheRootHoldsNothing();
    void keepsTheRootOfOneLibraryWhenItHoldsComics();
    void reportsALibraryThatCannotBeRead();
    void buildsTheRestoreDirectoriesOfTheTrash();
};

// The rules of the folder panel, without a window: the window only executes the plan.
class UnifiedPanelPlanTest : public QObject
{
    Q_OBJECT
private slots:
    void singleLibraryPathTreeIsTheFolderTree();
    void everyLibraryPathTreeListsTheLibraries();
    void theTrashPageKeepsTheDirectoriesPanel();
    void allDirectoriesUsesTheDirectoriesModel_data();
    void allDirectoriesUsesTheDirectoriesModel();
    void allItemsListsThePageRow_data();
    void allItemsListsThePageRow();
    void theHistoryNamesTheRow();
    void contentPageOfTheRootOfEachView();
};

class UnifiedComicModelTest : public UnifiedLibraryFixture
{
    Q_OBJECT
private slots:
    void showsThePageInOrder();
    void readsTheCoverOfTheLibraryOfTheRow();
    void fallsBackToALibraryThatHasTheCover();
    void givesTheFlowTheCoverOfEachRow();
    void mixesLibrariesInOneModel();
    void namesTheLibraryOfEveryRow();
    void editsTheRatingColumnOfARow();
    void supportsTheEditsOfItsOwnLibrary();
    void recycleIsOfferedOnlyOnTrashRows();
    void showsTheTemporaryTypeOfThePage();
    void aTypeWrittenToALibraryIsStillThereAfterItsDatabaseIsReopened();
    void aFolderTypeWrittenToALibraryReachesItsComics();
    void writesTheRatingToTheLibraryOfTheRow();
    void writesTheTypeToTheLibraryOfTheRow();
    void setsTheReadStateInTheLibraryOfTheRow();
    void readsTheFavoriteStateOfTheLibraryOfTheRow();
    void opensTheComicOfItsOwnLibrary();
    void goesBackToASingleLibraryModel();
    void showsPlaceholdersWithoutAFile();
    void removesMissingComicsFromTheFolderOfTheirLibrary();
    void readsTheHistoryRowsWithTheHistoryOfTheirLibrary();
};

class UnifiedSearchTest : public UnifiedLibraryFixture
{
    Q_OBJECT
private slots:
    void findsComicsInEveryLibrary();
    void ordersLikeTheUnifiedList();
    void reportsAnInvalidFilter();
    void skipsALibraryThatCannotBeRead();
    void capsEachLibraryAtTheSearchLimit();
    void cancellationKeepsNoRows();
    void findsDeletedComics();
};

LibraryRef UnifiedLibraryFixture::makeRef(const QString &name, const QString &path)
{
    LibraryRef library;
    library.name = name;
    library.path = path;
    library.dataPath = LibraryPaths::libraryDataPath(path);
    // the legacy id the reader protocol takes; only its stability matters here
    library.legacyId = static_cast<qulonglong>(libraries.size() + 1);
    return library;
}

void UnifiedLibraryFixture::init()
{
    root = std::make_unique<QTemporaryDir>();
    QVERIFY(root->isValid());
    libraries.clear();

    const auto first = QDir::cleanPath(root->filePath("first"));
    const auto second = QDir::cleanPath(root->filePath("second"));

    createLibrary(first);
    createLibrary(second);

    libraries.append(makeRef("first", first));
    libraries.append(makeRef("second", second));

    // first: one folder per series, so the folder order test can use a single series
    QVERIFY(execInLibrary(libraries.at(0).dataPath, "INSERT INTO folder (id, parentId, name, path) VALUES (2, 1, 'Batman', '/Batman')"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath, "INSERT INTO folder (id, parentId, name, path) VALUES (3, 1, 'Saga', '/Saga')"));
    // nested folders, so the lazy tree can be asked for the children of one folder
    QVERIFY(execInLibrary(libraries.at(0).dataPath, "INSERT INTO folder (id, parentId, name, path) VALUES (4, 2, 'Vol 10', '/Batman/Vol 10')"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath, "INSERT INTO folder (id, parentId, name, path) VALUES (5, 2, 'Vol 2', '/Batman/Vol 2')"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath, "INSERT INTO folder (id, parentId, name, path) VALUES (6, 2, 'Vol 1', '/Batman/Vol 1')"));
    QVERIFY(insertComic(libraries.at(0).dataPath, 1, 2, "Batman", { }, "1", "batman 1.cbz"));
    QVERIFY(insertComic(libraries.at(0).dataPath, 2, 2, "Batman", { }, "2", "batman 2.cbz"));
    QVERIFY(insertComic(libraries.at(0).dataPath, 3, 2, "Batman", { }, "10", "batman 10.cbz"));
    QVERIFY(insertComic(libraries.at(0).dataPath, 4, 3, "Saga", { }, "1", "saga 1.cbz"));
    QVERIFY(insertComic(libraries.at(0).dataPath, 5, 3, { }, { }, std::nullopt, "no series.cbz"));

    // second: the same series continues here, plus one series only it has
    QVERIFY(execInLibrary(libraries.at(1).dataPath, "INSERT INTO folder (id, parentId, name, path) VALUES (2, 1, 'Batman', '/Batman')"));
    QVERIFY(insertComic(libraries.at(1).dataPath, 1, 2, "Batman", { }, "3", "batman 3.cbz"));
    QVERIFY(insertComic(libraries.at(1).dataPath, 2, 2, "Batman", { }, "11", "batman 11.cbz"));
    QVERIFY(insertComic(libraries.at(1).dataPath, 3, 2, "Alpha", { }, "1", "alpha 1.cbz"));
    QVERIFY(insertComic(libraries.at(1).dataPath, 4, 2, "Saga", { }, std::nullopt, "saga extra.cbz"));
}

void UnifiedLibraryFixture::cleanup()
{
    root.reset();
}

void UnifiedLibraryOrderTest::interleavesTheSameSeriesAcrossLibraries()
{
    const auto result = OrderBuilder::build(libraries);
    QVERIFY(result.failedLibraries.isEmpty());
    QVERIFY(!result.cancelled);

    const QStringList expected {
        "alpha 1.cbz", // Alpha #1
        "batman 1.cbz", // Batman #1, first library
        "batman 2.cbz", // Batman #2, first library
        "batman 3.cbz", // Batman #3, second library: the series is interleaved
        "batman 10.cbz", // Batman #10, first library
        "batman 11.cbz", // Batman #11, second library
        "saga 1.cbz", // numbered before unnumbered
        "saga extra.cbz", // same series without a number
        "no series.cbz", // an empty series goes last
    };

    QCOMPARE(fileNamesOf(result, libraries), expected);
}

void UnifiedLibraryOrderTest::aWriteInTheSameMillisecondChangesTheStamp()
{
    // Given a library database whose last write is at a whole second,
    const auto database = QDir(libraries.at(0).dataPath).filePath(QStringLiteral("library.ydb"));
    const std::filesystem::path native(database.toStdWString());
    const auto first = std::filesystem::file_time_type(std::chrono::seconds(1000000));

    std::error_code error;
    std::filesystem::last_write_time(native, first, error);
    QVERIFY(!error);
    const auto before = libraryStamp(libraries.at(0));

    // When another write lands one clock tick later, still inside the same millisecond,
    std::filesystem::last_write_time(native, first + std::filesystem::file_time_type::duration(1), error);
    QVERIFY(!error);
    const auto after = libraryStamp(libraries.at(0));

    // Then the stamp is a new one, so the cache it guards is not taken for this write.
    QVERIFY(before != after);
}

void UnifiedLibraryOrderTest::matchesTheSearchOrder()
{
    // The unified order must be the order of the search results: the same series stay
    // together, and the number decides inside a series.
    const QList<RootRow> rows {
        { "Batman", { }, "1", "b1.cbz" },
        { "Batman", { }, "2", "b2.cbz" },
        { "Batman", { }, "10", "b10.cbz" },
        { "Batman", "2", "1", "b-v2-1.cbz" },
        { "Batman", { }, "1", "b1-again.cbz" }, // same number, the file name decides
        { "batman", { }, "3", "b-lowercase.cbz" }, // series compare ignores case
        { "Saga", { }, std::nullopt, "s-no-number.cbz" },
        { { }, { }, "1", "no-series-1.cbz" }, // an empty series goes last
        { "Batman", { }, "1a", "b1a.cbz" },
    };

    QList<SortKey> keys;
    QList<ComicItem> items;
    for (const auto &row : rows) {
        keys.append(makeKey(row));
        items.append(makeItem(row));
    }

    std::sort(keys.begin(), keys.end(), sortKeyLessThan);
    const auto searchOrder = ComicItems::sortedForSearch(items);

    QStringList ours;
    for (const auto &key : std::as_const(keys))
        ours.append(key.fileName);

    QStringList theirs;
    for (const auto &item : searchOrder)
        theirs.append(rowFileName(item));

    QCOMPARE(ours, theirs);
}

void UnifiedLibraryOrderTest::keepsTheFolderOrderOfOneSeries()
{
    QStringList folderOrder;
    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(libraries.at(0).dataPath);
        connectionName = db.connectionName();
        for (const auto &item : ComicItems::loadFolder(FolderId(2), db))
            folderOrder.append(rowFileName(item));
    }
    QSqlDatabase::removeDatabase(connectionName);

    QCOMPARE(folderOrder, QStringList({ "batman 1.cbz", "batman 2.cbz", "batman 10.cbz" }));

    // inside one folder the series and the volume never change, so the unified order has to
    // keep the same sequence the folder shows
    const auto result = OrderBuilder::build(libraries);
    QStringList ours;
    for (const auto &name : fileNamesOf(result, libraries)) {
        if (folderOrder.contains(name))
            ours.append(name);
    }
    QCOMPARE(ours, folderOrder);
}

void UnifiedLibraryOrderTest::sameInputGivesTheSameOrder()
{
    const auto first = OrderBuilder::build(libraries);
    const auto second = OrderBuilder::build(libraries);

    QCOMPARE(first.rows.size(), second.rows.size());
    for (qsizetype index = 0; index < first.rows.size(); ++index)
        QVERIFY(first.rows.at(index) == second.rows.at(index));
}

void UnifiedLibraryOrderTest::reportsALibraryThatCannotBeRead()
{
    auto missing = makeRef("missing", QDir::cleanPath(root->filePath("missing")));
    auto withMissing = libraries;
    withMissing.append(missing);

    const auto result = OrderBuilder::build(withMissing);
    QCOMPARE(result.failedLibraries, QStringList({ "missing" }));

    // the readable libraries are still there, and the missing one contributed no row
    QVERIFY(!result.rows.isEmpty());
    for (const auto &row : result.rows)
        QVERIFY(row.libraryIndex != 2);
}

void UnifiedLibraryOrderTest::cancellationKeepsNoRows()
{
    std::atomic_bool cancelled { true };

    const auto result = OrderBuilder::build(libraries, &cancelled);
    QVERIFY(result.cancelled);
    QVERIFY(result.rows.isEmpty());
}

void UnifiedLibraryOrderTest::progressReportsEveryLibrary()
{
    // The libraries are read at the same time, so the callback runs on more than one thread.
    // Appending to one list from there is a data race (and a heap corruption), hence the
    // lock.
    QList<QPair<int, int>> steps;
    QMutex mutex;
    const auto result = OrderBuilder::build(libraries, nullptr, [&steps, &mutex](int done, int total) {
        const QMutexLocker locker(&mutex);
        steps.append({ done, total });
    });

    QCOMPARE(steps.size(), libraries.size());
    QVERIFY(steps.contains(qMakePair(static_cast<int>(libraries.size()), static_cast<int>(libraries.size()))));
    QCOMPARE(result.rows.size(), qsizetype(9));
}

void UnifiedLibraryOrderTest::keepsPlaceholdersBetweenTheIssues()
{
    // Batman #3 is expected in the first library, which has 1, 2 and 10. A placeholder has
    // no file name, so it comes before the comic with the same number.
    QVERIFY(insertPlaceholder(libraries.at(0).dataPath, 100, 2, "Batman", { }, "3"));

    const auto result = OrderBuilder::build(libraries);
    const QStringList expected {
        "alpha 1.cbz",
        "batman 1.cbz",
        "batman 2.cbz",
        "placeholder:100",
        "batman 3.cbz",
        "batman 10.cbz",
        "batman 11.cbz",
        "saga 1.cbz",
        "saga extra.cbz",
        "no series.cbz",
    };

    QCOMPARE(fileNamesOf(result, libraries), expected);
}

void UnifiedLibraryOrderTest::fillsEmptyPlaceholderMetadataFromItsFolder()
{
    // The placeholder knows its number only. Its folder is mostly Batman, so the issue is
    // ordered inside Batman instead of in the empty series bucket at the end.
    QVERIFY(insertPlaceholder(libraries.at(0).dataPath, 101, 2, { }, { }, "4"));

    const auto result = OrderBuilder::build(libraries);
    const QStringList expected {
        "alpha 1.cbz",
        "batman 1.cbz",
        "batman 2.cbz",
        "batman 3.cbz",
        "placeholder:101",
        "batman 10.cbz",
        "batman 11.cbz",
        "saga 1.cbz",
        "saga extra.cbz",
        "no series.cbz",
    };

    QCOMPARE(fileNamesOf(result, libraries), expected);
}

void UnifiedLibraryOrderTest::showsOnePlaceholderPerFolder()
{
    // One expected Saga #2 and Batman #2, the same placeholder: it belongs to two folders.
    QVERIFY(insertPlaceholder(libraries.at(0).dataPath, 102, 2, { }, { }, "2"));
    QVERIFY(linkPlaceholder(libraries.at(0).dataPath, 3, 102));

    const auto result = OrderBuilder::build(libraries);
    const QStringList expected {
        "alpha 1.cbz",
        "batman 1.cbz",
        "placeholder:102", // Batman #2, in the Batman folder
        "batman 2.cbz",
        "batman 3.cbz",
        "batman 10.cbz",
        "batman 11.cbz",
        "saga 1.cbz",
        "placeholder:102", // Saga #2, in the Saga folder
        "saga extra.cbz",
        "no series.cbz",
    };

    QCOMPARE(fileNamesOf(result, libraries), expected);
}

void UnifiedLibraryOrderTest::picksRandomComicsAndNeverTheCurrentOne()
{
    auto rows = makeRows(50);
    // the other library can have the same comic id: the exclusion is by (library, comic)
    rows.append(RowRef { 1, 7 });

    QRandomGenerator generator(20261031);
    const RowRef current { 0, 7 };

    QSet<qint64> seen;
    for (int i = 0; i < 200; ++i) {
        const auto picked = randomComicRow(rows, current, generator);
        QVERIFY(picked.has_value());
        QVERIFY(!(picked->libraryIndex == current.libraryIndex && picked->comicId == current.comicId));
        seen.insert(picked->comicId);
    }

    // a pick that always answered the same row would pass the two checks above
    QVERIFY(seen.size() > 10);

    // comic 7 of the other library is another row, so it can be picked
    bool otherLibrary = false;
    for (int i = 0; i < 500 && !otherLibrary; ++i) {
        const auto picked = randomComicRow(rows, current, generator);
        QVERIFY(picked.has_value());
        otherLibrary = picked->libraryIndex == 1;
    }
    QVERIFY(otherLibrary);
}

void UnifiedLibraryOrderTest::neverPicksAPlaceholder()
{
    QList<RowRef> rows = makeRows(3);
    rows.append(RowRef { 0, 900, 3, RowKind::Placeholder });
    rows.append(RowRef { 0, 901, 3, RowKind::Placeholder });

    QRandomGenerator generator(7);
    for (int i = 0; i < 100; ++i) {
        const auto picked = randomComicRow(rows, RowRef { 0, 1 }, generator);
        QVERIFY(picked.has_value());
        QCOMPARE(picked->kind, RowKind::Comic);
        QVERIFY(picked->comicId > 1 && picked->comicId < 900);
    }
}

void UnifiedLibraryOrderTest::hasNothingToPickFromASingleComic()
{
    QRandomGenerator generator(3);
    const QList<RowRef> onlyTheCurrent { RowRef { 0, 7 } };

    QVERIFY(!randomComicRow(onlyTheCurrent, RowRef { 0, 7 }, generator).has_value());

    // a placeholder is not a comic, so it is not something to jump to either
    const QList<RowRef> onlyAPlaceholder { RowRef { 0, 900, 3, RowKind::Placeholder } };
    QVERIFY(!randomComicRow(onlyAPlaceholder, RowRef { 0, 7 }, generator).has_value());
}

void UnifiedLibraryOrderTest::weightedPickFavoursUnreadFromTheLibrary()
{
    const QString &dataPath = libraries.at(0).dataPath;
    // comic 1 unread, 2 opened but not finished, 3..5 finished
    QVERIFY(execInLibrary(dataPath, "UPDATE comic_info SET read = 0, hasBeenOpened = 0, currentPage = 0, numPages = 20 WHERE id = 1"));
    QVERIFY(execInLibrary(dataPath, "UPDATE comic_info SET read = 0, hasBeenOpened = 1, currentPage = 3, numPages = 20 WHERE id = 2"));
    QVERIFY(execInLibrary(dataPath, "UPDATE comic_info SET read = 1, hasBeenOpened = 1, currentPage = 20, numPages = 20 WHERE id IN (3, 4, 5)"));

    RandomCandidate candidate;
    candidate.libraries.append(libraries.at(0));
    for (qint64 id = 1; id <= 5; ++id)
        candidate.rows.append(RowRef { 0, id });
    candidate.rows.append(RowRef { 0, 900, 0, RowKind::Placeholder });
    // the current comic is the finished comic 5
    candidate.exclude = RowRef { 0, 5 };

    RandomComicPreferences preferences;
    const RandomComicHistory history;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QRandomGenerator generator(20261217);
    QHash<qint64, int> firstRound;
    for (int draw = 0; draw < 6000; ++draw) {
        const auto picked = pickRandomComic(candidate, preferences, history, now, generator);
        QVERIFY(picked.has_value());
        QVERIFY(picked->comicId != 5); // current
        QVERIFY(picked->comicId != 900); // placeholder
        QVERIFY(picked->kind == RowKind::Comic);
        ++firstRound[picked->comicId];
    }
    QVERIFY2(firstRound.value(1) > firstRound.value(2) + firstRound.value(3) + firstRound.value(4),
             qPrintable(QStringLiteral("1:%1 2:%2 3:%3 4:%4").arg(firstRound.value(1)).arg(firstRound.value(2)).arg(firstRound.value(3)).arg(firstRound.value(4))));
    QVERIFY(firstRound.value(2) > firstRound.value(3));
    QVERIFY2(firstRound.value(3) > 0, "a finished comic stays reachable");

    // The read state is read when picking, not baked into the order: swapping comic 1 and 2
    // changes the distribution without rebuilding the candidate.
    QVERIFY(execInLibrary(dataPath, "UPDATE comic_info SET read = 1, hasBeenOpened = 1, currentPage = 20 WHERE id = 1"));
    QVERIFY(execInLibrary(dataPath, "UPDATE comic_info SET read = 0, hasBeenOpened = 0, currentPage = 0 WHERE id = 2"));

    QHash<qint64, int> secondRound;
    for (int draw = 0; draw < 6000; ++draw) {
        const auto picked = pickRandomComic(candidate, preferences, history, now, generator);
        QVERIFY(picked.has_value());
        ++secondRound[picked->comicId];
    }
    QVERIFY(secondRound.value(2) > secondRound.value(1) + secondRound.value(3) + secondRound.value(4));
    QVERIFY(secondRound.value(1) > 0);
}

void UnifiedLibraryOrderTest::aLibraryThatCannotBeReadStillTakesPartAsUnread()
{
    const auto missing = makeRef("missing", QDir::cleanPath(root->filePath("missing")));
    RandomCandidate candidate;
    candidate.libraries.append(missing);
    candidate.rows = { RowRef { 0, 1 }, RowRef { 0, 2 } };
    candidate.exclude = RowRef { 0, 3 };

    const RandomComicPreferences preferences;
    const RandomComicHistory history;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QRandomGenerator generator(20261217);
    QSet<qint64> seen;
    for (int draw = 0; draw < 200; ++draw) {
        const auto picked = pickRandomComic(candidate, preferences, history, now, generator);
        QVERIFY(picked.has_value());
        seen.insert(picked->comicId);
    }
    QCOMPARE(seen.size(), 2);
    QVERIFY(seen.contains(1));
    QVERIFY(seen.contains(2));
}

void UnifiedLibraryOrderTest::uniformModeIgnoresWeightsFromTheLibrary()
{
    const QString &dataPath = libraries.at(0).dataPath;
    QVERIFY(execInLibrary(dataPath, "UPDATE comic_info SET read = 0, hasBeenOpened = 0, currentPage = 0 WHERE id = 1"));
    QVERIFY(execInLibrary(dataPath, "UPDATE comic_info SET read = 1, hasBeenOpened = 1, currentPage = 20 WHERE id IN (2, 3, 4, 5)"));

    RandomCandidate candidate;
    candidate.libraries.append(libraries.at(0));
    for (qint64 id = 1; id <= 5; ++id)
        candidate.rows.append(RowRef { 0, id });
    candidate.rows.append(RowRef { 0, 900, 0, RowKind::Placeholder });
    candidate.exclude = RowRef { 0, 5 };

    RandomComicPreferences preferences;
    preferences.mode = RandomComicMode::Uniform;
    const RandomComicHistory history;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QRandomGenerator generator(20261217);
    QHash<qint64, int> counts;
    for (int draw = 0; draw < 4000; ++draw) {
        const auto picked = pickRandomComic(candidate, preferences, history, now, generator);
        QVERIFY(picked.has_value());
        QVERIFY(picked->comicId != 5);
        QVERIFY(picked->comicId != 900);
        ++counts[picked->comicId];
    }
    for (qint64 id = 1; id <= 4; ++id) {
        QVERIFY2(qAbs(counts.value(id) - 1000) < 200,
                 qPrintable(QStringLiteral("id %1: %2").arg(id).arg(counts.value(id))));
    }
}

void UnifiedLibraryOrderTest::recentUpdateAndRandomHistoryWeightsChangeThePick()
{
    const QString &dataPath = libraries.at(0).dataPath;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 day = 86400;
    QVERIFY(execInLibrary(dataPath, "UPDATE comic_info SET read = 0, hasBeenOpened = 0, currentPage = 0"));
    QVERIFY(execInLibrary(dataPath, QStringLiteral("UPDATE comic_info SET added = %1 WHERE id = 1").arg(now)));
    QVERIFY(execInLibrary(dataPath, QStringLiteral("UPDATE comic_info SET added = %1 WHERE id = 2").arg(now - 10 * day)));
    QVERIFY(execInLibrary(dataPath, QStringLiteral("UPDATE comic_info SET added = %1 WHERE id = 3").arg(now)));
    QVERIFY(execInLibrary(dataPath, QStringLiteral("UPDATE comic_info SET added = %1 WHERE id = 4").arg(now - 10 * day)));

    RandomCandidate candidate;
    candidate.libraries.append(libraries.at(0));
    for (qint64 id = 1; id <= 4; ++id)
        candidate.rows.append(RowRef { 0, id });
    candidate.exclude = RowRef { 0, 5 };

    const RandomComicPreferences preferences;
    RandomComicHistory history;
    const auto libraryId = candidate.libraries.at(0).legacyId;
    history.ranks.insert(randomHistoryKeyForLibrary(libraryId, 3), 0);
    history.ranks.insert(randomHistoryKeyForLibrary(libraryId, 4), 1);
    history.ranks.insert(randomHistoryKeyForLibrary(libraryId, 99), 2);
    history.count = 3;

    QRandomGenerator generator(20261217);
    QHash<qint64, int> firstRound;
    for (int draw = 0; draw < 6000; ++draw) {
        const auto picked = pickRandomComic(candidate, preferences, history, now, generator);
        QVERIFY(picked.has_value());
        ++firstRound[picked->comicId];
    }
    // weights: 1 recent unread = 4.0; 2 old unread = 1.0; 4 history rank 1 = 0.55;
    // 3 recent unread at history rank 0 = 4.0 * 0.1 = 0.4
    QVERIFY2(firstRound.value(1) > firstRound.value(2),
             qPrintable(QStringLiteral("1:%1 2:%2 3:%3 4:%4").arg(firstRound.value(1)).arg(firstRound.value(2)).arg(firstRound.value(3)).arg(firstRound.value(4))));
    QVERIFY(firstRound.value(2) > firstRound.value(4));
    QVERIFY(firstRound.value(4) > firstRound.value(3));
    QVERIFY(firstRound.value(3) > 0);

    // both the update time and the history are read at pick time
    QVERIFY(execInLibrary(dataPath, QStringLiteral("UPDATE comic_info SET added = %1 WHERE id = 1").arg(now - 10 * day)));
    QVERIFY(execInLibrary(dataPath, QStringLiteral("UPDATE comic_info SET added = %1 WHERE id = 2").arg(now)));
    QHash<qint64, int> secondRound;
    for (int draw = 0; draw < 6000; ++draw) {
        const auto picked = pickRandomComic(candidate, preferences, history, now, generator);
        QVERIFY(picked.has_value());
        ++secondRound[picked->comicId];
    }
    QVERIFY(secondRound.value(2) > secondRound.value(1));
    QVERIFY(secondRound.value(1) > secondRound.value(4));
    QVERIFY(secondRound.value(4) > secondRound.value(3));

    // Uniform ignores the reading state, the update time and the history together
    RandomComicPreferences uniform;
    uniform.mode = RandomComicMode::Uniform;
    QHash<qint64, int> uniformCounts;
    for (int draw = 0; draw < 4000; ++draw) {
        const auto picked = pickRandomComic(candidate, uniform, history, now, generator);
        QVERIFY(picked.has_value());
        ++uniformCounts[picked->comicId];
    }
    for (qint64 id = 1; id <= 4; ++id)
        QVERIFY2(qAbs(uniformCounts.value(id) - 1000) < 200,
                 qPrintable(QStringLiteral("id %1: %2").arg(id).arg(uniformCounts.value(id))));
}

void UnifiedLibraryOrderTest::leavesOutDeletedComicsWhoseFileIsGone()
{
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/Batman/batman 1.cbz', '/.yacreaderunilibrary/trash/Batman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (11, 2, '/Batman/batman 2.cbz', '/.yacreaderunilibrary/trash/Batman/batman 2.cbz', 2, 'batman 2.cbz', 124, 456)"));

    // only the first row still has its file in `trash`
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));

    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;

    const auto order = OrderBuilder::build(removed);
    QVERIFY(order.failedLibraries.isEmpty());
    QCOMPARE(order.rows.size(), 1);
    QCOMPARE(order.rows.first().comicId, qint64(10));

    // the panel counts the same rows the page lists
    DirectoryModel::LoadOptions options;
    options.content = Content::Trash;
    const auto directories = DirectoryModel::loadDirectories(removed, options);
    QCOMPARE(directories.size(), 2);
    QCOMPARE(directories.at(0).comicCount, 1);
    QCOMPARE(directories.at(0).children.size(), 1);
    QCOMPARE(directories.at(0).children.first().trashDirectory, QString("/Batman"));
    QCOMPARE(directories.at(1).comicCount, 0);
}

void UnifiedLibraryOrderTest::trashRowsReadTheDirectoryTheyWillBeRestoredInto()
{
    // Given a waiting comic whose folder was renamed after it was deleted, one whose folder
    // is gone, and one waiting at the root,
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/OldBatman/batman 1.cbz', '/.yacreaderunilibrary/trash/OldBatman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (11, 2, '/Gone/batman 2.cbz', '/.yacreaderunilibrary/trash/Gone/batman 2.cbz', 99, 'batman 2.cbz', 124, 456)"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (12, 3, '/batman 10.cbz', '/.yacreaderunilibrary/trash/batman 10.cbz', 1, 'batman 10.cbz', 125, 456)"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/OldBatman/batman 1.cbz"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Gone/batman 2.cbz"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/batman 10.cbz"));

    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;

    // When the order is built, Then each row carries where restore will put it: the folder
    // it points at now, the recorded path when that folder is gone, and the root.
    const auto result = OrderBuilder::build(removed);
    QVERIFY(result.failedLibraries.isEmpty());
    QCOMPARE(result.rows.size(), 3);
    QCOMPARE(result.trashDirectories.size(), 2);
    QCOMPARE(result.trashDirectories.at(0).value(10), QString("/Batman"));
    QCOMPARE(result.trashDirectories.at(0).value(11), QString("/Gone"));
    QCOMPARE(result.trashDirectories.at(0).value(12), QString());
    QVERIFY(result.trashDirectories.at(1).isEmpty());
}

void UnifiedLibrarySourcesTest::loadsAPageInTheRequestedOrder()
{
    const auto order = OrderBuilder::build(libraries);
    QVERIFY(order.failedLibraries.isEmpty());

    // a page, not the whole order: the sources follow the slice they are asked for
    const auto page = order.rows.mid(2, 4);
    const auto loaded = loadRows(libraries, page);

    QCOMPARE(loaded.size(), page.size());
    for (qsizetype index = 0; index < loaded.size(); ++index) {
        QCOMPARE(loaded.at(index).row, page.at(index));
        QCOMPARE(static_cast<qint64>(loaded.at(index).comic.file.id.value()), page.at(index).comicId);
        QVERIFY(!loaded.at(index).comic.info.series.isNull());
    }

    // the page mixes both libraries, which is the point of the unified list
    QCOMPARE(loaded.at(0).comic.file.fileName, QString("batman 2.cbz"));
    QCOMPARE(loaded.at(0).row.libraryIndex, 0u);
    QCOMPARE(loaded.at(1).comic.file.fileName, QString("batman 3.cbz"));
    QCOMPARE(loaded.at(1).row.libraryIndex, 1u);
    QCOMPARE(loaded.at(0).comic.info.series.toString(), QString("Batman"));
    QCOMPARE(loaded.at(1).comic.info.series.toString(), QString("Batman"));
}

void UnifiedLibrarySourcesTest::skipsARowThatDisappeared()
{
    const auto order = OrderBuilder::build(libraries);
    auto asked = order.rows;

    const auto removed = asked.at(1);
    QVERIFY(execInLibrary(libraries.at(removed.libraryIndex).dataPath,
                          QString("DELETE FROM comic WHERE id = %1").arg(removed.comicId)));

    const auto loaded = loadRows(libraries, asked);

    QCOMPARE(loaded.size(), asked.size() - 1);
    QCOMPARE(loaded.at(0).row, asked.at(0));
    QCOMPARE(loaded.at(1).row, asked.at(2));
}

void UnifiedLibrarySourcesTest::anUnreadableLibraryLoadsNothing()
{
    const auto missing = makeRef("missing", QDir::cleanPath(root->filePath("missing")));

    QVERIFY(loadRows({ missing }, { RowRef { 0, 1 }, RowRef { 0, 2 } }).isEmpty());

    // a row that points past the library list is skipped, not a crash
    QVERIFY(loadRows(libraries, { RowRef { 7, 1 } }).isEmpty());
}

void UnifiedLibrarySourcesTest::loadsPlaceholdersWithTheirFolder()
{
    QVERIFY(insertPlaceholder(libraries.at(0).dataPath, 103, 2, "Batman", { }, "4"));

    const auto order = OrderBuilder::build(libraries);
    const auto loaded = loadRows(libraries, order.rows);

    QCOMPARE(loaded.size(), order.rows.size());

    int placeholders = 0;
    for (const auto &row : loaded) {
        if (!row.placeholder)
            continue;

        ++placeholders;
        QCOMPARE(static_cast<int>(row.row.kind), static_cast<int>(RowKind::Placeholder));
        QCOMPARE(row.row.folderId, quint64(2));
        QCOMPARE(row.placeholder->id.value(), quint64(103));
        QVERIFY(!row.comic.file.id.value());
    }
    QCOMPARE(placeholders, 1);
}

void UnifiedLibrarySourcesTest::loadsDeletedComics()
{
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/Batman/batman 1.cbz', '/.yacreaderunilibrary/trash/Batman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    // this row has no file in `trash`: the page reads the folder, so it is not listed
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (11, 2, '/Batman/batman 2.cbz', '/.yacreaderunilibrary/trash/Batman/batman 2.cbz', 2, 'batman 2.cbz', 124, 456)"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));

    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;

    const auto order = OrderBuilder::build(removed);
    QVERIFY(order.failedLibraries.isEmpty());
    QCOMPARE(order.rows.size(), 1);
    QCOMPARE(order.rows.first().comicId, qint64(10));

    const auto loaded = loadRows(removed, order.rows);
    QCOMPARE(loaded.size(), 1);
    QCOMPARE(loaded.first().comic.file.path, QString("/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));
    QCOMPARE(loaded.first().comic.file.fileName, QString("batman 1.cbz"));
    QCOMPARE(loaded.first().originalPath, QString("/Batman/batman 1.cbz"));

    UnifiedComicModel model;
    model.setRows(removed, loaded, UnifiedComicModel::RowsKind::Trash);
    QVERIFY(model.isTrashPage());
    QCOMPARE(model.comicSource(), OpenComicSource::Trash);
    // the list shows where the comic lived, the reader opens the copy in trash
    QCOMPARE(model.index(0, ComicModel::Path).data(Qt::DisplayRole).toString(), QString("/Batman/batman 1.cbz"));
    QCOMPARE(model.comicPath(model.index(0, 0)), QDir::cleanPath(removed.first().path + "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));

    // the folder panel lists the libraries, with what each one has waiting
    DirectoryModel::LoadOptions options;
    options.content = Content::Trash;
    const auto directories = DirectoryModel::loadDirectories(removed, options);
    QCOMPARE(directories.size(), 2);
    QCOMPARE(directories.at(0).comicCount, 1);
    QVERIFY(directories.at(0).isTrash);
    QCOMPARE(directories.at(1).comicCount, 0);
}

void UnifiedLibrarySourcesTest::aLinkOutOfTheTrashIsNotATrashComic()
{
    // Given a file that lives outside the library,
    QTemporaryDir outside;
    QVERIFY(outside.isValid());
    const auto outsideFile = QDir(outside.path()).filePath("book.cbz");
    {
        QFile file(outsideFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("x") > 0);
    }

    // and a folder link under the trash that points at it, so the text of a stored path
    // stays inside the trash while the file it names does not,
    const auto link = QDir::cleanPath(libraries.at(0).path + "/.yacreaderunilibrary/trash/escape");
    QVERIFY(QDir().mkpath(QFileInfo(link).absolutePath()));
    if (!createDirectoryLink(link, outside.path()))
        QSKIP("this machine cannot create a directory link for the test");

    const auto storedPath = QStringLiteral("/.yacreaderunilibrary/trash/escape/book.cbz");
    QVERIFY(QFileInfo::exists(QDir::cleanPath(libraries.at(0).path + storedPath)));

    // When the path is resolved for a trash row, it is not a file of this library's trash.
    QVERIFY(trashComicPath(libraries.at(0), storedPath).isEmpty());
    QVERIFY(!trashComicExists(libraries.at(0), storedPath));
}

void UnifiedLibrarySessionTest::buildsTheOrderAndShowsTheFirstPage()
{
    Session session;
    session.setLibraries(libraries);

    QSignalSpy finished(&session, &Session::finished);
    QVERIFY(session.build());
    // a second build while the first is running is refused, not queued by surprise
    QVERIFY(!session.build());

    QVERIFY(finished.wait(30000));
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.first().at(0).toBool(), false);

    QVERIFY(session.hasOrder());
    QCOMPARE(session.pager().rowCount(), 9);

    const auto page = session.currentPage();
    QCOMPARE(page.size(), qsizetype(9));
    QCOMPARE(page.first().comic.file.fileName, QString("alpha 1.cbz"));
    QCOMPARE(page.last().comic.file.fileName, QString("no series.cbz"));
}

void UnifiedLibrarySessionTest::reusesTheOrderUntilALibraryChanges()
{
    Session session;
    session.setLibraries(libraries);

    // there is no order to accept yet, so nothing changes
    session.revalidateOrder();
    QVERIFY(session.needsRebuild());

    QVERIFY(buildAndWait(session));
    QVERIFY(!session.needsRebuild());

    // the application wrote a library: the page stays, the next build is asked for
    session.invalidateOrder();
    QVERIFY(session.needsRebuild());
    QVERIFY(session.hasOrder());
    QVERIFY(buildAndWait(session));
    QVERIFY(!session.needsRebuild());

    // the reader saved its progress, which is no sort key: the order is accepted as it is,
    // so coming back to the list does not scan every library again
    QVERIFY(execInLibrary(libraries.at(0).dataPath, "UPDATE comic_info SET lastTimeOpened = 1234567890"));
    QVERIFY(session.needsRebuild());
    session.revalidateOrder();
    QVERIFY(!session.needsRebuild());
    QCOMPARE(session.pager().rowCount(), 9);

    // another writer changed one of the libraries behind the order
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO folder (id, parentId, name, path) VALUES (20, 1, 'Later', '/Later')"));
    QVERIFY(session.needsRebuild());
}

void UnifiedLibrarySessionTest::keepsThePageAcrossABuild()
{
    Session session(2); // two rows per page, so the nine rows need five pages
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));

    QCOMPARE(session.pager().pageCount(), 5);
    QVERIFY(session.setPage(1));
    QCOMPARE(session.currentPage().first().comic.file.fileName, QString("batman 2.cbz"));

    QVERIFY(buildAndWait(session));

    QCOMPARE(session.pager().page(), 1);
    QCOMPARE(session.currentPage().first().comic.file.fileName, QString("batman 2.cbz"));
}

void UnifiedLibrarySessionTest::appliesANewPageSize()
{
    Session session(4); // four rows per page, so the nine rows need three pages
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));
    QCOMPARE(session.pager().pageCount(), 3);

    QVERIFY(session.setPage(1));
    const auto top = session.currentPage().first();
    QCOMPARE(top.comic.file.fileName, QString("batman 10.cbz"));

    // the setting changed while the order was built: the page size has to be applied and
    // the row on screen has to stay the same one
    QVERIFY(session.setPageSize(2));
    QCOMPARE(session.pageSize(), 2);
    QCOMPARE(session.pager().pageCount(), 5);
    QCOMPARE(session.currentPage().first().comic.file.fileName, top.comic.file.fileName);

    // asking for the size it already has is not a change
    QVERIFY(!session.setPageSize(2));
}

void UnifiedLibrarySessionTest::jumpsToTheFirstAndLastPage()
{
    Session session(2); // two rows per page, so the nine rows need five pages
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));
    QCOMPARE(session.pager().pageCount(), 5);

    QVERIFY(session.lastPage());
    QCOMPARE(session.pager().page(), 4);
    QVERIFY(!session.lastPage());

    QVERIFY(session.firstPage());
    QCOMPARE(session.pager().page(), 0);
    QVERIFY(!session.firstPage());
}

void UnifiedLibrarySessionTest::dropsTheOrderWhenTheLibrariesChange()
{
    Session session;
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));
    QVERIFY(session.hasOrder());

    session.setLibraries({ libraries.at(0) });

    // a row is an index into the library list, so the old order would point at the wrong
    // library now
    QVERIFY(!session.hasOrder());
    QCOMPARE(session.pager().rowCount(), 0);
    QVERIFY(session.currentPage().isEmpty());

    // the same list again is not a change
    QVERIFY(buildAndWait(session));
    session.setLibraries({ libraries.at(0) });
    QVERIFY(session.hasOrder());
}

void UnifiedLibrarySessionTest::switchingContentRebuildsTheOrder()
{
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/Batman/batman 1.cbz', '/.yacreaderunilibrary/trash/Batman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));

    Session session;
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));
    QCOMPARE(session.pager().rowCount(), 9);

    // The deleted items are another table: the same libraries read another order, and the
    // session must not keep the one it built for the comics.
    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;
    session.setLibraries(removed);
    QVERIFY(session.needsRebuild());
    QVERIFY(buildAndWait(session));

    QCOMPARE(session.pager().rowCount(), 1);
    QCOMPARE(session.currentPage().first().comic.file.fileName, QString("batman 1.cbz"));
    QCOMPARE(session.currentPage().first().originalPath, QString("/Batman/batman 1.cbz"));

    // and back: leaving the deleted items restores the comics of the libraries
    session.setLibraries(libraries);
    QVERIFY(session.needsRebuild());
    QVERIFY(buildAndWait(session));
    QCOMPARE(session.pager().rowCount(), 9);
}

void UnifiedLibrarySessionTest::aRebuildForAnotherPageStopsTheBuildInFlight()
{
    // Given the order of the comics is still being built and the reader opens the Trash,
    // When the session is asked for the trash order, Then the build of the page that is gone
    // is cancelled and the trash is read instead of waiting for it.
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/Batman/batman 1.cbz', '/.yacreaderunilibrary/trash/Batman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));

    Session session;
    session.setLibraries(libraries);
    QVERIFY(session.build());
    QVERIFY(session.isBuilding());

    // The page changes while that build is still in flight.
    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;
    session.setLibraries(removed);
    session.rebuild();

    QVERIFY(session.isBuilding());
    QVERIFY(session.isCancelling());

    // The pending build finishes, and it read the trash, not the comics.
    QTRY_VERIFY_WITH_TIMEOUT(session.hasOrder(), 30000);
    QCOMPARE(session.pager().rowCount(), 1);
    QCOMPARE(session.currentPage().first().comic.file.fileName, QString("batman 1.cbz"));

    // Cancelling stops the read, not the cleanup: a connection a cancelled build
    // opened must be gone, or changing pages on a large library leaks one.
    const auto readConnectionsLeft = [](const QString &dataPath) {
        const QString prefix = QDir::cleanPath(QDir(dataPath).filePath(QStringLiteral("library.ydb"))) + QStringLiteral("#read");
        int left = 0;
        for (const QString &name : QSqlDatabase::connectionNames()) {
            if (name.startsWith(prefix))
                ++left;
        }
        return left;
    };
    QTRY_COMPARE_WITH_TIMEOUT(readConnectionsLeft(libraries.at(0).dataPath), 0, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(readConnectionsLeft(libraries.at(1).dataPath), 0, 5000);
}

void UnifiedLibrarySessionTest::reportsALibraryThatCannotBeRead()
{
    auto withMissing = libraries;
    withMissing.append(makeRef("missing", QDir::cleanPath(root->filePath("missing"))));

    Session session;
    session.setLibraries(withMissing);
    QSignalSpy failed(&session, &Session::failedLibrariesChanged);
    QVERIFY(buildAndWait(session));

    QCOMPARE(session.failedLibraries(), QStringList({ "missing" }));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.first().at(0).toStringList(), QStringList({ "missing" }));

    // the readable libraries are still there
    QCOMPARE(session.pager().rowCount(), 9);
}

void UnifiedLibrarySessionTest::forgetsALibraryThatWasFixed()
{
    // The library does not exist yet, so the first build names it as unreadable.
    const auto latePath = QDir::cleanPath(root->filePath("late"));
    auto withLate = libraries;
    withLate.append(makeRef("late", latePath));

    Session session;
    session.setLibraries(withLate);
    QSignalSpy failed(&session, &Session::failedLibrariesChanged);
    QVERIFY(buildAndWait(session));
    QCOMPARE(session.failedLibraries(), QStringList({ "late" }));

    // It is readable now, and a stale warning would be worse than none. The list did not
    // change, so only the rebuild can clear it.
    createLibrary(latePath);
    QVERIFY(buildAndWait(session));

    QVERIFY(session.failedLibraries().isEmpty());
    QCOMPARE(failed.count(), 2);
    QVERIFY(failed.last().at(0).toStringList().isEmpty());
}

void UnifiedLibrarySessionTest::reportsProgress()
{
    Session session;
    session.setLibraries(libraries);
    QSignalSpy progress(&session, &Session::progress);
    QVERIFY(buildAndWait(session));

    // The libraries are read at the same time and the signal is emitted from those threads,
    // so it reaches the spy through the event queue: it can still be on its way when the
    // build has finished. The delivery order across two threads is not the emission order,
    // so the highest count is what says every library was reported once.
    QTRY_COMPARE(progress.count(), libraries.size());
    int reported = 0;
    for (const auto &call : std::as_const(progress))
        reported = std::max(reported, call.at(0).toInt());
    QCOMPARE(reported, static_cast<int>(libraries.size()));
    QCOMPARE(progress.first().at(1).toInt(), static_cast<int>(libraries.size()));
}

void UnifiedLibrarySessionTest::rebuildRunsAgain()
{
    Session session;
    session.setLibraries(libraries);

    QSignalSpy finished(&session, &Session::finished);
    QVERIFY(session.build());
    // asked for while the first build runs, so it has to run once more afterwards
    session.rebuild();

    QVERIFY(finished.wait(30000));
    QVERIFY(finished.wait(30000));
    QCOMPARE(finished.count(), 2);
    QVERIFY(session.hasOrder());
    QCOMPARE(session.pager().rowCount(), 9);
}

void UnifiedLibrarySessionTest::anInvalidatedBuildIsNotTheCurrentOrder()
{
    Session session;
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));
    QVERIFY(session.isOrderCurrent());

    // Given a build is running, When the order is invalidated (a library was written),
    // Then the build that finishes does not stamp it as current: it may not have read the write.
    QVERIFY(session.build());
    QVERIFY(session.isBuilding());
    session.invalidateOrder();
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBuilding(), 30000);

    QVERIFY(!session.isOrderCurrent());
    QVERIFY(session.needsRebuild());
    // the rows stay on screen, they are just not the answer for the current files
    QCOMPARE(session.pager().rowCount(), 9);

    // The next build reads the files again and is current.
    QVERIFY(buildAndWait(session));
    QVERIFY(session.isOrderCurrent());
}

void UnifiedLibrarySessionTest::cancelWithoutABuildKeepsTheOrder()
{
    Session session;
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));

    session.cancel();

    QVERIFY(!session.isBuilding());
    QVERIFY(session.hasOrder());
    QCOMPARE(session.pager().rowCount(), 9);
}

void UnifiedLibrarySessionTest::anEmptyLibraryHasAnEmptyPage()
{
    Session session;
    session.setLibraries({ });
    QVERIFY(buildAndWait(session));

    QVERIFY(session.hasOrder());
    QCOMPARE(session.pager().rowCount(), 0);
    QCOMPARE(session.pager().pageCount(), 1);
    QVERIFY(session.currentPage().isEmpty());
}

void UnifiedLibrarySessionTest::searchFindsRowsInEveryLibrary()
{
    Session session;
    session.setLibraries(libraries);

    const auto result = searchAndWait(session, "series:Batman");

    QVERIFY(!result.invalidFilter);
    QCOMPARE(result.rows.size(), qsizetype(5));
    QCOMPARE(result.rows.first().comic.file.fileName, QString("batman 1.cbz"));
    // the third row comes from the second library
    QCOMPARE(result.rows.at(2).row.libraryIndex, 1u);
}

void UnifiedLibrarySessionTest::onlyTheLastSearchIsDelivered()
{
    Session session;
    session.setLibraries(libraries);

    QSignalSpy finished(&session, &Session::searchFinished);
    session.search("series:Batman");
    session.search("series:Saga");

    QVERIFY(finished.wait(30000));
    QTest::qWait(50); // a stale second result would arrive right after the first

    QCOMPARE(finished.count(), 1);
    const auto result = finished.first().at(0).value<SearchResult>();
    QStringList names;
    for (const auto &row : result.rows)
        names.append(row.comic.file.fileName);
    QCOMPARE(names, QStringList({ "saga 1.cbz", "saga extra.cbz" }));
}

void UnifiedLibrarySessionTest::aLibraryChangeDropsTheSearchThatWasRunning()
{
    Session session;
    session.setLibraries(libraries);

    // A search is looking at the two libraries of the fixture when the list is replaced:
    // its rows are indexed by position, so they belong to a list the session no longer has.
    QSignalSpy finished(&session, &Session::searchFinished);
    session.search("series:Batman");
    session.setLibraries({ libraries.at(1) });

    QTest::qWait(100); // the result of the old search arrives after this point, if at all
    QCOMPARE(finished.count(), 0);

    // The list that replaced it is the one the next search reads.
    session.search("series:Batman");
    QVERIFY(finished.wait(30000));
    QCOMPARE(finished.count(), 1);

    const auto result = finished.first().at(0).value<SearchResult>();
    QStringList names;
    for (const auto &row : result.rows) {
        QCOMPARE(row.row.libraryIndex, 0u);
        names.append(row.comic.file.fileName);
    }
    QCOMPARE(names, QStringList({ "batman 3.cbz", "batman 11.cbz" }));
}

void UnifiedLibrarySessionTest::aSearchCancelledAfterItFinishedIsNotDelivered()
{
    Session session;
    session.setLibraries(libraries);

    QSignalSpy finished(&session, &Session::searchFinished);

    // Given the search has read the libraries but its result was not delivered yet: the
    // main thread is held, so the worker finishes first and the result stays queued.
    session.search("series:Batman");
    QThread::msleep(300);

    // When the reader clears the field, Then the result already on its way is dropped.
    session.cancelSearch();
    QTest::qWait(100);
    QCOMPARE(finished.count(), 0);
}

void UnifiedLibrarySessionTest::searchReportsAnInvalidFilter()
{
    Session session;
    session.setLibraries(libraries);

    const auto result = searchAndWait(session, "series:(batman");

    QVERIFY(result.invalidFilter);
    QVERIFY(result.rows.isEmpty());
}

void UnifiedLibrarySessionTest::limitsTheOrderToOneLibrary()
{
    Session session;
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));
    QCOMPARE(session.pager().rowCount(), 9);

    session.setLibraryFilter(1);
    QVERIFY(session.libraryFilter().has_value());
    QCOMPARE(session.pager().rowCount(), 4); // second library: batman 3, batman 11, alpha 1, saga extra
    QCOMPARE(session.pager().page(), 0);

    const auto page = session.currentPage();
    QCOMPARE(page.size(), qsizetype(4));
    for (const auto &row : page)
        QCOMPARE(row.row.libraryIndex, 1u);
    QCOMPARE(page.first().comic.file.fileName, QString("alpha 1.cbz"));

    // the same filter asked for again is not a change
    session.setPage(0);
    session.setLibraryFilter(1);
    QCOMPARE(session.pager().rowCount(), 4);
}

void UnifiedLibrarySessionTest::goesBackToEveryLibraryAfterAFilter()
{
    Session session;
    session.setLibraries(libraries);
    QVERIFY(buildAndWait(session));

    session.setLibraryFilter(0);
    QCOMPARE(session.pager().rowCount(), 5); // first library: batman 1, 2, 10 and saga 1, no series

    session.setLibraryFilter(std::nullopt);
    QVERIFY(!session.libraryFilter().has_value());
    QCOMPARE(session.pager().rowCount(), 9);
    QCOMPARE(session.currentPage().size(), qsizetype(9));

    // a filter set before the first order only takes effect when the build finishes
    Session other;
    other.setLibraries(libraries);
    other.setLibraryFilter(1);
    QVERIFY(buildAndWait(other));
    QCOMPARE(other.pager().rowCount(), 4);
}

void UnifiedLibrarySessionTest::narrowsToARestoreDirectoryAndItsSubdirectories()
{
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/Batman/batman 1.cbz', '/.yacreaderunilibrary/trash/Batman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (11, 2, '/Batman/Vol 10/batman 2.cbz', '/.yacreaderunilibrary/trash/Batman/Vol 10/batman 2.cbz', 4, 'batman 2.cbz', 124, 456)"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (12, 3, '/Saga/batman 10.cbz', '/.yacreaderunilibrary/trash/Saga/batman 10.cbz', 3, 'batman 10.cbz', 125, 456)"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/Vol 10/batman 2.cbz"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Saga/batman 10.cbz"));

    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;

    Session session;
    session.setLibraries(removed);
    QVERIFY(buildAndWait(session));
    QCOMPARE(session.pager().rowCount(), 3);
    QVERIFY(session.isOrderCurrent());

    // Given the page is narrowed to /Batman, When it is applied, Then its subdirectory is
    // kept and /Saga is not.
    session.setTrashDirectoryFilter("/Batman");
    QCOMPARE(session.pager().rowCount(), 2);
    QCOMPARE(session.currentPage().size(), qsizetype(2));

    session.setTrashDirectoryFilter("/Batman/Vol 10");
    QCOMPARE(session.pager().rowCount(), 1);
    QCOMPARE(session.currentPage().first().comic.file.fileName, QString("batman 2.cbz"));

    // An empty filter brings the whole trash back.
    session.setTrashDirectoryFilter(QString());
    QCOMPARE(session.pager().rowCount(), 3);

    // A write makes the order old; a build makes it current again.
    session.invalidateOrder();
    QVERIFY(!session.isOrderCurrent());
    QVERIFY(buildAndWait(session));
    QVERIFY(session.isOrderCurrent());
    QCOMPARE(session.pager().rowCount(), 3);
}

void UnifiedComicModelTest::showsThePageInOrder()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows.mid(0, 4));

    UnifiedComicModel model;
    model.setRows(libraries, page);

    // the model holds the page, not the whole order
    QCOMPARE(model.rowCount(), 4);
    QCOMPARE(model.index(0, 0).data(ComicModel::FileNameRole).toString(), QString("alpha 1.cbz"));
    QCOMPARE(model.index(0, 0).data(ComicModel::SeriesRole).toString(), QString("Alpha"));
    QCOMPARE(model.index(3, 0).data(ComicModel::FileNameRole).toString(), QString("batman 3.cbz"));
}

void UnifiedComicModelTest::readsTheCoverOfTheLibraryOfTheRow()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);

    // "alpha 1.cbz" lives in the second library, so its cover is there and not in the first
    const auto covers = LibraryPaths::libraryCoversFolderPath(libraries.at(1).path);
    QVERIFY(QDir().mkpath(covers));
    QFile cover(QDir(covers).filePath("hash-3.jpg"));
    QVERIFY(cover.open(QIODevice::WriteOnly));
    cover.close();

    const auto row = indexOfFileName(model, "alpha 1.cbz");
    QVERIFY(row >= 0);

    const auto expected = QUrl::fromLocalFile(LibraryPaths::coverPath(libraries.at(1).path, "hash-3"));
    QCOMPARE(model.index(row, 0).data(ComicModel::CoverPathRole).toUrl(), expected);
    QCOMPARE(model.getCoverUrlPathForComicHash("hash-3"), expected);

    // a comic whose cover file is missing shows the fallback instead of a broken image
    const auto noCover = indexOfFileName(model, "batman 1.cbz");
    QVERIFY(noCover >= 0);
    QCOMPARE(model.index(noCover, 0).data(ComicModel::CoverPathRole).toUrl(),
             QUrl(QStringLiteral("qrc:/images/unavailableCover.png")));
}

void UnifiedComicModelTest::fallsBackToALibraryThatHasTheCover()
{
    // The same file sits in two libraries. The row of the first one comes first, but only
    // the second library has its cover, which must not leave that row without an image.
    QVERIFY(execInLibrary(libraries.at(0).dataPath, "UPDATE comic_info SET hash = 'hash-9' WHERE id = 1"));
    QVERIFY(execInLibrary(libraries.at(1).dataPath, "UPDATE comic_info SET hash = 'hash-9' WHERE id = 1"));

    const auto secondCovers = LibraryPaths::libraryCoversFolderPath(libraries.at(1).path);
    QVERIFY(QDir().mkpath(secondCovers));
    QFile cover(QDir(secondCovers).filePath("hash-9.jpg"));
    QVERIFY(cover.open(QIODevice::WriteOnly));
    cover.close();

    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);

    const auto row = indexOfFileName(model, "batman 1.cbz");
    QVERIFY(row >= 0);
    QCOMPARE(model.libraryPathForRow(row), libraries.at(0).path);

    const auto secondCover = LibraryPaths::coverPath(libraries.at(1).path, "hash-9");
    QCOMPARE(model.index(row, 0).data(ComicModel::CoverPathRole).toUrl(), QUrl::fromLocalFile(secondCover));
    QCOMPARE(model.getCoverUrlPathForComicHash("hash-9"), QUrl::fromLocalFile(secondCover));
    QCOMPARE(model.getPaths(model.getCurrentPath()).at(row), secondCover);

    // As soon as the first library has it too, it wins again: the choice stays stable.
    const auto firstCovers = LibraryPaths::libraryCoversFolderPath(libraries.at(0).path);
    QVERIFY(QDir().mkpath(firstCovers));
    QFile ownCover(QDir(firstCovers).filePath("hash-9.jpg"));
    QVERIFY(ownCover.open(QIODevice::WriteOnly));
    ownCover.close();

    model.setRows(libraries, page);
    QCOMPARE(model.index(row, 0).data(ComicModel::CoverPathRole).toUrl(),
             QUrl::fromLocalFile(LibraryPaths::coverPath(libraries.at(0).path, "hash-9")));
}

void UnifiedComicModelTest::givesTheFlowTheCoverOfEachRow()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);

    const auto covers = LibraryPaths::libraryCoversFolderPath(libraries.at(1).path);
    QVERIFY(QDir().mkpath(covers));
    QFile cover(QDir(covers).filePath("hash-3.jpg"));
    QVERIFY(cover.open(QIODevice::WriteOnly));
    cover.close();

    // The classic flow loads files, so it cannot use CoverPathRole: every row has to get
    // the path of its own library, not the one of the library the window has loaded.
    const auto paths = model.getPaths(model.getCurrentPath());
    QCOMPARE(paths.size(), model.rowCount());

    const auto row = indexOfFileName(model, "alpha 1.cbz");
    QVERIFY(row >= 0);
    QCOMPARE(paths.at(row), LibraryPaths::coverPath(libraries.at(1).path, "hash-3"));

    const auto noCover = indexOfFileName(model, "batman 1.cbz");
    QVERIFY(noCover >= 0);
    QCOMPARE(paths.at(noCover), QStringLiteral(":/images/unavailableCover.png"));
}

void UnifiedComicModelTest::mixesLibrariesInOneModel()
{
    const auto order = OrderBuilder::build(libraries);
    // batman 2 comes from the first library and batman 3 from the second, back to back
    const auto page = loadRows(libraries, order.rows.mid(2, 2));

    UnifiedComicModel model;
    model.setRows(libraries, page);

    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(model.libraryPathForRow(0), libraries.at(0).path);
    QCOMPARE(model.libraryPathForRow(1), libraries.at(1).path);
    // compare: the two comics are launched with the library of their own row
    QCOMPARE(model.libraryIdForRow(0), libraries.at(0).legacyId);
    QCOMPARE(model.libraryIdForRow(1), libraries.at(1).legacyId);

    QCOMPARE(model.comicPath(model.index(0, 0)),
             QDir::cleanPath(libraries.at(0).path + "/Folder/batman 2.cbz"));
    QCOMPARE(model.comicPath(model.index(1, 0)),
             QDir::cleanPath(libraries.at(1).path + "/Folder/batman 3.cbz"));

    // an index outside the page has no library and no path
    QVERIFY(model.libraryPathForRow(2).isEmpty());
    QCOMPARE(model.libraryIdForRow(2), qulonglong(0));
    QVERIFY(model.comicPath(model.index(2, 0)).isEmpty());
}

void UnifiedComicModelTest::namesTheLibraryOfEveryRow()
{
    const auto order = OrderBuilder::build(libraries);
    // batman 2 comes from the first library and batman 3 from the second
    const auto page = loadRows(libraries, order.rows.mid(2, 2));

    UnifiedComicModel model;
    model.setRows(libraries, page);

    QCOMPARE(model.libraryNameForRow(0), QString("first"));
    QCOMPARE(model.libraryNameForRow(1), QString("second"));
    QCOMPARE(model.index(0, 0).data(ComicModel::LibraryNameRole).toString(), QString("first"));
    QCOMPARE(model.index(1, 0).data(ComicModel::LibraryNameRole).toString(), QString("second"));

    // The Library column comes after the calculated ones, so no existing column moves.
    QVERIFY(model.showsLibraryColumn());
    QCOMPARE(model.columnCount(), static_cast<int>(ComicModel::Library) + 1);
    QCOMPARE(model.headerData(ComicModel::Library, Qt::Horizontal, Qt::DisplayRole).toString(),
             QString("Library"));
    QCOMPARE(model.index(1, ComicModel::Library).data(Qt::DisplayRole).toString(), QString("second"));
    QCOMPARE(model.index(1, ComicModel::Library).data(Qt::TextAlignmentRole),
             QVariant(Qt::AlignLeft | Qt::AlignVCenter));

    model.clearUnifiedPage();
    QVERIFY(!model.showsLibraryColumn());
    QCOMPARE(model.columnCount(), static_cast<int>(ComicModel::State) + 1);
}

void UnifiedComicModelTest::editsTheRatingColumnOfARow()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows.mid(0, 2));

    UnifiedComicModel model;
    model.setRows(libraries, page);

    // A page is edited like a folder: the rating column of a row with a file is editable.
    const auto rating = model.index(0, ComicModel::Rating);
    QVERIFY(model.flags(rating) & Qt::ItemIsEnabled);
    QVERIFY(model.flags(rating) & Qt::ItemIsSelectable);
    QVERIFY(model.flags(rating) & Qt::ItemIsEditable);

    // Dragging stays off: a row id means something only in the library it came from.
    QVERIFY(!(model.flags(rating) & Qt::ItemIsDragEnabled));
    QCOMPARE(model.flags(QModelIndex()), Qt::ItemFlags());
}

void UnifiedComicModelTest::supportsTheEditsOfItsOwnLibrary()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows.mid(0, 2));

    UnifiedComicModel model;
    model.setRows(libraries, page);
    const auto index = model.index(0, 0);

    // Reading state, rating, favorites, deleting metadata and deleting the file are written
    // to the database of the row, so they are offered just like in a folder.
    QVERIFY(model.supports(index, ComicAction::Open));
    QVERIFY(model.supports(index, ComicAction::OpenContainingFolder));
    QVERIFY(model.supports(index, ComicAction::ShowInLibrary));
    QVERIFY(model.supports(index, ComicAction::SetReadState));
    QVERIFY(model.supports(index, ComicAction::DeleteMetadata));
    QVERIFY(model.supports(index, ComicAction::AddToFavorites));
    QVERIFY(model.supports(index, ComicAction::ChangeFile));
    // The type is written to the library of the row, like the read state: the page as a
    // whole keeps its own view override, which is not this action.
    QVERIFY(model.supports(index, ComicAction::SetType));

    // These still need the database or the folder of the loaded library, which is not the
    // library of every row, or row ids that are unique across libraries.
    QVERIFY(!model.supports(index, ComicAction::SaveCover));
    QVERIFY(!model.supports(index, ComicAction::EditMetadata));
    QVERIFY(!model.supports(index, ComicAction::AddToList));
    QVERIFY(!model.supports(index, ComicAction::AssignNumbers));
    QVERIFY(!model.supports(index, ComicAction::SetCustomCover));
    QVERIFY(!model.supports(index, ComicAction::RemoveFromFolder));
    QVERIFY(!model.supports(QModelIndex(), ComicAction::Open));
}

void UnifiedComicModelTest::recycleIsOfferedOnlyOnTrashRows()
{
    // Given a page of comics of the libraries,
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows.mid(0, 1));
    UnifiedComicModel model;
    model.setRows(libraries, page);

    // When the page is not the Trash, Then it does not offer the computer's recycle bin.
    QVERIFY(!model.isTrashPage());
    QVERIFY(!model.supports(model.index(0, 0), ComicAction::Recycle));

    // Given a page of a waiting comic,
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/Batman/batman 1.cbz', '/.yacreaderunilibrary/trash/Batman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));
    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;
    const auto trashOrder = OrderBuilder::build(removed);
    const auto rows = loadRows(removed, trashOrder.rows);
    QVERIFY(!rows.isEmpty());
    model.setRows(removed, rows, UnifiedComicModel::RowsKind::Trash);

    // Then the Trash row offers recycling next to restoring and erasing it for good.
    QVERIFY(model.isTrashPage());
    const auto index = model.index(0, 0);
    QVERIFY(model.supports(index, ComicAction::Recycle));
    QVERIFY(model.supports(index, ComicAction::Restore));
    QVERIFY(model.supports(index, ComicAction::DeletePermanently));
    QVERIFY(!model.supports(index, ComicAction::ChangeFile));
    QVERIFY(!model.supports(QModelIndex(), ComicAction::Recycle));
}

void UnifiedComicModelTest::showsTheTemporaryTypeOfThePage()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows.mid(0, 2));

    UnifiedComicModel model;
    model.setRows(libraries, page);

    const auto comic = model.getComic(model.index(0, 0));
    QVERIFY(comic.has_value());
    const auto libraryType = comic->info.type.value<YACReader::FileType>();
    QCOMPARE(model.data(model.index(0, ComicModel::Type), ComicModel::TypeRole).value<YACReader::FileType>(), libraryType);

    QSignalSpy spy(&model, &QAbstractItemModel::dataChanged);
    model.setTypeOverride(YACReader::FileType::Manga);

    QCOMPARE(spy.count(), 1);
    for (int row = 0; row < model.rowCount(); ++row) {
        QCOMPARE(model.data(model.index(row, ComicModel::Type), ComicModel::TypeRole).value<YACReader::FileType>(), YACReader::FileType::Manga);
        QCOMPARE(model.data(model.index(row, ComicModel::Type), Qt::DisplayRole).value<YACReader::FileType>(), YACReader::FileType::Manga);
    }

    // The override of the page is not a write: the row still holds the type of its library.
    const auto unchanged = model.getComic(model.index(0, 0));
    QVERIFY(unchanged.has_value());
    QCOMPARE(unchanged->info.type.value<YACReader::FileType>(), libraryType);

    model.setTypeOverride(std::nullopt);
    QCOMPARE(model.data(model.index(0, ComicModel::Type), ComicModel::TypeRole).value<YACReader::FileType>(), libraryType);
}

void UnifiedComicModelTest::aTypeWrittenToALibraryIsStillThereAfterItsDatabaseIsReopened()
{
    // Given two libraries whose comics are all typed as Comic,
    const auto &target = libraries.first();
    QCOMPARE(rootTypeIn(target.dataPath), YACReader::FileType::Comic);
    QCOMPARE(comicInfoIn(target.dataPath, 1)->type.value<YACReader::FileType>(), YACReader::FileType::Comic);

    // When a type is written to that library alone,
    QVERIFY(DBHelper::writeTypeToLibrary(target.path, YACReader::FileType::Manga));

    // Then a fresh connection reads Manga for its root folder and every comic, while the
    // other library is untouched. Setting the type of one library is a database write, not
    // the temporary type of the All libraries page.
    QCOMPARE(rootTypeIn(target.dataPath), YACReader::FileType::Manga);
    for (qint64 id = 1; id <= 5; ++id)
        QCOMPARE(comicInfoIn(target.dataPath, id)->type.value<YACReader::FileType>(), YACReader::FileType::Manga);

    QCOMPARE(rootTypeIn(libraries.at(1).dataPath), YACReader::FileType::Comic);
    QCOMPARE(comicInfoIn(libraries.at(1).dataPath, 1)->type.value<YACReader::FileType>(), YACReader::FileType::Comic);
}

void UnifiedComicModelTest::aFolderTypeWrittenToALibraryReachesItsComics()
{
    // Given the Batman folder (id 2) of the first library, with its comics and a nested
    // folder whose type is Comic,
    const auto &target = libraries.first();
    QCOMPARE(folderTypeIn(target.dataPath, 2), YACReader::FileType::Comic);
    QCOMPARE(folderTypeIn(target.dataPath, 4), YACReader::FileType::Comic);

    // When the type of that folder is written through the database helper, as the folder
    // menu does on every page,
    QString connectionName;
    bool written = false;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(target.dataPath);
        connectionName = db.connectionName();
        db.transaction();
        written = DBHelper::updateFolderTreeType(2, db, YACReader::FileType::Manga) && db.commit();
    }
    QSqlDatabase::removeDatabase(connectionName);
    QVERIFY(written);

    // Then the folder, its nested folder and its comics read Manga from a fresh connection.
    QCOMPARE(folderTypeIn(target.dataPath, 2), YACReader::FileType::Manga);
    QCOMPARE(folderTypeIn(target.dataPath, 4), YACReader::FileType::Manga);
    for (qint64 id = 1; id <= 3; ++id)
        QCOMPARE(comicInfoIn(target.dataPath, id)->type.value<YACReader::FileType>(), YACReader::FileType::Manga);

    // The folders and comics of the other library are left alone.
    QCOMPARE(folderTypeIn(libraries.at(1).dataPath, 2), YACReader::FileType::Comic);
    QCOMPARE(comicInfoIn(libraries.at(1).dataPath, 1)->type.value<YACReader::FileType>(), YACReader::FileType::Comic);
}

void UnifiedComicModelTest::writesTheRatingToTheLibraryOfTheRow()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);

    // Comic 2 of the first library and comic 2 of the second one are both on the page, and
    // a comic_info id is only unique inside its own library.
    const auto batman2 = indexOfFileName(model, "batman 2.cbz");
    const auto batman11 = indexOfFileName(model, "batman 11.cbz");
    QVERIFY(batman2 >= 0);
    QVERIFY(batman11 >= 0);
    QCOMPARE(model.libraryPathForRow(batman2), libraries.at(0).path);
    QCOMPARE(model.libraryPathForRow(batman11), libraries.at(1).path);

    model.updateRating(4, model.index(batman2, 0));

    QCOMPARE(model.index(batman2, 0).data(ComicModel::RatingRole).toInt(), 4);
    // the row of the other library that shares the id was not touched in memory
    QCOMPARE(model.index(batman11, 0).data(ComicModel::RatingRole).toInt(), 0);

    const auto first = comicInfoIn(libraries.at(0).dataPath, 2);
    const auto second = comicInfoIn(libraries.at(1).dataPath, 2);
    QVERIFY(first.has_value());
    QVERIFY(second.has_value());
    QCOMPARE(first->rating, 4);
    QCOMPARE(second->rating, 0);
}

void UnifiedComicModelTest::writesTheTypeToTheLibraryOfTheRow()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);

    // batman 2 is comic 2 of the first library, batman 3 is comic 1 of the second one: two
    // rows of two libraries, written by one call.
    const auto batman2 = indexOfFileName(model, "batman 2.cbz");
    const auto batman3 = indexOfFileName(model, "batman 3.cbz");
    QVERIFY(batman2 >= 0);
    QVERIFY(batman3 >= 0);
    QCOMPARE(model.libraryPathForRow(batman2), libraries.at(0).path);
    QCOMPARE(model.libraryPathForRow(batman3), libraries.at(1).path);

    const QList<QModelIndex> selection { model.index(batman2, 0), model.index(batman3, 0) };
    model.setComicsType(selection, YACReader::FileType::Manga);

    // the page shows the type that was just written
    QCOMPARE(model.index(batman2, ComicModel::Type).data(ComicModel::TypeRole).value<YACReader::FileType>(), YACReader::FileType::Manga);
    QCOMPARE(model.index(batman3, ComicModel::Type).data(ComicModel::TypeRole).value<YACReader::FileType>(), YACReader::FileType::Manga);

    const auto first = comicInfoIn(libraries.at(0).dataPath, 2);
    const auto second = comicInfoIn(libraries.at(1).dataPath, 1);
    QVERIFY(first.has_value());
    QVERIFY(second.has_value());
    QCOMPARE(first->type.value<YACReader::FileType>(), YACReader::FileType::Manga);
    QCOMPARE(second->type.value<YACReader::FileType>(), YACReader::FileType::Manga);

    // every other row of both libraries keeps the type it had
    QCOMPARE(comicInfoIn(libraries.at(0).dataPath, 1)->type.value<YACReader::FileType>(), YACReader::FileType::Comic);
    QCOMPARE(comicInfoIn(libraries.at(1).dataPath, 2)->type.value<YACReader::FileType>(), YACReader::FileType::Comic);
}

void UnifiedComicModelTest::setsTheReadStateInTheLibraryOfTheRow()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);

    const auto batman2 = indexOfFileName(model, "batman 2.cbz"); // first library, comic 2
    const auto batman3 = indexOfFileName(model, "batman 3.cbz"); // second library, comic 1
    QVERIFY(batman2 >= 0);
    QVERIFY(batman3 >= 0);

    const QList<QModelIndex> selection { model.index(batman2, 0), model.index(batman3, 0) };
    model.setComicsRead(selection, YACReader::Read);

    QCOMPARE(model.index(batman2, 0).data(ComicModel::ReadColumnRole).toBool(), true);
    QCOMPARE(model.index(batman3, 0).data(ComicModel::ReadColumnRole).toBool(), true);

    const auto first = comicInfoIn(libraries.at(0).dataPath, 2);
    const auto second = comicInfoIn(libraries.at(1).dataPath, 1);
    QVERIFY(first.has_value());
    QVERIFY(second.has_value());
    QCOMPARE(first->read, true);
    QCOMPARE(second->read, true);
    // the other rows of both libraries keep their state
    QCOMPARE(comicInfoIn(libraries.at(0).dataPath, 1)->read, false);
    QCOMPARE(comicInfoIn(libraries.at(1).dataPath, 2)->read, false);
}

void UnifiedComicModelTest::readsTheFavoriteStateOfTheLibraryOfTheRow()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);

    const auto batman2 = indexOfFileName(model, "batman 2.cbz");
    const auto batman11 = indexOfFileName(model, "batman 11.cbz");
    QVERIFY(batman2 >= 0);
    QVERIFY(batman11 >= 0);

    QVERIFY(!model.isFavorite(model.index(batman2, 0)));
    model.addComicsToFavorites({ model.index(batman2, 0) });

    // The favorite is stored in the library of the row, and the comic with the same id in
    // the other library is not a favorite.
    QVERIFY(model.isFavorite(model.index(batman2, 0)));
    QVERIFY(!model.isFavorite(model.index(batman11, 0)));
}

void UnifiedComicModelTest::opensTheComicOfItsOwnLibrary()
{
    const auto order = OrderBuilder::build(libraries);
    // batman 2 comes from the first library and batman 3 from the second
    const auto page = loadRows(libraries, order.rows.mid(2, 2));

    UnifiedComicModel model;
    model.setRows(libraries, page);

    const auto comic = model.getComic(model.index(1, 0));
    QVERIFY(comic.has_value());
    QCOMPARE(comic->file.fileName, QString("batman 3.cbz"));
    QCOMPARE(static_cast<qint64>(comic->file.id.value()), page.at(1).row.comicId);
}

void UnifiedComicModelTest::goesBackToASingleLibraryModel()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows.mid(0, 2));

    UnifiedComicModel model;
    model.setRows(libraries, page);
    QVERIFY(model.isUnifiedPage());
    QVERIFY(!model.supports(model.index(0, 0), ComicAction::EditMetadata));
    QCOMPARE(model.libraryIdForRow(0), libraries.at(page.at(0).row.libraryIndex).legacyId);

    model.clearUnifiedPage();
    QVERIFY(!model.isUnifiedPage());
    QCOMPARE(model.libraryIdForRow(0), qulonglong(0));

    // the rows are a folder of the loaded library again, so the actions come back
    QVERIFY(model.supports(model.index(0, 0), ComicAction::EditMetadata));
}

void UnifiedComicModelTest::showsPlaceholdersWithoutAFile()
{
    QVERIFY(insertPlaceholder(libraries.at(0).dataPath, 105, 2, "Batman", { }, "4"));

    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);

    int row = -1;
    for (int index = 0; index < model.rowCount(); ++index) {
        if (std::holds_alternative<ComicRecordCase::Placeholder>(model.record(model.index(index, 0)))) {
            row = index;
            break;
        }
    }
    QVERIFY(row >= 0);

    const auto index = model.index(row, 0);
    // a placeholder has no file: it can be shown in its library and removed from its folder,
    // but not opened, edited, or deleted from a disk it has no file on
    QVERIFY(!model.supports(index, ComicAction::Open));
    QVERIFY(model.supports(index, ComicAction::ShowInLibrary));
    QVERIFY(model.supports(index, ComicAction::RemoveFromFolder));
    QVERIFY(!model.supports(index, ComicAction::ChangeFile));
    // a placeholder has no comic_info, so it has no type to write
    QVERIFY(!model.supports(index, ComicAction::SetType));
    QVERIFY(model.comicPath(index).isEmpty());
    QVERIFY(!model.getComic(index).has_value());
    QVERIFY(index.data(ComicModel::FileNameRole).toString().isEmpty());
    QVERIFY(!index.data(ComicModel::ShortTitleWithoutNumberOrFileNameRole).toString().isEmpty());
    // no cover key, so the delegate gets the placeholder image
    QCOMPARE(index.data(ComicModel::CoverPathRole).toUrl(), QUrl(QStringLiteral("qrc:/images/unavailableCover.png")));
}

void UnifiedComicModelTest::removesMissingComicsFromTheFolderOfTheirLibrary()
{
    // One expected issue in each library, in the folder that asks for it.
    QVERIFY(insertPlaceholder(libraries.at(0).dataPath, 105, 2, "Batman", { }, "4"));
    QVERIFY(insertPlaceholder(libraries.at(1).dataPath, 205, 2, "Batman", { }, "4"));

    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows);

    UnifiedComicModel model;
    model.setRows(libraries, page);
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);

    QList<QModelIndex> placeholders;
    for (int row = 0; row < model.rowCount(); ++row) {
        const auto index = model.index(row, 0);
        if (std::holds_alternative<ComicRecordCase::Placeholder>(model.record(index)))
            placeholders.append(index);
    }
    QCOMPARE(placeholders.size(), qsizetype(2));
    QCOMPARE(model.libraryPathForRow(placeholders.at(0).row()), libraries.at(0).path);
    QCOMPARE(model.libraryPathForRow(placeholders.at(1).row()), libraries.at(1).path);

    // the comics of both libraries are kept, and so is the library name of every remaining
    // row: dropping the placeholders must not shift it
    const auto comicsBefore = countInLibrary(libraries.at(0).dataPath, "SELECT COUNT(*) FROM comic");
    const auto otherComicsBefore = countInLibrary(libraries.at(1).dataPath, "SELECT COUNT(*) FROM comic");
    QCOMPARE(comicsBefore, 5);
    QCOMPARE(otherComicsBefore, 4);

    const auto rowsBefore = model.rowCount();
    model.removeMissingComicsFromFolder(placeholders);

    QCOMPARE(model.rowCount(), rowsBefore - 2);
    for (int row = 0; row < model.rowCount(); ++row) {
        const auto index = model.index(row, 0);
        QVERIFY(!std::holds_alternative<ComicRecordCase::Placeholder>(model.record(index)));

        // every remaining row still names the library of its own comic: a row that kept the
        // data of the placeholder above it would give the path of another library
        const auto library = std::find_if(libraries.cbegin(), libraries.cend(), [&](const LibraryRef &ref) {
            return ref.dataPath == model.databasePathForRow(row);
        });
        QVERIFY(library != libraries.cend());
        QCOMPARE(model.libraryNameForRow(row), library->name);
        QVERIFY(model.comicPath(index).startsWith(library->path + QLatin1Char('/')));
    }

    // each expected issue left the folder of its own library, and no comic was removed
    for (const auto &library : std::as_const(libraries)) {
        QCOMPARE(countInLibrary(library.dataPath, "SELECT COUNT(*) FROM folder_placeholder"), 0);
        QCOMPARE(countInLibrary(library.dataPath, "SELECT COUNT(*) FROM placeholder"), 0);
    }
    QCOMPARE(countInLibrary(libraries.at(0).dataPath, "SELECT COUNT(*) FROM comic"), comicsBefore);
    QCOMPARE(countInLibrary(libraries.at(1).dataPath, "SELECT COUNT(*) FROM comic"), otherComicsBefore);

    // the folder of the first library still holds its comics
    QCOMPARE(countInLibrary(libraries.at(0).dataPath, "SELECT COUNT(*) FROM comic WHERE parentId = 2"), 3);
}

void UnifiedSearchTest::findsComicsInEveryLibrary()
{
    const auto result = search(libraries, "series:Batman");

    QVERIFY(result.failedLibraries.isEmpty());
    QVERIFY(!result.invalidFilter);
    QVERIFY(!result.saturated);
    QCOMPARE(result.rows.size(), qsizetype(5));

    QStringList names;
    for (const auto &row : result.rows)
        names.append(row.comic.file.fileName);

    QCOMPARE(names, QStringList({ "batman 1.cbz", "batman 2.cbz", "batman 3.cbz", "batman 10.cbz", "batman 11.cbz" }));

    // batman 3 lives in the second library, between two rows of the first one
    QCOMPARE(result.rows.at(0).row.libraryIndex, 0u);
    QCOMPARE(result.rows.at(1).row.libraryIndex, 0u);
    QCOMPARE(result.rows.at(2).row.libraryIndex, 1u);
    QCOMPARE(result.rows.at(3).row.libraryIndex, 0u);
    QCOMPARE(result.rows.at(4).row.libraryIndex, 1u);
}

void UnifiedSearchTest::ordersLikeTheUnifiedList()
{
    const auto order = OrderBuilder::build(libraries);
    const auto loaded = loadRows(libraries, order.rows);

    QStringList expected;
    for (const auto &row : loaded) {
        if (row.comic.info.series.toString() == "Batman")
            expected.append(row.comic.file.fileName);
    }

    const auto result = search(libraries, "series:Batman");
    QStringList actual;
    for (const auto &row : result.rows)
        actual.append(row.comic.file.fileName);

    QCOMPARE(actual, expected);
}

void UnifiedSearchTest::reportsAnInvalidFilter()
{
    // the expression does not parse yet, which is not an error while the user types
    const auto result = search(libraries, "series:(batman");

    QVERIFY(result.invalidFilter);
    QVERIFY(result.rows.isEmpty());
    QVERIFY(result.failedLibraries.isEmpty());
}

void UnifiedSearchTest::skipsALibraryThatCannotBeRead()
{
    auto withMissing = libraries;
    withMissing.append(makeRef("missing", QDir::cleanPath(root->filePath("missing"))));

    const auto result = search(withMissing, "series:Batman");

    QCOMPARE(result.failedLibraries, QStringList({ "missing" }));
    QCOMPARE(result.rows.size(), qsizetype(5));
}

void UnifiedSearchTest::capsEachLibraryAtTheSearchLimit()
{
    // more matches than one search returns, so the result has to say it is not complete
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM n WHERE x < 510) "
                          "INSERT INTO comic_info (id, hash, title, series, number) "
                          "SELECT 1000 + x, 'bulk-' || x, 'Bulk', 'Zeta', x FROM n"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM n WHERE x < 510) "
                          "INSERT INTO comic (id, parentId, comicInfoId, fileName, path) "
                          "SELECT 1000 + x, 2, 1000 + x, 'z' || x || '.cbz', '/Batman/z' || x || '.cbz' FROM n"));

    const auto result = search(libraries, "Zeta");

    QVERIFY(result.saturated);
    QCOMPARE(result.rows.size(), qsizetype(SearchComicsLimit));
    QCOMPARE(result.rows.first().comic.info.number.toString(), QString("1"));
    QCOMPARE(result.rows.last().comic.info.number.toString(), QString("500"));
}

void UnifiedSearchTest::cancellationKeepsNoRows()
{
    std::atomic_bool cancelled { true };

    const auto result = search(libraries, "Batman", &cancelled);
    QVERIFY(result.cancelled);
    QVERIFY(result.rows.isEmpty());
}

void UnifiedSearchTest::findsDeletedComics()
{
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/Batman/batman 1.cbz', '/.yacreaderunilibrary/trash/Batman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    // no file for this row: the search shows the same rows as the page, which reads the folder
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (11, 2, '/Batman/batman 2.cbz', '/.yacreaderunilibrary/trash/Batman/batman 2.cbz', 2, 'batman 2.cbz', 124, 456)"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));

    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;

    const auto result = search(removed, "series:Batman");
    QVERIFY(result.failedLibraries.isEmpty());
    QVERIFY(!result.invalidFilter);
    QCOMPARE(result.rows.size(), qsizetype(1));
    QCOMPARE(result.rows.first().comic.file.fileName, QString("batman 1.cbz"));
    // the search reads storedPath through the temporary comic view, not originalPath
    QCOMPARE(result.rows.first().comic.file.path, QString("/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));
}

// Paging is pure arithmetic on the built order, so it needs no library on disk.
class UnifiedLibraryPagerTest : public QObject
{
    Q_OBJECT
private slots:
    void emptyOrderHasOneEmptyPage();
    void pageCountIncludesTheLastPartialPage();
    void slicesTheOrderIntoPages();
    void setPageClampsToTheBounds();
    void nextAndPreviousStopAtTheEnds();
    void setOrderKeepsTheFirstVisibleRow();
    void setOrderFallsBackWhenTheAnchorIsGone();
    void showRowFindsThePageOfARow();
    void rowIdentityIncludesTheLibrary();
    void changingThePageSizeKeepsTheTopRow();
    void rowsAroundAddsOnePageOnEachSide();
};

void UnifiedLibraryPagerTest::emptyOrderHasOneEmptyPage()
{
    Pager pager;

    QCOMPARE(pager.rowCount(), 0);
    QCOMPARE(pager.pageCount(), 1);
    QCOMPARE(pager.page(), 0);
    QVERIFY(pager.atFirstPage());
    QVERIFY(pager.atLastPage());
    QVERIFY(pager.currentRows().isEmpty());
    QVERIFY(!pager.next());
    QVERIFY(!pager.previous());
}

void UnifiedLibraryPagerTest::pageCountIncludesTheLastPartialPage()
{
    QCOMPARE(Pager(makeRows(0), 500).pageCount(), 1);
    QCOMPARE(Pager(makeRows(1), 500).pageCount(), 1);
    QCOMPARE(Pager(makeRows(500), 500).pageCount(), 1);
    QCOMPARE(Pager(makeRows(501), 500).pageCount(), 2);
    QCOMPARE(Pager(makeRows(1000), 500).pageCount(), 2);
    QCOMPARE(Pager(makeRows(1001), 500).pageCount(), 3);
}

void UnifiedLibraryPagerTest::slicesTheOrderIntoPages()
{
    Pager pager(makeRows(1200), 500);

    QCOMPARE(pager.currentRows().size(), qsizetype(500));
    QCOMPARE(pager.currentRows().first().comicId, qint64(1));

    QVERIFY(pager.next());
    QCOMPARE(pager.page(), 1);
    QCOMPARE(pager.currentRows().size(), qsizetype(500));
    QCOMPARE(pager.currentRows().first().comicId, qint64(501));

    QVERIFY(pager.next());
    QCOMPARE(pager.page(), 2);
    QVERIFY(pager.atLastPage());
    QCOMPARE(pager.currentRows().size(), qsizetype(200));
    QCOMPARE(pager.currentRows().first().comicId, qint64(1001));
    QCOMPARE(pager.currentRows().last().comicId, qint64(1200));
}

void UnifiedLibraryPagerTest::setPageClampsToTheBounds()
{
    Pager pager(makeRows(1200), 500);

    QVERIFY(pager.setPage(99));
    QCOMPARE(pager.page(), 2);
    QVERIFY(!pager.setPage(99));

    QVERIFY(pager.setPage(-3));
    QCOMPARE(pager.page(), 0);
    QVERIFY(!pager.setPage(-3));
}

void UnifiedLibraryPagerTest::nextAndPreviousStopAtTheEnds()
{
    Pager pager(makeRows(10), 5); // two pages

    QVERIFY(!pager.previous());
    QCOMPARE(pager.page(), 0);

    QVERIFY(pager.next());
    QCOMPARE(pager.page(), 1);
    QVERIFY(pager.atLastPage());

    QVERIFY(!pager.next());
    QCOMPARE(pager.page(), 1);

    QVERIFY(pager.previous());
    QCOMPARE(pager.page(), 0);
    QVERIFY(pager.atFirstPage());
}

void UnifiedLibraryPagerTest::setOrderKeepsTheFirstVisibleRow()
{
    Pager pager(makeRows(1200), 500);
    QVERIFY(pager.setPage(1));
    QCOMPARE(pager.currentRows().first().comicId, qint64(501));

    // a whole page appears before the first visible row, so its page number doubles
    auto shifted = makeRows(500, 1);
    shifted.append(makeRows(1200, 0));
    pager.setOrder(shifted);

    QCOMPARE(pager.page(), 2);
    QCOMPARE(pager.currentRows().first().comicId, qint64(501));
}

void UnifiedLibraryPagerTest::setOrderFallsBackWhenTheAnchorIsGone()
{
    Pager pager(makeRows(1200), 500);
    QVERIFY(pager.setPage(2));
    QCOMPARE(pager.currentRows().first().comicId, qint64(1001));

    // the anchored row is gone and the order shrinks to two pages
    pager.setOrder(makeRows(600));

    QCOMPARE(pager.page(), 1);
    QVERIFY(pager.atLastPage());
    QCOMPARE(pager.rowCount(), 600);
}

void UnifiedLibraryPagerTest::showRowFindsThePageOfARow()
{
    Pager pager(makeRows(1200), 500);

    QVERIFY(pager.showRow(RowRef { 0, 1100 }));
    QCOMPARE(pager.page(), 2);

    QVERIFY(!pager.showRow(RowRef { 0, 5000 }));
    QCOMPARE(pager.page(), 2);

    QCOMPARE(pager.indexOf(RowRef { 0, 1 }), 0);
    QCOMPARE(pager.indexOf(RowRef { 0, 5000 }), -1);
}

void UnifiedLibraryPagerTest::changingThePageSizeKeepsTheTopRow()
{
    QList<RowRef> order;
    for (int index = 0; index < 20; ++index)
        order.append(RowRef { 0, index });

    Pager pager(order, 5);
    QVERIFY(pager.setPage(2));
    const auto top = order.at(10);

    // the row that was at the top is on screen, on the page that now holds it
    pager.setPageSize(4);
    QCOMPARE(pager.pageSize(), 4);
    QCOMPARE(pager.pageCount(), 5);
    QVERIFY(pager.currentRows().contains(top));

    // a size below one is one, not a division by zero
    pager.setPageSize(0);
    QCOMPARE(pager.pageSize(), 1);
    QCOMPARE(pager.page(), 8);
    QCOMPARE(pager.currentRows().first().comicId, qint64(8));

    // an empty order still has its single empty page
    Pager empty;
    empty.setPageSize(2);
    QCOMPARE(empty.page(), 0);
    QCOMPARE(empty.pageCount(), 1);
}

void UnifiedLibraryPagerTest::rowsAroundAddsOnePageOnEachSide()
{
    QList<RowRef> order;
    for (int index = 0; index < 20; ++index)
        order.append(RowRef { 0, index });

    Pager pager(order, 5); // four pages
    QCOMPARE(pager.pageCount(), 4);

    // a row in the second page: the window is the first three pages
    QCOMPARE(pager.windowStart(7), 0);
    QCOMPARE(pager.rowsAround(7).size(), qsizetype(15));

    // the window keeps the row at a known offset, which is how the reader gets position
    QCOMPARE(pager.rowsAround(7).at(7 - pager.windowStart(7)).comicId, order.at(7).comicId);

    // the last page has no page after it
    QCOMPARE(pager.windowStart(19), 10);
    QCOMPARE(pager.rowsAround(19).size(), qsizetype(10));

    QVERIFY(pager.rowsAround(-1).isEmpty());
    QVERIFY(pager.rowsAround(20).isEmpty());
}

void UnifiedLibraryPagerTest::rowIdentityIncludesTheLibrary()
{
    // comic.id is per library, so comic 1 of another library is a different row
    const Pager pager(makeRows(10, 0), 5);
    QCOMPARE(pager.indexOf(RowRef { 0, 1 }), 0);
    QCOMPARE(pager.indexOf(RowRef { 1, 1 }), -1);
}

void UnifiedComicModelTest::readsTheHistoryRowsWithTheHistoryOfTheirLibrary()
{
    const auto order = OrderBuilder::build(libraries);
    const auto page = loadRows(libraries, order.rows.mid(0, 3));

    UnifiedComicModel model;
    model.setRows(libraries, page, UnifiedComicModel::RowsKind::History);

    // the page still mixes libraries (the library column, the covers and the file paths of a
    // row all depend on it), but the reader is told to walk the history of the row's library
    QVERIFY(model.isUnifiedPage());
    QCOMPARE(model.comicSource(), YACReader::OpenComicSource::History);
    QCOMPARE(model.libraryPathForRow(0), libraries.at(page.at(0).row.libraryIndex).path);

    model.clearUnifiedPage();
    QVERIFY(!model.isUnifiedPage());
    QCOMPARE(model.comicSource(), YACReader::OpenComicSource::Folder);
}

void UnifiedDirectoryModelTest::everyLibraryStartsWithItsRootRow()
{
    const auto rows = DirectoryModel::loadDirectories(libraries);

    QCOMPARE(rows.size(), qsizetype(2)); // one root per library

    QVERIFY(rows.at(0).isLibraryRoot);
    QCOMPARE(rows.at(0).name, QString("first"));
    QCOMPARE(rows.at(0).folderId, qulonglong(1));
    QCOMPARE(rows.at(0).libraryIndex, 0u);

    QVERIFY(rows.at(1).isLibraryRoot);
    QCOMPARE(rows.at(1).name, QString("second"));
    QCOMPARE(rows.at(1).libraryIndex, 1u);
}

void UnifiedDirectoryModelTest::aLibraryHoldsTheFolderTreeOfItsLibrary()
{
    const auto rows = DirectoryModel::loadDirectories(libraries);

    const auto &first = rows.at(0);
    // the root of the fixture holds no comic of its own: it is still a row, it just says so
    QCOMPARE(first.comicCount, 0);

    // the folders of the library are under the library, ordered by name
    QCOMPARE(first.children.size(), qsizetype(2));
    QCOMPARE(first.children.at(0).name, QString("Batman"));
    QCOMPARE(first.children.at(0).relativePath, QString("/Batman"));
    QCOMPARE(first.children.at(0).comicCount, 3);
    QCOMPARE(first.children.at(1).name, QString("Saga"));
    QCOMPARE(first.children.at(1).comicCount, 2);

    // and the nested folders are under their own folder, like the path tree
    const auto &batman = first.children.at(0);
    QCOMPARE(batman.children.size(), qsizetype(3));
    QCOMPARE(batman.children.at(0).name, QString("Vol 1"));
    QCOMPARE(batman.children.at(0).relativePath, QString("/Batman/Vol 1"));
    QCOMPARE(batman.children.at(1).name, QString("Vol 2"));
    QCOMPARE(batman.children.at(2).name, QString("Vol 10"));
    QCOMPARE(batman.children.at(0).comicCount, 0);

    // the second library starts again with its own folders
    QCOMPARE(rows.at(1).children.size(), qsizetype(1));
    QCOMPARE(rows.at(1).children.at(0).name, QString("Batman"));
    QCOMPARE(rows.at(1).children.at(0).comicCount, 4);
}

void UnifiedDirectoryModelTest::theModelIsATreeOfLibrariesAndFolders()
{
    DirectoryModel model;
    model.setRows(DirectoryModel::loadDirectories(libraries));

    // Every row has to be reachable through index() and to answer the same parent: a folder
    // that sits between one child and the next must not be found by a range of nodes.
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);

    QCOMPARE(model.rowCount(QModelIndex()), 2);

    const auto first = model.index(0, 0);
    QVERIFY(first.isValid());
    QCOMPARE(model.rowCount(first), 2);

    const auto batman = model.index(0, 0, first);
    QVERIFY(batman.isValid());
    QCOMPARE(model.rowAt(batman).name, QString("Batman"));
    QCOMPARE(model.parent(batman), first);
    QCOMPARE(model.rowCount(batman), 3);

    const auto volume = model.index(0, 0, batman);
    QVERIFY(volume.isValid());
    QCOMPARE(model.rowAt(volume).name, QString("Vol 1"));
    QCOMPARE(model.parent(volume), batman);

    // The sibling that follows a folder with children: its node is not the next node, and it
    // still has to be the second row of the library.
    const auto saga = model.index(1, 0, first);
    QVERIFY(saga.isValid());
    QCOMPARE(model.rowAt(saga).name, QString("Saga"));
    QCOMPARE(model.parent(saga), first);
    QCOMPARE(model.rowCount(saga), 0);

    // a row read out of the model is the row itself, not its subtree: the tree lives in the
    // indexes, and copying it into every row would copy the whole tree at every depth
    QVERIFY(model.rowAt(first).children.isEmpty());

    // the rows the window looks for
    QCOMPARE(model.indexOfLibrary(1), model.index(1, 0));
    QVERIFY(!model.indexOfLibrary(2).isValid());
    QCOMPARE(model.indexOf("first", 2), batman);
    QCOMPARE(model.indexOf("first", 6), volume); // Vol 1
    QCOMPARE(model.indexOf("first", 4), model.index(2, 0, batman)); // Vol 10
    QVERIFY(!model.indexOf("first", 999).isValid());
}

void UnifiedDirectoryModelTest::findsTheRowOfAFolderByItsLibraryPath()
{
    DirectoryModel model;
    model.setRows(DirectoryModel::loadDirectories(libraries));

    // Both libraries have a folder with id 2 called Batman: the path is what tells them apart.
    const auto first = model.indexOfPath(libraries.at(0).path, 2);
    const auto second = model.indexOfPath(libraries.at(1).path, 2);
    QVERIFY(first.isValid());
    QVERIFY(second.isValid());
    QVERIFY(first != second);
    QCOMPARE(model.rowAt(first).libraryName, QString("first"));
    QCOMPARE(model.rowAt(second).libraryName, QString("second"));

    // the root of a library is folder 1 of its path
    QCOMPARE(model.rowAt(model.indexOfPath(libraries.at(1).path, 1)).name, QString("second"));

    QVERIFY(!model.indexOfPath(QStringLiteral("/not/a/library"), 2).isValid());
    QVERIFY(!model.indexOfPath(libraries.at(0).path, 999).isValid());
}

void UnifiedDirectoryModelTest::listsOnlyTheFoldersThatHoldComics()
{
    DirectoryModel::LoadOptions options;
    options.onlyFoldersHoldingComics = true;
    const auto rows = DirectoryModel::loadDirectories(libraries, options);

    QCOMPARE(rows.size(), qsizetype(2));
    QVERIFY(rows.at(0).isLibraryRoot);

    // one row per folder that holds a comic, flat under the library: the nested folders of
    // the fixture hold none, so they are not rows of their own
    const auto &first = rows.at(0);
    QCOMPARE(first.children.size(), qsizetype(2));
    QCOMPARE(first.children.at(0).name, QString("Batman"));
    QCOMPARE(first.children.at(0).comicCount, 3);
    QVERIFY(first.children.at(0).children.isEmpty());
    QCOMPARE(first.children.at(1).name, QString("Saga"));
    QCOMPARE(first.children.at(1).comicCount, 2);

    QCOMPARE(rows.at(1).children.size(), qsizetype(1));
    QCOMPARE(rows.at(1).children.at(0).name, QString("Batman"));
}

void UnifiedDirectoryModelTest::readsTheCoverOfEachFolder()
{
    // The folder table already carries the hash of the cover the folder grid shows: the rows
    // read it with the folders, so a page of cards needs no query of its own.
    QVERIFY(execInLibrary(libraries.at(0).dataPath, "UPDATE folder SET firstChildHash = 'hash-batman' WHERE id IN (1, 2)"));

    DirectoryModel::LoadOptions options;
    options.onlyFoldersHoldingComics = true;
    const auto rows = DirectoryModel::loadDirectories(libraries, options);

    // The root of a library shows the cover of its first child, which is the hash the root
    // folder carries itself.
    QCOMPARE(rows.at(0).coverHash, QString("hash-batman"));
    QCOMPARE(rows.at(0).children.at(0).coverHash, QString("hash-batman")); // Batman
    QCOMPARE(rows.at(0).children.at(1).coverHash, QString()); // Saga: the empty folder shape
}

void UnifiedDirectoryModelTest::theAllItemsRowIsNotAFolder()
{
    // The all-items page is named by one row of the folder panel. The row opens nothing, so
    // it is not selectable and has no path, no count and no children: it only names the page.
    DirectoryRow row;
    row.name = "All items";
    row.isAllItems = true;

    DirectoryModel model;
    model.setRows({ row });

    QCOMPARE(model.rowCount(), 1);
    const auto index = model.index(0, 0);
    QCOMPARE(index.data().toString(), QString("All items"));
    QCOMPARE(index.data(Qt::ToolTipRole).toString(), QString());
    QVERIFY(index.flags() & Qt::ItemIsEnabled);
    QVERIFY(!(index.flags() & Qt::ItemIsSelectable));
    QVERIFY(!(index.flags() & Qt::ItemIsEditable));
    QCOMPARE(model.rowCount(index), 0);
    QVERIFY(model.rowAt(index).isAllItems);
    QVERIFY(!model.rowAt(index).isLibraryRoot);
}

void UnifiedDirectoryModelTest::readsOneLibraryWithoutNamingItAgain()
{
    // the single-library scope: one library, and no row that repeats which one
    DirectoryModel::LoadOptions options;
    options.onlyLibrary = 1u;
    options.includeLibraryRoot = false;
    const auto rows = DirectoryModel::loadDirectories(libraries, options);

    QCOMPARE(rows.size(), qsizetype(1));
    QCOMPARE(rows.at(0).name, QString("Batman"));
    QCOMPARE(rows.at(0).libraryIndex, 1u);
    QCOMPARE(rows.at(0).comicCount, 4);
}

void UnifiedDirectoryModelTest::readsOneLibraryWithoutItsRootWhenTheRootHoldsNothing()
{
    // The flat list of one library: the root of the fixture holds no comic, so there is
    // nothing to open at the root and no row that would open nothing.
    DirectoryModel::LoadOptions options;
    options.onlyLibrary = 0u;
    options.includeLibraryRoot = false;
    options.onlyFoldersHoldingComics = true;
    const auto rows = DirectoryModel::loadDirectories(libraries, options);

    QCOMPARE(rows.size(), qsizetype(2));
    QVERIFY(!rows.at(0).isLibraryRoot);
    QCOMPARE(rows.at(0).name, QString("Batman"));
    QCOMPARE(rows.at(1).name, QString("Saga"));
}

void UnifiedDirectoryModelTest::keepsTheRootOfOneLibraryWhenItHoldsComics()
{
    // A comic directly in the library root: the flat list has to be able to open it, so the
    // root is the first row, before the folders. It holds no children: the folders below are
    // siblings, not folders nested under it.
    QVERIFY(insertComic(libraries.at(0).dataPath, 10, 1, "Alpha", { }, "1", "alpha 1.cbz"));

    DirectoryModel::LoadOptions options;
    options.onlyLibrary = 0u;
    options.includeLibraryRoot = false;
    options.onlyFoldersHoldingComics = true;
    const auto rows = DirectoryModel::loadDirectories(libraries, options);

    QCOMPARE(rows.size(), qsizetype(3));
    QVERIFY(rows.at(0).isLibraryRoot);
    QCOMPARE(rows.at(0).folderId, qulonglong(1));
    QCOMPARE(rows.at(0).name, QString("first"));
    QCOMPARE(rows.at(0).comicCount, 1);
    QVERIFY(rows.at(0).children.isEmpty());

    // the folders that hold comics follow it, in path order
    QCOMPARE(rows.at(1).name, QString("Batman"));
    QCOMPARE(rows.at(2).name, QString("Saga"));
}

void UnifiedDirectoryModelTest::reportsALibraryThatCannotBeRead()
{
    auto withMissing = libraries;
    withMissing.append(makeRef("missing", QDir::cleanPath(root->filePath("missing"))));

    QStringList failed;
    const auto rows = DirectoryModel::loadDirectories(withMissing, { }, &failed);

    QCOMPARE(failed, QStringList({ "missing" }));
    QCOMPARE(rows.size(), qsizetype(2)); // the readable libraries are still there
}

void UnifiedDirectoryModelTest::buildsTheRestoreDirectoriesOfTheTrash()
{
    // Given three comics waiting under /Batman, /Batman/Vol 10 and /Saga,
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (10, 1, '/Batman/batman 1.cbz', '/.yacreaderunilibrary/trash/Batman/batman 1.cbz', 2, 'batman 1.cbz', 123, 456)"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (11, 2, '/Batman/Vol 10/batman 2.cbz', '/.yacreaderunilibrary/trash/Batman/Vol 10/batman 2.cbz', 4, 'batman 2.cbz', 124, 456)"));
    QVERIFY(execInLibrary(libraries.at(0).dataPath,
                          "INSERT INTO trash_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, trashedAt, size) "
                          "VALUES (12, 3, '/Saga/batman 10.cbz', '/.yacreaderunilibrary/trash/Saga/batman 10.cbz', 3, 'batman 10.cbz', 125, 456)"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/batman 1.cbz"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Batman/Vol 10/batman 2.cbz"));
    QVERIFY(writeTrashComicFile(libraries.at(0), "/.yacreaderunilibrary/trash/Saga/batman 10.cbz"));

    auto removed = libraries;
    removed[0].content = Content::Trash;
    removed[1].content = Content::Trash;

    // When the panel is read, Then the path tree hangs the restore directories under each
    // library and counts the comics of their subdirectories.
    DirectoryModel::LoadOptions options;
    options.content = Content::Trash;
    const auto rows = DirectoryModel::loadDirectories(removed, options);

    QCOMPARE(rows.size(), qsizetype(2)); // one library root per library
    QVERIFY(rows.at(0).isTrash);
    QCOMPARE(rows.at(0).comicCount, 3);
    QCOMPARE(rows.at(0).children.size(), 2); // /Batman, /Saga

    const auto &batman = rows.at(0).children.at(0);
    QVERIFY(batman.isTrashDirectory);
    QCOMPARE(batman.trashDirectory, QString("/Batman"));
    QCOMPARE(batman.comicCount, 2); // batman 1 and its Vol 10
    QCOMPARE(batman.children.size(), 1);
    QCOMPARE(batman.children.first().trashDirectory, QString("/Batman/Vol 10"));
    QCOMPARE(batman.children.first().comicCount, 1);
    QCOMPARE(rows.at(0).children.at(1).trashDirectory, QString("/Saga"));
    QCOMPARE(rows.at(1).comicCount, 0);

    // The flat list keeps the same directories, sorted, after the row of their library.
    options.onlyFoldersHoldingComics = true;
    const auto flat = DirectoryModel::loadDirectories(removed, options);
    QCOMPARE(flat.size(), qsizetype(5));
    QVERIFY(flat.at(0).isLibraryRoot);
    QCOMPARE(flat.at(1).trashDirectory, QString("/Batman"));
    QCOMPARE(flat.at(2).trashDirectory, QString("/Batman/Vol 10"));
    QCOMPARE(flat.at(3).trashDirectory, QString("/Saga"));
    QVERIFY(flat.at(4).isLibraryRoot);
    QCOMPARE(flat.at(4).libraryIndex, 1u);
}

void UnifiedPanelPlanTest::singleLibraryPathTreeIsTheFolderTree()
{
    // One library, path tree: the old folder browsing, with the tree that is loaded.
    PanelInput input;
    input.view = PanelView::PathTree;
    input.everyLibrary = false;

    const auto plan = planPanel(input);

    QVERIFY(plan.kind == PanelPlan::Kind::FolderTree);
    QVERIFY(plan.showsFolders());
    QVERIFY(!plan.readDirectories);
    QVERIFY(!plan.rowNamesHistory);
}

void UnifiedPanelPlanTest::everyLibraryPathTreeListsTheLibraries()
{
    // Every library, path tree: the libraries are the top folders, so the panel reads the
    // directories model, each library with its root row.
    PanelInput input;
    input.view = PanelView::PathTree;
    input.everyLibrary = true;

    const auto plan = planPanel(input);

    QVERIFY(plan.kind == PanelPlan::Kind::Directories);
    QVERIFY(plan.readDirectories);
    QVERIFY(plan.includeLibraryRoot);
    QVERIFY(!plan.rootRowNeedsComics);
}

void UnifiedPanelPlanTest::theTrashPageKeepsTheDirectoriesPanel()
{
    // Given the Trash page of one library, when the folder panel is asked what to show,
    // Then it is the list of library trash rows, not the folder tree of the loaded library.
    PanelInput input;
    input.view = PanelView::PathTree;
    input.everyLibrary = false;
    input.trash = true;

    const auto plan = planPanel(input);

    QVERIFY(plan.kind == PanelPlan::Kind::Directories);
    QVERIFY(plan.readDirectories);
    QVERIFY(plan.includeLibraryRoot);
    QVERIFY(contentPage(input) == ContentPage::None);

    // All directories is the same list in the trash.
    input.view = PanelView::AllDirectories;
    QVERIFY(planPanel(input).kind == PanelPlan::Kind::Directories);

    // All items keeps its single page row.
    input.view = PanelView::AllItems;
    QVERIFY(planPanel(input).kind == PanelPlan::Kind::AllItemsRow);
}

void UnifiedPanelPlanTest::allDirectoriesUsesTheDirectoriesModel_data()
{
    QTest::addColumn<bool>("everyLibrary");
    QTest::addColumn<bool>("includeLibraryRoot");
    QTest::addColumn<bool>("rootRowNeedsComics");

    QTest::newRow("every library") << true << true << false;
    QTest::newRow("one library") << false << false << true;
}

void UnifiedPanelPlanTest::allDirectoriesUsesTheDirectoriesModel()
{
    QFETCH(bool, everyLibrary);
    QFETCH(bool, includeLibraryRoot);
    QFETCH(bool, rootRowNeedsComics);

    PanelInput input;
    input.view = PanelView::AllDirectories;
    input.everyLibrary = everyLibrary;

    const auto plan = planPanel(input);

    QVERIFY(plan.kind == PanelPlan::Kind::Directories);
    QVERIFY(plan.showsFolders());
    QVERIFY(plan.readDirectories);
    QCOMPARE(plan.includeLibraryRoot, includeLibraryRoot);
    // the all-libraries list keeps the library name as the header of its group; only a
    // single library can leave the root row out
    QCOMPARE(plan.rootRowNeedsComics, rootRowNeedsComics);
}

void UnifiedPanelPlanTest::allItemsListsThePageRow_data()
{
    QTest::addColumn<bool>("everyLibrary");

    QTest::newRow("every library") << true;
    QTest::newRow("one library") << false;
}

void UnifiedPanelPlanTest::allItemsListsThePageRow()
{
    QFETCH(bool, everyLibrary);

    PanelInput input;
    input.view = PanelView::AllItems;
    input.everyLibrary = everyLibrary;

    const auto plan = planPanel(input);

    QVERIFY(plan.kind == PanelPlan::Kind::AllItemsRow);
    QVERIFY(!plan.showsFolders());
    QVERIFY(!plan.readDirectories);
    QVERIFY(!plan.rowNamesHistory);
}

void UnifiedPanelPlanTest::theHistoryNamesTheRow()
{
    // The reading history is shown over the same page: the row says what is on screen.
    PanelInput input;
    input.view = PanelView::AllItems;
    input.everyLibrary = true;
    input.historyActive = true;

    const auto plan = planPanel(input);

    QVERIFY(plan.kind == PanelPlan::Kind::AllItemsRow);
    QVERIFY(plan.rowNamesHistory);
}

void UnifiedPanelPlanTest::contentPageOfTheRootOfEachView()
{
    // The content area is not a second tree: the folders the panel lists are the cards of
    // the page it roots at.
    PanelInput input;

    input.view = PanelView::PathTree;
    input.everyLibrary = true;
    QVERIFY(contentPage(input) == ContentPage::Libraries);

    // the path tree of one library stays the folder browsing it always was
    input.everyLibrary = false;
    QVERIFY(contentPage(input) == ContentPage::None);

    // all directories means the same in both scopes
    input.view = PanelView::AllDirectories;
    input.everyLibrary = true;
    QVERIFY(contentPage(input) == ContentPage::Folders);
    input.everyLibrary = false;
    QVERIFY(contentPage(input) == ContentPage::Folders);

    // the all-items list is its own page, in both scopes
    input.view = PanelView::AllItems;
    input.everyLibrary = true;
    QVERIFY(contentPage(input) == ContentPage::None);
    input.everyLibrary = false;
    QVERIFY(contentPage(input) == ContentPage::None);

    // the history owns the content area while it is on
    input.view = PanelView::AllDirectories;
    input.historyActive = true;
    QVERIFY(contentPage(input) == ContentPage::None);
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    int status = 0;
    {
        UnifiedLibraryOrderTest test;
        status |= QTest::qExec(&test, argc, argv);
    }
    {
        UnifiedLibrarySourcesTest test;
        status |= QTest::qExec(&test, argc, argv);
    }
    {
        UnifiedLibrarySessionTest test;
        status |= QTest::qExec(&test, argc, argv);
    }
    {
        UnifiedDirectoryModelTest test;
        status |= QTest::qExec(&test, argc, argv);
    }
    {
        UnifiedPanelPlanTest test;
        status |= QTest::qExec(&test, argc, argv);
    }
    {
        UnifiedComicModelTest test;
        status |= QTest::qExec(&test, argc, argv);
    }
    {
        UnifiedSearchTest test;
        status |= QTest::qExec(&test, argc, argv);
    }
    {
        UnifiedLibraryPagerTest test;
        status |= QTest::qExec(&test, argc, argv);
    }

    return status;
}

#include "main.moc"

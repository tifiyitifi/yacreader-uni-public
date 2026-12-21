#include "data_base_management.h"
#include "yacreader_global.h"

#include <QDir>
#include <QFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

using namespace YACReader;

class DatabaseMigrationTest : public QObject
{
    Q_OBJECT
private slots:
    void migratesReadingListsAndLabels();
    void failedMigrationRollsBack();
    void failedOlderUpgradeRollsBack();
    void newLibraryUsesEntryTables();
    void upgradesHistoricalSchemas_data();
    void upgradesHistoricalSchemas();
    void historyIndexIsAddedOnce();
    void upgradesLibraryWithoutHistoryIndex();
    void webtoonJoinsColumnIsAddedToA10_8Library();
    void webtoonContentColumnsAreAddedToA10_9Library();
    void webtoonManualSplitsAreAddedToA10_10Library();
    void webtoonBackgroundIsAddedToA10_10_1Library();
    void cutPlanTablesAreAddedToA10_10_2Library();
    void webtoonUserCutsAreAddedToA10_10_3Library();
    void pageTransformsTableIsAddedToA10_10_4Library();
    void spreadTablesAreAddedToA10_10_5Library();
    void parentIndexesAreAddedToA10_10_6Library();
    void webtoonPositionTableIsAddedToA10_10_7Library();
    void failedFinalSchemaStepRollsBack();
    void renamesTheTrashTableAndFolder();
    void upgradesAnEmptyTrash();
    void resumesAfterTheTrashFolderMoved();
    void doesNotMergeTwoTrashFolders();
    void upgradesFrom10_5_0();
    void upgradesFrom10_5_3WithItsIndexes();

private:
    static bool createOldLibrary(const QString &libraryPath, const QString &version, const QStringList &extraStatements = { });
    static bool createHistoricalLibrary(const QString &libraryPath, const QString &version);
    static QList<int> ints(const QString &libraryPath, const QString &sql);
    static QStringList strings(const QString &libraryPath, const QString &sql);
};

bool DatabaseMigrationTest::createOldLibrary(const QString &libraryPath, const QString &version, const QStringList &extraStatements)
{
    QDir().mkpath(LibraryPaths::libraryDataPath(libraryPath));

    const QString connectionName = "old_library";
    bool success = false;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        db.setDatabaseName(LibraryPaths::libraryDatabasePath(libraryPath));
        success = db.open() && DataBaseManagement::createComicInfoTable(db, "comic_info");

        QStringList statements = {
            "CREATE TABLE folder (id INTEGER PRIMARY KEY, parentId INTEGER NOT NULL, name TEXT NOT NULL, path TEXT NOT NULL, "
            "FOREIGN KEY(parentId) REFERENCES folder(id) ON DELETE CASCADE)",
            "CREATE TABLE comic (id INTEGER PRIMARY KEY, parentId INTEGER NOT NULL, comicInfoId INTEGER NOT NULL, fileName TEXT NOT NULL, path TEXT, "
            "FOREIGN KEY(parentId) REFERENCES folder(id) ON DELETE CASCADE, FOREIGN KEY(comicInfoId) REFERENCES comic_info(id))",
            "CREATE TABLE db_info (version TEXT NOT NULL)",
            QString("INSERT INTO db_info (version) VALUES ('%1')").arg(version),
        };
        QSqlQuery query(db);
        for (const auto &statement : std::as_const(statements)) {
            success = success && query.exec(statement);
        }
        success = success && DataBaseManagement::createV8Tables(db);

        statements = {
            "CREATE INDEX comic_label_ordering_index ON label (ordering)",
            "CREATE INDEX reading_list_ordering_index ON label (ordering)",
            "CREATE INDEX comic_reading_list_ordering_index ON label (ordering)",
            "CREATE INDEX comic_default_reading_list_ordering_index ON label (ordering)",
            "INSERT INTO folder (id, parentId, name, path) VALUES (1, 1, 'root', '/')",
            "INSERT INTO comic_info (id, hash) VALUES (10, 'hash10'), (11, 'hash11'), (12, 'hash12')",
            "INSERT INTO comic (id, parentId, comicInfoId, fileName, path) VALUES "
            "(100, 1, 10, 'a.cbz', '/a.cbz'), (101, 1, 10, 'a copy.cbz', '/a copy.cbz'), "
            "(110, 1, 11, 'b.cbz', '/b.cbz'), (120, 1, 12, 'c.cbz', '/c.cbz')",
            "INSERT INTO reading_list (id, name) VALUES (1, 'List')",
            "INSERT INTO label (id, name, color, ordering) VALUES (1, 'Tag', 'red', 0)",
            // 999 is a comic that no longer exists.
            "INSERT INTO comic_reading_list (reading_list_id, comic_id, ordering) VALUES (1, 110, 5), (1, 100, 2), (1, 101, 9), (1, 999, 1)",
            "INSERT INTO comic_label (label_id, comic_id, ordering) VALUES (1, 120, NULL), (1, 100, 0), (1, 110, NULL)",
        };
        statements += extraStatements;
        for (const auto &statement : std::as_const(statements)) {
            if (!query.exec(statement)) {
                qWarning() << query.lastError().text() << statement;
                success = false;
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return success;
}

// Reconstruct the columns present at each historical migration boundary. Existing list data is
// meaningful from v8 onward; older libraries did not have lists or tags yet.
bool DatabaseMigrationTest::createHistoricalLibrary(const QString &libraryPath, const QString &version)
{
    if (!createOldLibrary(libraryPath, version))
        return false;

    QString connectionName;
    bool success = true;
    {
        auto db = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = db.connectionName();
        QSqlQuery query(db);
        const auto exec = [&](const QString &sql) {
            if (!query.exec(sql)) {
                qWarning() << query.lastError().text() << sql;
                success = false;
            }
        };
        const QList<QPair<QString, QStringList>> comicColumns = {
            { "7.0.0", { "hasBeenOpened", "rating", "currentPage", "bookmark1", "bookmark2", "bookmark3", "brightness", "contrast", "gamma" } },
            { "7.0.3", { "comicVineID" } },
            { "9.5.0", { "lastTimeOpened", "coverSizeRatio", "originalCoverSize" } },
            { "9.8.0", { "manga" } },
            { "9.13.0", { "added", "type", "editor", "imprint", "teams", "locations", "series", "alternateSeries", "alternateNumber", "alternateCount", "languageISO", "seriesGroup", "mainCharacterOrTeam", "review", "tags" } },
            { "9.16.0", { "imageFiltersJson", "lastTimeImageFiltersSet", "lastTimeCoverSet", "usesExternalCover", "lastTimeMetadataSet" } },
        };
        for (const auto &[introduced, columns] : comicColumns) {
            if (DataBaseManagement::compareVersions(version, introduced) < 0) {
                for (const auto &column : columns)
                    exec("ALTER TABLE comic_info DROP COLUMN " + column);
            }
        }
        const QList<QPair<QString, QStringList>> folderColumns = {
            { "7.0.3", { "finished BOOLEAN DEFAULT 0", "completed BOOLEAN DEFAULT 1" } },
            { "9.5.0", { "numChildren INTEGER", "firstChildHash TEXT", "customImage TEXT" } },
            { "9.8.0", { "manga BOOLEAN DEFAULT 0" } },
            { "9.13.0", { "added INTEGER", "updated INTEGER", "type INTEGER DEFAULT 0" } },
        };
        for (const auto &[introduced, columns] : folderColumns) {
            if (DataBaseManagement::compareVersions(version, introduced) >= 0) {
                for (const auto &column : columns)
                    exec("ALTER TABLE folder ADD COLUMN " + column);
            }
        }
        // The fixture is what a library *created* at that version looks like. The history index
        // was only ever created by the pre-9.5 upgrade, so a library created at 9.5 or later
        // does not have it: the upgrade has to add it, which is what the rows below check.
        if (DataBaseManagement::compareVersions(version, "8.0.0") < 0) {
            for (const auto &table : { "comic_reading_list", "comic_label", "comic_default_reading_list", "reading_list", "label", "default_reading_list" })
                exec(QString("DROP TABLE %1").arg(table));
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return success;
}

QList<int> DatabaseMigrationTest::ints(const QString &libraryPath, const QString &sql)
{
    QList<int> values;
    for (const auto &value : strings(libraryPath, sql)) {
        values.append(value.toInt());
    }
    return values;
}

QStringList DatabaseMigrationTest::strings(const QString &libraryPath, const QString &sql)
{
    const QString connectionName = "migration_check";
    QStringList values;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        db.setDatabaseName(LibraryPaths::libraryDatabasePath(libraryPath));
        if (db.open()) {
            QSqlQuery query(db);
            query.exec(sql);
            while (query.next()) {
                values.append(query.value(0).toString());
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return values;
}

void DatabaseMigrationTest::migratesReadingListsAndLabels()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "9.16.0"));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));

    QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM reading_list_entry WHERE reading_list_id = 1 ORDER BY ordering"), QList<int>({ 10, 11, 10 }));
    QCOMPARE(ints(library.path(), "SELECT ordering FROM reading_list_entry WHERE reading_list_id = 1 ORDER BY ordering"), QList<int>({ 0, 1, 2 }));

    QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM label_entry WHERE label_id = 1 ORDER BY ordering"), QList<int>({ 10, 12, 11 }));
    QCOMPARE(ints(library.path(), "SELECT ordering FROM label_entry WHERE label_id = 1 ORDER BY ordering"), QList<int>({ 0, 1, 2 }));

    const auto tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(tables.contains("placeholder"));
    QVERIFY(!tables.contains("comic_reading_list"));
    QVERIFY(!tables.contains("comic_label"));
    QVERIFY(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'index'").contains("comic_comic_info_id_index"));
    QCOMPARE(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'trigger'"), QStringList({ "comic_delete_last_known_file" }));
    QVERIFY(strings(library.path(), "SELECT name FROM pragma_table_info('reading_list_entry')").contains("source"));
}

void DatabaseMigrationTest::upgradesHistoricalSchemas_data()
{
    QTest::addColumn<QString>("version");
    for (const auto &version : { "6.0.0", "7.0.0", "7.0.3", "8.0.0", "9.4.0", "9.5.0", "9.8.0", "9.13.0", "9.14.0", "9.16.0" })
        QTest::newRow(version) << QString(version);
}

void DatabaseMigrationTest::upgradesHistoricalSchemas()
{
    QFETCH(QString, version);
    QTemporaryDir library;
    QTemporaryDir freshLibrary;
    QVERIFY(library.isValid());
    QVERIFY(freshLibrary.isValid());
    QVERIFY(createHistoricalLibrary(library.path(), version));
    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));
    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    QCOMPARE(ints(library.path(), "SELECT id FROM comic ORDER BY id"), QList<int>({ 100, 101, 110, 120 }));
    if (DataBaseManagement::compareVersions(version, "8.0.0") >= 0) {
        QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM reading_list_entry ORDER BY ordering"), QList<int>({ 10, 11, 10 }));
        QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM label_entry ORDER BY ordering"), QList<int>({ 10, 12, 11 }));
    } else {
        QCOMPARE(ints(library.path(), "SELECT COUNT(*) FROM reading_list_entry"), QList<int>({ 0 }));
        QCOMPARE(ints(library.path(), "SELECT COUNT(*) FROM label_entry"), QList<int>({ 0 }));
    }

    QDir().mkpath(LibraryPaths::libraryDataPath(freshLibrary.path()));
    QString connectionName;
    {
        auto db = DataBaseManagement::createDatabase(LibraryPaths::libraryDatabasePath(freshLibrary.path()));
        connectionName = db.connectionName();
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    // The release tables, indexes, trigger, and foreign keys match those of a newly created library.
    const QString schema = "SELECT type || ':' || name || ':' || sql FROM sqlite_master WHERE "
                           "tbl_name IN ('placeholder', 'reading_list_entry', 'label_entry', 'smart_list', "
                           "'reading_list_folder', 'smart_list_folder', 'folder_placeholder', 'trash_comic', "
                           "'webtoon_state', 'webtoon_position', 'cut_plan', 'cut_copy', 'page_transform', 'spread_state', "
                           "'spread_override') "
                           "OR name = 'comic_delete_last_known_file' OR name = 'comic_comic_info_id_index' "
                           "OR name = 'last_time_opened_index' OR name = 'trash_comic_comic_info_index' "
                           "OR name = 'trash_comic_stored_path_index' "
                           "OR name IN ('folder_parent_index', 'comic_parent_index', 'comic_info_added_index') ORDER BY type, name";
    QCOMPARE(strings(library.path(), schema), strings(freshLibrary.path(), schema));
    const QString labelIndexes = "SELECT name FROM sqlite_master WHERE type = 'index' AND tbl_name = 'label'";
    QCOMPARE(strings(library.path(), labelIndexes), QStringList({ "label_ordering_index" }));
    QCOMPARE(strings(freshLibrary.path(), labelIndexes), QStringList({ "label_ordering_index" }));
    QCOMPARE(strings(library.path(), "SELECT name FROM pragma_table_info('comic_info') ORDER BY name"),
             strings(freshLibrary.path(), "SELECT name FROM pragma_table_info('comic_info') ORDER BY name"));
    // webtoon: every upgrade creates the table that keeps the measurement of a
    // comic, whatever version the library came from.
    QCOMPARE(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table' AND name = 'webtoon_state'"),
             QStringList({ "webtoon_state" }));
    // page-ops: every upgrade creates the table that keeps a page's orientation,
    // whatever version the library came from.
    QCOMPARE(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table' AND name = 'page_transform'"),
             QStringList({ "page_transform" }));
    QVERIFY(strings(library.path(), "PRAGMA foreign_key_check").isEmpty());
    const auto backups = DataBaseManagement::libraryBackups(library.path());
    QCOMPARE(backups.size(), 1);

    // The history list and "continue reading" order by this column, so the column alone is not
    // enough: without the index both are a full scan of every comic. Exactly one index, even
    // though the pre-9.5 step creates it too.
    QCOMPARE(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'index' AND name = 'last_time_opened_index'"),
             QStringList({ "last_time_opened_index" }));
    QCOMPARE(strings(library.path(), "SELECT name FROM pragma_index_info('last_time_opened_index')"),
             QStringList({ "lastTimeOpened" }));
}

void DatabaseMigrationTest::webtoonJoinsColumnIsAddedToA10_8Library()
{
    // A 10.8.0 library has the measurement table, but it was created before the
    // seams were stored. The upgrade has to add the column without losing the row.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.8.0", {
                                                               "CREATE TABLE webtoon_state (comic_info_id INTEGER PRIMARY KEY, decided INTEGER NOT NULL DEFAULT 0, "
                                                               "is_webtoon INTEGER NOT NULL DEFAULT 0, complete INTEGER NOT NULL DEFAULT 0, aspect REAL NOT NULL DEFAULT 1.4, "
                                                               "page_sizes BLOB, slice_index INTEGER NOT NULL DEFAULT 0, virtual_page INTEGER, updated INTEGER, "
                                                               "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)",
                                                               "INSERT INTO webtoon_state (comic_info_id, decided, is_webtoon, complete, aspect) VALUES (10, 1, 1, 1, 1.4)",
                                                       }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    QVERIFY(strings(library.path(), "SELECT name FROM pragma_table_info('webtoon_state')").contains("page_joins"));
    QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM webtoon_state"), QList<int>({ 10 }));
    QCOMPARE(strings(library.path(), "SELECT quote(page_joins) FROM webtoon_state"), QStringList({ "NULL" }));
}

void DatabaseMigrationTest::webtoonContentColumnsAreAddedToA10_9Library()
{
    // A 10.9.0 library has the seam column but predates the content measurement
    // and the rotation marks. Both columns are added in place, and the row
    // survives.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.9.0", {
                                                               "CREATE TABLE webtoon_state (comic_info_id INTEGER PRIMARY KEY, decided INTEGER NOT NULL DEFAULT 0, "
                                                               "is_webtoon INTEGER NOT NULL DEFAULT 0, complete INTEGER NOT NULL DEFAULT 0, aspect REAL NOT NULL DEFAULT 1.4, "
                                                               "page_sizes BLOB, page_joins BLOB, slice_index INTEGER NOT NULL DEFAULT 0, virtual_page INTEGER, updated INTEGER, "
                                                               "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)",
                                                               "INSERT INTO webtoon_state (comic_info_id, decided, is_webtoon, complete, aspect) VALUES (10, 1, 1, 1, 1.4)",
                                                       }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList columns = strings(library.path(), "SELECT name FROM pragma_table_info('webtoon_state')");
    QVERIFY(columns.contains("page_content"));
    QVERIFY(columns.contains("rotated_points"));
    QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM webtoon_state"), QList<int>({ 10 }));
    QCOMPARE(strings(library.path(), "SELECT quote(page_content) FROM webtoon_state"), QStringList({ "NULL" }));
}

void DatabaseMigrationTest::webtoonManualSplitsAreAddedToA10_10Library()
{
    // A 10.10.0 library has the content measurement and the rotations but not the
    // manual page splits, and its seams were sampled by the first rule. Both
    // columns are added in place, and the row survives: the version of the
    // analysis is what makes the reader sample the seams again.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.10.0", {
                                                                "CREATE TABLE webtoon_state (comic_info_id INTEGER PRIMARY KEY, decided INTEGER NOT NULL DEFAULT 0, "
                                                                "is_webtoon INTEGER NOT NULL DEFAULT 0, complete INTEGER NOT NULL DEFAULT 0, aspect REAL NOT NULL DEFAULT 1.4, "
                                                                "page_sizes BLOB, page_joins BLOB, page_content BLOB, rotated_points BLOB, "
                                                                "slice_index INTEGER NOT NULL DEFAULT 0, virtual_page INTEGER, updated INTEGER, "
                                                                "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)",
                                                                "INSERT INTO webtoon_state (comic_info_id, decided, is_webtoon, complete, aspect) VALUES (10, 1, 1, 1, 1.4)",
                                                        }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList columns = strings(library.path(), "SELECT name FROM pragma_table_info('webtoon_state')");
    QVERIFY(columns.contains("forced_splits"));
    QVERIFY(columns.contains("analysis_version"));
    QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM webtoon_state"), QList<int>({ 10 }));
    QCOMPARE(ints(library.path(), "SELECT analysis_version FROM webtoon_state"), QList<int>({ 0 }));
}

void DatabaseMigrationTest::webtoonBackgroundIsAddedToA10_10_1Library()
{
    // A 10.10.1 library has the manual splits and the analysis version but not the
    // background palette; the column is added in place and its row survives.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.10.1", {
                                                                "CREATE TABLE webtoon_state (comic_info_id INTEGER PRIMARY KEY, decided INTEGER NOT NULL DEFAULT 0, "
                                                                "is_webtoon INTEGER NOT NULL DEFAULT 0, complete INTEGER NOT NULL DEFAULT 0, aspect REAL NOT NULL DEFAULT 1.4, "
                                                                "page_sizes BLOB, page_joins BLOB, page_content BLOB, rotated_points BLOB, forced_splits BLOB, "
                                                                "analysis_version INTEGER NOT NULL DEFAULT 0, "
                                                                "slice_index INTEGER NOT NULL DEFAULT 0, virtual_page INTEGER, updated INTEGER, "
                                                                "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)",
                                                                "INSERT INTO webtoon_state (comic_info_id, decided, is_webtoon, complete, aspect) VALUES (10, 1, 1, 1, 1.4)",
                                                        }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList columns = strings(library.path(), "SELECT name FROM pragma_table_info('webtoon_state')");
    QVERIFY(columns.contains("background_palette"));
    QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM webtoon_state"), QList<int>({ 10 }));
    QCOMPARE(strings(library.path(), "SELECT quote(background_palette) FROM webtoon_state"), QStringList({ "NULL" }));
}

void DatabaseMigrationTest::webtoonUserCutsAreAddedToA10_10_3Library()
{
    // A 10.10.3 library has every earlier mark but not the reader's own cut
    // layer; the column is added in place and its row survives.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.10.3", {
                                                                "CREATE TABLE webtoon_state (comic_info_id INTEGER PRIMARY KEY, decided INTEGER NOT NULL DEFAULT 0, "
                                                                "is_webtoon INTEGER NOT NULL DEFAULT 0, complete INTEGER NOT NULL DEFAULT 0, aspect REAL NOT NULL DEFAULT 1.4, "
                                                                "page_sizes BLOB, page_joins BLOB, page_content BLOB, rotated_points BLOB, forced_splits BLOB, "
                                                                "background_palette BLOB, analysis_version INTEGER NOT NULL DEFAULT 0, "
                                                                "slice_index INTEGER NOT NULL DEFAULT 0, virtual_page INTEGER, updated INTEGER, "
                                                                "FOREIGN KEY(comic_info_id) REFERENCES comic_info(id) ON DELETE CASCADE)",
                                                                "INSERT INTO webtoon_state (comic_info_id, decided, is_webtoon, complete, aspect) VALUES (10, 1, 1, 1, 1.4)",
                                                        }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList columns = strings(library.path(), "SELECT name FROM pragma_table_info('webtoon_state')");
    QVERIFY(columns.contains("user_cuts"));
    QCOMPARE(ints(library.path(), "SELECT comic_info_id FROM webtoon_state"), QList<int>({ 10 }));
    QCOMPARE(strings(library.path(), "SELECT quote(user_cuts) FROM webtoon_state"), QStringList({ "NULL" }));
}

void DatabaseMigrationTest::pageTransformsTableIsAddedToA10_10_4Library()
{
    // A 10.10.4 library keeps the cut marks of a webtoon but not the orientation
    // of a page that is not a slice; the upgrade creates the table empty.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.10.4", { }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(tables.contains("page_transform"));
}

void DatabaseMigrationTest::spreadTablesAreAddedToA10_10_5Library()
{
    // A 10.10.5 library has the orientation of a page but nothing for the
    // automatic scan of a page manga or the reader's manual verdicts; the
    // upgrade creates both tables empty.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.10.5", { }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(tables.contains("spread_state"));
    QVERIFY(tables.contains("spread_override"));
}

void DatabaseMigrationTest::parentIndexesAreAddedToA10_10_6Library()
{
    // A library stamped 10.10.6 does not have the indexes upstream added at its
    // 10.5.3 boundary: the upgrade has to create them under the fork's own boundary.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.10.6", { }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList indexes = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'index' ORDER BY name");
    QVERIFY(indexes.contains("folder_parent_index"));
    QVERIFY(indexes.contains("comic_parent_index"));
    QVERIFY(indexes.contains("comic_info_added_index"));
}

void DatabaseMigrationTest::webtoonPositionTableIsAddedToA10_10_7Library()
{
    // A 10.10.7 library keeps the measurement of a comic but not the exact slice
    // of a sliced webtoon; the upgrade creates the position table empty.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.10.7", { }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(tables.contains("webtoon_position"));
    const QStringList columns = strings(library.path(), "SELECT name FROM pragma_table_info('webtoon_position')");
    QVERIFY(columns.contains("source_page"));
    QVERIFY(columns.contains("slice_index"));
    QVERIFY(columns.contains("virtual_page"));
    QVERIFY(columns.contains("analysis_version"));
    QVERIFY(columns.contains("slicing_version"));
}

void DatabaseMigrationTest::cutPlanTablesAreAddedToA10_10_2Library()
{
    // A 10.10.2 library knows nothing about the cut plan; the upgrade creates the
    // table empty, with the same foreign key a new library gets.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.10.2", { }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(tables.contains("cut_plan"));
    QVERIFY(tables.contains("cut_copy"));
}

void DatabaseMigrationTest::historyIndexIsAddedOnce()
{
    // A library that came from pre-9.5 already has the index: the upgrade must not fail on it
    // and must not end up with two.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "9.16.0", { "CREATE INDEX last_time_opened_index ON comic_info (lastTimeOpened)" }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    QCOMPARE(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'index' AND name = 'last_time_opened_index'"),
             QStringList({ "last_time_opened_index" }));
}

void DatabaseMigrationTest::upgradesLibraryWithoutHistoryIndex()
{
    // What a 10.5.0 library created by the previous version looks like: the current schema with
    // the version stamped, but no index on lastTimeOpened, because that index was only ever
    // created by the pre-9.5 upgrade.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QDir().mkpath(LibraryPaths::libraryDataPath(library.path()));

    QString connectionName;
    {
        auto db = DataBaseManagement::createDatabase(LibraryPaths::libraryDatabasePath(library.path()));
        connectionName = db.connectionName();
        QSqlQuery query(db);
        QVERIFY(query.exec("DROP INDEX last_time_opened_index"));
        QVERIFY(query.exec("UPDATE db_info SET version = '10.5.0'"));
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    QCOMPARE(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'index' AND name = 'last_time_opened_index'"),
             QStringList({ "last_time_opened_index" }));
}

void DatabaseMigrationTest::failedFinalSchemaStepRollsBack()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "9.16.0", { "CREATE TABLE folder_placeholder (sentinel INTEGER)" }));
    QVERIFY(!DataBaseManagement::updateToCurrentVersion(library.path()));
    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ "9.16.0" }));
    QCOMPARE(ints(library.path(), "SELECT COUNT(*) FROM comic_reading_list"), QList<int>({ 4 }));
    QCOMPARE(ints(library.path(), "SELECT COUNT(*) FROM comic_label"), QList<int>({ 3 }));
    const auto tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(!tables.contains("reading_list_entry"));
    QVERIFY(!tables.contains("smart_list"));
    QVERIFY(!tables.contains("reading_list_folder"));
    QCOMPARE(strings(library.path(), "SELECT name FROM pragma_table_info('folder_placeholder')"), QStringList({ "sentinel" }));
}

void DatabaseMigrationTest::failedMigrationRollsBack()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "9.16.0", { "CREATE TABLE placeholder (id INTEGER PRIMARY KEY)" }));

    QVERIFY(!DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ "9.16.0" }));
    QCOMPARE(ints(library.path(), "SELECT COUNT(*) FROM comic_reading_list"), QList<int>({ 4 }));
    QCOMPARE(ints(library.path(), "SELECT COUNT(*) FROM comic_label"), QList<int>({ 3 }));
    QVERIFY(!strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'").contains("reading_list_entry"));
}

// The schema is current but the version says 9.4.0: every step from 9.5 runs, and the
// upgrade fails at the end because the columns it adds already exist.
void DatabaseMigrationTest::failedOlderUpgradeRollsBack()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "9.4.0"));

    QVERIFY(!DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ "9.4.0" }));
    QCOMPARE(ints(library.path(), "SELECT COUNT(*) FROM comic_reading_list"), QList<int>({ 4 }));
    QCOMPARE(ints(library.path(), "SELECT COUNT(*) FROM comic_label"), QList<int>({ 3 }));
    const auto tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(!tables.contains("reading_list_entry"));
    QVERIFY(!tables.contains("comic_info_migration"));
}

void DatabaseMigrationTest::newLibraryUsesEntryTables()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QDir().mkpath(LibraryPaths::libraryDataPath(library.path()));

    QString connectionName;
    {
        auto db = DataBaseManagement::createDatabase(LibraryPaths::libraryDatabasePath(library.path()));
        connectionName = db.connectionName();
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const auto tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(tables.contains("placeholder"));
    QVERIFY(tables.contains("smart_list"));
    QVERIFY(tables.contains("reading_list_folder"));
    QVERIFY(tables.contains("smart_list_folder"));
    QVERIFY(tables.contains("folder_placeholder"));
    QVERIFY(tables.contains("reading_list_entry"));
    QVERIFY(tables.contains("label_entry"));
    QVERIFY(tables.contains("trash_comic"));
    QVERIFY(!tables.contains("comic_reading_list"));
    QVERIFY(!tables.contains("comic_label"));
    QCOMPARE(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'trigger'"), QStringList({ "comic_delete_last_known_file" }));
    const auto columns = strings(library.path(), "SELECT name FROM pragma_table_info('reading_list_entry')");
    QVERIFY(columns.contains("source"));
    QVERIFY(columns.contains("source_format"));
    QVERIFY(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'index'").contains("last_time_opened_index"));
    // A comic waiting in the trash keeps pointing at its `comic_info` row.
    QCOMPARE(strings(library.path(), "SELECT name FROM pragma_index_info('trash_comic_comic_info_index')"), QStringList({ "comicInfoId" }));
    QCOMPARE(strings(library.path(), "SELECT name FROM pragma_index_info('trash_comic_stored_path_index')"), QStringList({ "storedPath" }));
}

// A 10.7.0 library keeps its waiting comics in `to_remove` and its rows in `removed_comic`.
// The upgrade renames the folder, the table, the column and the indexes together, and keeps
// every file that was waiting.
void DatabaseMigrationTest::renamesTheTrashTableAndFolder()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.7.0", {
                                                               // A 10.7.0 library had long dropped the pre-8 tables; the fixture still makes them.
                                                               "DROP TABLE comic_reading_list",
                                                               "CREATE TABLE removed_comic (id INTEGER PRIMARY KEY, comicInfoId INTEGER NOT NULL, originalPath TEXT NOT NULL, "
                                                               "storedPath TEXT NOT NULL, originalFolderId INTEGER, originalName TEXT NOT NULL, deletedAt INTEGER NOT NULL, "
                                                               "size INTEGER NOT NULL DEFAULT 0, FOREIGN KEY(comicInfoId) REFERENCES comic_info(id) ON DELETE RESTRICT)",
                                                               "CREATE INDEX removed_comic_comic_info_index ON removed_comic (comicInfoId)",
                                                               "CREATE UNIQUE INDEX removed_comic_stored_path_index ON removed_comic (storedPath)",
                                                               "INSERT INTO removed_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, deletedAt, size) "
                                                               "VALUES (1, 11, '/Series/one.cbz', '/.yacreaderunilibrary/to_remove/Series/one.cbz', 1, 'one.cbz', 1234, 42)",
                                                       }));

    const auto dataPath = LibraryPaths::libraryDataPath(library.path());
    const auto oldFolder = QDir(dataPath).filePath("to_remove/Series");
    QVERIFY(QDir().mkpath(oldFolder));
    {
        QFile file(QDir(oldFolder).filePath("one.cbz"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("comic"), qint64(5));
    }

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const auto tables = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'");
    QVERIFY(tables.contains("trash_comic"));
    QVERIFY(!tables.contains("removed_comic"));
    const auto columns = strings(library.path(), "SELECT name FROM pragma_table_info('trash_comic')");
    QVERIFY(columns.contains("trashedAt"));
    QVERIFY(!columns.contains("deletedAt"));
    QCOMPARE(strings(library.path(), "SELECT storedPath FROM trash_comic"), QStringList({ "/.yacreaderunilibrary/trash/Series/one.cbz" }));

    // SQLite follows the rename of the table in the indexes but keeps their names.
    QCOMPARE(strings(library.path(), "SELECT name FROM pragma_index_info('trash_comic_comic_info_index')"), QStringList({ "comicInfoId" }));
    QCOMPARE(strings(library.path(), "SELECT name FROM pragma_index_info('trash_comic_stored_path_index')"), QStringList({ "storedPath" }));
    const auto indexes = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'index'");
    QVERIFY(!indexes.contains("removed_comic_comic_info_index"));
    QVERIFY(!indexes.contains("removed_comic_stored_path_index"));

    QVERIFY(QFile::exists(QDir(dataPath).filePath("trash/Series/one.cbz")));
    QVERIFY(!QDir(QDir(dataPath).filePath("to_remove")).exists());
    const auto brokenForeignKeys = strings(library.path(), "SELECT \"table\" || ':' || rowid || ':' || \"parent\" FROM pragma_foreign_key_check");
    QVERIFY2(brokenForeignKeys.isEmpty(), qPrintable(brokenForeignKeys.join(", ")));
}

void DatabaseMigrationTest::upgradesAnEmptyTrash()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.7.0", {
                                                               // A 10.7.0 library had long dropped the pre-8 tables; the fixture still makes them.
                                                               "DROP TABLE comic_reading_list",
                                                               "CREATE TABLE removed_comic (id INTEGER PRIMARY KEY, comicInfoId INTEGER NOT NULL, originalPath TEXT NOT NULL, "
                                                               "storedPath TEXT NOT NULL, originalFolderId INTEGER, originalName TEXT NOT NULL, deletedAt INTEGER NOT NULL, "
                                                               "size INTEGER NOT NULL DEFAULT 0, FOREIGN KEY(comicInfoId) REFERENCES comic_info(id) ON DELETE RESTRICT)",
                                                               "CREATE INDEX removed_comic_comic_info_index ON removed_comic (comicInfoId)",
                                                               "CREATE UNIQUE INDEX removed_comic_stored_path_index ON removed_comic (storedPath)",
                                                       }));

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    QVERIFY(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'").contains("trash_comic"));
    // An empty trash has no folder to move and no folder is created for it.
    const auto dataPath = LibraryPaths::libraryDataPath(library.path());
    QVERIFY(!QDir(QDir(dataPath).filePath("to_remove")).exists());
    QVERIFY(!QDir(QDir(dataPath).filePath("trash")).exists());
}

// The upgrade moves the folder before it commits. A run that stopped in between leaves the
// rows of the old table and a folder already named `trash`: the next start has to carry on,
// not create a second folder or lose the files.
void DatabaseMigrationTest::resumesAfterTheTrashFolderMoved()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.7.0", {
                                                               // A 10.7.0 library had long dropped the pre-8 tables; the fixture still makes them.
                                                               "DROP TABLE comic_reading_list",
                                                               "CREATE TABLE removed_comic (id INTEGER PRIMARY KEY, comicInfoId INTEGER NOT NULL, originalPath TEXT NOT NULL, "
                                                               "storedPath TEXT NOT NULL, originalFolderId INTEGER, originalName TEXT NOT NULL, deletedAt INTEGER NOT NULL, "
                                                               "size INTEGER NOT NULL DEFAULT 0, FOREIGN KEY(comicInfoId) REFERENCES comic_info(id) ON DELETE RESTRICT)",
                                                               "CREATE INDEX removed_comic_comic_info_index ON removed_comic (comicInfoId)",
                                                               "CREATE UNIQUE INDEX removed_comic_stored_path_index ON removed_comic (storedPath)",
                                                               "INSERT INTO removed_comic (id, comicInfoId, originalPath, storedPath, originalFolderId, originalName, deletedAt, size) "
                                                               "VALUES (1, 11, '/Series/one.cbz', '/.yacreaderunilibrary/to_remove/Series/one.cbz', 1, 'one.cbz', 1234, 42)",
                                                       }));

    const auto dataPath = LibraryPaths::libraryDataPath(library.path());
    const auto movedFolder = QDir(dataPath).filePath("trash/Series");
    QVERIFY(QDir().mkpath(movedFolder));
    {
        QFile file(QDir(movedFolder).filePath("one.cbz"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("comic"), qint64(5));
    }

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    QCOMPARE(strings(library.path(), "SELECT storedPath FROM trash_comic"), QStringList({ "/.yacreaderunilibrary/trash/Series/one.cbz" }));
    QVERIFY(QFile::exists(QDir(dataPath).filePath("trash/Series/one.cbz")));
    QVERIFY(!QDir(QDir(dataPath).filePath("to_remove")).exists());
}

// Both names at once is what a half-copied library looks like. Merging them could put two
// different files at the same path, so the upgrade stops without changing either.
void DatabaseMigrationTest::doesNotMergeTwoTrashFolders()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(createOldLibrary(library.path(), "10.7.0", {
                                                               // A 10.7.0 library had long dropped the pre-8 tables; the fixture still makes them.
                                                               "DROP TABLE comic_reading_list",
                                                               "CREATE TABLE removed_comic (id INTEGER PRIMARY KEY, comicInfoId INTEGER NOT NULL, originalPath TEXT NOT NULL, "
                                                               "storedPath TEXT NOT NULL, originalFolderId INTEGER, originalName TEXT NOT NULL, deletedAt INTEGER NOT NULL, "
                                                               "size INTEGER NOT NULL DEFAULT 0, FOREIGN KEY(comicInfoId) REFERENCES comic_info(id) ON DELETE RESTRICT)",
                                                               "CREATE INDEX removed_comic_comic_info_index ON removed_comic (comicInfoId)",
                                                               "CREATE UNIQUE INDEX removed_comic_stored_path_index ON removed_comic (storedPath)",
                                                       }));

    const auto dataPath = LibraryPaths::libraryDataPath(library.path());
    QVERIFY(QDir().mkpath(QDir(dataPath).filePath("to_remove")));
    QVERIFY(QDir().mkpath(QDir(dataPath).filePath("trash")));

    QVERIFY(!DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ "10.7.0" }));
    QVERIFY(strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'table'").contains("removed_comic"));
    QVERIFY(QDir(QDir(dataPath).filePath("to_remove")).exists());
    QVERIFY(QDir(QDir(dataPath).filePath("trash")).exists());
}

void DatabaseMigrationTest::upgradesFrom10_5_0()
{
    QTemporaryDir library;
    QTemporaryDir freshLibrary;
    QVERIFY(library.isValid());
    QVERIFY(freshLibrary.isValid());
    QString connectionName;
    for (const auto &path : { library.path(), freshLibrary.path() }) {
        QDir().mkpath(LibraryPaths::libraryDataPath(path));
        auto db = DataBaseManagement::createDatabase(LibraryPaths::libraryDatabasePath(path));
        connectionName = db.connectionName();
        if (path == library.path()) {
            QSqlQuery query(db);
            for (const auto &statement : { "DROP INDEX folder_parent_index", "DROP INDEX comic_parent_index", "DROP INDEX comic_info_added_index",
                                           "UPDATE db_info SET version = '10.5.0'" })
                QVERIFY2(query.exec(statement), qPrintable(query.lastError().text()));
        }
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(connectionName);
    }

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QString indexes = "SELECT name || ':' || tbl_name || ':' || sql FROM sqlite_master WHERE type = 'index' ORDER BY name";
    QCOMPARE(strings(library.path(), indexes), strings(freshLibrary.path(), indexes));
    QVERIFY(strings(library.path(), indexes).contains("folder_parent_index:folder:CREATE INDEX folder_parent_index ON folder (parentId)"));
    QVERIFY(strings(library.path(), indexes).contains("comic_parent_index:comic:CREATE INDEX comic_parent_index ON comic (parentId)"));
    QVERIFY(strings(library.path(), indexes).contains("comic_info_added_index:comic_info:CREATE INDEX comic_info_added_index ON comic_info (added)"));
}

void DatabaseMigrationTest::upgradesFrom10_5_3WithItsIndexes()
{
    // An official 10.5.3 library already carries the three indexes; the fork's
    // 10.10.7 boundary runs on top of them without failing or duplicating them.
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QDir().mkpath(LibraryPaths::libraryDataPath(library.path()));
    QString connectionName;
    {
        auto db = DataBaseManagement::createDatabase(LibraryPaths::libraryDatabasePath(library.path()));
        connectionName = db.connectionName();
        QSqlQuery query(db);
        QVERIFY2(query.exec("UPDATE db_info SET version = '10.5.3'"), qPrintable(query.lastError().text()));
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    QVERIFY(DataBaseManagement::updateToCurrentVersion(library.path()));

    QCOMPARE(strings(library.path(), "SELECT version FROM db_info"), QStringList({ DB_VERSION }));
    const QStringList indexes = strings(library.path(), "SELECT name FROM sqlite_master WHERE type = 'index' ORDER BY name");
    QCOMPARE(indexes.count("folder_parent_index"), 1);
    QCOMPARE(indexes.count("comic_parent_index"), 1);
    QCOMPARE(indexes.count("comic_info_added_index"), 1);
}

QTEST_GUILESS_MAIN(DatabaseMigrationTest)
#include "main.moc"

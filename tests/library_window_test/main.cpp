// Window-level test for the library window.
//
// The window is built in-process, against the same object library the application is
// built from, under QT_QPA_PLATFORM=offscreen. The library it opens is a throwaway one
// created in a temporary folder, and the settings are the ones Qt redirects to its test
// location, so nothing here touches the user's library list or their ini.
//
// This test is also the offscreen probe: a modal dialog opened during the load would hang
// the process forever, because nothing can answer it, so the load is set up with a
// complete library and the QML views are checked first.

#include "appearance_configuration.h"
#include "comic_db.h"
#include "comic_deletion.h"
#include "comic_management_coordinator.h"
#include "comic_model.h"
#include "comics_view.h"
#include "data_base_management.h"
#include "folder_management_coordinator.h"
#include "folder_model.h"
#include "grid_comics_view.h"
#include "libraries_update_coordinator.h"
#include "library_comic_opener.h"
#include "library_creator.h"
#include "library_header/header_model.h"
#include "library_management_coordinator.h"
#include "library_window.h"
#include "library_window_menus.h"
#include "no_search_results_widget.h"
#include "ocr/ocr_capture_settings.h"
#include "ocr/ocr_model_manager_dialog.h"
#include "options_dialog.h"
#include "reader_settings.h"
#include "search_history/search_history_popup.h"
#include "search_history/search_history_store.h"
#include "shortcuts_manager.h"
#include "theme_manager.h"
#include "theme_repository.h"
#include "unified_library/unified_comic_model.h"
#include "unified_library/unified_directory_model.h"
#include "unified_library/unified_library_session.h"
#include "webtoon_cache_storage.h"
#include "yacreader_content_views_manager.h"
#include "yacreader_folders_view.h"
#include "yacreader_global.h"
#include "yacreader_global_gui.h"
#include "yacreader_http_server.h"
#include "yacreader_libraries.h"
#include "yacreader_library_list_widget.h"
#include "yacreader_search_line_edit.h"
#include "yacreader_sidebar.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QQuickItem>
#include <QQuickView>
#include <QRadioButton>
#include <QScopeGuard>
#include <QScopedPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <QWidget>
#include <QtTest>

#include <memory>

using namespace YACReader;

// library_window.cpp reaches the web server through this global; the application's
// main.cpp owns it. The test builds one and never starts it.
YACReaderHttpServer *httpServer = nullptr;

namespace {

quint32 crc32(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFF;
    for (const auto byte : data) {
        crc ^= static_cast<quint8>(byte);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
        }
    }
    return ~crc;
}

// A ZIP archive with stored (uncompressed) entries.
QByteArray storedZip(const QList<QPair<QString, QByteArray>> &entries)
{
    QByteArray archive;
    QByteArray centralDirectory;
    QDataStream out(&archive, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    QDataStream central(&centralDirectory, QIODevice::WriteOnly);
    central.setByteOrder(QDataStream::LittleEndian);

    for (const auto &[name, data] : entries) {
        const auto fileName = name.toUtf8();
        const auto crc = crc32(data);
        const auto offset = static_cast<quint32>(archive.size());

        out << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(0x21)
            << crc << quint32(data.size()) << quint32(data.size()) << quint16(fileName.size()) << quint16(0);
        out.writeRawData(fileName.constData(), fileName.size());
        out.writeRawData(data.constData(), data.size());

        central << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(0x21)
                << crc << quint32(data.size()) << quint32(data.size()) << quint16(fileName.size()) << quint16(0) << quint16(0)
                << quint16(0) << quint16(0) << quint32(0) << offset;
        central.writeRawData(fileName.constData(), fileName.size());
    }

    const auto centralOffset = static_cast<quint32>(archive.size());
    out.writeRawData(centralDirectory.constData(), centralDirectory.size());
    out << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(entries.size()) << quint16(entries.size())
        << quint32(centralDirectory.size()) << centralOffset << quint16(0);

    return archive;
}

QByteArray png(const QColor &color)
{
    QImage image(32, 48, QImage::Format_RGB32);
    image.fill(color);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

}

class LibraryWindowTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void settingsStayInTheTestLocation();
    void theLibraryOptionsOfferTheReadersOcrSettings();
    void theLibraryOcrPagePicksUpSettingsChangedByTheReader();
    void theLibraryReaderPageEditsRandomAndDisplaySettings();
    void theLibraryReaderPagePicksUpSettingsChangedByTheReader();
    void theLibraryReaderPageEditsSpreadJoinSettings();
    void theLibraryReaderPagePicksUpSpreadSettingsChangedByTheReader();
    void theLibraryReaderPageEditsWebtoonProcessingSettings();
    void theLibraryReaderPagePicksUpWebtoonSettingsChangedByTheReader();
    void theLibraryReaderPageRestoresWebtoonDefaultsAndClearsTheCache();
    void theLibraryReaderPageEditsGeneralPreferences();
    void theLibraryReaderPagePicksUpGeneralSettingsChangedByTheReader();
    void theOptionsDialogSavesTheAutomaticUpdateCheckbox();
    void theLibraryReaderPageWheelScrollsOverUnfocusedControls();
    void theLibraryOptionsPagesKeepTheWheelOffUnfocusedValues();
    void startupScope_data();
    void startupScope();
    void historyReturnsToThePage_data();
    void historyReturnsToThePage();
    void activationDuringLoadKeepsTheRoot();
    void allLibrariesPathTreeHomeShowsLibraries();
    void allLibrariesDirectoriesShowsFolders();
    void oneLibraryDirectoriesShowsItsFolders();
    void homeReturnsToTheDirectoryPage();
    void historyReturnsToTheDirectoryPage();
    void allItemsListsOneFakeRowInTheFolderPanel();
    void folderCardMovesTheDirectoryPanel();
    void updatingTheLibraryUpdatesTheDirectoryPage();
    void theReadOnlyLibraryIsRecheckedWhenItsFolderComesBack();
    void theEmptyLibraryEntryIsOnlyOfferedForAnEmptyRoot();
    void clearingTheSearchReturnsToTheLibraryPage();
    void aClearedSearchDoesNotComeBackAfterARebuild();
    void updateCurrentFolderUpdatesTheSelectedRowsFolderInAllItems();
    void updateCurrentFolderAtTheLibraryRootUpdatesTheLibrary();
    void updateCurrentFolderUsesTheRowsLibrary();
    void updateCurrentFolderStillReloadsTheFolderPage();
    void aCopyFolderUpdateRestoresTheLibraryActions();
    void aCopyFolderUpdateRestoresTheLibraryActionsInClassicMode();
    void aCopyFolderUpdateRefreshesTheAllLibrariesDirectoryPanel();
    void aReaderDeletionRefreshesTheClassicDirectoryPanel();
    void keepsTheTrashBelowEveryLibrary();
    void folderPanelMenuExplainsTheModes();
    void folderTypeIsWrittenToTheLibraryOfTheRow();
    void folderTypeAtReadsTheStoredTypeOfTheRow();
    void aTypeWrittenToTheLibraryRefreshesItsComics();
    void switchingTheViewKeepsThePanelAndTheContentTogether();
    void theTrashIsNotAnnouncedEmptyWhileItIsRead();
    void theTrashEntryShowsOnlyTheTrashedComics();
    void theTrashPanelSwitchesBetweenLibraries();
    void theTrashPanelKeepsItsView();
    void allItemsLeavesTheLibraryNarrowingOfTheTrash();
    void theTrashContextMenuOffersBothDeletions();
    void theComicsContextMenuKeepsTheUsualDeleteEntry();
    void pinnedEntriesOfferTheirOwnContextMenu();
    void compareActionBelongsToTheWindow();
    void comparePairArgumentsUseTheLibraryRoot();
    void gridSelectsSeveralComicsInAFolder();
    void gridSelectsSeveralComicsInAllItems();
    void ctrlASelectsEveryComicInTheGrid();
    void searchHistoryPopupFollowsTheTypedText();
    void searchHistoryKeyboardChoosesTheEntry();
    void searchHistoryOffKeepsTheOldMenu();
    void deletingFromTheReaderLeavesNoHoleInTheGrid();
    void deletingFromTheReaderKeepsALongPageInStep();
    void aReaderDeletionRefreshesTheTrashPanel();
    void deletingInTheLibraryLeavesNoHoleInTheGrid();
    void deletesTheRowsOfAllItemsInTheirOwnLibraries();
    void locateRequestSelectsTheComicInItsFolder();
    void locateRequestOpensItsLibrary();

private:
    // False when the QML views cannot be created with the current platform: the window
    // test then has nothing to check and is skipped instead of failing.
    bool qmlViewsWork();

    // Writes the keys the window reads at startup. \a scope is the path of a library, or
    // ScopeNotSaved to leave the key out the way a window that never saved it has it.
    void writeStartupSettings(int panelMode, const QString &scope);

    bool writeComic(const QString &relativePath, const QColor &color);
    QString title(LibraryWindow &window) const;

    std::unique_ptr<QTemporaryDir> root;
    QString libraryPath;
};

namespace {

const QString ScopeNotSaved = QStringLiteral("<not saved>");
const QString CurrentLibrary = QStringLiteral("<the library>");

bool titleMatches(const QString &title, const QString &expected, bool exact)
{
    return exact ? title == expected : title.startsWith(expected);
}

// The rows the page is showing, whichever model owns them: a single library keeps them in
// its folder model, the all-libraries page in the unified one.
int contentRows(LibraryWindow &window)
{
    if (window.unifiedMode)
        return window.unifiedComicsModel == nullptr ? -1 : window.unifiedComicsModel->rowCount();
    return window.comicsModel == nullptr ? -1 : window.comicsModel->rowCount();
}

bool writeComicTo(const QString &libraryRoot, const QString &relativePath, const QColor &color)
{
    const auto path = libraryRoot + "/" + relativePath;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(storedZip({ { "page.png", png(color) } })) > 0;
}

qulonglong folderIdInLibrary(const QString &libraryPath, const QString &relativePath)
{
    qulonglong id = 0;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            query.prepare(QStringLiteral("SELECT id FROM folder WHERE path = :path"));
            query.bindValue(":path", relativePath);
            if (query.exec() && query.next())
                id = query.value(0).toULongLong();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return id;
}

// The row of the unified page that holds the comics of that folder of that library.
int unifiedRow(LibraryWindow &window, const QString &libraryPath, qulonglong folderId)
{
    auto *model = window.unifiedComicsModel;
    if (model == nullptr)
        return -1;

    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->folderIdForRow(row) == folderId &&
            QDir::cleanPath(model->libraryPathForRow(row)) == QDir::cleanPath(libraryPath))
            return row;
    }

    return -1;
}

bool selectUnifiedRow(LibraryWindow &window, int row)
{
    auto *view = window.contentViewsManager == nullptr ? nullptr : window.contentViewsManager->visibleComicsView();
    if (view == nullptr || view->selectionModel() == nullptr || window.unifiedComicsModel == nullptr || row < 0)
        return false;

    const auto index = window.unifiedComicsModel->index(row, 0);
    view->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    return view->selectionModel()->isSelected(index);
}

// The number of cards the grid is showing, or -1 when it is not showing cards.
int cardCount(LibraryWindow &window)
{
    auto *grid = window.contentViewsManager == nullptr ? nullptr : window.contentViewsManager->gridView();
    return grid == nullptr ? -1 : grid->cardCount();
}

// Opens a card the way a double click does, without a real pointer.
void openCard(LibraryWindow &window, int row)
{
    window.contentViewsManager->gridView()->openListCard(row);
}

// Opens a folder from the panel, the way a click on its row does. The tests share one library,
// so the card of a folder is not the last one of the page: a test has to name the folder it wants
// instead of counting cards.
bool openFolderNamed(LibraryWindow &window, const QString &name)
{
    auto *model = window.foldersView == nullptr ? nullptr : window.foldersView->model();
    if (model == nullptr || window.foldersView->selectionModel() == nullptr)
        return false;
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        if (index.data(Qt::DisplayRole).toString() == name) {
            window.foldersView->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            return true;
        }
    }
    return false;
}

// Takes every entry of a library root except its metadata folder away, and puts it
// back: the window then sees a library whose files are gone, as when a drive is
// unplugged, while the database stays where it is.
struct LibraryFolderContent {
    QString libraryPath;
    QString away;
    QStringList moved;

    LibraryFolderContent(const QString &path, const QString &awayPath)
        : libraryPath(path), away(awayPath)
    {
        QDir().mkpath(away);
    }

    void moveAway()
    {
        QDir library(libraryPath);
        const auto entries = library.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
        for (const auto &entry : entries) {
            if (YACReader::LibraryPaths::isLibraryDataDirectoryName(entry))
                continue;
            if (QDir().rename(libraryPath + QLatin1Char('/') + entry, away + QLatin1Char('/') + entry))
                moved.append(entry);
        }
    }

    void moveBack()
    {
        for (int i = 0; i < moved.size(); ++i)
            QDir().rename(away + QLatin1Char('/') + moved.at(i), libraryPath + QLatin1Char('/') + moved.at(i));
        moved.clear();
    }
};

// The id of the `row`-th comic of the library, in the database's own order. The window keeps
// no connection of its own here: the test only reads the id, then the deletion path opens the
// database again, like the application does.
qulonglong comicIdInLibrary(const QString &libraryPath, int row)
{
    qulonglong id = 0;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            query.setForwardOnly(true);
            if (query.exec(QStringLiteral("SELECT id FROM comic ORDER BY id"))) {
                for (int current = 0; query.next(); ++current) {
                    if (current == row) {
                        id = query.value(0).toULongLong();
                        break;
                    }
                }
            }
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return id;
}

// The id of the comic with that file name, which is how a test names one comic of a folder
// without depending on the order the database returns the rows in.
qulonglong comicIdByFileName(const QString &libraryPath, const QString &fileName, const QString &folderName = { })
{
    qulonglong id = 0;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            // The tests share one library and more than one folder can hold a cNNN.cbz: a test
            // that names its folder gets the comic of that folder, not the first match.
            if (folderName.isEmpty()) {
                query.prepare(QStringLiteral("SELECT id FROM comic WHERE fileName = :fileName"));
            } else {
                query.prepare(QStringLiteral("SELECT comic.id FROM comic JOIN folder f ON f.id = comic.parentId "
                                             "WHERE comic.fileName = :fileName AND f.name = :folderName"));
                query.bindValue(":folderName", folderName);
            }
            query.bindValue(":fileName", fileName);
            if (query.exec() && query.next())
                id = query.value(0).toULongLong();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return id;
}

// The id of the folder of the library with that name, or 0 when it has none.
qulonglong folderIdNamed(const QString &libraryPath, const QString &name)
{
    qulonglong id = 0;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            query.prepare(QStringLiteral("SELECT id FROM folder WHERE name = :name"));
            query.bindValue(":name", name);
            if (query.exec() && query.next())
                id = query.value(0).toULongLong();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return id;
}

// The type stored for one folder, as the reader of the library sees it.
int storedFolderType(const QString &libraryPath, qulonglong folderId)
{
    int type = -1;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            query.prepare(QStringLiteral("SELECT type FROM folder WHERE id = :id"));
            query.bindValue(":id", folderId);
            if (query.exec() && query.next())
                type = query.value(0).toInt();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return type;
}

// The type of every comic directly inside a folder: a folder write changes the comics too.
QList<int> storedComicTypesIn(const QString &libraryPath, qulonglong folderId)
{
    QList<int> types;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            query.prepare(QStringLiteral("SELECT ci.type FROM comic c INNER JOIN comic_info ci ON (c.comicInfoId = ci.id) "
                                         "WHERE c.parentId = :folder"));
            query.bindValue(":folder", folderId);
            if (query.exec()) {
                while (query.next())
                    types.append(query.value(0).toInt());
            }
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return types;
}

// How many comics the library holds. The slots share one library, and the update slot adds
// comics to it: this test counts what is there instead of assuming the original fixture.
int comicCountInLibrary(const QString &libraryPath)
{
    int count = 0;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            if (query.exec(QStringLiteral("SELECT COUNT(*) FROM comic")) && query.next())
                count = query.value(0).toInt();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return count;
}

// How many comics wait in the trash of the library: the file a deletion moved is only there
// when the deletion used the library the comic came from.
int trashComicCountInLibrary(const QString &libraryPath)
{
    int count = 0;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            if (query.exec(QStringLiteral("SELECT COUNT(*) FROM trash_comic")) && query.next())
                count = query.value(0).toInt();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return count;
}

// The expected issues a folder of the library still asks for. A missing comic is a
// `placeholder` linked to a `folder_placeholder` row, not a row of `comic`.
int placeholderCountInFolder(const QString &libraryPath, qulonglong folderId)
{
    int count = 0;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            query.prepare(QStringLiteral("SELECT COUNT(*) FROM folder_placeholder WHERE folder_id = :folder"));
            query.bindValue(":folder", folderId);
            if (query.exec() && query.next())
                count = query.value(0).toInt();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return count;
}

// An expected issue of a folder, written before the window opens so the order that the page
// builds already holds it.
bool insertPlaceholderIn(const QString &libraryPath, qulonglong folderId, qulonglong placeholderId)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        QSqlQuery query(database);
        query.prepare(QStringLiteral("INSERT INTO placeholder (id, series, number) VALUES (:id, '000', '1')"));
        query.bindValue(":id", placeholderId);
        ok = query.exec();
        if (ok) {
            query.prepare(QStringLiteral("INSERT INTO folder_placeholder (folder_id, placeholder_id) VALUES (:folder, :placeholder)"));
            query.bindValue(":folder", folderId);
            query.bindValue(":placeholder", placeholderId);
            ok = query.exec();
        }
        if (!ok)
            qWarning() << query.lastError().text();
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

// The row of the page that holds the first row of that kind in that folder of that library,
// or -1. A folder can hold a comic and an expected issue at the same time, so the kind is part
// of what a test asks for.
int rowOfKindInThePage(LibraryWindow &window, const QString &libraryPath, qulonglong folderId, const QString &kind)
{
    auto *model = window.unifiedComicsModel;
    if (model == nullptr)
        return -1;

    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        if (index.data(ComicModel::KindRole).toString() != kind)
            continue;
        if (model->folderIdForRow(row) != folderId)
            continue;
        if (QDir::cleanPath(model->libraryPathForRow(row)) == QDir::cleanPath(libraryPath))
            return row;
    }

    return -1;
}

// The series the order sorts on, written after a scan: a test that needs its rows on the first
// page of the all-items list cannot depend on what the slots before it added to the library.
bool setSeriesInLibrary(const QString &libraryPath, const QString &series)
{
    bool ok = false;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        QSqlQuery query(database);
        query.prepare(QStringLiteral("UPDATE comic_info SET series = :series"));
        query.bindValue(":series", series);
        ok = query.exec();
        if (!ok)
            qWarning() << query.lastError().text();
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return ok;
}

// A library next to the fixture, registered so the all-items page lists it too. The caller puts
// the list back when it ends: the other slots expect the fixture's library alone.
QString addLibraryToTheList(const QString &rootPath, const QString &name, const QString &comicPath)
{
    const auto libraryPath = QDir::cleanPath(rootPath + QLatin1Char('/') + name);
    if (!QDir().mkpath(libraryPath) || !writeComicTo(libraryPath, comicPath, Qt::darkMagenta))
        return { };

    QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    LibraryCreator creator(&settings);
    bool failed = false;
    QObject::connect(&creator, &LibraryCreator::failedCreatingDB, &creator, [&failed](const QString &error) {
        qWarning() << error;
        failed = true; }, Qt::DirectConnection);
    QObject::connect(&creator, &LibraryCreator::failedOpeningDB, &creator, [&failed](const QString &error) {
        qWarning() << error;
        failed = true; }, Qt::DirectConnection);
    creator.createLibrary(libraryPath, LibraryPaths::libraryDataPath(libraryPath));
    creator.start();
    if (!creator.wait(120000) || failed)
        return { };

    YACReaderLibraries libraries;
    libraries.load();
    libraries.addLibrary(name, libraryPath);
    if (!libraries.save())
        return { };

    return libraryPath;
}

// Takes the second library out of the list again, whatever the test did.
void removeLibraryFromTheList(const QString &name)
{
    YACReaderLibraries current;
    current.load();
    current.remove(name);
    current.save();
}

// The confirmation of a normal deletion always asks, and nothing offscreen can answer it: a
// timer plays the reader and accepts it, while the delete policy of the test run is put back
// when the slot ends.
struct DeleteConfirmationGuard {
    DeleteConfirmationGuard()
    {
        previous = YACReader::deletePreferences();
        auto preferences = previous;
        preferences.policy = YACReader::DeletePolicy::Trash;
        YACReader::saveDeletePreferences(preferences);

        QObject::connect(&driver, &QTimer::timeout, [] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                box->button(QMessageBox::Yes)->click();
        });
        driver.start(10);
    }

    ~DeleteConfirmationGuard()
    {
        driver.stop();
        YACReader::saveDeletePreferences(previous);
    }

    QTimer driver;
    YACReader::DeletePreferences previous;
};

// How many comics of the library are marked as read. The multi-selection slots check that an
// action reached every selected comic, not just the first one.
int readComicCountInLibrary(const QString &libraryPath)
{
    int count = 0;
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            query.setForwardOnly(true);
            if (query.exec(QStringLiteral("SELECT COUNT(*) FROM comic_info WHERE read = 1")) && query.next())
                count = query.value(0).toInt();
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return count;
}

// Puts the read flags back the way the fixture has them. The "Set as unread" action cannot do
// it: DBHelper treats a comic whose current page is the last one as read, and the fixture
// comics have a single page, so unread immediately becomes read again.
void clearReadFlagsInLibrary(const QString &libraryPath)
{
    QString connectionName;
    {
        QSqlDatabase database = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        connectionName = database.connectionName();
        if (database.isOpen()) {
            QSqlQuery query(database);
            query.exec(QStringLiteral("UPDATE comic_info SET read = 0"));
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
}

// Asks the window to scan the library again, waiting for a scan another slot may have left
// running. False when the scan could not be started.
bool updateTheLibrary(LibraryWindow &window)
{
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto result = window.librariesUpdateCoordinator->requestLibrariesUpdate();
        if (result != LibrariesUpdateCoordinator::UpdateRequestResult::AlreadyRunning)
            return result == LibrariesUpdateCoordinator::UpdateRequestResult::Started;
        QTest::qWait(100);
    }
    return false;
}

}

void LibraryWindowTest::initTestCase()
{
    // Before anything is written: the whole point of the test location is that a mistake
    // here cannot corrupt the library list the user runs with.
    QVERIFY2(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation).contains("qttest"),
             "the settings are not isolated: refusing to touch the real library list");

    // The window shows What's New once per version, and that dialog would take the focus
    // away from the assertions. The common settings are redirected too.
    QSettings commonSettings(YACReader::getCommonSettingsFilePath(), QSettings::IniFormat);
    commonSettings.setValue("LAST_VERSION_INSTALLED", VERSION);

    // The comparison entry is asserted against its default; a shortcut stored by an earlier run
    // of the suite (or by the editor) would decide the value instead.
    QSettings librarySettings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    librarySettings.beginGroup("shortcuts");
    librarySettings.remove(COMPARE_COMICS_ACTION_YL);
    librarySettings.endGroup();

    httpServer = new YACReaderHttpServer();

    auto *appearanceConfig = new AppearanceConfiguration(
            YACReader::getCommonSettingsFilePath(),
            YACReader::getSettingsPath() + "/YACReaderLibrary.ini", qApp);
    auto *themeRepo = new ThemeRepository(
            ":/themes", YACReader::getSettingsPath() + "/themes/user", "YACReaderLibrary", minimumThemeVersion);
    ThemeManager::instance().initialize(appearanceConfig, themeRepo);

    root = std::make_unique<QTemporaryDir>();
    QVERIFY(root->isValid());
    libraryPath = QDir::cleanPath(root->filePath("library"));
    QVERIFY(QDir().mkpath(libraryPath));
    QVERIFY(writeComic("01/first.cbz", Qt::red));
    QVERIFY(writeComic("01/second.cbz", Qt::green));
    QVERIFY(writeComic("second.cbz", Qt::blue));

    QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    LibraryCreator creator(&settings);
    bool failed = false;
    connect(&creator, &LibraryCreator::failedCreatingDB, this, [&failed](const QString &error) {
        qWarning() << error;
        failed = true; }, Qt::DirectConnection);
    connect(&creator, &LibraryCreator::failedOpeningDB, this, [&failed](const QString &error) {
        qWarning() << error;
        failed = true; }, Qt::DirectConnection);
    creator.createLibrary(libraryPath, LibraryPaths::libraryDataPath(libraryPath));
    creator.start();
    QVERIFY2(creator.wait(120000), "the temporary library scan did not finish");
    QVERIFY2(!failed, "the temporary library could not be created");

    // A library without a database makes the window ask what to do with it, and a modal
    // dialog cannot be answered here: it would hang the test instead of failing it.
    QVERIFY2(QFile::exists(LibraryPaths::libraryDatabasePath(libraryPath)),
             "the temporary library has no database");

    YACReaderLibraries libraries;
    libraries.addLibrary("test", libraryPath);
    QVERIFY(libraries.save());
}

void LibraryWindowTest::cleanupTestCase()
{
    delete httpServer;
    httpServer = nullptr;
    root.reset();
}

bool LibraryWindowTest::qmlViewsWork()
{
    QTemporaryDir dir;
    if (!dir.isValid())
        return false;

    const auto qmlPath = dir.filePath("probe.qml");
    QFile file(qmlPath);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write("import QtQuick 2.0\nItem { width: 100; height: 100 }\n");
    file.close();

    // The container takes ownership of the view, so the view is not deleted here.
    auto *view = new QQuickView();
    view->setSource(QUrl::fromLocalFile(qmlPath));
    if (view->status() != QQuickView::Ready) {
        delete view;
        return false;
    }

    view->show();
    QWidget *container = QWidget::createWindowContainer(view);
    if (container == nullptr) {
        delete view;
        return false;
    }
    container->resize(200, 200);
    container->show();

    QTest::qWait(100);

    delete container;
    return true;
}

bool LibraryWindowTest::writeComic(const QString &relativePath, const QColor &color)
{
    return writeComicTo(libraryPath, relativePath, color);
}

QString LibraryWindowTest::title(LibraryWindow &window) const
{
    const auto *header = window.findChild<HeaderModel *>();
    return header == nullptr ? QString() : header->folderName();
}

void LibraryWindowTest::settingsStayInTheTestLocation()
{
    qInfo() << "settings path:" << YACReader::getSettingsPath();
    QVERIFY(YACReader::getSettingsPath().contains("qttest"));
}

// N39/N40: the library Options OCR page edits the reader's capture settings in
// the reader's own file, shows the current library default, opens the resolved
// folder and leaves the reader panel's controls in place.
void LibraryWindowTest::theLibraryOptionsOfferTheReadersOcrSettings()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::OcrCapture::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    readerSettings.remove(QStringLiteral("ocr"));
    readerSettings.remove(QStringLiteral("OCR_NOTE_ON_ROTATE"));
    readerSettings.sync();
    const auto cleanReaderSettings = qScopeGuard([&readerSettings] {
        readerSettings.remove(QStringLiteral("ocr"));
        readerSettings.remove(QStringLiteral("OCR_NOTE_ON_ROTATE"));
        readerSettings.sync();
    });

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);

    auto *output = window.optionsDialog->findChild<QLineEdit *>(QStringLiteral("ocrOutputEdit"));
    auto *openFolder = window.optionsDialog->findChild<QPushButton *>(QStringLiteral("ocrOpenOutputDirectory"));
    auto *resetFolder = window.optionsDialog->findChild<QPushButton *>(QStringLiteral("ocrResetOutputDirectory"));
    auto *defaultLabel = window.optionsDialog->findChild<QLabel *>(QStringLiteral("ocrDefaultDirectoryLabel"));
    auto *templateEdit = window.optionsDialog->findChild<QLineEdit *>(QStringLiteral("ocrTemplateEdit"));
    auto *conflict = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("ocrConflictCombo"));
    auto *conversion = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("ocrConversionCombo"));
    auto *fontSize = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("ocrTextFontSize"));
    auto *exitAfterSave = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("ocrExitAfterSave"));
    auto *balance = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("ocrBalanceFileName"));
    auto *pathLimit = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("ocrPathLimit"));
    auto *note = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("ocrNoteOnRotate"));
    auto *models = window.optionsDialog->findChild<QPushButton *>(QStringLiteral("ocrModelsButton"));
    QVERIFY(output != nullptr);
    QVERIFY(openFolder != nullptr);
    QVERIFY(resetFolder != nullptr);
    QVERIFY(defaultLabel != nullptr);
    QVERIFY(templateEdit != nullptr);
    QVERIFY(conflict != nullptr);
    QVERIFY(conversion != nullptr);
    QVERIFY(fontSize != nullptr);
    QVERIFY(exitAfterSave != nullptr);
    QVERIFY(balance != nullptr);
    QVERIFY(pathLimit != nullptr);
    QVERIFY(note != nullptr);
    QVERIFY(models != nullptr);

    const QString defaultDir = YACReader::OcrCapture::defaultOutputDirectory(libraryPath);
    QVERIFY(output->text().isEmpty());
    QVERIFY(defaultLabel->text().contains(QDir::toNativeSeparators(defaultDir)));
    QVERIFY(openFolder->isEnabled());
    QCOMPARE(templateEdit->text(), QStringLiteral("{comic}_p{page}_{text}.png"));
    QCOMPARE(conflict->currentData().toString(), QStringLiteral("rename"));
    QCOMPARE(conversion->currentData().toString(), QStringLiteral("simplified"));
    QVERIFY(balance->isChecked());
    QCOMPARE(pathLimit->value(), 240);
    QVERIFY(note->isChecked());

    QTemporaryDir captures;
    QVERIFY(captures.isValid());
    output->setText(captures.path());
    templateEdit->setText(QStringLiteral("{series}_p{page}_{text}.png"));
    conflict->setCurrentIndex(conflict->findData(QStringLiteral("overwrite")));
    conversion->setCurrentIndex(conversion->findData(QStringLiteral("off")));
    fontSize->setValue(12);
    exitAfterSave->setChecked(true);
    balance->setChecked(false);
    pathLimit->setValue(180);
    note->setChecked(false);

    resetFolder->click();
    QVERIFY(output->text().isEmpty());
    output->setText(captures.path());
    QVERIFY(openFolder->isEnabled());

    models->click();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->findChild<Ocr::ModelManagerDialog *>() != nullptr, 5000);
    if (auto *manager = window.optionsDialog->findChild<Ocr::ModelManagerDialog *>()) {
        manager->close();
    }

    window.optionsDialog->saveOptions();

    QSettings saved(readerIni, QSettings::IniFormat);
    QCOMPARE(saved.value(QStringLiteral("ocr/outputDirectory")).toString(), captures.path());
    QCOMPARE(saved.value(QStringLiteral("ocr/fileNameTemplate")).toString(), QStringLiteral("{series}_p{page}_{text}.png"));
    QCOMPARE(saved.value(QStringLiteral("ocr/conflictPolicy")).toString(), QStringLiteral("overwrite"));
    QCOMPARE(saved.value(QStringLiteral("ocr/autoConversion")).toString(), QStringLiteral("off"));
    QCOMPARE(saved.value(QStringLiteral("ocr/textFontSize")).toInt(), 12);
    QVERIFY(saved.value(QStringLiteral("ocr/exitAfterSave")).toBool());
    QVERIFY(!saved.value(QStringLiteral("ocr/balanceFileName"), true).toBool());
    QCOMPARE(saved.value(QStringLiteral("ocr/pathLengthLimit")).toInt(), 180);
    QVERIFY(!saved.value(QStringLiteral("OCR_NOTE_ON_ROTATE"), true).toBool());
}

// The dialog is created at start-up and kept alive, so the values another
// process changes while it is closed have to be read again on every show.
void LibraryWindowTest::theLibraryOcrPagePicksUpSettingsChangedByTheReader()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::OcrCapture::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    readerSettings.remove(QStringLiteral("ocr"));
    readerSettings.remove(QStringLiteral("OCR_NOTE_ON_ROTATE"));
    readerSettings.sync();
    const auto cleanReaderSettings = qScopeGuard([&readerSettings] {
        readerSettings.remove(QStringLiteral("ocr"));
        readerSettings.remove(QStringLiteral("OCR_NOTE_ON_ROTATE"));
        readerSettings.sync();
    });

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);
    auto *output = window.optionsDialog->findChild<QLineEdit *>(QStringLiteral("ocrOutputEdit"));
    auto *templateEdit = window.optionsDialog->findChild<QLineEdit *>(QStringLiteral("ocrTemplateEdit"));
    auto *note = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("ocrNoteOnRotate"));
    QVERIFY(output != nullptr);
    QVERIFY(templateEdit != nullptr);
    QVERIFY(note != nullptr);
    QVERIFY(output->text().isEmpty());
    QVERIFY(note->isChecked());

    QTemporaryDir captures;
    QVERIFY(captures.isValid());
    readerSettings.setValue(QStringLiteral("ocr/outputDirectory"), captures.path());
    readerSettings.setValue(QStringLiteral("ocr/fileNameTemplate"), QStringLiteral("{comic}_p{page}.png"));
    readerSettings.setValue(QStringLiteral("OCR_NOTE_ON_ROTATE"), false);
    readerSettings.sync();

    window.optionsDialog->close();
    QTRY_VERIFY_WITH_TIMEOUT(!window.optionsDialog->isVisible(), 5000);
    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->isVisible(), 5000);
    QCOMPARE(output->text(), captures.path());
    QCOMPARE(templateEdit->text(), QStringLiteral("{comic}_p{page}.png"));
    QVERIFY(!note->isChecked());
    window.optionsDialog->close();
}

// The library Options Reader page edits the shared random preferences and the
// reader's basic display settings in their own files, restores the recommended
// random values on demand and keeps the reader's keys and defaults intact.
void LibraryWindowTest::theLibraryReaderPageEditsRandomAndDisplaySettings()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    const QString commonIni = YACReader::getCommonSettingsFilePath();
    QVERIFY2(commonIni.contains("qttest"), "the common settings are not isolated");

    QSettings readerSettings(readerIni, QSettings::IniFormat);
    QSettings commonSettings(commonIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings, &commonSettings, &commonIni] {
        readerSettings.remove(QStringLiteral("ENLARGE_IMAGES"));
        readerSettings.remove(QStringLiteral("COVER_IS_SP"));
        readerSettings.remove(QStringLiteral("DOUBLE_PAGE_SHADOW"));
        readerSettings.remove(QStringLiteral("SCALING_METHOD"));
        readerSettings.sync();
        QSettings common(commonIni, QSettings::IniFormat);
        common.remove(QStringLiteral("RANDOM_COMIC_MODE"));
        common.remove(QStringLiteral("RANDOM_COMIC_UNREAD_WEIGHT"));
        common.remove(QStringLiteral("RANDOM_COMIC_STARTED_WEIGHT"));
        common.remove(QStringLiteral("RANDOM_COMIC_READ_WEIGHT"));
        common.remove(QStringLiteral("RANDOM_COMIC_RECENT_ENABLED"));
        common.remove(QStringLiteral("RANDOM_COMIC_RECENT_DAYS"));
        common.remove(QStringLiteral("RANDOM_COMIC_RECENT_MULTIPLIER"));
        common.remove(QStringLiteral("RANDOM_COMIC_HISTORY_LIMIT"));
        common.remove(QStringLiteral("RANDOM_COMIC_HISTORY_MIN_MULTIPLIER"));
        common.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);

    auto *mode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("randomComicModeCombo"));
    auto *unread = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("randomUnreadWeightSpinBox"));
    auto *started = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("randomStartedWeightSpinBox"));
    auto *read = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("randomReadWeightSpinBox"));
    auto *recent = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("randomRecentCheckBox"));
    auto *recentDays = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("randomRecentDaysSpinBox"));
    auto *recentMultiplier = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("randomRecentMultiplierSpinBox"));
    auto *historyLimit = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("randomHistoryLimitSpinBox"));
    auto *historyMin = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("randomHistoryMinMultiplierSpinBox"));
    auto *restoreRandom = window.optionsDialog->findChild<QPushButton *>(QStringLiteral("randomRestoreRecommendedButton"));
    auto *enlarge = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("readerEnlargeImagesCheckBox"));
    auto *coverSinglePage = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("readerCoverSinglePageCheckBox"));
    auto *shadow = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("readerDoublePageShadowCheckBox"));
    auto *scaling = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("readerScalingMethodCombo"));
    QVERIFY(mode != nullptr);
    QVERIFY(unread != nullptr);
    QVERIFY(started != nullptr);
    QVERIFY(read != nullptr);
    QVERIFY(recent != nullptr);
    QVERIFY(recentDays != nullptr);
    QVERIFY(recentMultiplier != nullptr);
    QVERIFY(historyLimit != nullptr);
    QVERIFY(historyMin != nullptr);
    QVERIFY(restoreRandom != nullptr);
    QVERIFY(enlarge != nullptr);
    QVERIFY(coverSinglePage != nullptr);
    QVERIFY(shadow != nullptr);
    QVERIFY(scaling != nullptr);

    QCOMPARE(mode->currentData().toInt(), static_cast<int>(YACReader::RandomComicMode::Weighted));
    QCOMPARE(unread->value(), 1.0);
    QCOMPARE(started->value(), 0.25);
    QCOMPARE(read->value(), 0.02);
    QVERIFY(recent->isChecked());
    QCOMPARE(recentDays->value(), 3);
    QCOMPARE(recentMultiplier->value(), 4.0);
    QCOMPARE(historyLimit->value(), 1000);
    QCOMPARE(historyMin->value(), 0.10);
    QVERIFY(enlarge->isChecked());
    QVERIFY(coverSinglePage->isChecked());
    QVERIFY(!shadow->isChecked());
    QCOMPARE(scaling->currentIndex(), 2);

    mode->setCurrentIndex(mode->findData(static_cast<int>(YACReader::RandomComicMode::Uniform)));
    unread->setValue(2.5);
    QVERIFY(!unread->isEnabled());
    restoreRandom->click();
    QCOMPARE(mode->currentData().toInt(), static_cast<int>(YACReader::RandomComicMode::Weighted));
    QCOMPARE(unread->value(), 1.0);
    QVERIFY(unread->isEnabled());

    mode->setCurrentIndex(mode->findData(static_cast<int>(YACReader::RandomComicMode::Uniform)));
    unread->setValue(2.5);
    started->setValue(0.75);
    read->setValue(0.10);
    recent->setChecked(false);
    recentDays->setValue(9);
    recentMultiplier->setValue(2.25);
    historyLimit->setValue(2500);
    historyMin->setValue(0.33);
    enlarge->setChecked(false);
    coverSinglePage->setChecked(false);
    shadow->setChecked(true);
    scaling->setCurrentIndex(3);

    window.optionsDialog->saveOptions();

    const auto savedRandom = YACReader::randomComicPreferences();
    QCOMPARE(savedRandom.mode, YACReader::RandomComicMode::Uniform);
    QCOMPARE(savedRandom.unreadWeight, 2.5);
    QCOMPARE(savedRandom.startedWeight, 0.75);
    QCOMPARE(savedRandom.readWeight, 0.10);
    QCOMPARE(savedRandom.recentUpdateEnabled, false);
    QCOMPARE(savedRandom.recentUpdateDays, 9);
    QCOMPARE(savedRandom.recentUpdateMultiplier, 2.25);
    QCOMPARE(savedRandom.historyLimit, 2500);
    QCOMPARE(savedRandom.historyMinMultiplier, 0.33);

    QSettings storedReader(readerIni, QSettings::IniFormat);
    QVERIFY(!storedReader.value(QStringLiteral("ENLARGE_IMAGES"), true).toBool());
    QVERIFY(!storedReader.value(QStringLiteral("COVER_IS_SP"), true).toBool());
    QVERIFY(storedReader.value(QStringLiteral("DOUBLE_PAGE_SHADOW"), false).toBool());
    QCOMPARE(storedReader.value(QStringLiteral("SCALING_METHOD")).toInt(), 3);

    const auto savedDisplay = YACReader::ReaderSettings::loadDisplaySettings();
    QVERIFY(!savedDisplay.enlargeImages);
    QVERIFY(!savedDisplay.coverAsSinglePage);
    QVERIFY(savedDisplay.doublePageShadow);
    QCOMPARE(savedDisplay.scalingMethod, 3);
}

// The dialog is created at start-up and kept alive, so the values the reader
// changes while it is closed have to be read again on every show.
void LibraryWindowTest::theLibraryReaderPagePicksUpSettingsChangedByTheReader()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    const QString commonIni = YACReader::getCommonSettingsFilePath();
    QVERIFY2(commonIni.contains("qttest"), "the common settings are not isolated");

    QSettings readerSettings(readerIni, QSettings::IniFormat);
    QSettings commonSettings(commonIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings, &commonSettings, &commonIni] {
        readerSettings.remove(QStringLiteral("ENLARGE_IMAGES"));
        readerSettings.remove(QStringLiteral("COVER_IS_SP"));
        readerSettings.remove(QStringLiteral("DOUBLE_PAGE_SHADOW"));
        readerSettings.remove(QStringLiteral("SCALING_METHOD"));
        readerSettings.sync();
        QSettings common(commonIni, QSettings::IniFormat);
        common.remove(QStringLiteral("RANDOM_COMIC_MODE"));
        common.remove(QStringLiteral("RANDOM_COMIC_UNREAD_WEIGHT"));
        common.remove(QStringLiteral("RANDOM_COMIC_RECENT_ENABLED"));
        common.remove(QStringLiteral("RANDOM_COMIC_RECENT_DAYS"));
        common.remove(QStringLiteral("RANDOM_COMIC_HISTORY_LIMIT"));
        common.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);
    auto *mode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("randomComicModeCombo"));
    auto *unread = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("randomUnreadWeightSpinBox"));
    auto *recent = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("randomRecentCheckBox"));
    auto *recentDays = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("randomRecentDaysSpinBox"));
    auto *historyLimit = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("randomHistoryLimitSpinBox"));
    auto *enlarge = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("readerEnlargeImagesCheckBox"));
    auto *coverSinglePage = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("readerCoverSinglePageCheckBox"));
    auto *shadow = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("readerDoublePageShadowCheckBox"));
    auto *scaling = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("readerScalingMethodCombo"));
    QVERIFY(mode != nullptr);
    QVERIFY(unread != nullptr);
    QVERIFY(recent != nullptr);
    QVERIFY(recentDays != nullptr);
    QVERIFY(historyLimit != nullptr);
    QVERIFY(enlarge != nullptr);
    QVERIFY(coverSinglePage != nullptr);
    QVERIFY(shadow != nullptr);
    QVERIFY(scaling != nullptr);
    QCOMPARE(mode->currentData().toInt(), static_cast<int>(YACReader::RandomComicMode::Weighted));
    QVERIFY(recent->isChecked());
    QVERIFY(enlarge->isChecked());
    QCOMPARE(scaling->currentIndex(), 2);

    QSettings common(commonIni, QSettings::IniFormat);
    common.setValue(QStringLiteral("RANDOM_COMIC_MODE"), static_cast<int>(YACReader::RandomComicMode::Uniform));
    common.setValue(QStringLiteral("RANDOM_COMIC_UNREAD_WEIGHT"), 3.5);
    common.setValue(QStringLiteral("RANDOM_COMIC_RECENT_ENABLED"), false);
    common.setValue(QStringLiteral("RANDOM_COMIC_RECENT_DAYS"), 8);
    common.setValue(QStringLiteral("RANDOM_COMIC_HISTORY_LIMIT"), 500);
    common.sync();
    readerSettings.setValue(QStringLiteral("ENLARGE_IMAGES"), false);
    readerSettings.setValue(QStringLiteral("COVER_IS_SP"), false);
    readerSettings.setValue(QStringLiteral("DOUBLE_PAGE_SHADOW"), true);
    readerSettings.setValue(QStringLiteral("SCALING_METHOD"), 0);
    readerSettings.sync();

    window.optionsDialog->close();
    QTRY_VERIFY_WITH_TIMEOUT(!window.optionsDialog->isVisible(), 5000);
    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->isVisible(), 5000);
    QCOMPARE(mode->currentData().toInt(), static_cast<int>(YACReader::RandomComicMode::Uniform));
    QCOMPARE(unread->value(), 3.5);
    QVERIFY(!recent->isChecked());
    QCOMPARE(recentDays->value(), 8);
    QCOMPARE(historyLimit->value(), 500);
    QVERIFY(!enlarge->isChecked());
    QVERIFY(!coverSinglePage->isChecked());
    QVERIFY(shadow->isChecked());
    QCOMPARE(scaling->currentIndex(), 0);
    window.optionsDialog->close();
}

// The library Options Reader page edits the reader's automatic-joining keys in
// YACReader.ini, writes only the values that changed and leaves unrelated keys
// alone.
void LibraryWindowTest::theLibraryReaderPageEditsSpreadJoinSettings()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings] {
        readerSettings.remove(QStringLiteral("SPREAD_JOIN"));
        readerSettings.remove(QStringLiteral("SPREAD_JOIN_CONTINUOUS"));
        readerSettings.remove(QStringLiteral("SPREAD_JOIN_SENSITIVITY"));
        readerSettings.remove(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP"));
        readerSettings.remove(QStringLiteral("ENLARGE_IMAGES"));
        readerSettings.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);
    readerSettings.setValue(QStringLiteral("ENLARGE_IMAGES"), false);
    readerSettings.sync();

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);

    auto *join = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("spreadJoinCheckBox"));
    auto *continuous = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("spreadJoinContinuousCheckBox"));
    auto *sensitivity = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("spreadSensitivityCombo"));
    auto *overlap = window.optionsDialog->findChild<QSlider *>(QStringLiteral("maxOverlapSlider"));
    auto *overlapValue = window.optionsDialog->findChild<QLabel *>(QStringLiteral("maxOverlapValue"));
    QVERIFY(join != nullptr);
    QVERIFY(continuous != nullptr);
    QVERIFY(sensitivity != nullptr);
    QVERIFY(overlap != nullptr);
    QVERIFY(overlapValue != nullptr);

    QVERIFY(join->isChecked());
    QVERIFY(continuous->isChecked());
    QCOMPARE(sensitivity->currentData().toInt(), 1);
    QCOMPARE(overlap->value(), 12);
    QCOMPARE(overlapValue->text(), QStringLiteral("12%"));

    join->setChecked(false);
    continuous->setChecked(false);
    sensitivity->setCurrentIndex(sensitivity->findData(0));
    overlap->setValue(30);
    QVERIFY(overlapValue->text().contains(QStringLiteral("30%")));
    QVERIFY(overlapValue->text().contains(QStringLiteral("not recommended")));
    QVERIFY(overlapValue->styleSheet().contains(QStringLiteral("c0392b")));

    window.optionsDialog->saveOptions();

    QSettings storedReader(readerIni, QSettings::IniFormat);
    QVERIFY(!storedReader.value(QStringLiteral("SPREAD_JOIN"), true).toBool());
    QVERIFY(!storedReader.value(QStringLiteral("SPREAD_JOIN_CONTINUOUS"), true).toBool());
    QCOMPARE(storedReader.value(QStringLiteral("SPREAD_JOIN_SENSITIVITY")).toInt(), 0);
    QCOMPARE(storedReader.value(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP")).toInt(), 30);
    QVERIFY(!storedReader.value(QStringLiteral("ENLARGE_IMAGES"), true).toBool());

    const auto saved = YACReader::ReaderSettings::loadSpreadJoinSettings();
    QVERIFY(!saved.joinSpreads);
    QVERIFY(!saved.joinInContinuousScroll);
    QCOMPARE(saved.sensitivity, 0);
    QCOMPARE(saved.maxOverlap, 30);
    window.optionsDialog->close();
}

// The dialog is created at start-up and kept alive, so the reader's changes
// while it is closed have to be read again on every show, including a retired
// sensitivity value that displays as Balanced.
void LibraryWindowTest::theLibraryReaderPagePicksUpSpreadSettingsChangedByTheReader()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings] {
        readerSettings.remove(QStringLiteral("SPREAD_JOIN"));
        readerSettings.remove(QStringLiteral("SPREAD_JOIN_CONTINUOUS"));
        readerSettings.remove(QStringLiteral("SPREAD_JOIN_SENSITIVITY"));
        readerSettings.remove(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP"));
        readerSettings.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);
    auto *join = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("spreadJoinCheckBox"));
    auto *continuous = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("spreadJoinContinuousCheckBox"));
    auto *sensitivity = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("spreadSensitivityCombo"));
    auto *overlap = window.optionsDialog->findChild<QSlider *>(QStringLiteral("maxOverlapSlider"));
    auto *overlapValue = window.optionsDialog->findChild<QLabel *>(QStringLiteral("maxOverlapValue"));
    QVERIFY(join != nullptr);
    QVERIFY(continuous != nullptr);
    QVERIFY(sensitivity != nullptr);
    QVERIFY(overlap != nullptr);
    QVERIFY(overlapValue != nullptr);
    QVERIFY(join->isChecked());
    QVERIFY(continuous->isChecked());
    QCOMPARE(sensitivity->currentData().toInt(), 1);
    QCOMPARE(overlap->value(), 12);

    readerSettings.setValue(QStringLiteral("SPREAD_JOIN"), false);
    readerSettings.setValue(QStringLiteral("SPREAD_JOIN_CONTINUOUS"), false);
    readerSettings.setValue(QStringLiteral("SPREAD_JOIN_SENSITIVITY"), 3);
    readerSettings.setValue(QStringLiteral("SPREAD_JOIN_MAX_OVERLAP"), 37);
    readerSettings.sync();

    window.optionsDialog->close();
    QTRY_VERIFY_WITH_TIMEOUT(!window.optionsDialog->isVisible(), 5000);
    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->isVisible(), 5000);
    QVERIFY(!join->isChecked());
    QVERIFY(!continuous->isChecked());
    QCOMPARE(sensitivity->currentData().toInt(), 1);
    QCOMPARE(sensitivity->currentIndex(), sensitivity->findData(1));
    QCOMPARE(overlap->value(), 37);
    QVERIFY(overlapValue->text().contains(QStringLiteral("37%")));
    QVERIFY(overlapValue->text().contains(QStringLiteral("not recommended")));
    window.optionsDialog->close();
}

// The library Options Reader page edits the reader's Webtoon processing keys
// in YACReader.ini, writes only what changed and keeps unrelated keys.
void LibraryWindowTest::theLibraryReaderPageEditsWebtoonProcessingSettings()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings] {
        for (const char *key : {
                     "WEBTOON_SLICING", "WEBTOON_PROCESSING_AUTO_ENTER", "WEBTOON_CUT_SAVE_AND_EXIT",
                     "WEBTOON_CUT_ASK_UNSAVED", "WEBTOON_CUT_UNSAVED_ANSWER", "WEBTOON_CUT_LINE_OVERHANG",
                     "WEBTOON_PAGE_ASPECT", "WEBTOON_MIN_PANEL_ASPECT", "WEBTOON_BAND_DRIFT",
                     "WEBTOON_WIDTH_TOLERANCE", "WEBTOON_GAP_MODE", "WEBTOON_GAP_MARGIN_MODE",
                     "WEBTOON_GAP_MARGIN_PIXELS", "WEBTOON_GAP_MARGIN_PERCENT", "SPREAD_JOIN" }) {
            readerSettings.remove(QString::fromLatin1(key));
        }
        readerSettings.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);
    readerSettings.setValue(QStringLiteral("SPREAD_JOIN"), false);
    readerSettings.sync();

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);

    auto *slicing = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonSlicingCheckBox"));
    auto *autoEnter = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonAutoEnterCheckBox"));
    auto *saveStay = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("webtoonSaveStayRadioButton"));
    auto *saveExit = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("webtoonSaveExitRadioButton"));
    auto *askUnsaved = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonCutAskUnsavedCheckBox"));
    auto *askHint = window.optionsDialog->findChild<QLabel *>(QStringLiteral("webtoonCutAskHintLabel"));
    auto *overhang = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonCutLineOverhangSpinBox"));
    auto *pageAspect = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonPageAspectSpinBox"));
    auto *minDrawing = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonMinPanelAspectSpinBox"));
    auto *bandDrift = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonBandDriftSpinBox"));
    auto *widthTolerance = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonWidthToleranceSpinBox"));
    auto *gapMode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("webtoonGapModeComboBox"));
    auto *marginMode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("webtoonGapMarginModeComboBox"));
    auto *marginPixels = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonGapMarginPixelsSpinBox"));
    auto *marginPercent = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonGapMarginPercentSpinBox"));
    QVERIFY(slicing != nullptr);
    QVERIFY(autoEnter != nullptr);
    QVERIFY(saveStay != nullptr);
    QVERIFY(saveExit != nullptr);
    QVERIFY(askUnsaved != nullptr);
    QVERIFY(askHint != nullptr);
    QVERIFY(overhang != nullptr);
    QVERIFY(pageAspect != nullptr);
    QVERIFY(minDrawing != nullptr);
    QVERIFY(bandDrift != nullptr);
    QVERIFY(widthTolerance != nullptr);
    QVERIFY(gapMode != nullptr);
    QVERIFY(marginMode != nullptr);
    QVERIFY(marginPixels != nullptr);
    QVERIFY(marginPercent != nullptr);

    QVERIFY(!slicing->isChecked());
    QVERIFY(autoEnter->isChecked());
    QVERIFY(saveStay->isChecked());
    QVERIFY(!saveExit->isChecked());
    QVERIFY(askUnsaved->isChecked());
    QVERIFY(askHint->text().isEmpty());
    QCOMPARE(overhang->value(), 24);
    QCOMPARE(pageAspect->value(), 2.0);
    QCOMPARE(minDrawing->value(), 0.45);
    QCOMPARE(bandDrift->value(), 3);
    QCOMPARE(widthTolerance->value(), 1);
    QCOMPARE(gapMode->currentData().toInt(), 0);
    QCOMPARE(marginMode->currentData().toInt(), 0);
    QCOMPARE(marginPixels->value(), 5);
    QVERIFY(marginPixels->isEnabled());
    QCOMPARE(marginPercent->value(), 2.0);
    QVERIFY(!marginPercent->isEnabled());

    slicing->setChecked(true);
    autoEnter->setChecked(false);
    saveExit->setChecked(true);
    QVERIFY(saveExit->isChecked());
    QVERIFY(!saveStay->isChecked());
    askUnsaved->setChecked(false);
    QCOMPARE(askHint->text(), QStringLiteral("Without asking, unsaved changes are saved."));
    overhang->setValue(80);
    pageAspect->setValue(3.5);
    minDrawing->setValue(0.8);
    bandDrift->setValue(12);
    widthTolerance->setValue(4);
    gapMode->setCurrentIndex(gapMode->findData(1));
    marginMode->setCurrentIndex(marginMode->findData(1));
    QVERIFY(!marginPixels->isEnabled());
    QVERIFY(marginPercent->isEnabled());
    marginPixels->setValue(20);
    marginPercent->setValue(4.5);

    window.optionsDialog->saveOptions();

    QSettings storedReader(readerIni, QSettings::IniFormat);
    QVERIFY(storedReader.value(QStringLiteral("WEBTOON_SLICING"), false).toBool());
    QVERIFY(!storedReader.value(QStringLiteral("WEBTOON_PROCESSING_AUTO_ENTER"), true).toBool());
    QVERIFY(storedReader.value(QStringLiteral("WEBTOON_CUT_SAVE_AND_EXIT"), false).toBool());
    QVERIFY(!storedReader.value(QStringLiteral("WEBTOON_CUT_ASK_UNSAVED"), true).toBool());
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_CUT_LINE_OVERHANG")).toInt(), 80);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_PAGE_ASPECT")).toDouble(), 3.5);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_MIN_PANEL_ASPECT")).toDouble(), 0.8);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_BAND_DRIFT")).toInt(), 12);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_WIDTH_TOLERANCE")).toInt(), 4);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_GAP_MODE")).toInt(), 1);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_GAP_MARGIN_MODE")).toInt(), 1);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_GAP_MARGIN_PIXELS")).toInt(), 20);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_GAP_MARGIN_PERCENT")).toDouble(), 4.5);
    QVERIFY(!storedReader.value(QStringLiteral("SPREAD_JOIN"), true).toBool());

    const auto saved = YACReader::ReaderSettings::loadWebtoonProcessingSettings();
    QVERIFY(saved.convertWebtoonsToPages);
    QVERIFY(!saved.openWebtoonsInProcessingMode);
    QVERIFY(saved.cutSaveAndExit);
    QVERIFY(!saved.cutAskUnsaved);
    QCOMPARE(saved.cutLineOverhang, 80);
    QCOMPARE(saved.pageAspectLimit, 3.5);
    QCOMPARE(saved.minDrawingAspect, 0.8);
    QCOMPARE(saved.emptyBandDrift, 12);
    QCOMPARE(saved.pageWidthTolerance, 4);
    QCOMPARE(saved.gapMode, 1);
    QCOMPARE(saved.gapMarginMode, 1);
    QCOMPARE(saved.gapMarginPixels, 20);
    QCOMPARE(saved.gapMarginPercent, 4.5);
    window.optionsDialog->close();
}

// The dialog is created at start-up and kept alive, so the reader's Webtoon
// changes while it is closed have to be read again on every show, including
// normalized values and the remembered unsaved-answer hint.
void LibraryWindowTest::theLibraryReaderPagePicksUpWebtoonSettingsChangedByTheReader()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings] {
        for (const char *key : {
                     "WEBTOON_SLICING", "WEBTOON_PROCESSING_AUTO_ENTER", "WEBTOON_CUT_SAVE_AND_EXIT",
                     "WEBTOON_CUT_ASK_UNSAVED", "WEBTOON_CUT_UNSAVED_ANSWER", "WEBTOON_CUT_LINE_OVERHANG",
                     "WEBTOON_PAGE_ASPECT", "WEBTOON_MIN_PANEL_ASPECT", "WEBTOON_BAND_DRIFT",
                     "WEBTOON_WIDTH_TOLERANCE", "WEBTOON_GAP_MODE", "WEBTOON_GAP_MARGIN_MODE",
                     "WEBTOON_GAP_MARGIN_PIXELS", "WEBTOON_GAP_MARGIN_PERCENT" }) {
            readerSettings.remove(QString::fromLatin1(key));
        }
        readerSettings.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);
    auto *slicing = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonSlicingCheckBox"));
    auto *autoEnter = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonAutoEnterCheckBox"));
    auto *saveStay = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("webtoonSaveStayRadioButton"));
    auto *saveExit = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("webtoonSaveExitRadioButton"));
    auto *askUnsaved = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonCutAskUnsavedCheckBox"));
    auto *askHint = window.optionsDialog->findChild<QLabel *>(QStringLiteral("webtoonCutAskHintLabel"));
    auto *overhang = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonCutLineOverhangSpinBox"));
    auto *pageAspect = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonPageAspectSpinBox"));
    auto *minDrawing = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonMinPanelAspectSpinBox"));
    auto *bandDrift = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonBandDriftSpinBox"));
    auto *widthTolerance = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonWidthToleranceSpinBox"));
    auto *gapMode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("webtoonGapModeComboBox"));
    auto *marginMode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("webtoonGapMarginModeComboBox"));
    auto *marginPixels = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonGapMarginPixelsSpinBox"));
    auto *marginPercent = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonGapMarginPercentSpinBox"));
    QVERIFY(slicing != nullptr);
    QVERIFY(autoEnter != nullptr);
    QVERIFY(saveStay != nullptr);
    QVERIFY(saveExit != nullptr);
    QVERIFY(askUnsaved != nullptr);
    QVERIFY(askHint != nullptr);
    QVERIFY(overhang != nullptr);
    QVERIFY(pageAspect != nullptr);
    QVERIFY(minDrawing != nullptr);
    QVERIFY(bandDrift != nullptr);
    QVERIFY(widthTolerance != nullptr);
    QVERIFY(gapMode != nullptr);
    QVERIFY(marginMode != nullptr);
    QVERIFY(marginPixels != nullptr);
    QVERIFY(marginPercent != nullptr);
    QVERIFY(!slicing->isChecked());
    QVERIFY(autoEnter->isChecked());
    QVERIFY(saveStay->isChecked());
    QVERIFY(askUnsaved->isChecked());
    QCOMPARE(pageAspect->value(), 2.0);

    readerSettings.setValue(QStringLiteral("WEBTOON_SLICING"), true);
    readerSettings.setValue(QStringLiteral("WEBTOON_PROCESSING_AUTO_ENTER"), false);
    readerSettings.setValue(QStringLiteral("WEBTOON_CUT_SAVE_AND_EXIT"), true);
    readerSettings.setValue(QStringLiteral("WEBTOON_CUT_ASK_UNSAVED"), false);
    readerSettings.setValue(QStringLiteral("WEBTOON_CUT_UNSAVED_ANSWER"), 1);
    readerSettings.setValue(QStringLiteral("WEBTOON_CUT_LINE_OVERHANG"), 999);
    readerSettings.setValue(QStringLiteral("WEBTOON_PAGE_ASPECT"), -1.0);
    readerSettings.setValue(QStringLiteral("WEBTOON_MIN_PANEL_ASPECT"), 3.0);
    readerSettings.setValue(QStringLiteral("WEBTOON_BAND_DRIFT"), 80);
    readerSettings.setValue(QStringLiteral("WEBTOON_WIDTH_TOLERANCE"), -2);
    readerSettings.setValue(QStringLiteral("WEBTOON_GAP_MODE"), 7);
    readerSettings.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_MODE"), 9);
    readerSettings.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_PIXELS"), 500);
    readerSettings.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_PERCENT"), 99.0);
    readerSettings.sync();

    window.optionsDialog->close();
    QTRY_VERIFY_WITH_TIMEOUT(!window.optionsDialog->isVisible(), 5000);
    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->isVisible(), 5000);
    QVERIFY(slicing->isChecked());
    QVERIFY(!autoEnter->isChecked());
    QVERIFY(saveExit->isChecked());
    QVERIFY(!saveStay->isChecked());
    QVERIFY(!askUnsaved->isChecked());
    QCOMPARE(askHint->text(), QStringLiteral("Without asking, unsaved changes are discarded."));
    QCOMPARE(overhang->value(), 200);
    QCOMPARE(pageAspect->value(), 0.0);
    QCOMPARE(minDrawing->value(), 1.0);
    QCOMPARE(bandDrift->value(), 64);
    QCOMPARE(widthTolerance->value(), 0);
    QCOMPARE(gapMode->currentData().toInt(), 0);
    QCOMPARE(marginMode->currentData().toInt(), 0);
    QCOMPARE(marginPixels->value(), 100);
    QVERIFY(marginPixels->isEnabled());
    QCOMPARE(marginPercent->value(), 10.0);
    QVERIFY(!marginPercent->isEnabled());
    window.optionsDialog->close();
}

// Restore on the library page waits for Save and only resets the cutting
// fields; Cancel leaves the file alone. Clear slice cache removes only the
// shared cache's own files and writes no setting.
void LibraryWindowTest::theLibraryReaderPageRestoresWebtoonDefaultsAndClearsTheCache()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings] {
        for (const char *key : {
                     "WEBTOON_SLICING", "WEBTOON_PROCESSING_AUTO_ENTER", "WEBTOON_CUT_SAVE_AND_EXIT",
                     "WEBTOON_CUT_ASK_UNSAVED", "WEBTOON_CUT_UNSAVED_ANSWER", "WEBTOON_CUT_LINE_OVERHANG",
                     "WEBTOON_PAGE_ASPECT", "WEBTOON_MIN_PANEL_ASPECT", "WEBTOON_BAND_DRIFT",
                     "WEBTOON_WIDTH_TOLERANCE", "WEBTOON_GAP_MODE", "WEBTOON_GAP_MARGIN_MODE",
                     "WEBTOON_GAP_MARGIN_PIXELS", "WEBTOON_GAP_MARGIN_PERCENT" }) {
            readerSettings.remove(QString::fromLatin1(key));
        }
        readerSettings.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);
    readerSettings.setValue(QStringLiteral("WEBTOON_SLICING"), true);
    readerSettings.setValue(QStringLiteral("WEBTOON_PROCESSING_AUTO_ENTER"), false);
    readerSettings.setValue(QStringLiteral("WEBTOON_CUT_SAVE_AND_EXIT"), true);
    readerSettings.setValue(QStringLiteral("WEBTOON_CUT_ASK_UNSAVED"), false);
    readerSettings.setValue(QStringLiteral("WEBTOON_CUT_LINE_OVERHANG"), 80);
    readerSettings.setValue(QStringLiteral("WEBTOON_PAGE_ASPECT"), 3.5);
    readerSettings.setValue(QStringLiteral("WEBTOON_MIN_PANEL_ASPECT"), 0.8);
    readerSettings.setValue(QStringLiteral("WEBTOON_BAND_DRIFT"), 12);
    readerSettings.setValue(QStringLiteral("WEBTOON_WIDTH_TOLERANCE"), 4);
    readerSettings.setValue(QStringLiteral("WEBTOON_GAP_MODE"), 1);
    readerSettings.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_MODE"), 1);
    readerSettings.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_PIXELS"), 20);
    readerSettings.setValue(QStringLiteral("WEBTOON_GAP_MARGIN_PERCENT"), 4.5);
    readerSettings.sync();

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);
    auto *slicing = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonSlicingCheckBox"));
    auto *autoEnter = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonAutoEnterCheckBox"));
    auto *saveExit = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("webtoonSaveExitRadioButton"));
    auto *askUnsaved = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("webtoonCutAskUnsavedCheckBox"));
    auto *overhang = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonCutLineOverhangSpinBox"));
    auto *pageAspect = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonPageAspectSpinBox"));
    auto *minDrawing = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonMinPanelAspectSpinBox"));
    auto *bandDrift = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonBandDriftSpinBox"));
    auto *widthTolerance = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonWidthToleranceSpinBox"));
    auto *gapMode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("webtoonGapModeComboBox"));
    auto *marginMode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("webtoonGapMarginModeComboBox"));
    auto *marginPixels = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonGapMarginPixelsSpinBox"));
    auto *marginPercent = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonGapMarginPercentSpinBox"));
    auto *restore = window.optionsDialog->findChild<QPushButton *>(QStringLiteral("webtoonRestoreRecommendedButton"));
    auto *clearCache = window.optionsDialog->findChild<QPushButton *>(QStringLiteral("webtoonClearCacheButton"));
    QVERIFY(slicing != nullptr);
    QVERIFY(autoEnter != nullptr);
    QVERIFY(saveExit != nullptr);
    QVERIFY(askUnsaved != nullptr);
    QVERIFY(overhang != nullptr);
    QVERIFY(pageAspect != nullptr);
    QVERIFY(minDrawing != nullptr);
    QVERIFY(bandDrift != nullptr);
    QVERIFY(widthTolerance != nullptr);
    QVERIFY(gapMode != nullptr);
    QVERIFY(marginMode != nullptr);
    QVERIFY(marginPixels != nullptr);
    QVERIFY(marginPercent != nullptr);
    QVERIFY(restore != nullptr);
    QVERIFY(clearCache != nullptr);

    restore->click();
    QCOMPARE(pageAspect->value(), 2.0);
    QCOMPARE(minDrawing->value(), 0.45);
    QCOMPARE(bandDrift->value(), 3);
    QCOMPARE(widthTolerance->value(), 1);
    QCOMPARE(gapMode->currentData().toInt(), 0);
    QCOMPARE(marginMode->currentData().toInt(), 0);
    QCOMPARE(marginPixels->value(), 5);
    QVERIFY(marginPixels->isEnabled());
    QCOMPARE(marginPercent->value(), 4.5);
    QVERIFY(!marginPercent->isEnabled());
    QVERIFY(slicing->isChecked());
    QVERIFY(!autoEnter->isChecked());
    QVERIFY(saveExit->isChecked());
    QVERIFY(!askUnsaved->isChecked());
    QCOMPARE(overhang->value(), 80);

    QSettings beforeSave(readerIni, QSettings::IniFormat);
    QCOMPARE(beforeSave.value(QStringLiteral("WEBTOON_PAGE_ASPECT")).toDouble(), 3.5);
    QCOMPARE(beforeSave.value(QStringLiteral("WEBTOON_GAP_MODE")).toInt(), 1);

    window.optionsDialog->close();
    QTRY_VERIFY_WITH_TIMEOUT(!window.optionsDialog->isVisible(), 5000);
    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->isVisible(), 5000);
    QCOMPARE(pageAspect->value(), 3.5);
    QCOMPARE(minDrawing->value(), 0.8);
    QCOMPARE(bandDrift->value(), 12);
    QCOMPARE(widthTolerance->value(), 4);
    QCOMPARE(gapMode->currentData().toInt(), 1);
    QCOMPARE(marginMode->currentData().toInt(), 1);
    QCOMPARE(marginPixels->value(), 20);

    restore->click();
    window.optionsDialog->saveOptions();
    QSettings afterSave(readerIni, QSettings::IniFormat);
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_PAGE_ASPECT")).toDouble(), 2.0);
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_MIN_PANEL_ASPECT")).toDouble(), 0.45);
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_BAND_DRIFT")).toInt(), 3);
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_WIDTH_TOLERANCE")).toInt(), 1);
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_GAP_MODE")).toInt(), 0);
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_GAP_MARGIN_MODE")).toInt(), 0);
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_GAP_MARGIN_PIXELS")).toInt(), 5);
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_GAP_MARGIN_PERCENT")).toDouble(), 4.5);
    QVERIFY(afterSave.value(QStringLiteral("WEBTOON_SLICING"), false).toBool());
    QVERIFY(!afterSave.value(QStringLiteral("WEBTOON_PROCESSING_AUTO_ENTER"), true).toBool());
    QVERIFY(afterSave.value(QStringLiteral("WEBTOON_CUT_SAVE_AND_EXIT"), false).toBool());
    QVERIFY(!afterSave.value(QStringLiteral("WEBTOON_CUT_ASK_UNSAVED"), true).toBool());
    QCOMPARE(afterSave.value(QStringLiteral("WEBTOON_CUT_LINE_OVERHANG")).toInt(), 80);

    const QString cacheDirectory = YACReader::WebtoonCache::directory();
    QVERIFY2(cacheDirectory.contains("qttest"), "the webtoon cache is not isolated");
    QVERIFY(QDir().mkpath(cacheDirectory));
    const QString keep = QDir(cacheDirectory).filePath(QStringLiteral("library-window-test-keep.txt"));
    const QStringList cacheFiles {
        QDir(cacheDirectory).filePath(QStringLiteral("library-window-test.bin")),
        QDir(cacheDirectory).filePath(QStringLiteral("library-window-test.cuts.txt")),
        QDir(cacheDirectory).filePath(QStringLiteral("library-window-test.measure"))
    };
    const auto removeTestFiles = [keep, cacheFiles] {
        QFile::remove(keep);
        for (const QString &path : cacheFiles) {
            QFile::remove(path);
        }
    };
    removeTestFiles();
    const auto cleanCacheFiles = qScopeGuard(removeTestFiles);
    for (const QString &path : cacheFiles) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("cache");
    }
    {
        QFile file(keep);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("keep");
    }

    clearCache->click();
    QVERIFY(!QFile::exists(cacheFiles.at(0)));
    QVERIFY(!QFile::exists(cacheFiles.at(1)));
    QVERIFY(!QFile::exists(cacheFiles.at(2)));
    QVERIFY(QFile::exists(keep));
    QSettings afterClear(readerIni, QSettings::IniFormat);
    QCOMPARE(afterClear.value(QStringLiteral("WEBTOON_PAGE_ASPECT")).toDouble(), 2.0);
    window.optionsDialog->close();
}

// The library Options Reader page edits the remaining general reader
// preferences in YACReader.ini, writes only changed values, keeps unrelated
// keys and follows the magnifier's circular/ring dependency.
void LibraryWindowTest::theLibraryReaderPageEditsGeneralPreferences()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings] {
        for (const char *key : {
                     "SHOW_TIME_IN_INFO", "HISTORY_PANEL_SIDE", "MAG_GLASS_CIRCULAR", "MAG_GLASS_RING",
                     "MAG_GLASS_EDGE_EASE", "DISABLE_SCROLL_ANIMATION", "DO_NOT_TURN_PAGE_ON_SCROLL",
                     "USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE", "MOUSE_MODE", "ESCAPE_KEY_BEHAVIOR",
                     "READER_JUMP_STEP", "WEBTOON_JUMP_STEP", "READER_GOTO_DEFAULT_FIELD", "SPREAD_JOIN" }) {
            readerSettings.remove(QString::fromLatin1(key));
        }
        readerSettings.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);
    readerSettings.setValue(QStringLiteral("SPREAD_JOIN"), false);
    readerSettings.sync();

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);

    auto *showTime = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("showTimeInInformationCheckBox"));
    auto *historySide = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("historyPanelSideCombo"));
    auto *circular = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("circularMagnifyingGlassCheckBox"));
    auto *ring = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("magnifyingGlassRingCheckBox"));
    auto *edgeEase = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("magnifyingGlassEdgeEaseCheckBox"));
    auto *disableScroll = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("disableScrollAnimationsCheckBox"));
    auto *doNotTurn = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("doNotTurnPageOnScrollCheckBox"));
    auto *singleStep = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("useSingleScrollStepToTurnPageCheckBox"));
    auto *normalMouse = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("normalMouseModeRadioButton"));
    auto *leftRightMouse = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("leftRightNavigationMouseModeRadioButton"));
    auto *hotAreas = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("hotAreasMouseModeRadioButton"));
    auto *escapeQuits = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("escapeQuitsRadioButton"));
    auto *escapeCancels = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("escapeCancelsModeRadioButton"));
    auto *readerJump = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("readerJumpStepSpinBox"));
    auto *webtoonJump = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonJumpStepSpinBox"));
    auto *goToField = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("goToDefaultFieldCombo"));
    QVERIFY(showTime != nullptr);
    QVERIFY(historySide != nullptr);
    QVERIFY(circular != nullptr);
    QVERIFY(ring != nullptr);
    QVERIFY(edgeEase != nullptr);
    QVERIFY(disableScroll != nullptr);
    QVERIFY(doNotTurn != nullptr);
    QVERIFY(singleStep != nullptr);
    QVERIFY(normalMouse != nullptr);
    QVERIFY(leftRightMouse != nullptr);
    QVERIFY(hotAreas != nullptr);
    QVERIFY(escapeQuits != nullptr);
    QVERIFY(escapeCancels != nullptr);
    QVERIFY(readerJump != nullptr);
    QVERIFY(webtoonJump != nullptr);
    QVERIFY(goToField != nullptr);

    QVERIFY(showTime->isChecked());
    QCOMPARE(historySide->currentData().toInt(), 0);
    QVERIFY(!circular->isChecked());
    QVERIFY(ring->isChecked());
    QVERIFY(!ring->isEnabled());
    QVERIFY(edgeEase->isChecked());
    QCOMPARE(disableScroll->isChecked(), YACReader::ReaderSettings::DefaultDisableScrollAnimations);
    QVERIFY(!doNotTurn->isChecked());
    QVERIFY(!singleStep->isChecked());
    QVERIFY(normalMouse->isChecked());
    QVERIFY(!leftRightMouse->isChecked());
    QVERIFY(!hotAreas->isChecked());
    QVERIFY(escapeQuits->isChecked());
    QVERIFY(!escapeCancels->isChecked());
    QCOMPARE(readerJump->value(), 5);
    QCOMPARE(webtoonJump->value(), 10);
    QCOMPARE(goToField->currentData().toInt(), 0);

    showTime->setChecked(false);
    historySide->setCurrentIndex(historySide->findData(1));
    circular->setChecked(true);
    QVERIFY(ring->isEnabled());
    ring->setChecked(false);
    edgeEase->setChecked(false);
    disableScroll->setChecked(!YACReader::ReaderSettings::DefaultDisableScrollAnimations);
    doNotTurn->setChecked(true);
    singleStep->setChecked(true);
    hotAreas->setChecked(true);
    escapeCancels->setChecked(true);
    readerJump->setValue(42);
    webtoonJump->setValue(77);
    goToField->setCurrentIndex(goToField->findData(1));

    window.optionsDialog->saveOptions();

    QSettings storedReader(readerIni, QSettings::IniFormat);
    QVERIFY(!storedReader.value(QStringLiteral("SHOW_TIME_IN_INFO"), true).toBool());
    QCOMPARE(storedReader.value(QStringLiteral("HISTORY_PANEL_SIDE")).toInt(), 1);
    QVERIFY(storedReader.value(QStringLiteral("MAG_GLASS_CIRCULAR"), false).toBool());
    QVERIFY(!storedReader.value(QStringLiteral("MAG_GLASS_RING"), true).toBool());
    QVERIFY(!storedReader.value(QStringLiteral("MAG_GLASS_EDGE_EASE"), true).toBool());
    QCOMPARE(storedReader.value(QStringLiteral("DISABLE_SCROLL_ANIMATION")).toBool(),
             !YACReader::ReaderSettings::DefaultDisableScrollAnimations);
    QVERIFY(storedReader.value(QStringLiteral("DO_NOT_TURN_PAGE_ON_SCROLL"), false).toBool());
    QVERIFY(storedReader.value(QStringLiteral("USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE"), false).toBool());
    QCOMPARE(storedReader.value(QStringLiteral("MOUSE_MODE")).toInt(), 2);
    QCOMPARE(storedReader.value(QStringLiteral("ESCAPE_KEY_BEHAVIOR")).toInt(), 1);
    QCOMPARE(storedReader.value(QStringLiteral("READER_JUMP_STEP")).toInt(), 42);
    QCOMPARE(storedReader.value(QStringLiteral("WEBTOON_JUMP_STEP")).toInt(), 77);
    QCOMPARE(storedReader.value(QStringLiteral("READER_GOTO_DEFAULT_FIELD")).toInt(), 1);
    QVERIFY(!storedReader.value(QStringLiteral("SPREAD_JOIN"), true).toBool());

    const auto saved = YACReader::ReaderSettings::loadGeneralReaderSettings();
    QVERIFY(!saved.showTimeInInformation);
    QCOMPARE(saved.historyPanelSide, 1);
    QVERIFY(saved.magnifyingGlassCircular);
    QVERIFY(!saved.magnifyingGlassRing);
    QVERIFY(!saved.magnifyingGlassEdgeEase);
    QCOMPARE(saved.disableScrollAnimations, !YACReader::ReaderSettings::DefaultDisableScrollAnimations);
    QVERIFY(saved.doNotTurnPageOnScroll);
    QVERIFY(saved.useSingleScrollStepToTurnPage);
    QCOMPARE(saved.mouseMode, 2);
    QCOMPARE(saved.escapeKeyBehavior, 1);
    QCOMPARE(saved.readerJumpStep, 42);
    QCOMPARE(saved.webtoonJumpStep, 77);
    QCOMPARE(saved.goToDefaultField, 1);
    window.optionsDialog->close();
}

// The dialog is created at start-up and kept alive, so the reader's changes to
// the general preferences while it is closed are read again on every show.
void LibraryWindowTest::theLibraryReaderPagePicksUpGeneralSettingsChangedByTheReader()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString readerIni = YACReader::ReaderSettings::readerSettingsFilePath();
    QVERIFY2(readerIni.contains("qttest"), "the reader settings are not isolated");
    QSettings readerSettings(readerIni, QSettings::IniFormat);
    const auto removeKeys = [&readerSettings] {
        for (const char *key : {
                     "SHOW_TIME_IN_INFO", "HISTORY_PANEL_SIDE", "MAG_GLASS_CIRCULAR", "MAG_GLASS_RING",
                     "MAG_GLASS_EDGE_EASE", "DISABLE_SCROLL_ANIMATION", "DO_NOT_TURN_PAGE_ON_SCROLL",
                     "USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE", "MOUSE_MODE", "ESCAPE_KEY_BEHAVIOR",
                     "READER_JUMP_STEP", "WEBTOON_JUMP_STEP", "READER_GOTO_DEFAULT_FIELD" }) {
            readerSettings.remove(QString::fromLatin1(key));
        }
        readerSettings.sync();
    };
    removeKeys();
    const auto cleanReaderSettings = qScopeGuard(removeKeys);

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);
    auto *showTime = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("showTimeInInformationCheckBox"));
    auto *historySide = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("historyPanelSideCombo"));
    auto *circular = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("circularMagnifyingGlassCheckBox"));
    auto *ring = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("magnifyingGlassRingCheckBox"));
    auto *edgeEase = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("magnifyingGlassEdgeEaseCheckBox"));
    auto *disableScroll = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("disableScrollAnimationsCheckBox"));
    auto *doNotTurn = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("doNotTurnPageOnScrollCheckBox"));
    auto *singleStep = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("useSingleScrollStepToTurnPageCheckBox"));
    auto *normalMouse = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("normalMouseModeRadioButton"));
    auto *leftRightMouse = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("leftRightNavigationMouseModeRadioButton"));
    auto *hotAreas = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("hotAreasMouseModeRadioButton"));
    auto *escapeQuits = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("escapeQuitsRadioButton"));
    auto *escapeCancels = window.optionsDialog->findChild<QRadioButton *>(QStringLiteral("escapeCancelsModeRadioButton"));
    auto *readerJump = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("readerJumpStepSpinBox"));
    auto *webtoonJump = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("webtoonJumpStepSpinBox"));
    auto *goToField = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("goToDefaultFieldCombo"));
    QVERIFY(showTime != nullptr);
    QVERIFY(historySide != nullptr);
    QVERIFY(circular != nullptr);
    QVERIFY(ring != nullptr);
    QVERIFY(edgeEase != nullptr);
    QVERIFY(disableScroll != nullptr);
    QVERIFY(doNotTurn != nullptr);
    QVERIFY(singleStep != nullptr);
    QVERIFY(normalMouse != nullptr);
    QVERIFY(leftRightMouse != nullptr);
    QVERIFY(hotAreas != nullptr);
    QVERIFY(escapeQuits != nullptr);
    QVERIFY(escapeCancels != nullptr);
    QVERIFY(readerJump != nullptr);
    QVERIFY(webtoonJump != nullptr);
    QVERIFY(goToField != nullptr);
    QVERIFY(showTime->isChecked());
    QCOMPARE(historySide->currentData().toInt(), 0);
    QVERIFY(normalMouse->isChecked());
    QVERIFY(escapeQuits->isChecked());
    QCOMPARE(readerJump->value(), 5);
    QCOMPARE(webtoonJump->value(), 10);
    QCOMPARE(goToField->currentData().toInt(), 0);

    readerSettings.setValue(QStringLiteral("SHOW_TIME_IN_INFO"), false);
    readerSettings.setValue(QStringLiteral("HISTORY_PANEL_SIDE"), 7);
    readerSettings.setValue(QStringLiteral("MAG_GLASS_CIRCULAR"), true);
    readerSettings.setValue(QStringLiteral("MAG_GLASS_RING"), false);
    readerSettings.setValue(QStringLiteral("MAG_GLASS_EDGE_EASE"), false);
    readerSettings.setValue(QStringLiteral("DISABLE_SCROLL_ANIMATION"), true);
    readerSettings.setValue(QStringLiteral("DO_NOT_TURN_PAGE_ON_SCROLL"), true);
    readerSettings.setValue(QStringLiteral("USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE"), true);
    readerSettings.setValue(QStringLiteral("MOUSE_MODE"), 2);
    readerSettings.setValue(QStringLiteral("ESCAPE_KEY_BEHAVIOR"), 7);
    readerSettings.setValue(QStringLiteral("READER_JUMP_STEP"), 9999);
    readerSettings.setValue(QStringLiteral("WEBTOON_JUMP_STEP"), 0);
    readerSettings.setValue(QStringLiteral("READER_GOTO_DEFAULT_FIELD"), 5);
    readerSettings.sync();

    window.optionsDialog->close();
    QTRY_VERIFY_WITH_TIMEOUT(!window.optionsDialog->isVisible(), 5000);
    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->isVisible(), 5000);
    QVERIFY(!showTime->isChecked());
    QCOMPARE(historySide->currentData().toInt(), 0);
    QVERIFY(circular->isChecked());
    QVERIFY(ring->isEnabled());
    QVERIFY(!ring->isChecked());
    QVERIFY(!edgeEase->isChecked());
    QVERIFY(disableScroll->isChecked());
    QVERIFY(doNotTurn->isChecked());
    QVERIFY(singleStep->isChecked());
    QVERIFY(!normalMouse->isChecked());
    QVERIFY(!leftRightMouse->isChecked());
    QVERIFY(hotAreas->isChecked());
    QVERIFY(escapeQuits->isChecked());
    QVERIFY(!escapeCancels->isChecked());
    QCOMPARE(readerJump->value(), 999);
    QCOMPARE(webtoonJump->value(), 1);
    QCOMPARE(goToField->currentData().toInt(), 1);
    window.optionsDialog->close();
}

// The Reader page is taller than the dialog. The wheel scrolls the page over a
// field that is not focused instead of changing its value; once the field has
// focus the wheel still adjusts it, as it does in the reader's own Options.
void LibraryWindowTest::theLibraryReaderPageWheelScrollsOverUnfocusedControls()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);

    auto *scroll = window.optionsDialog->findChild<QScrollArea *>();
    QVERIFY(scroll != nullptr);
    auto *pages = qobject_cast<QStackedWidget *>(scroll->parentWidget());
    QVERIFY(pages != nullptr);
    auto *navigation = pages->parentWidget()->findChild<QListWidget *>();
    auto *pageAspect = window.optionsDialog->findChild<QDoubleSpinBox *>(QStringLiteral("webtoonPageAspectSpinBox"));
    auto *gapMode = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("webtoonGapModeComboBox"));
    auto *overlap = window.optionsDialog->findChild<QSlider *>(QStringLiteral("maxOverlapSlider"));
    QVERIFY(navigation != nullptr);
    QVERIFY(pageAspect != nullptr);
    QVERIFY(gapMode != nullptr);
    QVERIFY(overlap != nullptr);

    const int readerRow = pages->indexOf(scroll);
    QVERIFY(readerRow >= 0);
    navigation->setCurrentRow(readerRow);
    window.optionsDialog->resize(720, 460);
    QCoreApplication::processEvents();
    QScrollBar *bar = scroll->verticalScrollBar();
    QVERIFY(bar != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(bar->maximum() > 0, 5000);

    const auto sendWheel = [](QWidget *target, int angleDeltaY) {
        const QPointF pos = target->rect().center();
        QWheelEvent event(pos, target->mapToGlobal(pos), QPoint(), QPoint(0, angleDeltaY),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(target, &event);
    };

    const double aspectBefore = pageAspect->value();
    bar->setValue(0);
    QVERIFY(!pageAspect->hasFocus());
    sendWheel(pageAspect, -120);
    QCOMPARE(pageAspect->value(), aspectBefore);
    QVERIFY(bar->value() > 0);

    const int gapModeBefore = gapMode->currentData().toInt();
    bar->setValue(0);
    QVERIFY(!gapMode->hasFocus());
    sendWheel(gapMode, -120);
    QCOMPARE(gapMode->currentData().toInt(), gapModeBefore);
    QVERIFY(bar->value() > 0);

    const int overlapBefore = overlap->value();
    bar->setValue(0);
    QVERIFY(!overlap->hasFocus());
    sendWheel(overlap, -120);
    QCOMPARE(overlap->value(), overlapBefore);
    QVERIFY(bar->value() > 0);

    // A field that already has focus keeps the wheel for itself.
    QApplication::setActiveWindow(window.optionsDialog);
    pageAspect->setFocus();
    QTRY_VERIFY(pageAspect->hasFocus());
    bar->setValue(0);
    const double focusedBefore = pageAspect->value();
    sendWheel(pageAspect, -120);
    QVERIFY(pageAspect->value() < focusedBefore);
    QCOMPARE(bar->value(), 0);

    window.optionsDialog->close();
}

void LibraryWindowTest::theLibraryOptionsPagesKeepTheWheelOffUnfocusedValues()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);

    auto *readerScroll = window.optionsDialog->findChild<QScrollArea *>();
    QVERIFY(readerScroll != nullptr);
    auto *pages = qobject_cast<QStackedWidget *>(readerScroll->parentWidget());
    QVERIFY(pages != nullptr);
    auto *navigation = pages->parentWidget()->findChild<QListWidget *>();
    auto *fontSpin = window.optionsDialog->findChild<QSpinBox *>(QStringLiteral("ocrTextFontSize"));
    auto *conflictCombo = window.optionsDialog->findChild<QComboBox *>(QStringLiteral("ocrConflictCombo"));
    QVERIFY(navigation != nullptr);
    QVERIFY(fontSpin != nullptr);
    QVERIFY(conflictCombo != nullptr);

    QWidget *ocrPage = conflictCombo;
    while (ocrPage != nullptr && ocrPage->parentWidget() != pages)
        ocrPage = ocrPage->parentWidget();
    QVERIFY(ocrPage != nullptr);
    const int ocrRow = pages->indexOf(ocrPage);
    QVERIFY(ocrRow >= 0);
    navigation->setCurrentRow(ocrRow);
    window.optionsDialog->resize(720, 460);
    QCoreApplication::processEvents();

    const auto sendWheel = [](QWidget *target, int angleDeltaY) {
        const QPointF pos = target->rect().center();
        QWheelEvent event(pos, target->mapToGlobal(pos), QPoint(), QPoint(0, angleDeltaY),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(target, &event);
    };

    QApplication::setActiveWindow(window.optionsDialog);
    window.optionsDialog->setFocus(Qt::OtherFocusReason);
    QCoreApplication::processEvents();
    QVERIFY(!fontSpin->hasFocus());
    QVERIFY(!conflictCombo->hasFocus());

    const int fontBefore = fontSpin->value();
    sendWheel(fontSpin, -120);
    QCOMPARE(fontSpin->value(), fontBefore);
    if (QLineEdit *edit = fontSpin->findChild<QLineEdit *>()) {
        sendWheel(edit, -120);
        QCOMPARE(fontSpin->value(), fontBefore);
    }

    const int conflictBefore = conflictCombo->currentIndex();
    sendWheel(conflictCombo, -120);
    QCOMPARE(conflictCombo->currentIndex(), conflictBefore);

    // A focused field still takes the wheel and changes its value.
    fontSpin->setFocus();
    QTRY_VERIFY(fontSpin->hasFocus());
    sendWheel(fontSpin, -120);
    QVERIFY(fontSpin->value() != fontBefore);

    window.optionsDialog->close();
}

void LibraryWindowTest::writeStartupSettings(int panelMode, const QString &scope)
{
    QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    settings.beginGroup("libraryConfig");
    settings.setValue(FOLDER_PANEL_MODE, panelMode);
    // The fork browses folders in the grid view, where the folders and the comics of a folder
    // are one page. Without the key the application falls back to the flow view, and the
    // folder cards of these tests would never be on screen.
    settings.setValue(COMICS_VIEW_STATUS, int(YACReader::Grid));
    settings.setValue(UNIFIED_MODE_ON_STARTUP, false);
    settings.setValue(LIBRARY_SCOPE_TRASH, false);
    if (scope == ScopeNotSaved)
        settings.remove(LIBRARY_SCOPE_PATH);
    else
        settings.setValue(LIBRARY_SCOPE_PATH, scope);
    settings.endGroup();
    settings.sync();
}

void LibraryWindowTest::startupScope_data()
{
    QTest::addColumn<int>("panelMode");
    QTest::addColumn<QString>("scope");
    QTest::addColumn<QString>("expected");
    QTest::addColumn<bool>("exact");

    // The scope is what the window was left on: an empty path means every library, a
    // library path means that one, and a window that predates the key has none at all.
    QTest::newRow("every library, list") << int(YACReader::FolderPanelMode::AllItems) << QString("") << QStringLiteral("All libraries - page") << false;
    QTest::newRow("one library, list") << int(YACReader::FolderPanelMode::AllItems) << CurrentLibrary << QStringLiteral("test - page") << false;
    QTest::newRow("one library, path tree") << int(YACReader::FolderPanelMode::PathTree) << CurrentLibrary << QStringLiteral("test") << true;
    QTest::newRow("no saved scope, list") << int(YACReader::FolderPanelMode::AllItems) << ScopeNotSaved << QStringLiteral("All libraries - page") << false;
}

void LibraryWindowTest::startupScope()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    QFETCH(int, panelMode);
    QFETCH(QString, scope);
    QFETCH(QString, expected);
    QFETCH(bool, exact);

    writeStartupSettings(panelMode, scope == CurrentLibrary ? libraryPath : scope);

    {
        LibraryWindow window;
        window.show();

        QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);
        QTRY_VERIFY_WITH_TIMEOUT(titleMatches(title(window), expected, exact), 30000);
        qInfo() << panelMode << scope << "->" << title(window);
    }
}

void LibraryWindowTest::historyReturnsToThePage_data()
{
    QTest::addColumn<int>("panelMode");
    QTest::addColumn<QString>("scope");
    QTest::addColumn<QString>("expected");
    QTest::addColumn<bool>("exact");
    QTest::addColumn<QString>("historyTitle");

    // The history page names the scope it was opened from, and closing it has to bring
    // that scope back rather than a default page. A single library names the page alone,
    // without a library, because the window is already in that library.
    QTest::newRow("every library, list")
            << int(YACReader::FolderPanelMode::AllItems) << QString("") << QStringLiteral("All libraries - page") << false
            << QStringLiteral("All libraries - history - page");
    QTest::newRow("one library, list")
            << int(YACReader::FolderPanelMode::AllItems) << CurrentLibrary << QStringLiteral("test - page") << false
            << QStringLiteral("test - history - page");
    QTest::newRow("one library, path tree")
            << int(YACReader::FolderPanelMode::PathTree) << CurrentLibrary << QStringLiteral("test") << true
            << QStringLiteral("History - page");
}

void LibraryWindowTest::historyReturnsToThePage()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    QFETCH(int, panelMode);
    QFETCH(QString, scope);
    QFETCH(QString, expected);
    QFETCH(bool, exact);
    QFETCH(QString, historyTitle);

    writeStartupSettings(panelMode, scope == CurrentLibrary ? libraryPath : scope);

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(titleMatches(title(window), expected, exact), 30000);
    const auto original = title(window);
    const int originalRows = contentRows(window);
    QVERIFY2(originalRows > 0, "the page the history is opened from is empty");

    // The shortcut belongs to a window shortcut context, so the window has to be the
    // active one for the key to reach it.
    QApplication::setActiveWindow(&window);

    // Activating the window must not change the page: the folder tree moves its current row
    // to the first folder when it gains focus, and the panel used to open that folder as if
    // it had been chosen. That is what made the history come back to the first folder.
    QCOMPARE(title(window), original);
    QCOMPARE(contentRows(window), originalRows);

    QTest::keyClick(&window, Qt::Key_H, Qt::ControlModifier);
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(historyTitle), 15000);
    qInfo() << "history:" << title(window);

    QTest::keyClick(&window, Qt::Key_H, Qt::ControlModifier);

    // The page comes back through the same load that opened it, so it is compared with a
    // wait that reports both values when it never arrives.
    QElapsedTimer elapsed;
    elapsed.start();
    QString back = title(window);
    while (back != original && elapsed.elapsed() < 15000) {
        QTest::qWait(100);
        back = title(window);
    }
    QCOMPARE(back, original);
    QCOMPARE(contentRows(window), originalRows);
}

void LibraryWindowTest::activationDuringLoadKeepsTheRoot()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();

    // The desktop activates the window as soon as it is shown, usually while the library is
    // still loading. The folder tree only gets its rows later.
    QApplication::setActiveWindow(&window);

    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);
    QTest::qWait(1500);
    qInfo() << "activated while loading ->" << title(window);
    QCOMPARE(title(window), QStringLiteral("test"));
}

void LibraryWindowTest::allLibrariesPathTreeHomeShowsLibraries()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    // Every library, path tree: the root of the view is the libraries, shown as folders.
    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), QString(""));

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All libraries"), 30000);
    QCOMPARE(cardCount(window), 1); // the fixture has one library

    // opening the library card is the old folder browsing of that library: its root page
    openCard(window, 0);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);
    QCOMPARE(contentRows(window), 1); // second.cbz, in the root of the fixture
}

void LibraryWindowTest::allLibrariesDirectoriesShowsFolders()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), QString(""));

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All directories"), 30000);

    // The root of the fixture holds a comic, so it is a card, and 01 is the folder that holds
    // the other two: the page lists the folders that hold comics, by library.
    QCOMPARE(cardCount(window), 2);

    // the cards follow the rows of the panel: the library root first, then 01. The title keeps
    // the path of the folder as the database has it, leading slash included.
    openCard(window, 1);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - /01"), 30000);
    QCOMPARE(contentRows(window), 2);
}

void LibraryWindowTest::oneLibraryDirectoriesShowsItsFolders()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), CurrentLibrary);

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);
    QCOMPARE(cardCount(window), 2);
}

void LibraryWindowTest::homeReturnsToTheDirectoryPage()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), QString(""));

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All libraries"), 30000);
    QCOMPARE(cardCount(window), 1);

    // a folder is on screen
    openCard(window, 0);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    // Home is the root of the view: the cards come back.
    window.setRootIndex();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All libraries"), 30000);
    QCOMPARE(cardCount(window), 1);
}

void LibraryWindowTest::historyReturnsToTheDirectoryPage()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), QString(""));

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All libraries"), 30000);
    QCOMPARE(cardCount(window), 1);

    // The shortcut belongs to a window shortcut context, so the window has to be the active
    // one for the key to reach it.
    QApplication::setActiveWindow(&window);

    QTest::keyClick(&window, Qt::Key_H, Qt::ControlModifier);
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("History - page")), 15000);

    QTest::keyClick(&window, Qt::Key_H, Qt::ControlModifier);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All libraries"), 15000);
    QCOMPARE(cardCount(window), 1);
}

void LibraryWindowTest::allItemsListsOneFakeRowInTheFolderPanel()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    // The state the folder panel was left in: one library and the flat list of its folders.
    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);
    QCOMPARE(cardCount(window), 2);
    QVERIFY(!window.foldersView->isHidden());

    // The icon a real folder row shows, to tell it from the page row below.
    const auto folderIcon = window.foldersView->model()->index(0, 0).data(Qt::DecorationRole).value<QIcon>();
    QVERIFY(!folderIcon.isNull());

    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);

    // The list is the page, and the panel lists one fake directory row naming it. The row is
    // drawn by the folder panel itself, so the tree stays on screen with the row height and the
    // indent of a folder; it is not a folder to open and it cannot be selected.
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.foldersView->model()->rowCount(), 1, 15000);
    QVERIFY(!window.foldersView->isHidden());

    const auto pageRow = window.foldersView->model()->index(0, 0);
    QCOMPARE(pageRow.data(Qt::DisplayRole).toString(), QStringLiteral("All items"));
    QVERIFY(!(pageRow.flags() & Qt::ItemIsSelectable));
    const auto pageIcon = pageRow.data(Qt::DecorationRole).value<QIcon>();
    QVERIFY(!pageIcon.isNull());
    QVERIFY(pageIcon.cacheKey() != folderIcon.cacheKey()); // the collection icon, not a folder

    // Clicking the row opens nothing: the page and its title stay what they were.
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 0, 30000);
    const auto pageTitle = title(window);
    QTest::mouseClick(window.foldersView->viewport(), Qt::LeftButton, Qt::NoModifier,
                      window.foldersView->visualRect(pageRow).center());
    QTest::qWait(100);
    QCOMPARE(title(window), pageTitle);
    QCOMPARE(window.foldersView->model()->rowCount(), 1);
    QVERIFY(!window.foldersView->currentIndex().isValid());

    // Back to the flat list: the folder rows return and its cards are the root of the view.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllDirectories);
    QTRY_VERIFY_WITH_TIMEOUT(!window.foldersView->isHidden(), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(cardCount(window), 2, 30000);
}

void LibraryWindowTest::folderCardMovesTheDirectoryPanel()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);
    QCOMPARE(cardCount(window), 2);

    // The library root holds second.cbz, so it is a card. It opens the old folder page of that
    // folder: 01 is a folder card above the comic the root holds itself.
    openCard(window, 0);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    auto *grid = window.contentViewsManager->gridView();
    QCOMPARE(grid->cardCount(), -1); // the page is rows now, not cards
    QSignalSpy folderSelected(grid, &GridComicsView::folderSelected);
    grid->openFolder(0); // the first folder row: 01
    QTRY_COMPARE_WITH_TIMEOUT(folderSelected.count(), 1, 5000);

    // The content follows the folder, and the flat panel moves to the row of that folder.
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - /01"), 30000);
    QCOMPARE(contentRows(window), 2);

    const auto current = window.foldersView->currentIndex();
    QVERIFY(current.isValid());
    QCOMPARE(current.data(Qt::DisplayRole).toString(), QStringLiteral("01"));
}

void LibraryWindowTest::updatingTheLibraryUpdatesTheDirectoryPage()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), QString(""));

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All directories"), 30000);
    QCOMPARE(cardCount(window), 2); // the root of the fixture and 01

    // A comic in a folder the library does not know yet, then the update the user asks for:
    // the page has to follow the library, without a trip through another folder view.
    QVERIFY(writeComic("02/third.cbz", Qt::yellow));

    LibrariesUpdateCoordinator::UpdateRequestResult result = LibrariesUpdateCoordinator::UpdateRequestResult::AlreadyRunning;
    for (int attempt = 0; attempt < 100 && result == LibrariesUpdateCoordinator::UpdateRequestResult::AlreadyRunning; ++attempt) {
        result = window.librariesUpdateCoordinator->requestLibrariesUpdate();
        if (result == LibrariesUpdateCoordinator::UpdateRequestResult::AlreadyRunning)
            QTest::qWait(100);
    }
    QCOMPARE(result, LibrariesUpdateCoordinator::UpdateRequestResult::Started);

    QTRY_COMPARE_WITH_TIMEOUT(cardCount(window), 3, 60000);
    QCOMPARE(title(window), QStringLiteral("All directories"));

    // A folder page reads the library on its own too: the comic is added while the folder is
    // open, and the update has to reach the rows on screen, not only the cards of the root.
    openCard(window, 2); // 02, the folder that was just added
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - /02"), 30000);
    QCOMPARE(contentRows(window), 1);

    QVERIFY(writeComic("02/fourth.cbz", Qt::magenta));

    result = LibrariesUpdateCoordinator::UpdateRequestResult::AlreadyRunning;
    for (int attempt = 0; attempt < 100 && result == LibrariesUpdateCoordinator::UpdateRequestResult::AlreadyRunning; ++attempt) {
        result = window.librariesUpdateCoordinator->requestLibrariesUpdate();
        if (result == LibrariesUpdateCoordinator::UpdateRequestResult::AlreadyRunning)
            QTest::qWait(100);
    }
    QCOMPARE(result, LibrariesUpdateCoordinator::UpdateRequestResult::Started);

    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), 2, 60000);
    QCOMPARE(title(window), QStringLiteral("test - /02"));
}

// The read-only state of a library is a fact about the disk at one moment, not a
// latch of the load: when its folder comes back, opening its menu has to offer
// Update again without restarting the application.
void LibraryWindowTest::theReadOnlyLibraryIsRecheckedWhenItsFolderComesBack()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), CurrentLibrary);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    auto *list = window.selectedLibrary;
    QVERIFY(list != nullptr);
    auto *update = window.actions.updateLibraryAction;
    QVERIFY(update != nullptr);
    QVERIFY(update->isEnabled());

    // The library goes away for a moment: only its own data folder is left.
    // Every other entry is moved, including the comics other slots added.
    LibraryFolderContent content(libraryPath, root->filePath(QStringLiteral("away")));
    content.moveAway();
    const auto restore = qScopeGuard([&content] { content.moveBack(); });
    QVERIFY(!YACReader::LibraryPaths::libraryRootHasContent(libraryPath));

    // Opening its menu is what re-reads the folder: the update is grey while the
    // comics are away,
    {
        QScopedPointer<QMenu> menu(list->createContextMenu(list->firstLibraryIndex()));
        QVERIFY(!menu.isNull());
    }
    QVERIFY(!update->isEnabled());

    // and it comes back once they are there again.
    content.moveBack();
    {
        QScopedPointer<QMenu> menu(list->createContextMenu(list->firstLibraryIndex()));
        QVERIFY(!menu.isNull());
    }
    QVERIFY(update->isEnabled());
}

// Clearing the contents is only offered for a library root that is there and empty:
// an unplugged drive is not an empty library, and its database must not be cleared.
void LibraryWindowTest::theEmptyLibraryEntryIsOnlyOfferedForAnEmptyRoot()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), CurrentLibrary);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    auto *list = window.selectedLibrary;
    QVERIFY(list != nullptr);
    auto *empty = window.actions.emptyLibraryAction;
    QVERIFY(empty != nullptr);

    // The comics are on disk, so there is nothing to clear.
    QVERIFY(!empty->isEnabled());

    LibraryFolderContent content(libraryPath, root->filePath(QStringLiteral("away-clear")));
    content.moveAway();
    const auto restore = qScopeGuard([&content] { content.moveBack(); });

    // The menu re-reads the folder: empty, so the clear is offered where the
    // update is not.
    {
        QScopedPointer<QMenu> menu(list->createContextMenu(list->firstLibraryIndex()));
        QVERIFY(!menu.isNull());
    }
    QVERIFY(empty->isEnabled());
    QVERIFY(!window.actions.updateLibraryAction->isEnabled());

    // The files come back: the entry goes away with the read-only state.
    content.moveBack();
    {
        QScopedPointer<QMenu> menu(list->createContextMenu(list->firstLibraryIndex()));
        QVERIFY(!menu.isNull());
    }
    QVERIFY(!empty->isEnabled());
    QVERIFY(window.actions.updateLibraryAction->isEnabled());
}

// The no-results page of a search is a page of the query, not of the library:
// clearing the field has to bring the library back. Reported as "All libraries -
// 0 results" with the field already empty, which is what the page shows inside
// the 400 ms debounce; this holds the answer after it.
void LibraryWindowTest::clearingTheSearchReturnsToTheLibraryPage()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllItems), QString(""));

    LibraryWindow window;
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("All libraries")), 30000);

    auto *search = window.findChild<YACReaderSearchLineEdit *>();
    QVERIFY(search != nullptr);
    auto *empty = window.findChild<NoSearchResultsWidget *>();
    QVERIFY(empty != nullptr);

    // A query that matches nothing shows the no-results page...
    search->setText(QStringLiteral("zzz no such comic"));
    QTRY_VERIFY_WITH_TIMEOUT(empty->isVisible(), 5000);
    QVERIFY(title(window).contains(QStringLiteral("0 results")));

    // ...and clearing the field leaves it again.
    search->clear();
    QTRY_VERIFY_WITH_TIMEOUT(!empty->isVisible(), 5000);
    QVERIFY(!title(window).contains(QStringLiteral("0 results")));
}

// The search page belongs to the text in the field: clearing it has to leave the page for
// good. A build that finished afterwards used to run the cleared search again and put
// "0 results" back under an empty field, until another view was chosen.
void LibraryWindowTest::aClearedSearchDoesNotComeBackAfterARebuild()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllItems), QString());

    LibraryWindow window;
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("All libraries")), 30000);

    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);

    auto *search = window.findChild<YACReaderSearchLineEdit *>();
    QVERIFY(search != nullptr);
    auto *empty = window.findChild<NoSearchResultsWidget *>();
    QVERIFY(empty != nullptr);

    // A query that matches nothing shows the no-results page...
    search->setText(QStringLiteral("zzz no such comic"));
    QTRY_VERIFY_WITH_TIMEOUT(empty->isVisible(), 5000);
    QVERIFY(title(window).contains(QStringLiteral("0 results")));

    // ...and clearing the field leaves it.
    search->clear();
    QTRY_VERIFY_WITH_TIMEOUT(!empty->isVisible(), 5000);

    // A build finishes after the field was cleared: it must not run the search again.
    QVERIFY(window.unifiedSession != nullptr);
    window.unifiedSession->rebuild();
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedSession->hasOrder() && !window.unifiedSession->isBuilding(), 30000);
    QTest::qWait(500);

    QVERIFY(!empty->isVisible());
    QVERIFY(!title(window).contains(QStringLiteral("0 results")));
}

// "Update current folder" on the all-items list updates the folder of the row it was asked
// from, in that row's library, and leaves the page where it is. It used to send the id of no
// folder at all (0) to the scan, and the page came back as the root of the library that
// happened to be loaded, under the title of the list.
void LibraryWindowTest::updateCurrentFolderUpdatesTheSelectedRowsFolderInAllItems()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    // A library is loaded first: its folder tree is what the update would have read, and the
    // bug is that the tree is not the library the page is showing.
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);
    const auto loadedDatabase = window.foldersModel->getDatabase();
    QCOMPARE(loadedDatabase, LibraryPaths::libraryDataPath(libraryPath));

    const auto folderOneIndex = window.foldersModel->index(0, 0);
    QCOMPARE(folderOneIndex.data(Qt::DisplayRole).toString(), QStringLiteral("01"));
    const auto folderOneId = folderOneIndex.data(FolderModel::IdRole).toULongLong();
    QVERIFY(folderOneId != 0);

    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::AllItems, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 0, 30000);

    const auto row = unifiedRow(window, libraryPath, folderOneId);
    QVERIFY2(row >= 0, "the all-items page does not list the folder of the fixture");
    QVERIFY(selectUnifiedRow(window, row));

    const auto pageTitle = title(window);
    const int pageRows = contentRows(window);
    QVERIFY(writeComic("01/added.cbz", Qt::darkYellow));

    // The window shortcut reaches the coordinator even when the menu entry is not the one
    // clicked, so the update is asked for where the action would ask for it.
    QSignalSpy finished(window.libraryManagementCoordinator, &LibraryManagementCoordinator::folderUpdateFinished);
    window.libraryManagementCoordinator->updateCurrentFolder();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 60000);
    // The scan was told the library of the row, not only its folder.
    QCOMPARE(finished.at(0).at(0).toString(), LibraryPaths::libraryDataPath(libraryPath));
    QCOMPARE(finished.at(0).at(1).toULongLong(), folderOneId);

    // The new comic is on the list, which is still the list: same page, same scope, same
    // library behind the folder tree.
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), pageRows + 1, 60000);
    QCOMPARE(window.contentKind, LibraryWindow::ContentKind::AllItems);
    QVERIFY(title(window).startsWith(QStringLiteral("test - page")));
    QCOMPARE(window.foldersModel->getDatabase(), loadedDatabase);
}

// A comic directly in the library root: "the current folder" is the library, so the update is
// the library one, and the list comes back with the new comic.
void LibraryWindowTest::updateCurrentFolderAtTheLibraryRootUpdatesTheLibrary()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::AllItems, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 0, 30000);

    const auto row = unifiedRow(window, libraryPath, FolderModel::RootFolderId);
    QVERIFY2(row >= 0, "the all-items page does not list the comic of the library root");
    QVERIFY(selectUnifiedRow(window, row));

    const int pageRows = contentRows(window);
    QVERIFY(writeComic("added-at-root.cbz", Qt::darkCyan));

    QSignalSpy reload(window.libraryManagementCoordinator, &LibraryManagementCoordinator::currentLibraryReloadRequested);
    window.libraryManagementCoordinator->updateCurrentFolder();
    QTRY_COMPARE_WITH_TIMEOUT(reload.count(), 1, 60000);

    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), pageRows + 1, 60000);
    QVERIFY(window.unifiedMode);
    QCOMPARE(window.contentKind, LibraryWindow::ContentKind::AllItems);
    QVERIFY(title(window).startsWith(QStringLiteral("test - page")));
}

// The page can mix libraries: the folder to update is the one of the row it was asked from,
// even when the scope is every library and the window has no library of its own in front.
void LibraryWindowTest::updateCurrentFolderUsesTheRowsLibrary()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const auto secondLibraryPath = QDir::cleanPath(root->filePath("library2"));
    QVERIFY(QDir().mkpath(secondLibraryPath));
    QVERIFY(writeComicTo(secondLibraryPath, "sub/one.cbz", Qt::darkMagenta));

    QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    {
        LibraryCreator creator(&settings);
        bool failed = false;
        connect(&creator, &LibraryCreator::failedCreatingDB, this, [&failed](const QString &error) {
            qWarning() << error;
            failed = true; }, Qt::DirectConnection);
        connect(&creator, &LibraryCreator::failedOpeningDB, this, [&failed](const QString &error) {
            qWarning() << error;
            failed = true; }, Qt::DirectConnection);
        creator.createLibrary(secondLibraryPath, LibraryPaths::libraryDataPath(secondLibraryPath));
        creator.start();
        QVERIFY(creator.wait(120000));
        QVERIFY(!failed);
    }

    YACReaderLibraries libraries;
    libraries.load();
    libraries.addLibrary("second", secondLibraryPath);
    QVERIFY(libraries.save());

    // The other slots expect the list of the fixture: put it back however this ends.
    const auto removeSecondLibrary = qScopeGuard([] {
        YACReaderLibraries current;
        current.load();
        current.remove("second");
        current.save();
    });

    writeStartupSettings(int(YACReader::FolderPanelMode::AllItems), QString(""));

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("All libraries - page")), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 0, 30000);

    const auto subFolderId = folderIdInLibrary(secondLibraryPath, QStringLiteral("/sub"));
    QVERIFY(subFolderId != 0);
    const auto row = unifiedRow(window, secondLibraryPath, subFolderId);
    QVERIFY2(row >= 0, "the all-libraries page does not list the folder of the second library");
    QVERIFY(selectUnifiedRow(window, row));

    const int pageRows = contentRows(window);
    QVERIFY(writeComicTo(secondLibraryPath, "sub/added.cbz", Qt::darkGreen));

    QSignalSpy finished(window.libraryManagementCoordinator, &LibraryManagementCoordinator::folderUpdateFinished);
    window.libraryManagementCoordinator->updateCurrentFolder();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 60000);
    QCOMPARE(finished.at(0).at(0).toString(), LibraryPaths::libraryDataPath(secondLibraryPath));
    QCOMPARE(finished.at(0).at(1).toULongLong(), subFolderId);

    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), pageRows + 1, 60000);
    QVERIFY(window.unifiedMode);
    QVERIFY(title(window).startsWith(QStringLiteral("All libraries - page")));
}

// The update of a folder page still reloads the folder on screen when the scan ends.
void LibraryWindowTest::updateCurrentFolderStillReloadsTheFolderPage()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    // The folder the update is asked for: 01, the folder of the fixture. Other slots add comics
    // to the library, so the number of rows is what it is here, not what the fixture had.
    const auto folderRow = window.foldersView->model()->index(0, 0);
    QCOMPARE(folderRow.data(Qt::DisplayRole).toString(), QStringLiteral("01"));
    window.foldersView->selectionModel()->setCurrentIndex(folderRow, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 0, 30000);
    QVERIFY(window.getCurrentFolderIndex().isValid());

    const auto folderTitle = title(window);
    const auto folderId = window.getCurrentFolderIndex().data(FolderModel::IdRole).toULongLong();
    const int folderRows = contentRows(window);
    QVERIFY(folderId != 0);

    QSignalSpy finished(window.libraryManagementCoordinator, &LibraryManagementCoordinator::folderUpdateFinished);
    window.libraryManagementCoordinator->updateCurrentFolder();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 60000);
    // The page is told which library the folder belongs to, not only its id, and the id is the
    // one of the folder on screen.
    QCOMPARE(finished.at(0).at(0).toString(), LibraryPaths::libraryDataPath(libraryPath));
    QCOMPARE(finished.at(0).at(1).toULongLong(), folderId);

    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), folderRows, 30000);
    QCOMPARE(title(window), folderTitle);
    // Still that folder on screen, not the root of the library it belongs to.
    QCOMPARE(window.getCurrentFolderIndex().data(FolderModel::IdRole).toULongLong(), folderId);
}

// Given the unified list, When the folder scan the reader asks for adds a copy,
// Then the library and folder actions it disabled while scanning are available again.
void LibraryWindowTest::aCopyFolderUpdateRestoresTheLibraryActions()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllItems), QString());

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("All libraries - page")), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 0, 30000);
    QVERIFY(window.actions.updateLibraryAction->isEnabled());
    QVERIFY(window.actions.backupLibraryAction->isEnabled());

    QSignalSpy finished(window.libraryManagementCoordinator, &LibraryManagementCoordinator::folderUpdateFinished);
    QVERIFY(window.libraryManagementCoordinator->updateFolderOfLibrary(QStringLiteral("test"), libraryPath,
                                                                       FolderModel::RootFolderId));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 60000);

    QVERIFY2(window.actions.updateLibraryAction->isEnabled(),
             "the copy scan left Update library disabled");
    QVERIFY2(window.actions.backupLibraryAction->isEnabled(),
             "the copy scan left the library actions disabled");
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode && title(window).startsWith(QStringLiteral("All libraries - page")),
                             30000);
}

// Given the all-libraries directory panel, When the folder scan the reader asks for adds a
// new folder, Then the panel's directory rows (and the All directories cards) show it
// without reopening the window, even when the scanned library is not the loaded one.
void LibraryWindowTest::aCopyFolderUpdateRefreshesTheAllLibrariesDirectoryPanel()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString refreshPath = addLibraryToTheList(root->path(), QStringLiteral("panel-refresh"), QStringLiteral("refresh.cbz"));
    QVERIFY(!refreshPath.isEmpty());
    const auto removeLibrary = qScopeGuard([] {
        removeLibraryFromTheList(QStringLiteral("panel-refresh"));
    });

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), QString());

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All directories"), 30000);
    QVERIFY(window.directoriesModel != nullptr);
    const auto hasDirectoryRow = [&window](const QString &name) {
        bool found = false;
        window.directoriesModel->forEachRow([&found, &name](const UnifiedLibrary::DirectoryRow &row) {
            if (row.name == name)
                found = true;
        });
        return found;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasDirectoryRow(QStringLiteral("panel-refresh")), 15000);
    QVERIFY(!hasDirectoryRow(QStringLiteral("new-folder")));

    QVERIFY(writeComicTo(refreshPath, QStringLiteral("new-folder/added.cbz"), Qt::yellow));
    QSignalSpy finished(window.libraryManagementCoordinator, &LibraryManagementCoordinator::folderUpdateFinished);
    QVERIFY(window.libraryManagementCoordinator->updateFolderOfLibrary(QStringLiteral("panel-refresh"), refreshPath,
                                                                       FolderModel::RootFolderId));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 60000);

    QTRY_VERIFY_WITH_TIMEOUT(hasDirectoryRow(QStringLiteral("new-folder")), 30000);
}

// Given the classic single-library window showing library A, When the reader asks for a folder
// scan of library B, Then the importing page's disabled actions are restored when the scan ends.
void LibraryWindowTest::aCopyFolderUpdateRestoresTheLibraryActionsInClassicMode()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString otherPath = addLibraryToTheList(root->path(), QStringLiteral("classic-actions"),
                                                  QStringLiteral("other.cbz"));
    QVERIFY(!otherPath.isEmpty());
    const auto removeLibrary = qScopeGuard([] {
        removeLibraryFromTheList(QStringLiteral("classic-actions"));
    });

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);
    QVERIFY(!window.unifiedMode);
    QVERIFY(window.actions.updateLibraryAction->isEnabled());
    QVERIFY(window.actions.backupLibraryAction->isEnabled());

    QSignalSpy finished(window.libraryManagementCoordinator, &LibraryManagementCoordinator::folderUpdateFinished);
    QVERIFY(window.libraryManagementCoordinator->updateFolderOfLibrary(QStringLiteral("classic-actions"), otherPath,
                                                                       FolderModel::RootFolderId));
    QVERIFY2(!window.actions.updateLibraryAction->isEnabled(),
             "the copy scan did not pass through the importing page");
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 60000);

    QTRY_VERIFY_WITH_TIMEOUT(window.actions.updateLibraryAction->isEnabled(), 15000);
    QVERIFY2(window.actions.backupLibraryAction->isEnabled(),
             "the copy scan of another library left the actions disabled");
}

// Given the All directories page in classic single-library mode, When the reader deletes a
// comic, Then the directory cards of the panel are reloaded and lose its count.
void LibraryWindowTest::aReaderDeletionRefreshesTheClassicDirectoryPanel()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString classicPath = addLibraryToTheList(root->path(), QStringLiteral("classic-panel"),
                                                    QStringLiteral("panel-folder/one.cbz"));
    QVERIFY(!classicPath.isEmpty());
    const auto removeLibrary = qScopeGuard([] {
        removeLibraryFromTheList(QStringLiteral("classic-panel"));
    });

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), classicPath);

    LibraryWindow window;
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("classic-panel")), 30000);
    QVERIFY(!window.unifiedMode);
    QVERIFY(window.directoriesModel != nullptr);

    const auto folderRowCount = [&window]() {
        int count = -1;
        bool found = false;
        window.directoriesModel->forEachRow([&found, &count](const UnifiedLibrary::DirectoryRow &row) {
            if (row.name == QStringLiteral("panel-folder")) {
                found = true;
                count = row.comicCount;
            }
        });
        return found ? count : -1;
    };
    QTRY_COMPARE_WITH_TIMEOUT(folderRowCount(), 1, 15000);

    const auto comicId = comicIdInLibrary(classicPath, 0);
    QVERIFY(comicId != 0);
    YACReaderLibraries libraries;
    libraries.load();
    const int libraryId = libraries.getId(QStringLiteral("classic-panel"));
    QVERIFY(libraryId > 0);
    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(classicPath, comicId, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));
    window.updateViewsOnComicRemoved(quint64(libraryId), comicId);

    QTRY_VERIFY_WITH_TIMEOUT(folderRowCount() <= 0, 15000);
}

void LibraryWindowTest::keepsTheTrashBelowEveryLibrary()
{
    YACReaderLibraryListWidget sidebar;
    sidebar.addPinnedItem(QStringLiteral("All libraries"), YACReaderLibraryListWidget::EntryKind::AllLibraries,
                          YACReaderLibraryListWidget::PinnedPosition::Front);
    sidebar.addItem(QStringLiteral("beta"), QStringLiteral("beta"));
    sidebar.addItem(QStringLiteral("delta"), QStringLiteral("delta"));
    sidebar.addPinnedItem(QStringLiteral("Trash"), YACReaderLibraryListWidget::EntryKind::Trash,
                          YACReaderLibraryListWidget::PinnedPosition::Back);

    // All libraries, then the libraries in natural order, then the trash.
    QCOMPARE(sidebar.firstLibraryIndex(), 1);
    QCOMPARE(sidebar.trashIndex(), 3);
    QCOMPARE(sidebar.entryKind(0), YACReaderLibraryListWidget::EntryKind::AllLibraries);
    QCOMPARE(sidebar.entryKind(3), YACReaderLibraryListWidget::EntryKind::Trash);
    QVERIFY(sidebar.isPinnedIndex(0));
    QVERIFY(sidebar.isPinnedIndex(3));
    QVERIFY(!sidebar.isPinnedIndex(1));
    QCOMPARE(sidebar.findText(QStringLiteral("beta")), 1);
    QCOMPARE(sidebar.findText(QStringLiteral("delta")), 2);

    // A library added later goes between the others, never below the trash.
    sidebar.addItem(QStringLiteral("alpha"), QStringLiteral("alpha"));
    QCOMPARE(sidebar.findText(QStringLiteral("alpha")), 1);
    QCOMPARE(sidebar.trashIndex(), 4);

    // Removing one library leaves the trash where it was: at the bottom.
    const auto beta = sidebar.findText(QStringLiteral("beta"));
    sidebar.removeItem(beta);
    QCOMPARE(sidebar.trashIndex(), 3);

    // Renaming a library re-sorts it among the libraries, not past the trash.
    const auto delta = sidebar.findText(QStringLiteral("delta"));
    sidebar.setCurrentIndex(delta);
    sidebar.renameCurrentLibrary(QStringLiteral("zeta"));
    QCOMPARE(sidebar.trashIndex(), 3);
    QVERIFY(sidebar.findText(QStringLiteral("zeta")) < sidebar.trashIndex());
    QCOMPARE(sidebar.currentIndex(), sidebar.findText(QStringLiteral("zeta")));

    // A pinned entry is not a library: it cannot be removed or renamed.
    sidebar.setCurrentIndex(sidebar.trashIndex());
    sidebar.renameCurrentLibrary(QStringLiteral("not the trash"));
    sidebar.removeItem(sidebar.trashIndex());
    QCOMPARE(sidebar.trashIndex(), 3);
}

void LibraryWindowTest::folderTypeIsWrittenToTheLibraryOfTheRow()
{
    // The folder panel of the all-libraries views lists folders of libraries whose tree is
    // not loaded, so the coordinator cannot reach them through the model: the type of such a
    // row is written by opening the library of the row, and it has to reach the comics of the
    // folder like the type of a folder of the loaded tree does.
    const auto folderId = folderIdNamed(libraryPath, QStringLiteral("01"));
    QVERIFY(folderId != 0);
    QVERIFY(folderId != 1);

    FolderModel tree; // no library loaded, like a row of another library
    FolderManagementCoordinator coordinator(&tree, nullptr, { }, { }, [] { return QString(); });
    QSignalSpy written(&coordinator, &FolderManagementCoordinator::folderTypeWritten);

    coordinator.setFolderType(folderId, libraryPath, YACReader::FileType::Manga);

    QCOMPARE(written.count(), 1);
    QCOMPARE(storedFolderType(libraryPath, folderId), static_cast<int>(YACReader::FileType::Manga));
    const auto types = storedComicTypesIn(libraryPath, folderId);
    QVERIFY(!types.isEmpty());
    for (const auto type : types)
        QCOMPARE(type, static_cast<int>(YACReader::FileType::Manga));

    // the slots share one library: leave it as the fixture had it
    coordinator.setFolderType(folderId, libraryPath, YACReader::FileType::Comic);
    QCOMPARE(storedFolderType(libraryPath, folderId), static_cast<int>(YACReader::FileType::Comic));
}

void LibraryWindowTest::folderTypeAtReadsTheStoredTypeOfTheRow()
{
    // A folder row of the panel is not the folder the content is on: the menu that checks it
    // has to read that row's stored type, in the loaded tree or through its library.
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);
    QVERIFY(window.hasLoadedLibraryModels());

    const auto folderId = folderIdNamed(libraryPath, QStringLiteral("01"));
    QVERIFY(folderId != 0);

    window.setCurrentLibraryAs(YACReader::FileType::Manga);
    QCOMPARE(storedFolderType(libraryPath, folderId), static_cast<int>(YACReader::FileType::Manga));

    const auto manga = window.folderTypeAt(folderId, libraryPath);
    QVERIFY(manga.has_value());
    QCOMPARE(static_cast<int>(*manga), static_cast<int>(YACReader::FileType::Manga));

    // the slots share one library: leave it as the fixture had it
    window.setCurrentLibraryAs(YACReader::FileType::Comic);
    QCOMPARE(storedFolderType(libraryPath, folderId), static_cast<int>(YACReader::FileType::Comic));
}

void LibraryWindowTest::aTypeWrittenToTheLibraryRefreshesItsComics()
{
    // A type written to the library is stored in the comics too, but the rows on screen keep
    // the type they were loaded with. The write has to read them again.
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);
    // The slots share one library and the update slot adds comics to its root: the type of
    // the first row is what the write has to change, not the number of rows.
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 0, 30000);

    const auto typeOfFirstRow = [&window] {
        return static_cast<int>(window.comicsModel->index(0, ComicModel::Type).data(ComicModel::TypeRole).value<YACReader::FileType>());
    };
    window.setCurrentLibraryAs(YACReader::FileType::Comic);
    QTRY_COMPARE_WITH_TIMEOUT(typeOfFirstRow(), static_cast<int>(YACReader::FileType::Comic), 15000);

    window.setCurrentLibraryAs(YACReader::FileType::Manga);
    QTRY_COMPARE_WITH_TIMEOUT(typeOfFirstRow(), static_cast<int>(YACReader::FileType::Manga), 15000);

    // the slots share one library: leave it as the fixture had it
    window.setCurrentLibraryAs(YACReader::FileType::Comic);
    QTRY_COMPARE_WITH_TIMEOUT(typeOfFirstRow(), static_cast<int>(YACReader::FileType::Comic), 15000);
}

void LibraryWindowTest::folderPanelMenuExplainsTheModes()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    LibraryWindow window;

    auto *menu = window.actions.folderPanelModeAction->menu();
    QVERIFY(menu != nullptr);

    // The three modes, then the explanation of why the panel is shaped that way.
    const auto entries = menu->actions();
    QVERIFY(entries.size() >= 5);
    QCOMPARE(entries.at(0), window.actions.pathTreeModeAction);
    QCOMPARE(entries.at(1), window.actions.allDirectoriesModeAction);
    QCOMPARE(entries.at(2), window.actions.allItemsModeAction);
    QVERIFY(entries.at(3)->isSeparator());
    QCOMPARE(entries.at(4), window.actions.folderModesHelpAction);
    QVERIFY(!window.actions.folderModesHelpAction->isCheckable());
    QCOMPARE(window.actions.folderModesHelpAction->text(), QStringLiteral("About"));
    QCOMPARE(window.actions.folderModesHelpAction->icon().cacheKey(),
             ThemeManager::instance().getCurrentTheme().mainToolbar.sidebarButtons.helpIcon.cacheKey());

    // The panel modes and the comics views are two different controls. The About text has to
    // say so, including the icon meaning of the view button that belongs to YACReader, so a
    // later rewrite cannot quietly drop the part that explains the mismatch.
    const auto help = LibraryWindow::folderModesHelpText();
    QVERIFY(help.contains(QStringLiteral("are not the comics views")));
    QVERIFY(help.contains(QStringLiteral("shows the view it will switch to")));
    QVERIFY(help.contains(QStringLiteral("keeps that behavior unchanged")));
    QVERIFY(help.contains(QStringLiteral("select several comics with Ctrl and Shift")));
}

// compare: the shortcut of the comparison entry only fires while the action belongs to a
// widget of the window. The comics context menu is built on demand, so the action has to be
// carried by the window itself. The entry keeps the key the shortcut editor gave it, and the
// menus draw that key themselves; the label is just the feature.
void LibraryWindowTest::compareActionBelongsToTheWindow()
{
    LibraryWindow window;

    auto *compare = window.actions.compareComicsAction;
    QVERIFY(compare != nullptr);
    // `actions` is also the name of the window's action set, so ask the widget explicitly.
    QVERIFY(static_cast<QWidget *>(&window)->actions().contains(compare));
    QCOMPARE(compare->shortcut(),
             QKeySequence(ShortcutsManager::getShortcutsManager().getShortcut(COMPARE_COMICS_ACTION_YL)));
    // The library opens the comparison with `Shift+P`; the reader's own compare key does not
    // share the settings file with it, so the two defaults can be the same.
    QCOMPARE(compare->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_P));
    QVERIFY(!compare->shortcut().isEmpty());
    QCOMPARE(compare->text(), QStringLiteral("Compare two comics"));
    // The key is drawn by the menu, not written into the label.
    QVERIFY(!compare->text().contains(QLatin1Char('\t')));
    // it needs two selected comics, so it starts disabled
    QVERIFY(!compare->isEnabled());

    // page-edit: the pair window entry is only in the comic context menus. It has
    // no key, it is carried by the window like the comparison, and it needs the
    // same exactly-two-openable-comics selection.
    auto *cut = window.actions.compareCutCopiesAction;
    QVERIFY(cut != nullptr);
    QVERIFY(static_cast<QWidget *>(&window)->actions().contains(cut));
    QVERIFY(cut->shortcut().isEmpty());
    QCOMPARE(cut->text(), QStringLiteral("Compare cut copies"));
    QVERIFY(!cut->isEnabled());
}

// The reader is launched with two comics, and the second one has to resolve against the root of
// its library: the path of a comic is relative to that root, not to the folder the library was
// showing when the pair was picked.
void LibraryWindowTest::comparePairArgumentsUseTheLibraryRoot()
{
    ComicDB left;
    left.file.id = ComicId(1129);
    left.file.path = QStringLiteral("/02/[Group] left.cbz");

    ComicDB right;
    right.file.id = ComicId(1032);
    right.file.path = QStringLiteral("/02/[Group] right.cbz");

    const QString root = QStringLiteral("C:/work/library/16-z");
    const QStringList args = YACReader::compareComicPairArguments(left, 7, root, right, 9, root);
    QCOMPARE(args.value(0), root);
    QCOMPARE(args.value(1), QStringLiteral("--comicId=1129"));
    QCOMPARE(args.value(2), QStringLiteral("--libraryId=7"));
    QCOMPARE(args.value(3), QStringLiteral("--comparePath=C:/work/library/16-z/02/[Group] right.cbz"));
    QCOMPARE(args.value(4), QStringLiteral("--compareComicId=1032"));
    QCOMPARE(args.value(5), QStringLiteral("--compareLibraryId=9"));
    QCOMPARE(args.value(6), QStringLiteral("--compareRoot=C:/work/library/16-z"));
    // The pair is marked as the library's own entry, which is what lets the reader run the
    // duplicate detection by itself.
    QCOMPARE(args.value(7), QStringLiteral("--compareFromLibrary"));
    QCOMPARE(args.size(), qsizetype(8));

    // A comic at the top of its library: the folder is the root, and the argument says so too.
    right.file.path = QStringLiteral("/right.cbz");
    QStringList topLevel = YACReader::compareComicPairArguments(left, 7, root, right, 9, root);
    QCOMPARE(topLevel.value(3), QStringLiteral("--comparePath=C:/work/library/16-z/right.cbz"));
    QCOMPARE(topLevel.value(6), QStringLiteral("--compareRoot=C:/work/library/16-z"));

    // Roots with spaces and non-ASCII characters travel as one argument, not as several.
    const QString unicodeRoot = QStringLiteral("C:/work/library/漫画 库/16-z");
    topLevel = YACReader::compareComicPairArguments(left, 7, unicodeRoot, right, 9, unicodeRoot);
    QCOMPARE(topLevel.value(0), unicodeRoot);
    QCOMPARE(topLevel.value(3), QStringLiteral("--comparePath=C:/work/library/漫画 库/16-z/right.cbz"));
    QCOMPARE(topLevel.value(6), QStringLiteral("--compareRoot=C:/work/library/漫画 库/16-z"));

    // An older library sends no root: the option is left out instead of being sent empty, so
    // the reader can fall back to the path it knows.
    const QStringList withoutRoot = YACReader::compareComicPairArguments(left, 7, root, right, 9, QString());
    QCOMPARE(withoutRoot.value(3), QStringLiteral("--comparePath=/right.cbz"));
    QVERIFY(!withoutRoot.join(QLatin1Char(' ')).contains(QStringLiteral("--compareRoot=")));

    // page-edit: the pair window takes the original the usual way and the copy by
    // its absolute path, because a copy can sit outside every library. The original
    // also travels by path: the first argument is the library root, not the comic.
    const QString copyPath = QStringLiteral("C:/work/library/16-z/02/[Group] right.cbz");
    const QStringList cutArgs = YACReader::cutComparePairArguments(left, 7, root, copyPath);
    QCOMPARE(cutArgs.value(0), root);
    QCOMPARE(cutArgs.value(1), QStringLiteral("--comicId=1129"));
    QCOMPARE(cutArgs.value(2), QStringLiteral("--libraryId=7"));
    QCOMPARE(cutArgs.value(3), QStringLiteral("--cutCompareLeftPath=C:/work/library/16-z/02/[Group] left.cbz"));
    QCOMPARE(cutArgs.value(4), QStringLiteral("--cutComparePath=") + copyPath);
    QCOMPARE(cutArgs.value(5), QStringLiteral("--cutComparePage=0"));
    QCOMPARE(cutArgs.size(), qsizetype(6));

    // A comic at the top of the library: the root and the file are joined with one
    // separator, not two.
    left.file.path = QStringLiteral("/left.cbz");
    const QStringList topLevelCut = YACReader::cutComparePairArguments(left, 7, root, copyPath);
    QCOMPARE(topLevelCut.value(3), QStringLiteral("--cutCompareLeftPath=C:/work/library/16-z/left.cbz"));
    left.file.path = QStringLiteral("/02/[Group] left.cbz");
}

// The grid is the multi-selection surface, in a folder page and in the all-items page alike:
// Ctrl adds and removes, Shift takes a range, and every action works on the whole selection.
// The 3D flow and the Info view are single-comic views, as they are in YACReader.
void LibraryWindowTest::gridSelectsSeveralComicsInAFolder()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), QString(""));

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All directories"), 30000);

    // A page of cards has no comic rows: there is nothing to act on, and the selection must
    // not fall back to the first row of a model that is not on screen.
    QVERIFY(window.getSelectedComics().isEmpty());
    QVERIFY(!window.actions.compareComicsAction->isEnabled());

    // A folder of its own, so the test does not depend on what the other slots left behind.
    QVERIFY(writeComic("selection/a.cbz", Qt::red));
    QVERIFY(writeComic("selection/b.cbz", Qt::green));
    const int cardsBefore = cardCount(window);
    QVERIFY(updateTheLibrary(window));
    QTRY_COMPARE_WITH_TIMEOUT(cardCount(window), cardsBefore + 1, 60000);

    openCard(window, cardCount(window) - 1); // the folder that was just added
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), 2, 30000);
    QTRY_VERIFY_WITH_TIMEOUT(title(window).endsWith(QStringLiteral("/selection")), 30000);

    auto *grid = window.contentViewsManager->gridView();
    QVERIFY(grid != nullptr);
    auto *view = static_cast<ComicsView *>(grid);

    const int first = grid->viewRowForComicRow(0);
    const int second = grid->viewRowForComicRow(1);
    QVERIFY(first >= 0);
    QVERIFY(second > first);

    grid->selectComicRange(first, second);
    QCOMPARE(window.getSelectedComics().size(), 2);
    // two is also the number of comics Compare needs
    QVERIFY(window.actions.compareComicsAction->isEnabled());

    // The current comic is the row that was clicked last, not the first selected one.
    grid->setCurrentViewRow(second);
    QCOMPARE(view->currentIndex().row(), 1);

    // The action reaches both rows: the database says so, not only the model.
    const int readBefore = readComicCountInLibrary(libraryPath);
    QCOMPARE(readBefore, 0);
    window.actions.setAsReadAction->trigger();
    QCOMPARE(readComicCountInLibrary(libraryPath), readBefore + 2);

    // Leave the fixture as the other slots find it.
    clearReadFlagsInLibrary(libraryPath);
    QCOMPARE(readComicCountInLibrary(libraryPath), readBefore);
}

void LibraryWindowTest::gridSelectsSeveralComicsInAllItems()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("test - ")), 30000);

    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::AllItems, 15000);

    // The slots share one library and the trash slot moves a comic out of it: count what the
    // page is holding instead of assuming the fixture.
    const int comicCount = comicCountInLibrary(libraryPath);
    QVERIFY(comicCount > 2);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comicCount, 30000);

    auto *grid = window.contentViewsManager->gridView();
    QVERIFY(grid != nullptr);
    auto *view = static_cast<ComicsView *>(grid);

    // The first and the last comic of the page, not two adjacent rows.
    grid->selectIndex(0);
    grid->selectIndex(comicCount - 1);
    QCOMPARE(window.getSelectedComics().size(), 2);
    QVERIFY(window.actions.setAsReadAction->isEnabled());
    // The all-items page can hand a pair to the reader: each row resolves against its own
    // library, so two selected comics are enough.
    QVERIFY(window.actions.compareComicsAction->isEnabled());

    // One comic alone: the comparison is for exactly two, and nobody else enables it.
    view->selectionModel()->clear();
    grid->selectIndex(0);
    QCOMPARE(window.getSelectedComics().size(), 1);
    QVERIFY(!window.actions.compareComicsAction->isEnabled());
    // Three is not two either.
    grid->selectIndex(1);
    grid->selectIndex(comicCount - 1);
    QCOMPARE(window.getSelectedComics().size(), 3);
    QVERIFY(!window.actions.compareComicsAction->isEnabled());
    view->selectionModel()->clear();
    grid->selectIndex(0);
    grid->selectIndex(comicCount - 1);
    QCOMPARE(window.getSelectedComics().size(), 2);
    QVERIFY(window.actions.compareComicsAction->isEnabled());

    grid->setCurrentViewRow(grid->viewRowForComicRow(comicCount - 1));
    QCOMPARE(view->currentIndex().row(), comicCount - 1);

    // Each row is written in the library it belongs to, and both are reached.
    const int readBefore = readComicCountInLibrary(libraryPath);
    QCOMPARE(readBefore, 0);
    window.actions.setAsReadAction->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(readComicCountInLibrary(libraryPath), readBefore + 2, 15000);

    // Leave the fixture as the other slots find it. The unread action cannot undo this on a
    // one-page comic, which the library treats as read on its last page.
    clearReadFlagsInLibrary(libraryPath);
    QTRY_COMPARE_WITH_TIMEOUT(readComicCountInLibrary(libraryPath), readBefore, 15000);
}

// The QML view is a native child window, so the shortcuts of the window do not reach it on
// their own. Ctrl+A has to select every comic of the page, like the "Select all comics"
// entry of the toolbar does.
void LibraryWindowTest::ctrlASelectsEveryComicInTheGrid()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("test - ")), 30000);

    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 1, 30000);

    auto *grid = window.contentViewsManager->gridView();
    QVERIFY(grid != nullptr);
    QVERIFY(grid->qmlView() != nullptr);
    QVERIFY(window.getSelectedComics().isEmpty());

    QTest::keyClick(grid->qmlView(), Qt::Key_A, Qt::ControlModifier);
    QTRY_COMPARE_WITH_TIMEOUT(window.getSelectedComics().size(), contentRows(window), 15000);
}

// Every switch between the panel views and the sidebar entries has to leave the two sides
// naming the same thing. The bug this guards against was an All directories panel with the
// all-items list on the right, where choosing All directories did nothing at all.
void LibraryWindowTest::switchingTheViewKeepsThePanelAndTheContentTogether()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);
    QCOMPARE(window.contentKind, LibraryWindow::ContentKind::FolderPage);

    const int libraryEntry = window.selectedLibrary->findText(QStringLiteral("test"));
    QVERIFY(libraryEntry >= 0);

    // All directories -> All items -> All directories: the list, then the page again.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::AllItems, 15000);

    window.setFolderPanelMode(YACReader::FolderPanelMode::AllDirectories);
    QTRY_VERIFY_WITH_TIMEOUT(!window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::FolderPage, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    // Trash, then All libraries from the sidebar: the page the panel names replaces the trash,
    // not the all-items list.
    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::Trash, 15000);
    window.selectedLibrary->setCurrentIndex(0);
    QTRY_VERIFY_WITH_TIMEOUT(!window.trashScope, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::FolderPage, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("All directories"), 30000);

    // Trash, then All items from the toolbar: the view changes the panel, not the page.
    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::Trash, 15000);
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::Trash, 15000);

    // The sidebar is the way out of the Trash, and it leads to the view the panel names.
    window.selectedLibrary->setCurrentIndex(0);
    QTRY_VERIFY_WITH_TIMEOUT(!window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::AllItems, 15000);

    // The all-items list scoped to one library, then the page of that library's folders.
    window.selectedLibrary->setCurrentIndex(libraryEntry);
    QTRY_VERIFY_WITH_TIMEOUT(window.libraryScope.has_value(), 15000);
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllDirectories);
    QTRY_VERIFY_WITH_TIMEOUT(!window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::FolderPage, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);
}

void LibraryWindowTest::theTrashIsNotAnnouncedEmptyWhileItIsRead()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    // The all-libraries list has an order of its own; the Trash reads another table for the
    // same libraries, so its page starts without one.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedSession != nullptr && window.unifiedSession->hasOrder(), 30000);

    // Given the comics order is on screen, When the reader opens the Trash, Then the page has
    // no trash order yet and that is not an empty trash: it keeps the comics view.
    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QVERIFY(window.trashScope);
    QVERIFY(window.unifiedSession != nullptr);
    QVERIFY(!window.unifiedSession->hasOrder());
    QVERIFY(window.contentViewsManager->isComicsViewVisible());

    // Choosing a library row while the order is read asks for the title again. That must not
    // turn the indexing page into an empty one: the title stays the one showUnifiedPage() set.
    const QString indexingTitle = title(window);
    QVERIFY2(indexingTitle.contains(QStringLiteral("indexing")), qPrintable(indexingTitle));
    window.updateUnifiedPageTitle();
    QCOMPARE(title(window), indexingTitle);

    // The toolbar views do not leave the Trash: All items changes the panel, not the page.
    // The trash title and the trash page stay while the order is read.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY(window.trashScope);
    QVERIFY(window.unifiedMode);
    QCOMPARE(window.contentKind, LibraryWindow::ContentKind::Trash);
    QVERIFY2(title(window).contains(QStringLiteral("Trash")), qPrintable(title(window)));

    // Once the order has been read the page settles. The slots share one library,
    // so how many comics wait in it is not this test's business.
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedSession->hasOrder(), 30000);
}

void LibraryWindowTest::theTrashEntryShowsOnlyTheTrashedComics()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);
    // The trash is pinned below every library, not between All libraries and the first one.
    const int libraryEntry = window.selectedLibrary->findText(QStringLiteral("test"));
    QVERIFY(libraryEntry >= 0);
    QVERIFY(window.selectedLibrary->trashIndex() > libraryEntry);
    // The slots share one library and the update slot adds comics to it: count what is there.
    const int comicCount = comicCountInLibrary(libraryPath);
    QVERIFY(comicCount > 1);

    // Build the order of the comics first: this is the state the Trash entry used to reuse.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedSession != nullptr && window.unifiedSession->hasOrder(), 30000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comicCount, 30000);

    // Leave the list without destroying its session: the order of the comics survives the
    // view, and the Trash entry must not take it for its own.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllDirectories);
    QTRY_VERIFY_WITH_TIMEOUT(!window.unifiedMode, 15000);

    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), 0, 30000);
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("Trash - page 1 of 1 (0 comics)"), 30000);

    // The Trash page lists its All libraries row first, then the row of each library: the
    // first names the page and the second carries the recycle bin. The rows are read again on
    // every try, because replacing the rows of the model invalidates the index.
    QTRY_COMPARE_WITH_TIMEOUT(window.foldersView->model()->rowCount(), 2, 15000);
    const auto &theme = ThemeManager::instance().getCurrentTheme();
    QTRY_COMPARE_WITH_TIMEOUT(window.foldersView->model()->index(0, 0).data(Qt::DecorationRole).value<QIcon>().cacheKey(),
                              theme.sidebarIcons.libraryIcon.cacheKey(), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.foldersView->model()->index(1, 0).data(Qt::DecorationRole).value<QIcon>().cacheKey(),
                              theme.sidebarIcons.trashIcon.cacheKey(), 15000);
    const auto trashedIcon = window.foldersView->model()->index(1, 0).data(Qt::DecorationRole).value<QIcon>();
    QVERIFY(!trashedIcon.isNull());
    QVERIFY(trashedIcon.cacheKey() != theme.sidebarIcons.libraryIcon.cacheKey());

    // Delete one comic into trash, the way the application does.
    const auto comicId = comicIdInLibrary(libraryPath, 0);
    QVERIFY(comicId != 0);
    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(libraryPath, comicId, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));

    // All libraries, with the panel still on All directories: the page of folders comes back,
    // not the all-items list, even though the trash list was on screen.
    window.selectedLibrary->setCurrentIndex(0);
    QTRY_VERIFY_WITH_TIMEOUT(!window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::FolderPage, 15000);

    // Choosing All directories again is not a no-op: the panel and the content agree.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllDirectories);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::FolderPage, 15000);

    // All items from the page: the comics of every library, without the one that was trashed.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comicCount - 1, 30000);
    QVERIFY(window.unifiedComicsModel != nullptr);
    QVERIFY(!window.unifiedComicsModel->isTrashPage());

    // Trash: the one comic waiting in the trash.
    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), 1, 30000);
    QVERIFY(window.unifiedComicsModel->isTrashPage());
    QVERIFY(window.unifiedComicsModel->comicPath(window.unifiedComicsModel->index(0, 0)).contains(QStringLiteral("/trash/")));

    // The library entry lists its comics again, not the trashed one.
    window.selectedLibrary->setCurrentIndex(libraryEntry);
    QTRY_VERIFY_WITH_TIMEOUT(!window.trashScope, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comicCount - 1, 30000);
    QVERIFY(!window.unifiedComicsModel->isTrashPage());
}

// The Trash page keeps the folder panel on the library rows: choosing one narrows the page
// to that library's trash and the All libraries row above them brings every library back.
void LibraryWindowTest::theTrashPanelSwitchesBetweenLibraries()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    // Two libraries of their own, so the counts are the trash this slot wrote.
    const auto firstPath = addLibraryToTheList(root->path(), QStringLiteral("trash-a"), QStringLiteral("a.cbz"));
    const auto secondPath = addLibraryToTheList(root->path(), QStringLiteral("trash-b"), QStringLiteral("b.cbz"));
    QVERIFY(!firstPath.isEmpty());
    QVERIFY(!secondPath.isEmpty());
    const auto removeLibraries = qScopeGuard([] {
        removeLibraryFromTheList(QStringLiteral("trash-a"));
        removeLibraryFromTheList(QStringLiteral("trash-b"));
    });

    QString error;
    const auto firstComic = comicIdInLibrary(firstPath, 0);
    const auto secondComic = comicIdInLibrary(secondPath, 0);
    QVERIFY(firstComic != 0);
    QVERIFY(secondComic != 0);
    QVERIFY2(YACReader::deleteComicFromLibrary(firstPath, firstComic, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));
    error.clear();
    QVERIFY2(YACReader::deleteComicFromLibrary(secondPath, secondComic, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), QString());

    LibraryWindow window;
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);

    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) >= 2, 30000);

    // The panel lists the All libraries row first, then one trash row per library.
    QVERIFY(window.foldersView->model() == window.directoriesProxy);
    auto *panel = window.foldersView->model();
    QTRY_VERIFY_WITH_TIMEOUT(panel->rowCount() >= 3, 15000);
    QCOMPARE(panel->index(0, 0).data().toString(), LibraryWindow::tr("All libraries"));

    const auto rowWithName = [panel](const QString &name) {
        for (int row = 0; row < panel->rowCount(); ++row) {
            const auto index = panel->index(row, 0);
            if (index.data().toString() == name)
                return index;
        }
        return QModelIndex();
    };
    const auto secondRow = rowWithName(QStringLiteral("trash-b"));
    QVERIFY(secondRow.isValid());

    const int rowsBefore = panel->rowCount();

    // Choosing a library keeps the trash page and its panel: the content is that library's
    // trash, not the folder tree of the library.
    window.foldersView->scrollTo(secondRow);
    QTest::mouseClick(window.foldersView->viewport(), Qt::LeftButton, Qt::NoModifier,
                      window.foldersView->visualRect(secondRow).center());

    QTRY_VERIFY_WITH_TIMEOUT(window.libraryScope.has_value(), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), 1, 15000);
    QCOMPARE(window.unifiedComicsModel->libraryPathForRow(0), secondPath);
    QVERIFY(window.trashScope);
    QVERIFY(window.foldersView->model() == window.directoriesProxy);
    QTRY_COMPARE_WITH_TIMEOUT(window.foldersView->model()->rowCount(), rowsBefore, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("Trash - trash-b")), 15000);

    // The All libraries row is the way back to every library's trash.
    QTest::mouseClick(window.foldersView->viewport(), Qt::LeftButton, Qt::NoModifier,
                      window.foldersView->visualRect(window.foldersView->model()->index(0, 0)).center());

    QTRY_VERIFY_WITH_TIMEOUT(!window.libraryScope.has_value(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) >= 2, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("Trash - page")), 15000);
    QCOMPARE(window.foldersView->currentIndex().data().toString(), LibraryWindow::tr("All libraries"));
    QVERIFY(window.foldersView->model() == window.directoriesProxy);
}

// The toolbar views are panel layouts, not a way out of the Trash: choosing one keeps the
// page and its title. Only the sidebar returns to a library.
void LibraryWindowTest::theTrashPanelKeepsItsView()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.contentKind, LibraryWindow::ContentKind::Trash, 15000);

    // Given the Trash is on, When each view is chosen, Then the page stays the trash and the
    // panel takes the shape of that view.
    for (const auto mode : { YACReader::FolderPanelMode::PathTree,
                             YACReader::FolderPanelMode::AllDirectories,
                             YACReader::FolderPanelMode::AllItems }) {
        window.setFolderPanelMode(mode);
        QVERIFY(window.trashScope);
        QVERIFY(window.unifiedMode);
        QCOMPARE(window.contentKind, LibraryWindow::ContentKind::Trash);
        QVERIFY2(title(window).contains(QStringLiteral("Trash")), qPrintable(title(window)));
        if (mode == YACReader::FolderPanelMode::AllItems)
            QVERIFY(window.foldersView->model() == window.directoriesModel);
        else
            QVERIFY(window.foldersView->model() == window.directoriesProxy);
    }

    // The sidebar is the way out.
    const int libraryEntry = window.selectedLibrary->findText(QStringLiteral("test"));
    QVERIFY(libraryEntry >= 0);
    window.selectedLibrary->setCurrentIndex(libraryEntry);
    QTRY_VERIFY_WITH_TIMEOUT(!window.trashScope, 15000);
}

// All items is the whole Trash: the library a path-tree row narrowed the page to is not kept
// in a view whose panel has no row to show it. Two libraries, one waiting comic each.
void LibraryWindowTest::allItemsLeavesTheLibraryNarrowingOfTheTrash()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const auto firstPath = addLibraryToTheList(root->path(), QStringLiteral("trash-a"), QStringLiteral("a.cbz"));
    const auto secondPath = addLibraryToTheList(root->path(), QStringLiteral("trash-b"), QStringLiteral("b.cbz"));
    QVERIFY(!firstPath.isEmpty());
    QVERIFY(!secondPath.isEmpty());
    const auto removeLibraries = qScopeGuard([] {
        removeLibraryFromTheList(QStringLiteral("trash-a"));
        removeLibraryFromTheList(QStringLiteral("trash-b"));
    });

    QString error;
    for (const auto &path : { firstPath, secondPath }) {
        const auto comic = comicIdInLibrary(path, 0);
        QVERIFY(comic != 0);
        QVERIFY2(YACReader::deleteComicFromLibrary(path, comic, YACReader::DeletePolicy::Trash,
                                                   YACReader::DeleteMode::Normal, &error),
                 qPrintable(error));
        error.clear();
    }

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), QString());

    LibraryWindow window;
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);

    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) >= 2, 30000);

    // Narrow the page to the trash of one library from its row.
    auto *panel = window.foldersView->model();
    QTRY_VERIFY_WITH_TIMEOUT(panel->rowCount() >= 3, 15000);
    QModelIndex secondRow;
    for (int row = 0; row < panel->rowCount(); ++row) {
        const auto index = panel->index(row, 0);
        if (index.data().toString() == QStringLiteral("trash-b"))
            secondRow = index;
    }
    QVERIFY(secondRow.isValid());
    window.foldersView->scrollTo(secondRow);
    QTest::mouseClick(window.foldersView->viewport(), Qt::LeftButton, Qt::NoModifier,
                      window.foldersView->visualRect(secondRow).center());
    QTRY_VERIFY_WITH_TIMEOUT(window.libraryScope.has_value(), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), 1, 15000);

    // All items has no row for that narrowing: it shows every library's trash again.
    window.setFolderPanelMode(YACReader::FolderPanelMode::AllItems);
    QVERIFY(window.trashScope);
    QVERIFY(!window.libraryScope.has_value());
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) >= 2, 15000);
}

// The Trash page offers the two ways out of a waiting comic in its right-click menu: the
// computer's recycle bin and the deletion that cannot be recovered. The warning-only Delete
// entry of the other pages is not one of them.
void LibraryWindowTest::theTrashContextMenuOffersBothDeletions()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const auto trashLibraryPath = addLibraryToTheList(root->path(), QStringLiteral("trash-menu"), QStringLiteral("book.cbz"));
    QVERIFY(!trashLibraryPath.isEmpty());
    const auto removeLibrary = qScopeGuard([] { removeLibraryFromTheList(QStringLiteral("trash-menu")); });

    const auto comicId = comicIdInLibrary(trashLibraryPath, 0);
    QVERIFY(comicId != 0);
    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(trashLibraryPath, comicId, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), QString());
    LibraryWindow window;
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);

    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) >= 1, 30000);
    // The shared fixture library may already have a comic waiting in its own trash.
    const int rowsBefore = contentRows(window);
    QVERIFY(selectUnifiedRow(window, 0));

    auto *menus = window.findChild<LibraryWindowMenus *>();
    QVERIFY(menus != nullptr);
    QScopedPointer<QMenu> menu(menus->createComicsContextMenu(false));
    QStringList texts;
    QAction *recycleAction = nullptr;
    QAction *permanentAction = nullptr;
    for (QAction *action : menu->actions()) {
        if (action->isSeparator())
            continue;
        texts.append(action->text());
        if (action->text() == QStringLiteral("Delete to the computer recycle bin"))
            recycleAction = action;
        else if (action->text() == QStringLiteral("Delete permanently (cannot be recovered)"))
            permanentAction = action;
    }
    QVERIFY2(recycleAction != nullptr, qPrintable(texts.join(QStringLiteral(" | "))));
    QVERIFY2(permanentAction != nullptr, qPrintable(texts.join(QStringLiteral(" | "))));
    QVERIFY(!texts.contains(QStringLiteral("Delete selected comics")));
    QVERIFY(!texts.contains(QStringLiteral("Delete selected comics permanently")));
    QVERIFY(texts.contains(QStringLiteral("Restore selected comics")));
    // The two entries exist only in this menu: they carry no shortcut of their own.
    QVERIFY(recycleAction->shortcut().isEmpty());
    QVERIFY(permanentAction->shortcut().isEmpty());

    // A cancelled recycle leaves the comic waiting in the Trash.
    bool sawConfirmation = false;
    QTimer reject;
    QObject::connect(&reject, &QTimer::timeout, [&sawConfirmation] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (box == nullptr)
            return;
        sawConfirmation = true;
        if (auto *no = box->button(QMessageBox::No))
            no->click();
    });
    reject.start(10);
    recycleAction->trigger();
    reject.stop();

    QVERIFY(sawConfirmation);
    QCOMPARE(trashComicCountInLibrary(trashLibraryPath), 1);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), rowsBefore, 15000);
}

void LibraryWindowTest::theComicsContextMenuKeepsTheUsualDeleteEntry()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);
    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    auto *menus = window.findChild<LibraryWindowMenus *>();
    QVERIFY(menus != nullptr);
    QScopedPointer<QMenu> menu(menus->createComicsContextMenu(false));
    QStringList texts;
    for (QAction *action : menu->actions()) {
        if (!action->isSeparator())
            texts.append(action->text());
    }
    QVERIFY(texts.contains(QStringLiteral("Delete selected comics")));
    QVERIFY(!texts.contains(QStringLiteral("Delete to the computer recycle bin")));
    QVERIFY(!texts.contains(QStringLiteral("Delete permanently (cannot be recovered)")));
}

// The pinned entries have no library of their own: their context menu is their own list,
// never the library commands the window added to the list.
void LibraryWindowTest::pinnedEntriesOfferTheirOwnContextMenu()
{
    YACReaderLibraryListWidget list;
    QAction updateLibrary(&list);
    updateLibrary.setText(QStringLiteral("Update library"));
    QAction pageActions(&list);
    pageActions.setText(QStringLiteral("View this page as..."));
    QAction manageTrash(&list);
    manageTrash.setText(QStringLiteral("Manage trash..."));

    list.addPinnedItem(QStringLiteral("All libraries"), YACReaderLibraryListWidget::EntryKind::AllLibraries,
                       YACReaderLibraryListWidget::PinnedPosition::Front);
    list.addItem(QStringLiteral("library"), QStringLiteral("C:/work/library"));
    list.addPinnedItem(QStringLiteral("Trash"), YACReaderLibraryListWidget::EntryKind::Trash,
                       YACReaderLibraryListWidget::PinnedPosition::Back);
    list.setPinnedActions({ &updateLibrary, &pageActions });
    list.setTrashActions({ &manageTrash });
    // The window adds its library commands to the widget itself.
    list.addAction(&updateLibrary);

    QCOMPARE(list.contextMenuPolicy(), Qt::CustomContextMenu);

    QSignalSpy aboutToShow(&list, &YACReaderLibraryListWidget::contextMenuAboutToShow);

    QScopedPointer<QMenu> trashMenu(list.createContextMenu(list.trashIndex()));
    QVERIFY(!trashMenu.isNull());
    QCOMPARE(trashMenu->actions(), QList<QAction *> { &manageTrash });
    QCOMPARE(aboutToShow.count(), 1);
    QCOMPARE(aboutToShow.at(0).at(0).toInt(), list.trashIndex());

    QScopedPointer<QMenu> allLibrariesMenu(list.createContextMenu(0));
    QVERIFY(!allLibrariesMenu.isNull());
    QCOMPARE(allLibrariesMenu->actions(), QList<QAction *>({ &updateLibrary, &pageActions }));
    QCOMPARE(aboutToShow.count(), 2);
    QCOMPARE(aboutToShow.at(1).at(0).toInt(), 0);

    QScopedPointer<QMenu> libraryMenu(list.createContextMenu(list.firstLibraryIndex()));
    QVERIFY(!libraryMenu.isNull());
    QVERIFY(libraryMenu->actions().contains(&updateLibrary));
    QVERIFY(!libraryMenu->actions().contains(&manageTrash));
}

// The history popup must never take the keyboard away from the search field: a Qt popup
// window (QMenu, Qt::Popup) would, and the user could not type. This is the regression gate
// for the focus proxy used by SearchHistory::Popup.
void LibraryWindowTest::searchHistoryPopupFollowsTheTypedText()
{
#ifdef Y_MAC_UI
    QSKIP("the search history popup belongs to the Windows search field");
#else
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);
    {
        QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
        settings.beginGroup("libraryConfig");
        settings.setValue(SearchHistory::EnabledKey, true);
        settings.setValue(SearchHistory::MaxItemsKey, SearchHistory::DefaultMaxItems);
        settings.setValue(SearchHistory::ItemsKey,
                          QStringList { QStringLiteral("ability"), QStringLiteral("applblue"), QStringLiteral("zzz only") });
        settings.endGroup();
        settings.sync();
    }

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("test - ")), 30000);

    QApplication::setActiveWindow(&window);
    auto *edit = window.findChild<YACReaderSearchLineEdit *>();
    QVERIFY(edit != nullptr);
    QVERIFY(edit->text().isEmpty());

    auto *popup = window.findChild<SearchHistory::Popup *>();
    QVERIFY2(popup != nullptr, "the history is on but the search field has no popup");

    // Clicking the empty field opens the list; the same release that opens it must not land on
    // a row.
    QTest::mouseClick(edit, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(popup->isVisible(), 5000);
    QCOMPARE(popup->historyList()->count(), 3);
    QCOMPARE(edit->text(), QString());

    // The popup did not take the focus: what is typed still reaches the line edit.
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), edit, 5000);
    QTest::keyClicks(QApplication::focusWidget(), QStringLiteral("a b"));
    QCOMPARE(edit->text(), QStringLiteral("a b"));

    // Filtering is the free-text search of the library: both tokens, any order, case folded.
    QCOMPARE(popup->historyList()->count(), 2);
    QVERIFY(popup->isVisible());

    // Nothing holds a, b and zzz: the popup folds away, and the typing goes on.
    QTest::keyClicks(QApplication::focusWidget(), QStringLiteral(" zzz"));
    QCOMPARE(edit->text(), QStringLiteral("a b zzz"));
    QVERIFY(!popup->isVisible());
#endif
}

// The arrows and Enter work from the editor: the popup never owns the keyboard, so its event
// filter is what moves the selection and applies the entry.
void LibraryWindowTest::searchHistoryKeyboardChoosesTheEntry()
{
#ifdef Y_MAC_UI
    QSKIP("the search history popup belongs to the Windows search field");
#else
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);
    {
        QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
        settings.beginGroup("libraryConfig");
        settings.setValue(SearchHistory::EnabledKey, true);
        settings.setValue(SearchHistory::ItemsKey,
                          QStringList { QStringLiteral("ability"), QStringLiteral("applblue"), QStringLiteral("zzz only") });
        settings.endGroup();
        settings.sync();
    }

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("test - ")), 30000);

    QApplication::setActiveWindow(&window);
    auto *edit = window.findChild<YACReaderSearchLineEdit *>();
    QVERIFY(edit != nullptr);

    auto *popup = window.findChild<SearchHistory::Popup *>();
    QVERIFY(popup != nullptr);

    QTest::mouseClick(edit, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(popup->isVisible(), 5000);
    QTest::keyClicks(edit, QStringLiteral("a b"));
    QCOMPARE(popup->historyList()->count(), 2);

    // Down selects the first row even though the focus stayed in the editor.
    QTest::keyClick(edit, Qt::Key_Down);
    QCOMPARE(popup->historyList()->currentRow(), 0);

    // Enter applies it, which is the same as clicking the row.
    QTest::keyClick(edit, Qt::Key_Return);
    QVERIFY(!popup->isVisible());
    QCOMPARE(edit->text(), QStringLiteral("ability"));
#endif
}

// With the feature off the window has to behave exactly like it did before: no popup, the
// plain menu on the chevron, and nothing recorded.
void LibraryWindowTest::searchHistoryOffKeepsTheOldMenu()
{
#ifdef Y_MAC_UI
    QSKIP("the search history popup belongs to the Windows search field");
#else
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);
    {
        QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
        settings.beginGroup("libraryConfig");
        settings.setValue(SearchHistory::EnabledKey, false);
        settings.remove(SearchHistory::ItemsKey);
        settings.endGroup();
        settings.sync();
    }

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("test - ")), 30000);

    QApplication::setActiveWindow(&window);
    auto *edit = window.findChild<YACReaderSearchLineEdit *>();
    QVERIFY(edit != nullptr);

    // No popup exists at all, and clicking the field does not create one.
    QVERIFY(window.findChild<SearchHistory::Popup *>() == nullptr);
    QTest::mouseClick(edit, Qt::LeftButton);
    QTest::qWait(100);
    QVERIFY(window.findChild<SearchHistory::Popup *>() == nullptr);

    // Searching still works, and the store is never written.
    QTest::keyClicks(edit, QStringLiteral("ability"));
    QTest::keyClick(edit, Qt::Key_Return);
    QTest::qWait(100);

    QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    settings.beginGroup("libraryConfig");
    QVERIFY(!settings.contains(SearchHistory::ItemsKey));
    QCOMPARE(settings.value(SearchHistory::EnabledKey).toBool(), false);
#endif
}

// The reader deletes a comic through the local server, and the window answers that by reloading
// the page instead of removing one row. The grid has to end up showing every remaining comic in
// the cell of its own row: a delegate left behind on the row of the deleted comic is what a
// "hole" in the grid looks like.
void LibraryWindowTest::deletingFromTheReaderLeavesNoHoleInTheGrid()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    // A folder of its own, with enough comics to fill more than one row of cells.
    const int comics = 60;
    for (int i = 1; i <= comics; ++i)
        QVERIFY(writeComic(QStringLiteral("readerdelete/c%1.cbz").arg(i, 3, 10, QLatin1Char('0')), Qt::red));

    const int cardsBefore = cardCount(window);
    QVERIFY(updateTheLibrary(window));
    QTRY_COMPARE_WITH_TIMEOUT(cardCount(window), cardsBefore + 1, 60000);

    QVERIFY2(openFolderNamed(window, QStringLiteral("readerdelete")), "the folder is not in the panel");
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - /readerdelete"), 30000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comics, 30000);

    auto *grid = window.contentViewsManager->gridView();
    QVERIFY(grid != nullptr);
    auto *quick = grid->qmlView();
    QVERIFY(quick != nullptr);
    auto *rootObject = quick->rootObject();
    QVERIFY(rootObject != nullptr);
    auto *quickGrid = rootObject->findChild<QQuickItem *>(QStringLiteral("grid"));
    QVERIFY(quickGrid != nullptr);

    // The sixth comic: inside the first screen of cells, and not the first one.
    const auto deletedId = comicIdByFileName(libraryPath, QStringLiteral("c006.cbz"), QStringLiteral("readerdelete"));
    QVERIFY(deletedId != 0);
    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(libraryPath, deletedId, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));

    // What the local server makes the window do: main.cpp connects comicDeleted to this slot.
    YACReaderLibraries libraries;
    libraries.load();
    const int libraryId = libraries.getId(QStringLiteral("test"));
    QVERIFY(libraryId > 0);
    window.updateViewsOnComicRemoved(quint64(libraryId), deletedId);

    // The model has one row fewer and the rest moved up: the row that held the sixth comic holds
    // the seventh one now.
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comics - 1, 30000);
    QCOMPARE(window.comicsModel->index(5, 0).data(ComicModel::FileNameRole).toString(), QStringLiteral("c007.cbz"));

    // The view counts the same rows, and every delegate shows the row of its own index in the
    // cell of its own row of cells.
    const int firstViewRow = grid->viewRowForComicRow(0);
    QTRY_COMPARE_WITH_TIMEOUT(quickGrid->property("count").toInt(), firstViewRow + comics - 1, 15000);

    QVariant columnsValue;
    QVERIFY(QMetaObject::invokeMethod(quickGrid, "numCellsPerRow", Q_RETURN_ARG(QVariant, columnsValue)));
    const int columns = columnsValue.toInt();
    QVERIFY(columns > 0);

    const qreal cellHeight = quickGrid->property("cellHeight").toReal();
    QVERIFY(cellHeight > 0);

    // The remove and displaced transitions take 250 ms.
    QTest::qWait(500);

    int checked = 0;
    int previousRow = -2;
    qreal previousY = 0;
    for (int viewRow = firstViewRow; viewRow < firstViewRow + comics - 1; ++viewRow) {
        QQuickItem *item = nullptr;
        if (!QMetaObject::invokeMethod(quickGrid, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, viewRow)))
            QFAIL("the grid does not answer itemAtIndex");
        if (item == nullptr)
            continue;

        const int sourceRow = viewRow - firstViewRow;
        const int shownSourceRow = item->property("source_index").toInt();
        QVERIFY2(shownSourceRow == sourceRow,
                 qPrintable(QStringLiteral("view row %1 shows source row %2").arg(viewRow).arg(shownSourceRow)));
        QCOMPARE(item->property("title").toString(),
                 window.comicsModel->index(sourceRow, 0).data(ComicModel::ShortTitleWithoutNumberOrFileNameRole).toString());

        if (previousRow == viewRow - 1) {
            const qreal step = item->y() - previousY;
            const qreal expected = viewRow % columns == 0 ? cellHeight : 0;
            QVERIFY2(qAbs(step - expected) < 1.0,
                     qPrintable(QStringLiteral("view row %1 sits %2 away from row %3, expected %4")
                                        .arg(viewRow)
                                        .arg(step)
                                        .arg(previousRow)
                                        .arg(expected)));
        }

        previousRow = viewRow;
        previousY = item->y();
        ++checked;
    }
    QVERIFY2(checked > 3, "the grid created too few delegates to check");
}

// The same deletion on a page as long as the ones the real library has: 120 rows, so the cells
// after the deleted one are on screen and have to move up, while the rest of the page is never
// built at all.
void LibraryWindowTest::deletingFromTheReaderKeepsALongPageInStep()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    const int comics = 120;
    for (int i = 1; i <= comics; ++i)
        QVERIFY(writeComic(QStringLiteral("zlongpage/c%1.cbz").arg(i, 3, 10, QLatin1Char('0')), Qt::red));

    const int cardsBefore = cardCount(window);
    QVERIFY(updateTheLibrary(window));
    QTRY_COMPARE_WITH_TIMEOUT(cardCount(window), cardsBefore + 1, 120000);

    QVERIFY2(openFolderNamed(window, QStringLiteral("zlongpage")), "the folder is not in the panel");
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - /zlongpage"), 60000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comics, 60000);

    auto *grid = window.contentViewsManager->gridView();
    QVERIFY(grid != nullptr);
    auto *quick = grid->qmlView();
    QVERIFY(quick != nullptr);
    auto *rootObject = quick->rootObject();
    QVERIFY(rootObject != nullptr);
    auto *quickGrid = rootObject->findChild<QQuickItem *>(QStringLiteral("grid"));
    QVERIFY(quickGrid != nullptr);

    QVariant columnsValue;
    QVERIFY(QMetaObject::invokeMethod(quickGrid, "numCellsPerRow", Q_RETURN_ARG(QVariant, columnsValue)));
    const int columns = columnsValue.toInt();
    QVERIFY(columns > 0);
    const qreal cellHeight = quickGrid->property("cellHeight").toReal();
    QVERIFY(cellHeight > 0);

    // The sixth row of the page: on screen with the cells after it, and not the first one.
    const int firstVisibleRow = 5;
    const auto deletedName = QStringLiteral("c%1.cbz").arg(firstVisibleRow + 1, 3, 10, QLatin1Char('0'));
    const auto deletedId = comicIdByFileName(libraryPath, deletedName, QStringLiteral("zlongpage"));
    QVERIFY2(deletedId != 0, qPrintable(deletedName));

    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(libraryPath, deletedId, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));

    YACReaderLibraries libraries;
    libraries.load();
    const int libraryId = libraries.getId(QStringLiteral("test"));
    QVERIFY(libraryId > 0);
    window.updateViewsOnComicRemoved(quint64(libraryId), deletedId);

    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comics - 1, 60000);
    QCOMPARE(window.comicsModel->index(firstVisibleRow, 0).data(ComicModel::FileNameRole).toString(),
             QStringLiteral("c%1.cbz").arg(firstVisibleRow + 2, 3, 10, QLatin1Char('0')));

    const int firstViewRow = grid->viewRowForComicRow(0);
    QTRY_COMPARE_WITH_TIMEOUT(quickGrid->property("count").toInt(), firstViewRow + comics - 1, 15000);

    // The remove and displaced transitions take 250 ms.
    QTest::qWait(500);

    int checked = 0;
    int previousRow = -2;
    qreal previousY = 0;
    for (int viewRow = firstViewRow; viewRow < firstViewRow + comics - 1; ++viewRow) {
        QQuickItem *item = nullptr;
        if (!QMetaObject::invokeMethod(quickGrid, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, viewRow)))
            QFAIL("the grid does not answer itemAtIndex");
        if (item == nullptr)
            continue;

        const int sourceRow = viewRow - firstViewRow;
        const int shownSourceRow = item->property("source_index").toInt();
        QVERIFY2(shownSourceRow == sourceRow,
                 qPrintable(QStringLiteral("view row %1 shows source row %2").arg(viewRow).arg(shownSourceRow)));
        QCOMPARE(item->property("title").toString(),
                 window.comicsModel->index(sourceRow, 0).data(ComicModel::ShortTitleWithoutNumberOrFileNameRole).toString());

        if (previousRow == viewRow - 1) {
            const qreal step = item->y() - previousY;
            const qreal expected = viewRow % columns == 0 ? cellHeight : 0;
            QVERIFY2(qAbs(step - expected) < 1.0,
                     qPrintable(QStringLiteral("view row %1 sits %2 away from row %3, expected %4")
                                        .arg(viewRow)
                                        .arg(step)
                                        .arg(previousRow)
                                        .arg(expected)));
        }

        previousRow = viewRow;
        previousY = item->y();
        ++checked;
    }
    QVERIFY2(checked > 3, "the grid created too few delegates to check");
}

// Given the Trash page, When the reader deletes a comic of one library,
// Then the page lists it and the panel counts it without reopening the window.
void LibraryWindowTest::aReaderDeletionRefreshesTheTrashPanel()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const auto trashLibraryPath = addLibraryToTheList(root->path(), QStringLiteral("trash-reader-refresh"),
                                                      QStringLiteral("waiting.cbz"));
    QVERIFY(!trashLibraryPath.isEmpty());
    const auto removeLibrary = qScopeGuard([] {
        removeLibraryFromTheList(QStringLiteral("trash-reader-refresh"));
    });

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), QString());

    LibraryWindow window;
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!title(window).isEmpty(), 30000);

    window.selectedLibrary->setCurrentIndex(window.selectedLibrary->trashIndex());
    QTRY_VERIFY_WITH_TIMEOUT(window.trashScope, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window.unifiedMode, 15000);

    auto *panel = window.foldersView->model();
    QVERIFY(panel != nullptr);
    const auto trashRow = [panel]() {
        for (int row = 0; row < panel->rowCount(); ++row) {
            const auto index = panel->index(row, 0);
            if (index.data(UnifiedLibrary::DirectoryModel::LibraryNameRole).toString() ==
                QStringLiteral("trash-reader-refresh"))
                return index;
        }
        return QModelIndex();
    };
    QTRY_VERIFY_WITH_TIMEOUT(trashRow().isValid(), 15000);
    QCOMPARE(trashRow().data(UnifiedLibrary::DirectoryModel::ComicCountRole).toInt(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("Trash - page")), 30000);
    const int rowsBefore = contentRows(window);

    const auto comicId = comicIdInLibrary(trashLibraryPath, 0);
    QVERIFY(comicId != 0);
    YACReaderLibraries libraries;
    libraries.load();
    const int libraryId = libraries.getId(QStringLiteral("trash-reader-refresh"));
    QVERIFY(libraryId > 0);

    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(trashLibraryPath, comicId, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));
    // What the local server makes the window do: main.cpp connects comicDeleted to this slot.
    window.updateViewsOnComicRemoved(quint64(libraryId), comicId);

    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), rowsBefore + 1, 30000);
    QTRY_VERIFY_WITH_TIMEOUT(trashRow().isValid(), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(trashRow().data(UnifiedLibrary::DirectoryModel::ComicCountRole).toInt(), 1, 15000);
}

// The other deletion path: the library window takes the row out itself, without the reload the
// reader triggers. The grid has to move the rest up the same way.
void LibraryWindowTest::deletingInTheLibraryLeavesNoHoleInTheGrid()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::AllDirectories), libraryPath);

    LibraryWindow window;
    window.show();

    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - All directories"), 30000);

    const int comics = 40;
    for (int i = 1; i <= comics; ++i)
        QVERIFY(writeComic(QStringLiteral("zzlastpage/c%1.cbz").arg(i, 3, 10, QLatin1Char('0')), Qt::red));

    const int cardsBefore = cardCount(window);
    QVERIFY(updateTheLibrary(window));
    QTRY_COMPARE_WITH_TIMEOUT(cardCount(window), cardsBefore + 1, 120000);

    QVERIFY2(openFolderNamed(window, QStringLiteral("zzlastpage")), "the folder is not in the panel");
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test - /zzlastpage"), 60000);
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comics, 60000);

    auto *grid = window.contentViewsManager->gridView();
    QVERIFY(grid != nullptr);
    auto *quick = grid->qmlView();
    QVERIFY(quick != nullptr);
    auto *rootObject = quick->rootObject();
    QVERIFY(rootObject != nullptr);
    auto *quickGrid = rootObject->findChild<QQuickItem *>(QStringLiteral("grid"));
    QVERIFY(quickGrid != nullptr);

    // The row the comic is on, found by name, before the database lets go of it.
    const auto fileName = QStringLiteral("c011.cbz");
    int row = -1;
    for (int i = 0; i < window.comicsModel->rowCount(); ++i) {
        if (window.comicsModel->index(i, 0).data(ComicModel::FileNameRole).toString() == fileName) {
            row = i;
            break;
        }
    }
    QVERIFY(row > 0);

    const auto deletedId = comicIdByFileName(libraryPath, fileName, QStringLiteral("zzlastpage"));
    QVERIFY(deletedId != 0);
    QString error;
    QVERIFY2(YACReader::deleteComicFromLibrary(libraryPath, deletedId, YACReader::DeletePolicy::Trash,
                                               YACReader::DeleteMode::Normal, &error),
             qPrintable(error));

    // What ComicsRemover makes the model do after the file is gone.
    window.comicsModel->removeRowFromModel(row);

    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), comics - 1, 30000);
    QCOMPARE(window.comicsModel->index(row, 0).data(ComicModel::FileNameRole).toString(), QStringLiteral("c012.cbz"));

    const int firstViewRow = grid->viewRowForComicRow(0);
    QTRY_COMPARE_WITH_TIMEOUT(quickGrid->property("count").toInt(), firstViewRow + comics - 1, 15000);

    QVariant columnsValue;
    QVERIFY(QMetaObject::invokeMethod(quickGrid, "numCellsPerRow", Q_RETURN_ARG(QVariant, columnsValue)));
    const int columns = columnsValue.toInt();
    QVERIFY(columns > 0);
    const qreal cellHeight = quickGrid->property("cellHeight").toReal();
    QVERIFY(cellHeight > 0);

    // The remove and displaced transitions take 250 ms.
    QTest::qWait(500);

    int checked = 0;
    int previousRow = -2;
    qreal previousY = 0;
    for (int viewRow = firstViewRow; viewRow < firstViewRow + comics - 1; ++viewRow) {
        QQuickItem *item = nullptr;
        if (!QMetaObject::invokeMethod(quickGrid, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, viewRow)))
            QFAIL("the grid does not answer itemAtIndex");
        if (item == nullptr)
            continue;

        const int sourceRow = viewRow - firstViewRow;
        const int shownSourceRow = item->property("source_index").toInt();
        QVERIFY2(shownSourceRow == sourceRow,
                 qPrintable(QStringLiteral("view row %1 shows source row %2").arg(viewRow).arg(shownSourceRow)));
        QCOMPARE(item->property("title").toString(),
                 window.comicsModel->index(sourceRow, 0).data(ComicModel::ShortTitleWithoutNumberOrFileNameRole).toString());

        if (previousRow == viewRow - 1) {
            const qreal step = item->y() - previousY;
            const qreal expected = viewRow % columns == 0 ? cellHeight : 0;
            QVERIFY2(qAbs(step - expected) < 1.0,
                     qPrintable(QStringLiteral("view row %1 sits %2 away from row %3, expected %4")
                                        .arg(viewRow)
                                        .arg(step)
                                        .arg(previousRow)
                                        .arg(expected)));
        }

        previousRow = viewRow;
        previousY = item->y();
        ++checked;
    }
    QVERIFY2(checked > 3, "the grid created too few delegates to check");
}

// The Delete of the all-items page deletes each selected row in the library it came from: the
// comic moves to the trash of its own library, the expected issue leaves the folder that asks
// for it, and the page stays where it is.
void LibraryWindowTest::deletesTheRowsOfAllItemsInTheirOwnLibraries()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const auto secondLibraryPath = addLibraryToTheList(root->path(), QStringLiteral("second"), QStringLiteral("sub/one.cbz"));
    QVERIFY(!secondLibraryPath.isEmpty());
    const auto thirdLibraryPath = addLibraryToTheList(root->path(), QStringLiteral("third"), QStringLiteral("other/two.cbz"));
    QVERIFY(!thirdLibraryPath.isEmpty());
    const auto removeNewLibraries = qScopeGuard([] {
        removeLibraryFromTheList(QStringLiteral("second"));
        removeLibraryFromTheList(QStringLiteral("third"));
    });

    const auto subFolderId = folderIdInLibrary(secondLibraryPath, QStringLiteral("/sub"));
    QVERIFY(subFolderId != 0);
    const auto otherFolderId = folderIdInLibrary(thirdLibraryPath, QStringLiteral("/other"));
    QVERIFY(otherFolderId != 0);
    // The expected issue sorts before the comic of its folder, so removing it moves the row of
    // the comic: the deletion has to find that row again before it deletes anything.
    QVERIFY(insertPlaceholderIn(secondLibraryPath, subFolderId, 1));
    QCOMPARE(placeholderCountInFolder(secondLibraryPath, subFolderId), 1);
    // The rows of the two new libraries lead the order, so they are on the first page of the
    // list whatever the slots before this one added to the fixture library.
    QVERIFY(setSeriesInLibrary(secondLibraryPath, QStringLiteral("0001")));
    QVERIFY(setSeriesInLibrary(thirdLibraryPath, QStringLiteral("0002")));

    writeStartupSettings(int(YACReader::FolderPanelMode::AllItems), QString(""));

    const DeleteConfirmationGuard preferences;

    LibraryWindow window;
    window.show();

    QTRY_VERIFY_WITH_TIMEOUT(title(window).startsWith(QStringLiteral("All libraries - page")), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(contentRows(window) > 0, 30000);

    const auto comicRow = rowOfKindInThePage(window, secondLibraryPath, subFolderId, QStringLiteral("Comic"));
    const auto expectedRow = rowOfKindInThePage(window, secondLibraryPath, subFolderId, QStringLiteral("PlaceholderInFolder"));
    const auto otherComicRow = rowOfKindInThePage(window, thirdLibraryPath, otherFolderId, QStringLiteral("Comic"));
    QVERIFY2(comicRow >= 0, "the all-libraries page does not list the comic of the second library");
    QVERIFY2(expectedRow >= 0, "the all-libraries page does not list the expected issue of the second library");
    QVERIFY2(otherComicRow >= 0, "the all-libraries page does not list the comic of the third library");
    QVERIFY2(expectedRow < comicRow, "the expected issue has to come before the comic for this test");

    auto *view = window.contentViewsManager->visibleComicsView();
    QVERIFY(view != nullptr);
    QVERIFY(selectUnifiedRow(window, comicRow));
    view->selectionModel()->select(window.unifiedComicsModel->index(expectedRow, 0),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    view->selectionModel()->select(window.unifiedComicsModel->index(otherComicRow, 0),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    QVERIFY(view->selectionModel()->isSelected(window.unifiedComicsModel->index(comicRow, 0)));
    QVERIFY(view->selectionModel()->isSelected(window.unifiedComicsModel->index(expectedRow, 0)));
    QVERIFY(view->selectionModel()->isSelected(window.unifiedComicsModel->index(otherComicRow, 0)));
    // `Delete` is also a key of the text inputs: the focus has to be on the view, as it is when
    // the user presses it with a selection.
    view->setFocus();

    // The page offers the deletion, and keeps renaming and organizing off: those move the files
    // of one folder, and the page mixes libraries.
    QVERIFY(window.actions.deleteComicsAction->isEnabled());
    QVERIFY(!window.actions.renameComicsFilesAction->isEnabled());
    QVERIFY(!window.actions.organizeComicsFilesAction->isEnabled());

    const int pageRows = contentRows(window);
    const int firstLibraryComics = comicCountInLibrary(libraryPath);
    const int firstLibraryTrash = trashComicCountInLibrary(libraryPath);
    QCOMPARE(comicCountInLibrary(secondLibraryPath), 1);
    QCOMPARE(trashComicCountInLibrary(secondLibraryPath), 0);
    QCOMPARE(comicCountInLibrary(thirdLibraryPath), 1);
    QCOMPARE(trashComicCountInLibrary(thirdLibraryPath), 0);

    QSignalSpy finished(window.findChild<ComicManagementCoordinator *>(), &ComicManagementCoordinator::comicDeletionFinished);
    window.actions.deleteComicsAction->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 60000);

    // the two rows of the second library and the row of the third one left the page, which is
    // still the all-items page of every library
    QTRY_COMPARE_WITH_TIMEOUT(contentRows(window), pageRows - 3, 60000);
    QVERIFY(window.unifiedMode);
    QVERIFY(window.unifiedComicsModel->isUnifiedPage());
    QVERIFY(title(window).startsWith(QStringLiteral("All libraries - page")));

    // Each file went to the trash of its own library, and the expected issue left the folder
    // that asked for it: one remover, two libraries.
    QTRY_COMPARE_WITH_TIMEOUT(comicCountInLibrary(secondLibraryPath), 0, 30000);
    QTRY_COMPARE_WITH_TIMEOUT(trashComicCountInLibrary(secondLibraryPath), 1, 30000);
    QTRY_COMPARE_WITH_TIMEOUT(placeholderCountInFolder(secondLibraryPath, subFolderId), 0, 30000);
    QTRY_COMPARE_WITH_TIMEOUT(comicCountInLibrary(thirdLibraryPath), 0, 30000);
    QTRY_COMPARE_WITH_TIMEOUT(trashComicCountInLibrary(thirdLibraryPath), 1, 30000);
    // The library on screen was not touched.
    QCOMPARE(comicCountInLibrary(libraryPath), firstLibraryComics);
    QCOMPARE(trashComicCountInLibrary(libraryPath), firstLibraryTrash);
}

// The Options General page carries the shared update group: it starts from the
// common ini, Save writes AUTO_CHECK_UPDATES without losing the other keys, and
// a later opening reads the saved value instead of a blind write.
void LibraryWindowTest::theOptionsDialogSavesTheAutomaticUpdateCheckbox()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const QString commonIni = YACReader::getCommonSettingsFilePath();
    QVERIFY2(commonIni.contains("qttest"), "the common settings are not isolated");
    const auto clearUpdateKeys = [&commonIni] {
        QSettings common(commonIni, QSettings::IniFormat);
        common.remove(QStringLiteral("AUTO_CHECK_UPDATES"));
        common.remove(QStringLiteral("LAST_UPDATE_CHECK"));
        common.remove(QStringLiteral("SKIPPED_UPDATE_VERSION"));
        common.sync();
    };
    clearUpdateKeys();
    const auto cleanUpdateKeys = qScopeGuard(clearUpdateKeys);

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_COMPARE_WITH_TIMEOUT(title(window), QStringLiteral("test"), 30000);

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog != nullptr && window.optionsDialog->isVisible(), 15000);

    auto *autoCheck = window.optionsDialog->findChild<QCheckBox *>(QStringLiteral("autoUpdateCheckBox"));
    auto *checkNow = window.optionsDialog->findChild<QPushButton *>(QStringLiteral("checkForUpdatesButton"));
    QVERIFY(autoCheck != nullptr);
    QVERIFY(checkNow != nullptr);
    QVERIFY(autoCheck->isChecked());

    autoCheck->setChecked(false);
    {
        QSettings beforeSave(commonIni, QSettings::IniFormat);
        QVERIFY(!beforeSave.contains(QStringLiteral("AUTO_CHECK_UPDATES")));
    }

    window.optionsDialog->saveOptions();
    {
        QSettings saved(commonIni, QSettings::IniFormat);
        QVERIFY(saved.contains(QStringLiteral("AUTO_CHECK_UPDATES")));
        QCOMPARE(saved.value(QStringLiteral("AUTO_CHECK_UPDATES")).toBool(), false);
    }

    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->isVisible(), 5000);
    QVERIFY(!autoCheck->isChecked());

    // An edit closed without Save leaves the common ini untouched; the next show
    // reads the saved value again.
    autoCheck->setChecked(true);
    window.optionsDialog->close();
    QTRY_VERIFY_WITH_TIMEOUT(!window.optionsDialog->isVisible(), 5000);
    {
        QSettings unsaved(commonIni, QSettings::IniFormat);
        QCOMPARE(unsaved.value(QStringLiteral("AUTO_CHECK_UPDATES")).toBool(), false);
    }
    window.actions.optionsAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.optionsDialog->isVisible(), 5000);
    QVERIFY(!autoCheck->isChecked());
}

void LibraryWindowTest::locateRequestSelectsTheComicInItsFolder()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();

    const auto comicId = comicIdByFileName(libraryPath, QStringLiteral("second.cbz"), QStringLiteral("01"));
    QVERIFY(comicId != 0);
    const auto folderId = folderIdInLibrary(libraryPath, QStringLiteral("/01"));
    QVERIFY(folderId != 0);

    QString error;
    QVERIFY2(window.locateComicInLibrary(libraryPath, comicId, &error), qPrintable(error));

    // The folder of the comic is the page on screen, the comic is its current row, and the
    // grid knows which row the frame belongs to.
    const auto index = window.comicsModel->getIndexFromId(comicId);
    QVERIFY(index.isValid());
    QTRY_COMPARE_WITH_TIMEOUT(QDir::cleanPath(window.foldersModel->getDatabase()),
                              QDir::cleanPath(LibraryPaths::libraryDataPath(libraryPath)), 30000);
    QTRY_COMPARE(window.foldersView->currentIndex().data(FolderModel::IdRole).toULongLong(), folderId);
    QTRY_COMPARE(window.contentViewsManager->visibleComicsView()->currentIndex().row(), index.row());
    QTRY_COMPARE(window.contentViewsManager->gridView()->property("locateSourceRow").toInt(), index.row());
}

void LibraryWindowTest::locateRequestOpensItsLibrary()
{
    if (!qmlViewsWork())
        QSKIP("the QML views cannot be created with the current Qt platform");

    const auto otherLibraryPath = addLibraryToTheList(root->path(), QStringLiteral("locate"), QStringLiteral("sub/other.cbz"));
    QVERIFY(!otherLibraryPath.isEmpty());
    const auto removeTheLibrary = qScopeGuard([] { removeLibraryFromTheList(QStringLiteral("locate")); });

    // The window starts on the fixture library; the request names the other one.
    writeStartupSettings(int(YACReader::FolderPanelMode::PathTree), libraryPath);

    LibraryWindow window;
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(QDir::cleanPath(window.foldersModel->getDatabase()) ==
                                     QDir::cleanPath(LibraryPaths::libraryDataPath(libraryPath)),
                             30000);

    const auto comicId = comicIdByFileName(otherLibraryPath, QStringLiteral("other.cbz"));
    QVERIFY(comicId != 0);

    QString error;
    QVERIFY2(window.locateComicInLibrary(otherLibraryPath, comicId, &error), qPrintable(error));

    QTRY_COMPARE_WITH_TIMEOUT(QDir::cleanPath(window.foldersModel->getDatabase()),
                              QDir::cleanPath(LibraryPaths::libraryDataPath(otherLibraryPath)), 30000);
    const auto index = window.comicsModel->getIndexFromId(comicId);
    QVERIFY(index.isValid());
    QTRY_COMPARE(window.contentViewsManager->visibleComicsView()->currentIndex().row(), index.row());
}

int main(int argc, char *argv[])
{ // Before QApplication: every path below is resolved from the test location.
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);
    app.setApplicationName("YACReaderLibrary" YACREADER_APP_NAME_SUFFIX);
    app.setOrganizationName("YACReader");

    LibraryWindowTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "main.moc"

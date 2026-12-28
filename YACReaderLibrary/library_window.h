#ifndef __LIBRARYWINDOW_H
#define __LIBRARYWINDOW_H

#include "comic_db.h"
#include "comic_model.h"
#include "folder.h"
#include "folder_management_coordinator.h"
#include "grid_content_model.h"
#include "libraries_update_coordinator.h"
#include "library_management_coordinator.h"
#include "library_window_actions.h"
#include "themable.h"
#include "unified_directory_model.h"
#include "unified_library_sources.h"
#include "unified_panel_plan.h"
#include "yacreader_global.h"
#include "yacreader_global_gui.h"
#include "yacreader_libraries.h"
#include "yacreader_navigation_controller.h"

#include <QMainWindow>
#include <QModelIndex>
#include <QPair>
#include <QPersistentModelIndex>
#include <QSet>

#include <memory>
#include <optional>

namespace SearchHistory {
class Store;
class Popup;
}

class QTreeView;
class QDirModel;
class QAction;
class QAbstractItemDelegate;
class QMenu;
class QToolBar;
class QComboBox;
class QThread;
class QStackedWidget;
class CreateLibraryDialog;
class ExportLibraryDialog;
class ImportLibraryDialog;
class ExportComicsInfoDialog;
class ImportComicsInfoDialog;
class AddLibraryDialog;
class HelpAboutDialog;
class RenameLibraryDialog;
class PropertiesDialog;
class QPushButton;
class QLineEdit;
class ComicModel;
class YACReaderLocalServer;
class QSortFilterProxyModel;

namespace UnifiedLibrary {
class DirectoryModel;
}

namespace UnifiedLibrary {
class Session;
class UnifiedComicModel;
struct PanelPlan;
}
class QSplitter;
class FolderModel;
class FolderModelProxy;
class QItemSelectionModel;
class QString;
class QLabel;
class NoLibrariesWidget;
class OptionsDialog;
class ServerConfigDialog;
class QCloseEvent;
class ImportWidget;
class QSettings;
class QShowEvent;
class YACReaderTableView;
class YACReaderSideBar;
class YACReaderLibraryListWidget;
class YACReaderFoldersView;
class HeaderModel;
class LibraryHeader;
class WindowFrame;
class ComicVineDialog;
class ComicsView;
class ClassicComicsView;
class GridComicsView;
class ComicsViewTransition;
class NoSearchResultsWidget;
class EditShortcutsDialog;
class ReadingListModel;
class ReadingListModelProxy;
class YACReaderReadingListsView;
class YACReaderHistoryController;
class EmptyLabelWidget;
class EmptySpecialListWidget;
class EmptyReadingListWidget;
class RecentVisibilityCoordinator;
class OrganizeFilesCoordinator;
class QToolButton;
class ComicManagementCoordinator;
class ReadingListManagementCoordinator;
class FolderManagementCoordinator;
class LibraryDatabaseMaintenanceCoordinator;
class LibraryRepairCoordinator;
class LibraryManagementCoordinator;
class LibraryWindowMenus;
class LibrarySearchCoordinator;

namespace YACReader {
class TrayIconController;
}

#include "comic_db.h"

using namespace YACReader;

class LibraryWindow : public QMainWindow, protected Themable
{
    friend class YACReaderNavigationController;

    Q_OBJECT
public:
    YACReaderSideBar *sideBar;
    QWidget *sidebarColumn;
    QSplitter *mainSplitter;

    CreateLibraryDialog *createLibraryDialog;
    ExportLibraryDialog *exportLibraryDialog;
    ImportLibraryDialog *importLibraryDialog;
    ExportComicsInfoDialog *exportComicsInfoDialog;
    ImportComicsInfoDialog *importComicsInfoDialog;
    AddLibraryDialog *addLibraryDialog;
    HelpAboutDialog *had;
    RenameLibraryDialog *renameLibraryDialog;
    PropertiesDialog *propertiesDialog;
    ComicVineDialog *comicVineDialog;
    EditShortcutsDialog *editShortcutsDialog;
    bool fullscreen;
    bool importedCovers; // if true, the library is read only (not updates,open comic or properties)
    bool fromMaximized;
    QByteArray geometryBeforeFullScreen;

    QSize slideSizeW;
    QSize slideSizeF;
    YACReaderNavigationController *navigationController;
    YACReaderContentViewsManager *contentViewsManager;
    LibraryWindowMenus *menus;

    YACReaderFoldersView *foldersView;
    YACReaderReadingListsView *listsView;
    YACReaderLibraryListWidget *selectedLibrary;
    FolderModel *foldersModel;
    FolderModelProxy *foldersModelProxy;
    ComicModel *comicsModel;
    ReadingListModel *listsModel;
    ReadingListModelProxy *listsModelProxy;

    // unified-library: every configured library as one paginated list
    UnifiedLibrary::Session *unifiedSession = nullptr;
    UnifiedLibrary::UnifiedComicModel *unifiedComicsModel = nullptr;
    bool unifiedMode = false;
    bool unifiedEntryAdded = false;
    bool trashEntryAdded = false;
    // the window comes back to the Trash entry once the library models are loaded
    bool pendingTrashAtStartup = false;
    // the list on screen reads the comics waiting in `trash`, not the comics of the libraries
    bool trashScope = false;
    bool unifiedSearchActive = false;
    QString unifiedSearchText;
    QString unifiedReturnLibrary;
    // unified-library: the type the page is read with, empty meaning "the type of every
    // comic". It only lives in this window: no library is written with it.
    std::optional<YACReader::FileType> unifiedTypeOverride;
    // unified-library: the local server asks the window for the siblings of the page or of
    // the last search, because only the window holds the order of every library
    YACReaderLocalServer *localServer = nullptr;
    QList<UnifiedLibrary::ComicRow> unifiedSearchRows;
    // unified-library: libraries the last build could not read, named in the title tooltip
    QStringList unifiedFailedLibraries;
    std::optional<QPair<QString, qulonglong>> pendingUnifiedFolder;
    // locate-in-library: a comic to reveal once the pending folder load lands. Kept with
    // its library so a load of another library cannot reveal a row that is not there.
    struct PendingLocate {
        QString libraryPath;
        qulonglong comicId = 0;
    };
    std::optional<PendingLocate> pendingLocateComic;
    // The toolbar title for the folder a pending load is opening: a folder row of another
    // library names the library, which the folder tree of that library cannot say.
    QString pendingPanelTitle;
    void installUnifiedSiblingsProvider();
    void clearUnifiedSiblingsProvider();
    // unified-library: the type override travels to the reader with the comic information
    void installUnifiedTypeProvider();
    void clearUnifiedTypeProvider();
    // unified-library: the reader asks for a random comic of the order on screen
    void installUnifiedRandomProvider();
    void clearUnifiedRandomProvider();
    // history: the reader asks for a page of the reading history, which only the window can read
    void installHistoryProvider();
    // page-edit: the reader wrote a new file and asks for its folder to be scanned
    void installRegisterComicProvider();
    // locate-in-library: the reader asks the window to show a comic in its folder
    void installLocateComicProvider();
    // unified-library: the name of a library from the data path a load reports
    QString libraryNameForDataPath(const QString &libraryDataPath) const;
    // unified-library: leave the list and show a folder of its library
    void showInLibrary(const QString &libraryPath, qulonglong folderId);
    // locate-in-library: the reader asks for the folder of a comic, with the comic selected
    // and its cover marked. False when the library or the comic cannot be found; `error`
    // says why.
    bool locateComicInLibrary(const QString &libraryPath, qulonglong comicId, QString *error = nullptr);
    // The body shared by showInLibrary() and locateComicInLibrary(): leave any list or page,
    // load the library when it is not the loaded one, show the folder and reveal the comic.
    void showFolderInLibrary(const QString &libraryPath, qulonglong folderId, std::optional<qulonglong> comicId);
    // Selects the comic of the loaded folder and starts the highlight of the visible view.
    void revealComicInCurrentFolder(qulonglong comicId);
    void raiseWindow();
    void selectFolder(qulonglong folderId);
    void openFolderFromUnifiedTree();
    void enterUnifiedMode();
    // opens the dialog that manages the comics waiting in `trash`
    void showTrashDialog();
    void teardownUnifiedList();
    void showUnifiedPage();
    void updateUnifiedPageTitle();
    // unified-library: the page size the paged lists use, clamped to what the setting allows.
    // The all-libraries list and the reading history share it.
    int pagedListPageSize() const;
    // unified-library: the first load brings the window to the scope it was left on: every
    // library, which is the pinned entry of the sidebar
    bool pendingEveryLibraryAtStartup = false;

    // folder panel (fork-only): the library panel chooses the scope - every library, or one
    // - and the folder panel chooses the view. The view is remembered; the scope is the
    // sidebar selection.
    YACReader::FolderPanelMode panelMode = YACReader::FolderPanelMode::PathTree;
    // a library is loaded into the folder tree and the reading lists
    bool libraryModelsLoaded = false;
    YACReader::FolderPanelMode folderPanelMode() const;
    void setFolderPanelMode(YACReader::FolderPanelMode mode);
    // attaches the model the view needs and selects the row that was on screen
    void applyFolderPanelModel();
    // what the panel shows and what attaching it has to do, decided without the window
    UnifiedLibrary::PanelPlan folderPanelPlan() const;
    // the view as the panel plan takes it: the mode, the scope and the history page
    UnifiedLibrary::PanelInput folderPanelInput() const;
    // what the content area has at the root of the view: library cards, folder cards, or the
    // folder/list page the view already shows
    UnifiedLibrary::ContentPage folderPanelPage() const;
    // The directory page: the folders the panel lists, as cards in the grid. It is built from
    // the rows the panel already read, so it never goes back to the databases.
    QList<GridListCard> directoryCards() const;
    void showDirectoryPage();
    // What the content area shows. The folder panel mode, the trash scope and the reading
    // history are inputs; this is the one answer they produce. Every switch sets it before it
    // shows the content, so the panel and the content can be compared instead of guessed.
    enum class ContentKind {
        None,
        Folder,
        FolderPage,
        AllItems,
        Trash,
        History
    };
    // Whether the content area shows what the folder panel names. The two directory views show
    // a folder or a page of folders; the all-items view shows the list of the comics, never the
    // trash.
    bool contentMatchesPanelMode() const;
    ContentKind contentKind = ContentKind::None;
    // The file the application logs to, which is what a bug report needs.
    QString logFilePath() const;
    // One line per switch of the view, at trace level: the state that a wrong page is made of.
    void traceViewState(const char *where) const;
    // a folder card was opened: the same entry point as a row of the panel
    void openDirectoryCard(const QString &libraryPath, qulonglong folderId);
    // a row the panel already resolved: the panel follows it without opening it twice
    void selectDirectorySourceRow(const QModelIndex &sourceIndex);
    // A folder was opened from the content area (a folder card of the old page): the panel on
    // screen moves to that folder, whichever library it belongs to. The row is found by the
    // path of the loaded library, because a folder id is only unique inside one library.
    void selectDirectoryFolderRow(qulonglong folderId);
    // The grid is the directory page, not a folder. The folder actions ask for a current
    // folder, and the page has none; a load that lands while it is on rebuilds it.
    bool directoryPageActive = false;
    // what the page on screen was built from: an unchanged page is not rebuilt when Home is
    // pressed again, because a grid reset is the whole cost of building it
    UnifiedLibrary::ContentPage directoryPageKind = UnifiedLibrary::ContentPage::None;
    int directoryPageRevision = -1;
    // A view change asked for a page while the library it names was still loading: the load
    // shows it once the panel has the rows.
    bool pendingDirectoryPage = false;
    // reads the folders of the libraries again, so the panel follows a library that changed
    void reloadDirectoryRows();
    // the single entry point of the panel whatever the view, so nothing else connects to the
    // view: a programmatic selection sets `suppressFolderPanelSelection` and is ignored
    void folderPanelSelectionChanged(const QModelIndex &proxyIndex);
    // a programmatic selection change must not be taken for the user choosing a row
    bool suppressFolderPanelSelection = false;
    void openDirectoryRow(const QModelIndex &proxyIndex);
    void selectDirectoryRow(const QString &libraryName, qulonglong folderId);
    // The all-libraries views list the folders of every library as one tree, so the view
    // holds the directories model instead of the tree of the loaded library.
    bool panelListsDirectories() const;
    // the panel lists folders, not the comics of the all-items list
    bool isFolderPanelView() const { return panelMode != YACReader::FolderPanelMode::AllItems; }
    // Every library or one of them: the scope of the panel, which the sidebar sets. The path
    // is the identity: indices move when a library is added or removed, a path does not.
    std::optional<quint32> libraryScope;
    QString libraryScopePath;
    UnifiedLibrary::Content libraryContent() const { return trashScope ? UnifiedLibrary::Content::Trash : UnifiedLibrary::Content::Comics; }
    // Switches the unified list between the comics of the libraries and their deleted items.
    void setTrashScope(bool deleted);
    // Narrows the Trash page to the directory its comics will be restored into. An empty
    // directory is the whole library (or every library when the scope says so).
    void setTrashDirectory(const QString &directory);
    // Drops both narrowings (the library and the restore directory): All items has no row
    // that would show them, so it is the whole Trash.
    void clearTrashNarrowing();
    // Selects the row of the panel the scope and the trash directory name, without reading
    // the directories again.
    void selectTrashPanelRow();
    // The directory the Trash page is narrowed to, reachable from the panel's virtual
    // directory rows. Empty outside the Trash and for a whole library.
    QString trashDirectory;
    void setLibraryScope(std::optional<quint32> scope);
    // re-resolves the index of the scope after the list of libraries changed
    void refreshLibraryScope();
    // the index of a library in UnifiedLibrary::libraryRefs(), which is the order the panel
    // and the unified list use
    std::optional<quint32> libraryIndexForName(const QString &name) const;
    std::optional<quint32> libraryIndexForPath(const QString &path) const;
    // the name of the library the panel is scoped to, empty for every library
    QString scopeLibraryName() const;
    // the library the folder panel is browsing, which is the loaded one in the folder views
    QString panelLibrary;
    qulonglong panelFolderId = 0;
    // All directories and the all-libraries path tree show every library as an expandable
    // folder: the libraries the user closed stay closed when the list is built again.
    void applyDirectoryExpansion();
    void directoryRowExpanded(const QModelIndex &proxyIndex);
    void directoryRowCollapsed(const QModelIndex &proxyIndex);
    bool applyingDirectoryExpansion = false;
    QSet<QString> collapsedLibraryRows;
    // The folder of the loaded library behind a row of the panel, in any view. Empty when
    // the row belongs to another library (or is not a folder), which is what the folder
    // actions have to refuse.
    QModelIndex folderIndexFromPanelIndex(const QModelIndex &viewIndex) const;
    // The folder an external drop on the panel goes to, as a row of the folder proxy the
    // import maps through. Invalid for a row of another library, or for a row that is no
    // folder of the loaded one.
    QModelIndex panelDropTarget(const QModelIndex &panelIndex) const;
    // The folder a row of the panel names, with the library that holds it, for the pages whose
    // panel lists folders of libraries that are not loaded. Empty for a row that names a page
    // instead of a folder: the all-items entry and the trash.
    std::optional<FolderTarget> folderTargetFromPanelIndex(const QModelIndex &viewIndex) const;
    // The type stored for one folder of one library, read from the loaded tree when it holds
    // that library and from a short-lived connection otherwise. Empty when it cannot be read.
    std::optional<YACReader::FileType> folderTypeAt(qulonglong folderId, const QString &libraryPath) const;
    UnifiedLibrary::DirectoryModel *directoriesModel = nullptr;
    QSortFilterProxyModel *directoriesProxy = nullptr;
    void createDirectoriesModel();
    // The rows of each library the panel read, with the token of the library they came
    // from: a library that was not written is not read again when the scope or the view
    // changes. The key is the library and the kind of list (tree or flat).
    struct CachedDirectoryRows {
        QString stamp;
        QList<UnifiedLibrary::DirectoryRow> rows;
    };
    QHash<QString, CachedDirectoryRows> directoryCache;
    QString directoryCacheKey(const UnifiedLibrary::LibraryRef &library, quint32 libraryIndex, bool flat, bool includeLibraryRoot) const;
    // forgets the libraries that are no longer configured
    void dropMissingDirectoryCache();
    // the name of the library whose models are loaded. The all-libraries views open the
    // folders of any library without moving the sidebar, so the sidebar is not the answer
    // there.
    QString loadedLibraryName() const;
    // leaving the unified list goes back to a folder of the scope library, or of the library
    // the last folder was in
    void showFolderAfterUnifiedList();
    void applyUnifiedSearch(const QString &text);
    void updatePager();
    // unified-library: the page number typed in the toolbar
    void commitGotoPage();
    // the library of the selected row while the unified list is showing
    QString currentRowLibraryPath() const;
    // The library whose hidden OCR capture folder the Options dialog names:
    // the selected row while the unified list is showing, otherwise the
    // library currently loaded into the window.
    QString currentOcrLibraryRoot() const;
    qulonglong currentLibraryId();
    // the configured name of a library root, for an update asked from a row
    QString libraryNameForPath(const QString &libraryPath) const;
    // unified-library: the content is every library at once, so there is no current library
    bool allLibrariesScope() const;
    // the "Update library" entry says what it is about to update
    void updateLibraryActionText();

    // history: the page of the reading history on screen. It shares the pager of the toolbar
    // with the unified list, because both are lists of a fixed number of rows.
    struct HistoryPage {
        bool active = false;
        // the rows come from the unified model: every library at once, or one of them
        bool unified = false;
        // one library at a time, from the library whose folders are loaded
        bool merged = false;
        // the library of a unified page, nothing when every library is merged
        std::optional<quint32> libraryFilter;
        // the library of a single-library page, empty when unified
        QString databasePath;
        int page = 0;
        int pageCount = 0;
        int totalRows = 0;
    } historyPage;
    int historyMaxPages() const;
    // the database of the library whose history the window shows
    QString historyScopeLibraryPath() const;
    // loads `page` of the history and leaves it on screen
    void showHistoryPage(int page);
    // history: Ctrl+H again, back to the source that was on screen before the history
    void leaveHistory();
    // history: the folder or the reading list to show when the history closes. It is taken
    // when the page opens, because the views keep pointing at that source while the history
    // is on screen and nothing else in the window has to remember it.
    struct HistoryReturn {
        bool valid = false;
        // opened from the History row of the reading lists: there is no other source to go
        // back to, so closing the page shows the library root
        bool fromHistoryRow = false;
        // the history was opened over a directory page: closing it puts the cards back
        // instead of showing the folder that was last opened
        bool directoryPage = false;
        qulonglong folderId = 0;
        QPersistentModelIndex listIndex;
    } historyReturn;
    void setPagerVisible(bool visible);

    YACReaderLibraries libraries;
    LibrariesUpdateCoordinator *librariesUpdateCoordinator;
    LibraryManagementCoordinator *libraryManagementCoordinator;

    QStackedWidget *mainWidget;
    NoLibrariesWidget *noLibrariesWidget;
    ImportWidget *importWidget;

    LibraryWindowActions actions;

    HeaderModel *headerModel;
    LibraryHeader *libraryHeader;
    WindowFrame *windowFrame = nullptr;
    // The header's Help button opens this menu (About, the log file), not a single dialog.
    QMenu *helpMenu = nullptr;
    QToolBar *treeActions;
    QToolBar *comicsToolBar;
    QToolBar *editInfoToolBar;
    QLineEdit *gotoPageEdit = nullptr;
    QToolButton *organizeToolButton = nullptr;
    QToolButton *setTypeToolButton = nullptr;
    QList<QAction *> comicToolbarEntries;
    QAction *comicToolbarEndAnchor = nullptr;

    OptionsDialog *optionsDialog;
    ServerConfigDialog *serverConfigDialog;

    void createSettings();
    void setupUI();
    void createToolBars();
    void createConnections();
    void doLayout();
    void doDialogs();
    void setUpShortcutsManagement();
    void doModels();
    void setupCoordinators();
    bool hasLoadedLibraryModels() const;
    QMenu *createSearchMenu();
    // search history (fork-only): the dropdown is a popup when the feature is on and the old
    // menu when it is off, so it is rebuilt whenever the option changes
    void rebuildSearchDropdown();
    void recordSearchQuery();
    void showSearchSyntaxDialog();
    void applySearchQuery(const QString &query);
    void setSearchInputEnabled(bool enabled);
    void clearSearchInput(bool notify);
    void focusSearchInput();

    // search history (fork-only): the store holds the entries, the popup only shows them
    std::unique_ptr<SearchHistory::Store> searchHistoryStore;
    SearchHistory::Popup *searchHistoryPopup = nullptr;
    QMenu *searchMenu = nullptr;
    bool suppressSearchHistoryRecording = false;

    QString currentPath();

    // settings
    QSettings *settings;

    // navigation backward and forward
    YACReaderHistoryController *historyController;

    // QTBUG-41883
    QSize _size;
    QPoint _pos;

protected:
    virtual void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void applyTheme(const Theme &theme) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;

public:
    LibraryWindow();
    ~LibraryWindow() override;
    QString searchText() const;
    // The explanation of the three folder panel modes, which the "About" entry of the panel
    // shows. It is also the place that explains the difference between the panel modes and the
    // comics views, so it is kept out of the dialog to be testable.
    static QString folderModesHelpText();

public slots:
    void checkEmptyFolder();
    void loadLibraries();
    void reloadCurrentLibrary();
    void setRootIndex();
    // history: the special list of the navigation controller shows the history of the library
    // on screen, a page at a time
    void enterHistory();
    // history: Ctrl+H (and the toolbar action) open the history, and close it on the second
    // press, which puts the source that was on screen before it back
    void toggleHistory();
    // any other content leaves the history and gives the pager back
    void resetHistoryPager();
    // unified-library: enter or leave the mode that browses every library as one list
    void setUnifiedMode(bool enabled);
    // unified-library: the reader asks this server for the siblings of a comic
    void setLocalServer(YACReaderLocalServer *server);
    // unified-library: the type of the page, only for this session; leaving the page (or
    // the window) drops it and every library keeps its own settings
    void setUnifiedType(YACReader::FileType type);
    // unified-library: the one explicit way to write the type of the page to every library
    void applyUnifiedTypeToAllLibraries();
    void toggleFullScreen();
    void toNormal();
    void toFullScreen();
    void reloadOptions();
    // unified-library: the options dialog asks for a restart after changing the language
    void restartApplication();
    void showExportComicsInfo();
    void showImportComicsInfo();
    void showNoLibrariesWidget();
    void showRootWidget();
    void showImportingWidget();
    QModelIndexList getSelectedComics();
    void updateViewsOnLibraryContentChanged(const QUuid &libraryId);
    // The reader deletes a comic through the local server; the library has to forget it too.
    void updateViewsOnComicRemoved(quint64 libraryId, quint64 comicId);
    void updateViewsOnComicUpdateWithId(quint64 libraryId, quint64 comicId);
    void updateViewsOnComicUpdate(quint64 libraryId, const ComicDB &comic);
    void loadCoversFromCurrentModel();
    void reloadCurrentFolderComicsContent();
    void reloadAfterCopyMove(const QModelIndex &mi);
    QModelIndex getCurrentFolderIndex();
    // The folder the current page asks to update: the folder of the row the update was asked
    // from on a unified page, the folder (or library root) on screen otherwise.
    std::optional<LibraryManagementCoordinator::FolderUpdateTarget> currentFolderUpdateTarget();
    void enableNeededActions();
    // The read-only answer can change while the window is open (a drive or share
    // comes back, a folder is moved back): ask the disk again instead of keeping
    // the answer of the load that saw it empty (U9).
    void recheckLibraryReadOnly();
    void setComicActionsDisabled(bool disabled);
    void setComicToolbarEntriesVisible(bool visible);
    void setToolbarTitle(const QModelIndex &modelIndex);
    void setCurrentLibraryAs(FileType fileType);
    // A library of the sidebar, which need not be the one whose folders are loaded: write
    // the type to that library's own database without changing what the window is showing.
    void setLibraryAs(const QString &libraryName, FileType fileType);

    void prepareToCloseApp();
    void closeApp();

    void afterLaunchTasks();

    bool eventFilter(QObject *object, QEvent *event) override;

private:
    bool startsHiddenInTray() const;

    // the storage section of the About dialog: per-library database and cover estimate
    QString libraryStorageInfo() const;

    void applyLoadedLibrary(const QString &libraryDataPath, bool readOnly);
    // Applies (or lifts) the read-only restrictions of the loaded library.
    void applyLibraryReadOnly(bool readOnly);
    void showLibraryManagementOnly();
    void addLibraryToSelector(const QString &libraryName, const QString &libraryPath);
    void handleLibraryRemoved(const QString &libraryName, bool librariesEmpty);

    TrayIconController *trayIconController;

    LibrarySearchCoordinator *librarySearchCoordinator;
    RecentVisibilityCoordinator *recentVisibilityCoordinator;
    OrganizeFilesCoordinator *organizeFilesCoordinator;
    ComicManagementCoordinator *comicManagementCoordinator;
    ReadingListManagementCoordinator *readingListManagementCoordinator;
    FolderManagementCoordinator *folderManagementCoordinator;
    LibraryDatabaseMaintenanceCoordinator *libraryDatabaseMaintenanceCoordinator;
    LibraryRepairCoordinator *libraryRepairCoordinator;
    bool pendingAfterLaunchTasks;
};

#endif

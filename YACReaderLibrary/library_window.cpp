#include "library_window.h"

#include "QsLog.h"
#include "add_library_dialog.h"
#include "comic_db.h"
#include "comic_management_coordinator.h"
#include "comic_model.h"
#include "comic_vine_dialog.h"
#include "comics_view.h"
#include "create_library_dialog.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "edit_shortcuts_dialog.h"
#include "export_comics_info_dialog.h"
#include "export_library_dialog.h"
#include "feature_flags.h"
#include "folder_item.h"
#include "folder_management_coordinator.h"
#include "folder_model.h"
#include "grid_comics_view.h"
#include "help_about_dialog.h"
#include "import_comics_info_dialog.h"
#include "import_library_dialog.h"
#include "import_widget.h"
#include "library_database_maintenance_coordinator.h"
#include "library_header/header_model.h"
#include "library_header/library_header.h"
#include "library_header/window_frame.h"
#include "library_management_coordinator.h"
#include "library_repair_coordinator.h"
#include "library_search_coordinator.h"
#include "library_window_menus.h"
#include "no_libraries_widget.h"
#include "options_dialog.h"
#include "organize_files_coordinator.h"
#include "properties_dialog.h"
#include "reading_list_management_coordinator.h"
#include "reading_list_model.h"
#include "recent_visibility_coordinator.h"
#include "rename_library_dialog.h"
#include "search_filter_items.h"
#include "search_filters_menu.h"
#include "search_history/search_history_popup.h"
#include "search_history/search_history_store.h"
#include "search_query.h"
#include "search_syntax_dialog.h"
#include "server_config_dialog.h"
#include "shortcuts_manager.h"
#include "static.h"
#include "trash_dialog.h"
#include "trayicon_controller.h"
#include "unified_comic_model.h"
#include "unified_directory_model.h"
#include "unified_library_random.h"
#include "unified_library_session.h"
#include "unified_library_timing.h"
#include "unified_panel_plan.h"
#include "update_check_ui.h"
#include "whats_new_controller.h"
#include "yacreader_content_views_manager.h"
#include "yacreader_folders_view.h"
#include "yacreader_global.h"
#include "yacreader_global_gui.h"
#include "yacreader_history_controller.h"
#include "yacreader_http_server.h"
#include "yacreader_library_list_widget.h"
#include "yacreader_local_server.h"
#include "yacreader_reading_lists_view.h"
#include "yacreader_search_line_edit.h"
#include "yacreader_sidebar.h"
#include "yacreader_titled_toolbar.h"
#include "yacreader_tool_bar_stretch.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileIconProvider>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpressionValidator>
#include <QScopedValueRollback>
#include <QSettings>
#include <QShowEvent>
#include <QSplitter>
#include <QSqlError>
#include <QStackedWidget>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QWindow>
#include <QtCore>

#include <algorithm>
#include <utility>
extern YACReaderHttpServer *httpServer;

#include <KDSignalThrottler.h>

using namespace YACReader;

LibraryWindow::LibraryWindow()
    : QMainWindow(), fullscreen(false), pendingAfterLaunchTasks(false)
{
    createSettings();

    setupUI();

    loadLibraries();

    if (libraries.isEmpty()) {
        showNoLibrariesWidget();
    } else {
        showRootWidget();

        // unified-library: the option forces the list with every library; otherwise the window
        // comes back to the mode and the scope it was left on.
        const bool openEveryLibrary = settings->value(UNIFIED_MODE_ON_STARTUP, false).toBool();

        // folder panel: the mode the user left the window in, unless the all-libraries
        // startup asks for All items, which is the same list.
        const int storedMode = settings->value(FOLDER_PANEL_MODE, static_cast<int>(YACReader::FolderPanelMode::PathTree)).toInt();
        if (storedMode >= static_cast<int>(YACReader::FolderPanelMode::PathTree) && storedMode <= static_cast<int>(YACReader::FolderPanelMode::AllItems)) {
            panelMode = static_cast<YACReader::FolderPanelMode>(storedMode);
        }
        if (openEveryLibrary)
            panelMode = YACReader::FolderPanelMode::AllItems;

        // The scope is the sidebar entry the window was left on, by path. A library has to be
        // loaded even when every library is the scope, because the folder tree and the reading
        // lists come from one; the pinned entry is selected once that load lands, which is what
        // applyLoadedLibrary() waits for. That load is synchronous, so the flag has to be read
        // before the sidebar changes the current library below.
        const bool scopeWasSaved = settings->contains(LIBRARY_SCOPE_PATH);
        auto savedScopePath = settings->value(LIBRARY_SCOPE_PATH).toString();
        // The scope is compared against the paths of the configured libraries, which are
        // cleaned paths: a file edited by hand may hold the other separator.
        if (!savedScopePath.isEmpty())
            savedScopePath = QDir::cleanPath(savedScopePath);
        // A window that predates the setting opens the library it always opened, the first one,
        // unless it was left on the all-items page, which is the page of every library.
        pendingEveryLibraryAtStartup = openEveryLibrary || (scopeWasSaved ? savedScopePath.isEmpty() : panelMode == YACReader::FolderPanelMode::AllItems);

        // The Trash entry has no path to restore: it is remembered on its own, and the
        // library models are loaded before the list is entered.
        pendingTrashAtStartup = !openEveryLibrary && settings->value(LIBRARY_SCOPE_TRASH, settings->value(LIBRARY_SCOPE_TRASH_LEGACY, false)).toBool();
        if (pendingTrashAtStartup)
            pendingEveryLibraryAtStartup = true;

        int startupLibraryIndex = selectedLibrary->firstLibraryIndex();
        if (pendingTrashAtStartup) {
            const QSignalBlocker blocker(selectedLibrary);
            selectedLibrary->setCurrentIndex(selectedLibrary->trashIndex()); // below every library
        } else {
            if (!pendingEveryLibraryAtStartup) {
                if (const auto scope = libraryIndexForPath(savedScopePath); scope.has_value()) {
                    const auto index = selectedLibrary->findText(UnifiedLibrary::libraryRefs().at(*scope).name);
                    if (index >= 0)
                        startupLibraryIndex = index;
                }
            }

            selectedLibrary->setCurrentIndex(startupLibraryIndex);
        }
    }

    actions.syncFolderPanelMode(panelMode);

    if (startsHiddenInTray()) {
        pendingAfterLaunchTasks = true;
    } else {
        afterLaunchTasks();
    }
}

void LibraryWindow::afterLaunchTasks()
{
    if (!libraries.isEmpty()) {
        WhatsNewController whatsNewController;
        whatsNewController.showWhatsNewIfNeeded(this);
    }

    // app-update: independent of the library list and deferred with the launch
    // tasks when the window starts hidden in the tray.
    auto *updateCheck = new UpdateCheckController(this);
    updateCheck->scheduleStartupCheck();
}

bool LibraryWindow::startsHiddenInTray() const
{
    return settings->value(START_TO_TRAY, false).toBool() && settings->value(CLOSE_TO_TRAY, false).toBool();
}

void LibraryWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);

    if (pendingAfterLaunchTasks) {
        pendingAfterLaunchTasks = false;
        afterLaunchTasks();
    }
}

bool LibraryWindow::eventFilter(QObject *object, QEvent *event)
{
    if (this->isActiveWindow()) {
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease) {
            auto mouseEvent = static_cast<QMouseEvent *>(event);

            if (mouseEvent->button() == Qt::ForwardButton) {
                if (event->type() == QEvent::MouseButtonRelease)
                    actions.forwardAction->trigger();
                event->accept();
                return true;
            }

            if (mouseEvent->button() == Qt::BackButton) {
                if (event->type() == QEvent::MouseButtonRelease)
                    actions.backAction->trigger();
                event->accept();
                return true;
            }
        }
    }

    if (this->foldersView->hasFocus() && event->type() == QEvent::Shortcut) {
        auto shortcutEvent = static_cast<QShortcutEvent *>(event);
        auto keySequence = shortcutEvent->key();

        if (keySequence.count() > 1) {
            return QMainWindow::eventFilter(object, event);
        }

        auto keyCombination = keySequence[0];

        if (keyCombination.keyboardModifiers() != Qt::NoModifier) {
            return QMainWindow::eventFilter(object, event);
        }

        auto string = keySequence.toString();

        if (string.size() > 1) {
            return QMainWindow::eventFilter(object, event);
        }

        event->ignore();

        foldersView->keyboardSearch(keySequence.toString());
        return true;
    }

    return QMainWindow::eventFilter(object, event);
}

void LibraryWindow::createSettings()
{
    settings = new QSettings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat); // TODO unificar la creación del fichero de config con el servidor
    settings->beginGroup("libraryConfig");

    searchHistoryStore = std::make_unique<SearchHistory::Store>(settings);
}

LibraryWindow::~LibraryWindow()
{
    // ~QWidget destroys the child widgets after this body, and some of them emit while they go:
    // a line edit that loses the focus sends editingFinished(). QObject drops the connections into
    // this object only in ~QObject, which runs after ~QWidget, so such a signal would reach a slot
    // of a LibraryWindow that is already gone (the debug builds assert on the receiver type).
    // Nothing can be delivered while the window is being destroyed, so cut those connections first.
    const auto children = findChildren<QObject *>();
    for (auto *child : children)
        child->disconnect(this);
}

void LibraryWindow::setupUI()
{
    historyController = new YACReaderHistoryController(this);

    actions.createActions(this, settings);
    doModels();

    doDialogs();
    doLayout();
    createToolBars();

    librarySearchCoordinator = new LibrarySearchCoordinator(
            foldersModel,
            foldersModelProxy,
            comicsModel,
            foldersView,
            contentViewsManager,
            [this] { clearSearchInput(false); },
            this);
    navigationController = new YACReaderNavigationController(this, contentViewsManager, librarySearchCoordinator);
    connect(librarySearchCoordinator, &LibrarySearchCoordinator::previousNavigationStateRequested, navigationController, &YACReaderNavigationController::loadPreviousStatus);
    connect(librarySearchCoordinator, &LibrarySearchCoordinator::comicActionsDisabledChanged, this, &LibraryWindow::setComicActionsDisabled);

    setupCoordinators();

    menus = new LibraryWindowMenus(
            this,
            actions,
            selectedLibrary,
            foldersView,
            contentViewsManager,
            foldersModel,
            foldersModelProxy,
            listsModel,
            folderManagementCoordinator,
            comicManagementCoordinator,
            organizeFilesCoordinator,
            [this] { return getSelectedComics(); },
            [this] { return currentLibraryId(); },
            [this] { return currentPath(); },
            [this]() -> const Theme & { return theme; });
    menus->setupMenus();
    contentViewsManager->setLibraryWindowMenus(menus);
    connect(menus, &LibraryWindowMenus::currentLibraryTypeChangeRequested, this, &LibraryWindow::setCurrentLibraryAs);
    connect(menus, &LibraryWindowMenus::libraryTypeChangeRequested, this, &LibraryWindow::setLibraryAs);
    // unified-library: the type of the page is a session override, and writing it to every
    // library stays an explicit action of its own
    connect(menus, &LibraryWindowMenus::unifiedTypeChangeRequested, this, &LibraryWindow::setUnifiedType);
    connect(menus, &LibraryWindowMenus::applyUnifiedTypeToAllLibrariesRequested, this, &LibraryWindow::applyUnifiedTypeToAllLibraries);
    menus->setUnifiedTypeProvider([this] { return unifiedMode ? unifiedTypeOverride : std::nullopt; });
    menus->setUnifiedModeProvider([this] { return unifiedMode; });
    menus->setLibraryTypeProvider([this](const QString &libraryName) -> std::optional<FileType> {
        if (libraryName.isEmpty())
            return std::nullopt;
        const auto libraryPath = libraries.getPath(libraryName);
        if (libraryPath.isEmpty())
            return std::nullopt;

        const auto databasePath = YACReader::LibraryPaths::libraryDataPath(libraryPath);
        // the loaded model already holds the type of this library, including a write made in
        // this session that another connection may not see yet
        if (hasLoadedLibraryModels() && foldersModel->getDatabase() == databasePath)
            return foldersModel->getRootFolder().type;

        QString connectionName;
        std::optional<FileType> type;
        {
            QSqlDatabase db = DataBaseManagement::loadDatabase(databasePath);
            if (db.isValid() && db.isOpen()) {
                connectionName = db.connectionName();
                if (const auto folder = DBHelper::loadFolder(FolderModel::RootFolderId, db))
                    type = folder->type;
            }
        }
        if (!connectionName.isEmpty())
            QSqlDatabase::removeDatabase(connectionName);
        return type;
    });
    connect(menus, &LibraryWindowMenus::folderUpdateRequested, libraryManagementCoordinator, &LibraryManagementCoordinator::updateFolder);
    connect(menus, &LibraryWindowMenus::folderXmlRescanRequested, libraryManagementCoordinator, &LibraryManagementCoordinator::rescanFolderForXMLInfo);
    // the request comes from a QML delegate of the continue reading model that the navigation replaces
    connect(menus, &LibraryWindowMenus::comicLocationRequested, navigationController, &YACReaderNavigationController::goToComicLocation, Qt::QueuedConnection);

    createConnections();

    setWindowTitle(tr("YACReader Library"));

    setMinimumSize(800, 480);

    // restore
    if (settings->contains(MAIN_WINDOW_GEOMETRY)) {
        restoreGeometry(settings->value(MAIN_WINDOW_GEOMETRY).toByteArray());
        restoreState(settings->value(MAIN_WINDOW_STATE).toByteArray());
#ifndef Q_OS_MACOS
        // The library never starts in full screen; settings saved by 10.x can still have it.
        // macOS has only the native full screen, which the user can always leave.
        if (isFullScreen())
            setWindowState(windowState() & ~Qt::WindowFullScreen);
#endif
        // Guard against the window landing off-screen when a monitor is unplugged
        // between sessions. Qt 6 tries to remap the geometry to the primary screen
        // when the saved screen is gone, but the result can still be off-screen.
        const QRect restored = geometry();
        const auto availableScreens = QApplication::screens();
        const bool onScreen = std::any_of(
                availableScreens.cbegin(), availableScreens.cend(),
                [&restored](QScreen *s) { return s->availableGeometry().intersects(restored); });
        if (!onScreen) {
            const QRect avail = QApplication::primaryScreen()->availableGeometry();
            setGeometry(QRect(avail.center() - QPoint(width() / 2, height() / 2), size()));
        }
    } else if (startsHiddenInTray()) {
        setWindowState(windowState() | Qt::WindowMaximized);
    } else {
        // if(settings->value(USE_OPEN_GL).toBool() == false)
        showMaximized();
    }

    trayIconController = new TrayIconController(settings, this);

    initTheme(this);
}

void LibraryWindow::applyTheme(const Theme &theme)
{
    editInfoToolBar->setStyleSheet(theme.comicsViewToolbar.toolbarQSS);
    // Both menu buttons carry their own icon, because neither has a default action
    // to take one from. See createMenuToolButton().
    if (organizeToolButton != nullptr)
        organizeToolButton->setIcon(theme.comicsViewToolbar.organizeIcon);
    if (setTypeToolButton != nullptr)
        setTypeToolButton->setIcon(theme.comicsViewToolbar.setAsNormalIcon);
    mainSplitter->setStyleSheet(theme.contentSplitter.horizontalSplitterQSS);

    // Update main toolbar and comics view toolbar icons
    actions.updateTheme(theme);
    // The header's Help button is the menu, not the About action it holds: it takes the
    // same icon the action does.
    if (helpMenu != nullptr)
        helpMenu->menuAction()->setIcon(actions.helpAboutAction->icon());

    // the folder panel button takes the icon of the mode that is on
    actions.syncFolderPanelMode(panelMode);

    // The all-items row reads its icon from the theme, and the panel is what puts the row on
    // screen: applying it again is what a theme that changed under the window needs.
    if (panelMode == YACReader::FolderPanelMode::AllItems)
        applyFolderPanelModel();

    windowFrame->applyTheme(theme);
}

bool LibraryWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
    if (windowFrame != nullptr && windowFrame->handleNativeEvent(eventType, message, result))
        return true;
    return QMainWindow::nativeEvent(eventType, message, result);
}

void LibraryWindow::doLayout()
{
    // LAYOUT ELEMENTS------------------------------------------------------------
    mainSplitter = new QSplitter(Qt::Horizontal); // spliter principal
    auto sHorizontal = mainSplitter; // Keep local alias for existing code

    // TOOLBARS-------------------------------------------------------------------
    //---------------------------------------------------------------------------
    editInfoToolBar = new QToolBar();

    // HEADER---------------------------------------------------------------------
    //---------------------------------------------------------------------------
    // The Help button opens a menu: About, and the log the user can send with a bug report.
    // A source build writes no .qm next to the executable, so this is also the fastest way to
    // see that the application is running at all.
    helpMenu = new QMenu(this);
    helpMenu->addAction(actions.helpAboutAction);
    helpMenu->addSeparator();
    auto *openLogAction = helpMenu->addAction(tr("Open log file"));
    connect(openLogAction, &QAction::triggered, this, [this] {
        const auto path = logFilePath();
        QDir().mkpath(QFileInfo(path).absolutePath());
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    auto *copyLogPathAction = helpMenu->addAction(tr("Copy log path"));
    connect(copyLogPathAction, &QAction::triggered, this, [this] { QApplication::clipboard()->setText(logFilePath()); });

    HeaderActions headerActions;
    headerActions.back = actions.backAction;
    headerActions.forward = actions.forwardAction;
    headerActions.settings = actions.optionsAction;
    headerActions.server = actions.serverConfigAction;
    headerActions.help = helpMenu->menuAction();
#ifndef Q_OS_MACOS
    headerActions.fullscreen = actions.toggleFullScreenAction;
#endif
    headerActions.gridView = actions.gridViewAction;
    headerActions.flowView = actions.flowViewAction;
    headerActions.infoView = actions.infoViewAction;
    headerModel = new HeaderModel(headerActions, this);
    libraryHeader = new LibraryHeader(headerModel, this);

    // SIDEBAR--------------------------------------------------------------------
    //---------------------------------------------------------------------------
    sideBar = new YACReaderSideBar;

    foldersView = sideBar->foldersView;
    listsView = sideBar->readingListsView;
    selectedLibrary = sideBar->selectedLibrary;

    YACReaderTitledToolBar *librariesTitle = sideBar->librariesTitle;
    YACReaderTitledToolBar *foldersTitle = sideBar->foldersTitle;
    YACReaderTitledToolBar *readingListsTitle = sideBar->readingListsTitle;

    librariesTitle->addAction(actions.createLibraryAction);
    librariesTitle->addAction(actions.openLibraryAction);
    librariesTitle->addSpacing(3);
    // the help mark fills its box edge to edge: a smaller box keeps it the size of the
    // icons next to it
    librariesTitle->addAction(actions.librariesHelpAction, 10);

    foldersTitle->addAction(actions.folderPanelModeAction);
    foldersTitle->addAction(actions.addFolderAction);
    foldersTitle->addAction(actions.deleteFolderAction);
    foldersTitle->addSepartor();
    foldersTitle->addAction(actions.setRootIndexAction);
    foldersTitle->addAction(actions.expandAllNodesAction);
    foldersTitle->addAction(actions.colapseAllNodesAction);
    foldersTitle->addAction(actions.foldersHelpAction, 10);

    readingListsTitle->addAction(actions.newListMenuAction);
    // readingListsTitle->addSepartor();
    readingListsTitle->addAction(actions.addLabelAction);
    // readingListsTitle->addSepartor();
    readingListsTitle->addAction(actions.renameListAction);
    readingListsTitle->addAction(actions.deleteReadingListAction);
    readingListsTitle->addSpacing(3);
    readingListsTitle->addAction(actions.readingListsHelpAction, 10);

    // FINAL LAYOUT-------------------------------------------------------------

    contentViewsManager = new YACReaderContentViewsManager(settings, this);

    // Both header parts sit in the splitter columns, so they follow the sidebar width.
    auto *leftLayout = new QVBoxLayout;
    leftLayout->addWidget(libraryHeader->sidebarPart());
    leftLayout->addWidget(sideBar);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);

    sidebarColumn = new QWidget();
    sidebarColumn->setLayout(leftLayout);

    sHorizontal->addWidget(sidebarColumn);

    QVBoxLayout *rightLayout = new QVBoxLayout;
    rightLayout->addWidget(libraryHeader->contentPart());
    rightLayout->addWidget(contentViewsManager->containerWidget());

    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);

    QWidget *rightWidget = new QWidget();
    rightWidget->setLayout(rightLayout);

    sHorizontal->addWidget(rightWidget);

    sHorizontal->setStretchFactor(0, 0);
    sHorizontal->setStretchFactor(1, 1);
    mainWidget = new QStackedWidget(this);
    mainWidget->addWidget(sHorizontal);
    setCentralWidget(mainWidget);
    // FINAL LAYOUT-------------------------------------------------------------

    // OTHER----------------------------------------------------------------------
    //---------------------------------------------------------------------------
    noLibrariesWidget = new NoLibrariesWidget();
    mainWidget->addWidget(noLibrariesWidget);

    importWidget = new ImportWidget();
    mainWidget->addWidget(importWidget);

    windowFrame = WindowFrame::create(this, libraryHeader);
}

void LibraryWindow::doDialogs()
{
    createLibraryDialog = new CreateLibraryDialog(this);
    renameLibraryDialog = new RenameLibraryDialog(this);
    propertiesDialog = new PropertiesDialog(this);
    comicVineDialog = new ComicVineDialog(this);
    exportLibraryDialog = new ExportLibraryDialog(this);
    importLibraryDialog = new ImportLibraryDialog(this);
    exportComicsInfoDialog = new ExportComicsInfoDialog(this);
    importComicsInfoDialog = new ImportComicsInfoDialog(this);
    addLibraryDialog = new AddLibraryDialog(this);
    optionsDialog = new OptionsDialog(this);
    optionsDialog->setOcrLibraryRootProvider([this] { return currentOcrLibraryRoot(); });
    optionsDialog->restoreOptions(settings);

    editShortcutsDialog = new EditShortcutsDialog(this);
    actions.setUpShortcutsManagement(editShortcutsDialog);

#ifdef SERVER_RELEASE
    serverConfigDialog = new ServerConfigDialog(this);
#endif

    had = new HelpAboutDialog(this); // TODO load data.
    had->setAdditionalSystemInfoProvider([this]() {
        QString text = QStringLiteral("\nRENDERING INFORMATION\n");
        // Qt 6 switches the top-level window to a GPU surface type once it has to compose
        // RHI-rendered widgets (e.g. QQuickWidget, QRhiWidget); from then on every repaint is composited.
        const QWindow *topLevel = windowHandle();
        if (topLevel == nullptr || topLevel->surfaceType() == QSurface::RasterSurface)
            text.append(QStringLiteral("Library renderer: QWidget (Raster)\n"));
        else
            text.append(QStringLiteral("Library renderer: QWidget (Raster, window composited through RHI)\n"));
        text.append(libraryStorageInfo());
        return text;
    });
    // The dialog resolves the localized page itself, from the language the UI is in.
    had->loadAboutInformation(":/files/about.html");
    had->loadHelp(":/files/helpYACReaderLibrary.html");
}

QString LibraryWindow::libraryStorageInfo() const
{
    const QLocale locale = QLocale::system();

    const auto formatSize = [&locale](qint64 bytes) {
        const double kilobytes = static_cast<double>(bytes) / 1024.0;
        if (kilobytes >= 1024.0 * 1024.0)
            return QStringLiteral("%1 GB").arg(locale.toString(kilobytes / (1024.0 * 1024.0), 'f', 1));
        if (kilobytes >= 1024.0)
            return QStringLiteral("%1 MB").arg(locale.toString(kilobytes / 1024.0, 'f', 1));
        return QStringLiteral("%1 KB").arg(locale.toString(kilobytes, 'f', 0));
    };

    // The figures below are derived from what the library actually writes: a cover is a 480px-wide
    // JPEG saved at quality 75 (65.6 KB on the sample library) and a comic_info row costs well
    // under a kilobyte. Nothing walks a directory, so the page stays instant on libraries of tens
    // of thousands of comics.
    constexpr qint64 referenceComicBytes = 50LL * 1024 * 1024; // 50 MB per comic
    constexpr double coverBytes = 65.6 * 1024.0;
    constexpr double rowBytes = 0.45 * 1024.0;
    constexpr qint64 databaseOverheadBytes = 150LL * 1024;

    QString text = QStringLiteral("\n") + tr("LIBRARY STORAGE") + QStringLiteral("\n");

    const auto libraries = DBHelper::getLibraries().getLibraries();
    qint64 totalDatabaseBytes = 0;
    qint64 totalCoverBytes = 0;
    int totalComics = 0;
    int listedLibraries = 0;

    for (const auto &library : libraries) {
        const QString databasePath = library.getDBPath();
        const auto comics = DBHelper::comicCount(databasePath);
        if (!comics.has_value()) {
            text.append(tr("%1 (%2): database not available").arg(library.getName(), library.getPath()) + QStringLiteral("\n"));
            continue;
        }

        // A -wal, -shm or -journal file holds rows that are not checkpointed into the .ydb yet.
        qint64 databaseBytes = QFileInfo(databasePath).size();
        for (const auto &suffix : { QStringLiteral("-wal"), QStringLiteral("-shm"), QStringLiteral("-journal") }) {
            const QFileInfo sidecar(databasePath + suffix);
            if (sidecar.exists())
                databaseBytes += sidecar.size();
        }

        const qint64 coversBytes = static_cast<qint64>(*comics * coverBytes);
        text.append(tr("%1 (%2): %3 comics, database %4, covers about %5")
                            .arg(library.getName(), library.getPath(), locale.toString(*comics), formatSize(databaseBytes), formatSize(coversBytes)) +
                    QStringLiteral("\n"));

        ++listedLibraries;
        totalComics += *comics;
        totalDatabaseBytes += databaseBytes;
        totalCoverBytes += coversBytes;
    }

    if (listedLibraries > 1) {
        text.append(tr("Total: %1 libraries, %2 comics, database %3, covers about %4")
                            .arg(locale.toString(listedLibraries), locale.toString(totalComics), formatSize(totalDatabaseBytes), formatSize(totalCoverBytes)) +
                    QStringLiteral("\n"));
    }

    text.append(QStringLiteral("\n"));
    text.append(tr("Reference, at 50 MB per comic (a comic_info row is about 0.5 KB and a cover about 65 KB):") + QStringLiteral("\n"));

    const auto appendReference = [&](const QString &volume, qint64 volumeBytes) {
        const qint64 comics = volumeBytes / referenceComicBytes;
        const qint64 covers = static_cast<qint64>(comics * coverBytes);
        const qint64 database = databaseOverheadBytes + static_cast<qint64>(comics * rowBytes);
        text.append(tr("%1: about %2 comics, database about %3, covers about %4")
                            .arg(volume, locale.toString(comics), formatSize(database), formatSize(covers)) +
                    QStringLiteral("\n"));
    };
    appendReference(QStringLiteral("100 GB"), 100LL * 1024 * 1024 * 1024);
    appendReference(QStringLiteral("500 GB"), 500LL * 1024 * 1024 * 1024);
    appendReference(QStringLiteral("1 TB"), 1024LL * 1024 * 1024 * 1024);

    text.append(tr("Comics that average 100 MB instead of 50 MB halve these figures; comics of 20 MB double them.") + QStringLiteral("\n"));
    text.append(tr("Covers are 480px-wide JPEGs by default; webtoon covers are taller and can take two to three times more.") + QStringLiteral("\n"));

    return text;
}

void LibraryWindow::doModels()
{
    // folders
    foldersModel = new FolderModel(this);
    foldersModelProxy = new FolderModelProxy(this);
    // foldersModelProxy->setSourceModel(foldersModel);
    // comics
    // unified-library: the same model shows a folder of the loaded library and a page of
    // every library, so there is no second model to keep in sync
    unifiedComicsModel = new UnifiedLibrary::UnifiedComicModel(this);
    comicsModel = unifiedComicsModel;
    // lists
    listsModel = new ReadingListModel(this);
    listsModelProxy = new ReadingListModelProxy(this);
}

void LibraryWindow::setupCoordinators()
{
    recentVisibilityCoordinator = new RecentVisibilityCoordinator(settings, foldersModel, comicsModel);
    organizeFilesCoordinator = new OrganizeFilesCoordinator(
            settings,
            this,
            comicsModel,
            foldersModel,
            [this] { return getSelectedComics(); },
            [this] {
                // A search shows comics from the whole library while the folder
                // tree keeps its old selection. That folder says nothing about the
                // results, so the base is the library root, forced.
                if (librarySearchCoordinator != nullptr && librarySearchCoordinator->isSearching())
                    return QModelIndex();
                return getCurrentFolderIndex();
            },
            [this] {
                const auto libraryName = loadedLibraryName();
                return OrganizeFilesCoordinator::LibraryContext { static_cast<qulonglong>(libraries.getId(libraryName)), libraries.getPath(libraryName) };
            });
    connect(organizeFilesCoordinator, &OrganizeFilesCoordinator::libraryContentChanged, this, &LibraryWindow::reloadCurrentLibrary);
    comicManagementCoordinator = new ComicManagementCoordinator(
            this,
            settings,
            comicsModel,
            foldersModel,
            foldersModelProxy,
            propertiesDialog,
            comicVineDialog,
            [this] { return getSelectedComics(); },
            [this] {
                if (listsView->selectionModel() == nullptr || listsView->selectionModel()->selectedRows().isEmpty())
                    return QModelIndex();
                return listsModelProxy->mapToSource(listsView->currentIndex());
            },
            [this] { return getCurrentFolderIndex(); },
            [this] { return contentViewsManager->visibleComicsView()->currentIndex(); },
            [this] { return !importedCovers; },
            [this] { return currentLibraryId(); },
            [this] { return currentPath(); });
    comicManagementCoordinator->setUnifiedSearchActiveProvider([this] { return unifiedMode && unifiedSearchActive; });
    comicManagementCoordinator->setHistoryPageProvider([this]() -> std::optional<ComicManagementCoordinator::HistoryPageScope> {
        if (!historyPage.active)
            return std::nullopt;
        return ComicManagementCoordinator::HistoryPageScope { historyPage.page * pagedListPageSize(), historyPage.merged };
    });
    contentViewsManager->setComicManagementCoordinator(comicManagementCoordinator);
    connect(comicManagementCoordinator, &ComicManagementCoordinator::currentComicViewUpdateRequested, contentViewsManager, &YACReaderContentViewsManager::updateCurrentComicView);
    connect(comicManagementCoordinator, &ComicManagementCoordinator::currentSourceRefreshStarted, navigationController, &YACReaderNavigationController::beginCurrentSourceRefresh);
    connect(comicManagementCoordinator, &ComicManagementCoordinator::currentSourceRefreshAccepted, navigationController, &YACReaderNavigationController::refreshCurrentSource);
    connect(comicManagementCoordinator, &ComicManagementCoordinator::currentSourceRefreshCancelled, navigationController, &YACReaderNavigationController::cancelCurrentSourceRefresh);
    connect(comicManagementCoordinator, &ComicManagementCoordinator::comicNumbersAssigned, this, [this](const ComicRowId &firstRow) {
        navigationController->loadFolderContent(foldersModelProxy->mapToSource(foldersView->currentIndex()));

        const auto editedComic = comicsModel->indexOf(firstRow);
        if (editedComic.isValid()) {
            contentViewsManager->comicsView->scrollTo(editedComic, QAbstractItemView::PositionAtCenter);
            contentViewsManager->comicsView->setCurrentIndex(editedComic);
        }
    });
    connect(comicManagementCoordinator, &ComicManagementCoordinator::comicDeletionFinished, this, &LibraryWindow::checkEmptyFolder);
    connect(comicManagementCoordinator, &ComicManagementCoordinator::trashChanged, this, [this] {
        if (trashScope && unifiedMode && unifiedSession != nullptr) {
            unifiedSession->invalidateOrder();
            unifiedSession->rebuild();
            // The rows on screen are the old order: an empty one goes back to indexing
            // instead of announcing an empty Trash until the rebuild lands. A page of search
            // results is not the order and stays until its search runs again.
            if (!unifiedSearchActive)
                showUnifiedPage();
        }
        if (panelListsDirectories())
            reloadDirectoryRows();
    });
    connect(comicManagementCoordinator, &ComicManagementCoordinator::rootContinueReadingReloadRequested, navigationController, &YACReaderNavigationController::reloadRootContinueReading);
    readingListManagementCoordinator = new ReadingListManagementCoordinator(
            this,
            listsModel,
            comicsModel,
            [this] {
                if (listsView->selectionModel() == nullptr)
                    return QModelIndex();
                const auto selectedLists = listsView->selectionModel()->selectedIndexes();
                return selectedLists.isEmpty() ? QModelIndex() : listsModelProxy->mapToSource(selectedLists.constFirst());
            },
            [this] { return currentPath(); },
            settings);
    connect(readingListManagementCoordinator, &ReadingListManagementCoordinator::currentListReselectionRequested, navigationController, &YACReaderNavigationController::reselectCurrentList);
    connect(readingListManagementCoordinator, &ReadingListManagementCoordinator::listEntriesChanged, navigationController, &YACReaderNavigationController::refreshCurrentSource);
    listsView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(listsView, &QWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        const auto index = listsModelProxy->mapToSource(listsView->indexAt(point));
        if (!index.isValid())
            return;
        const auto type = index.data(ReadingListModel::TypeListsRole).toInt();
        const QPersistentModelIndex list(index);
        QMenu menu;
        // the dialogs run their own event loop, so the actions run after the menu is gone
        const auto addAction = [&](const QString &text, std::function<void()> action) {
            connect(menu.addAction(text), &QAction::triggered, readingListManagementCoordinator, std::move(action), Qt::QueuedConnection);
        };

        switch (type) {
        case ReadingListModel::SmartList:
            addAction(tr("Edit smart list..."), [this, list] { readingListManagementCoordinator->editSmartList(list); });
            addAction(tr("Delete smart list"), [this, list] { readingListManagementCoordinator->deleteList(list); });
            menu.addSeparator();
            addAction(tr("New folder..."), [this, list] { readingListManagementCoordinator->addListFolderAt(list); });
            addAction(tr("Move to folder..."), [this, list] { readingListManagementCoordinator->moveToFolder(list); });
            break;
        case ReadingListModel::ReadingListFolder:
        case ReadingListModel::SmartListFolder:
            addAction(tr("New folder..."), [this, list] { readingListManagementCoordinator->addListFolderAt(list); });
            addAction(tr("Rename folder..."), [this, list] { readingListManagementCoordinator->renameList(list); });
            addAction(tr("Move to folder..."), [this, list] { readingListManagementCoordinator->moveToFolder(list); });
            addAction(tr("Delete folder"), [this, list] { readingListManagementCoordinator->deleteList(list); });
            break;
        case ReadingListModel::ReadingList:
        case ReadingListModel::Label: {
            const auto listKind = type == ReadingListModel::Label ? ListKind::Label : ListKind::ReadingList;
            const auto listId = index.data(ReadingListModel::IDRole).toULongLong();
            const auto name = index.data(Qt::DisplayRole).toString();
            addAction(tr("Match to library comics..."), [this, listKind, listId, name] { readingListManagementCoordinator->matchListToLibraryComics(listKind, listId, name); });
            if (type == ReadingListModel::ReadingList) {
                connect(menu.addAction(tr("Track missing issues...")), &QAction::triggered, comicManagementCoordinator, [this, listId] { comicManagementCoordinator->trackMissingIssuesInReadingList(listId); }, Qt::QueuedConnection);
                addAction(tr("Export reading list..."), [this, list] { readingListManagementCoordinator->exportReadingList(list); });
                menu.addSeparator();
                addAction(tr("New folder..."), [this, list] { readingListManagementCoordinator->addListFolderAt(list); });
                if (!listsModel->isReadingSubList(index))
                    addAction(tr("Move to folder..."), [this, list] { readingListManagementCoordinator->moveToFolder(list); });
            }
            break;
        }
        default:
            return;
        }
        menu.exec(listsView->viewport()->mapToGlobal(point));
    });
    folderManagementCoordinator = new FolderManagementCoordinator(
            foldersModel,
            this,
            [this] { return foldersModelProxy->mapToSource(foldersView->currentIndex()); },
            [this] { return getCurrentFolderIndex(); },
            [this] { return currentPath(); });
    // The all-libraries pages list the folders of every library, and a folder there is written
    // in its own library, not in the tree that is loaded.
    folderManagementCoordinator->setPanelFolderTargetProvider([this] { return folderTargetFromPanelIndex(foldersView->currentIndex()); });
    connect(folderManagementCoordinator, &FolderManagementCoordinator::folderTypeWritten, this, [this] {
        // the page reads the type of its comics from the databases, so it has to read them again;
        // a loaded folder keeps the old type in its rows until it is read again too
        reloadCurrentLibrary();
    });
    connect(folderManagementCoordinator, &FolderManagementCoordinator::folderRenamed, navigationController, &YACReaderNavigationController::refreshCurrentSource);
    connect(folderManagementCoordinator, &FolderManagementCoordinator::folderCreationStarted, this, [this] { librarySearchCoordinator->exitSearchMode(); });
    connect(folderManagementCoordinator, &FolderManagementCoordinator::folderNavigationRequested, this, [this](const QModelIndex &folder) {
        foldersView->setCurrentIndex(foldersModelProxy->mapFromSource(folder));
        navigationController->loadFolderContent(folder);
        historyController->updateHistory(YACReaderLibrarySourceContainer(folder, YACReaderLibrarySourceContainer::Folder));
    });
    connect(folderManagementCoordinator, &FolderManagementCoordinator::folderAboutToBeDeleted, this, [this](const QModelIndex &parentFolder) {
        // The unified grid observes the main folder model directly. Move away
        // from the folder before removing its model index so the content view
        // never retains the index being deleted.
        if (parentFolder.isValid())
            foldersView->setCurrentIndex(foldersModelProxy->mapFromSource(parentFolder));
        else
            setRootIndex();
    });
    connect(folderManagementCoordinator, &FolderManagementCoordinator::folderDeletionFinished, navigationController, &YACReaderNavigationController::reselectCurrentFolder);
    connect(contentViewsManager->gridView(), &ComicsView::customFolderCoverRequested, folderManagementCoordinator, qOverload<qulonglong, const QString &>(&FolderManagementCoordinator::setCustomCover));
    libraryDatabaseMaintenanceCoordinator = new LibraryDatabaseMaintenanceCoordinator(
            libraries,
            this,
            [this] { return loadedLibraryName(); });
    connect(libraryDatabaseMaintenanceCoordinator, &LibraryDatabaseMaintenanceCoordinator::backupAvailabilityChanged, actions.backupLibraryAction, &QAction::setEnabled);
    connect(libraryDatabaseMaintenanceCoordinator, &LibraryDatabaseMaintenanceCoordinator::maintenanceStarted, this, [this] {
        contentViewsManager->comicsView->setModel(nullptr);
        foldersView->setModel(nullptr);
        listsView->setModel(nullptr);
        actions.disableAllActions();
    });
    connect(libraryDatabaseMaintenanceCoordinator, &LibraryDatabaseMaintenanceCoordinator::invalidDatabaseRestoreCancelled, this, [this] {
        actions.renameLibraryAction->setEnabled(true);
        actions.removeLibraryAction->setEnabled(true);
        actions.restoreLibraryAction->setEnabled(true);
    });
    connect(libraryDatabaseMaintenanceCoordinator, &LibraryDatabaseMaintenanceCoordinator::databaseUnavailableAfterRestore, this, [this] {
        actions.restoreLibraryAction->setEnabled(true);
        actions.removeLibraryAction->setEnabled(true);
    });
    connect(libraryDatabaseMaintenanceCoordinator, &LibraryDatabaseMaintenanceCoordinator::databaseSalvageFailed, this, [this] {
        actions.restoreLibraryAction->setEnabled(true);
    });
    libraryRepairCoordinator = new LibraryRepairCoordinator(
            settings,
            libraries,
            this,
            [this] { return loadedLibraryName(); });
    connect(libraryRepairCoordinator, &LibraryRepairCoordinator::repairStarted, importWidget, &ImportWidget::setRepairLook);
    connect(libraryRepairCoordinator, &LibraryRepairCoordinator::repairStarted, this, &LibraryWindow::showImportingWidget);
    connect(libraryRepairCoordinator, &LibraryRepairCoordinator::repairFinished, this, &LibraryWindow::showRootWidget);
    connect(libraryRepairCoordinator, &LibraryRepairCoordinator::repairFinished, this, &LibraryWindow::reloadCurrentLibrary);
    connect(libraryRepairCoordinator, &LibraryRepairCoordinator::comicProcessed, importWidget, &ImportWidget::newComic);
    libraryManagementCoordinator = new LibraryManagementCoordinator(
            settings,
            libraries,
            this,
            createLibraryDialog,
            addLibraryDialog,
            exportLibraryDialog,
            importLibraryDialog,
            foldersModel,
            [this] { return loadedLibraryName(); },
            [this] { return getCurrentFolderIndex(); },
            [this] { return currentFolderUpdateTarget(); },
            tr("Library info"));
    connect(noLibrariesWidget, &NoLibrariesWidget::createNewLibrary, libraryManagementCoordinator, &LibraryManagementCoordinator::showCreateLibraryDialog);
    connect(noLibrariesWidget, &NoLibrariesWidget::addExistingLibrary, libraryManagementCoordinator, &LibraryManagementCoordinator::showAddLibraryDialog);
    connect(libraryDatabaseMaintenanceCoordinator, &LibraryDatabaseMaintenanceCoordinator::libraryReloadRequested, libraryManagementCoordinator, &LibraryManagementCoordinator::loadLibrary);
    connect(comicManagementCoordinator, &ComicManagementCoordinator::importRequested, libraryManagementCoordinator, [this](qulonglong folderId) {
        libraryManagementCoordinator->updateFolder(foldersModel->getIndexFromFolderId(folderId));
    });
    // A missing comic asked for a repair. The scan is the same one the folder panel and the
    // toolbar run; the dialog only names the target. Choosing "Leave it" never reaches here,
    // so a temporarily unavailable file keeps its row and opens again when it comes back.
    connect(comicManagementCoordinator, &ComicManagementCoordinator::repairFolderRequested, this, [this](const QString &libraryPath, qulonglong folderId) {
        const auto libraryName = libraryNameForPath(libraryPath);
        if (libraryName.isEmpty())
            return;

        if (folderId == 0 || folderId == FolderModel::RootFolderId) {
            if (!libraryManagementCoordinator->updateLibraryOf(libraryName, libraryPath))
                QMessageBox::information(this, tr("Library update"), tr("Another library update is already running. Try again when it finishes."));
            return;
        }

        if (!libraryManagementCoordinator->updateFolderOfLibrary(libraryName, libraryPath, folderId))
            QMessageBox::information(this, tr("Library update"), tr("Another library update is already running. Try again when it finishes."));
    });
    connect(comicManagementCoordinator, &ComicManagementCoordinator::repairLibraryRequested, this, [this](const QString &libraryPath) {
        const auto libraryName = libraryNameForPath(libraryPath);
        if (libraryName.isEmpty())
            return;

        if (!libraryManagementCoordinator->updateLibraryOf(libraryName, libraryPath))
            QMessageBox::information(this, tr("Library update"), tr("Another library update is already running. Try again when it finishes."));
    });
    // Opening a comic writes its opened mark, which is no sort key: the unified order is
    // accepted as it is instead of being read again when the window comes back to the list.
    connect(comicManagementCoordinator, &ComicManagementCoordinator::comicMarkedAsOpened, this, [this] {
        if (unifiedMode && unifiedSession != nullptr)
            unifiedSession->revalidateOrder();
    });
    connect(contentViewsManager->gridView(), &GridComicsView::openLibraryFolderRequested, libraryManagementCoordinator, &LibraryManagementCoordinator::openCurrentLibraryFolder);
    // A folder card of a directory page opens through the same entry point as a row of the
    // panel, so the title, the load of another library and the history stay the same.
    connect(contentViewsManager->gridView(), &GridComicsView::directoryCardOpened, this, &LibraryWindow::openDirectoryCard);
    connect(libraryDatabaseMaintenanceCoordinator, &LibraryDatabaseMaintenanceCoordinator::libraryUpdateRequested, libraryManagementCoordinator, &LibraryManagementCoordinator::updateCurrentLibrary);
    connect(libraryRepairCoordinator, &LibraryRepairCoordinator::databaseRecoveryRequested, libraryDatabaseMaintenanceCoordinator, [coordinator = libraryDatabaseMaintenanceCoordinator, restoreAction = actions.restoreLibraryAction](const QString &libraryName) {
        coordinator->offerDatabaseRecovery(libraryName, restoreAction->text());
    });
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::loadStarted, this, [this] {
        historyController->clear();
        showRootWidget();
    });
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::noLibrariesRequested, this, [this] {
        actions.disableAllActions();
        showNoLibrariesWidget();
    });
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::libraryReady, this, &LibraryWindow::applyLoadedLibrary);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::libraryManagementOnlyRequested, this, &LibraryWindow::showLibraryManagementOnly);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::databaseRecoveryRequested, libraryDatabaseMaintenanceCoordinator, [coordinator = libraryDatabaseMaintenanceCoordinator, restoreAction = actions.restoreLibraryAction](const QString &libraryName) {
        coordinator->offerDatabaseRecovery(libraryName, restoreAction->text());
    });
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::upgradeStarted, importWidget, &ImportWidget::setUpgradeLook);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::upgradeStarted, this, &LibraryWindow::showImportingWidget);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::creationStarted, importWidget, &ImportWidget::setImportLook);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::creationStarted, this, &LibraryWindow::showImportingWidget);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::updateStarted, importWidget, &ImportWidget::setUpdateLook);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::updateStarted, this, &LibraryWindow::showImportingWidget);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::operationUiResetRequested, this, &LibraryWindow::showRootWidget);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::operationAborted, this, [this] {
        if (libraries.isEmpty()) {
            showNoLibrariesWidget();
        } else if (hasLoadedLibraryModels() && QFile::exists(LibraryPaths::libraryDatabasePath(libraries.getPath(selectedLibrary->currentText()))) && DataBaseManagement::isLibraryDatabaseValid(libraries.getPath(selectedLibrary->currentText()))) {
            showRootWidget();
            // Restore action availability, including imported-library restrictions.
            applyLoadedLibrary(LibraryPaths::libraryDataPath(libraries.getPath(selectedLibrary->currentText())), importedCovers);
        } else {
            showRootWidget();
            showLibraryManagementOnly();
        }
    });
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::operationFinished, this, [this] {
        if (libraries.isEmpty())
            showNoLibrariesWidget();
        else
            showRootWidget();
    });
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::currentLibraryReloadRequested, this, &LibraryWindow::reloadCurrentLibrary);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::libraryAdded, this, &LibraryWindow::addLibraryToSelector);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::libraryRemoved, this, &LibraryWindow::handleLibraryRemoved);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::libraryRenamed, this, [this](const QString &oldName, const QString &newName) {
        if (newName == oldName)
            return;

        selectedLibrary->renameCurrentLibrary(newName);
        if (!foldersModelProxy->mapToSource(foldersView->currentIndex()).isValid())
            headerModel->setFolderName(newName);
    });
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::folderUpdateFinished, this, [this](const QString &libraryDataPath, qulonglong folderId) {
        // The page may have left the folder while the update ran: the all-items list is not a
        // folder, and another library can be loaded by the time the update ends. Reloading it
        // as a folder is what replaced the list with the root of the wrong library.
        // A directory panel lists folders from every library, so its rows do not belong
        // to the loaded library's folder model: refresh them for whichever library was
        // scanned. The unified page has no loaded folder model of its own either.
        if (panelListsDirectories()) {
            reloadDirectoryRows();
        }
        if (unifiedMode) {
            reloadCurrentLibrary();
            // A single-library path tree in the unified page reads the loaded folder
            // model of that library; reload it when the scan was for that library.
            if (folderPanelPlan().kind == UnifiedLibrary::PanelPlan::Kind::FolderTree && hasLoadedLibraryModels() &&
                QDir::cleanPath(foldersModel->getDatabase()) == QDir::cleanPath(libraryDataPath)) {
                foldersModel->reload();
            }
            // The scan went through the importing page, which disabled every action: the
            // unified reload does not pass through applyLoadedLibrary, so restore them here.
            enableNeededActions();
            if (importedCovers)
                applyLibraryReadOnly(true);
            return;
        }
        if (!hasLoadedLibraryModels() || QDir::cleanPath(foldersModel->getDatabase()) != QDir::cleanPath(libraryDataPath)) {
            // A copy scan of another library still ran through the importing page,
            // which disabled every action of this window even though this library
            // did not reload. Restore them here too instead of leaving the window
            // greyed out until the next library reload.
            enableNeededActions();
            if (importedCovers)
                applyLibraryReadOnly(true);
            return;
        }

        reloadAfterCopyMove(foldersModel->getIndexFromFolderId(folderId));
    });
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::comicAdded, importWidget, &ImportWidget::newComic);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::xmlScanStarted, importWidget, &ImportWidget::setXMLScanLook);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::xmlScanStarted, this, &LibraryWindow::showImportingWidget);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::xmlScanFinished, this, &LibraryWindow::showRootWidget);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::xmlScanFinished, this, &LibraryWindow::reloadCurrentFolderComicsContent);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::xmlComicScanned, importWidget, &ImportWidget::newComic);
    connect(libraryManagementCoordinator, &LibraryManagementCoordinator::packageFailed, this, [this](const QString &error) {
        QMessageBox::critical(this, tr("Package operation failed"), error.isEmpty() ? tr("The covers package operation could not be completed.") : error);
    });

    auto canStartUpdateProvider = [this]() {
        return comicVineDialog->isVisible() == false &&
                propertiesDialog->isVisible() == false;
    };
    librariesUpdateCoordinator = new LibrariesUpdateCoordinator(settings, libraries, canStartUpdateProvider, this);

    // Allow HTTP requests (e.g. the WebUI "Update now" button) to trigger updates.
    Static::librariesUpdateCoordinator = librariesUpdateCoordinator;

    connect(librariesUpdateCoordinator, &LibrariesUpdateCoordinator::updateStarted, sideBar->librariesTitle, &YACReaderTitledToolBar::showBusyIndicator);
    connect(librariesUpdateCoordinator, &LibrariesUpdateCoordinator::updateEnded, sideBar->librariesTitle, &YACReaderTitledToolBar::hideBusyIndicator);

    connect(librariesUpdateCoordinator, &LibrariesUpdateCoordinator::updateStarted, this, [=, this]() {
        actions.disableAllActions();
    });
    connect(librariesUpdateCoordinator, &LibrariesUpdateCoordinator::updateEnded, this, &LibraryWindow::reloadCurrentLibrary);

    // One library that could not be read does not stop the others, so the report comes once
    // the whole update is over.
    connect(librariesUpdateCoordinator, &LibrariesUpdateCoordinator::librariesCouldNotBeUpdated, this, [this](const QStringList &paths) {
        QMessageBox::warning(this,
                             tr("Libraries could not be updated"),
                             tr("These libraries could not be updated:\n\n%1").arg(paths.join('\n')));
    });

    librariesUpdateCoordinator->init();

    connect(sideBar->librariesTitle, &YACReaderTitledToolBar::cancelOperationRequested, librariesUpdateCoordinator, &LibrariesUpdateCoordinator::cancel);
}

bool LibraryWindow::hasLoadedLibraryModels() const
{
    // The panel shows whatever the mode lists, so the view is not the question: the models
    // the content area reads are the folder tree of the loaded library and its lists.
    return libraryModelsLoaded &&
            foldersModelProxy->sourceModel() == foldersModel &&
            listsModelProxy->sourceModel() == listsModel;
}

namespace {

QToolButton *createMenuToolButton(const QList<QAction *> &entries, const QString &toolTip)
{
    Q_ASSERT(!entries.isEmpty());

    auto button = new QToolButton();
    for (auto *entry : entries)
        button->addAction(entry);

    button->setPopupMode(QToolButton::InstantPopup);
    button->setToolTip(toolTip);

    auto *first = entries.first();
    const auto followFirstEntry = [button, first] { button->setEnabled(first->isEnabled()); };
    QObject::connect(first, &QAction::changed, button, followFirstEntry);
    followFirstEntry();

    return button;
}

}

void LibraryWindow::createToolBars()
{
    // The view selector replaced the cycle button; the shortcut stays.
    addAction(actions.toggleComicsViewAction);

    headerModel->setSearchMenu(createSearchMenu());

    rebuildSearchDropdown();
    auto *searchEdit = libraryHeader->contentPart()->searchField();
    if (searchEdit != nullptr) {
        connect(searchEdit, &YACReaderSearchLineEdit::dropdownRequested, this, [this, searchEdit] {
            if (searchHistoryPopup != nullptr)
                searchHistoryPopup->showUnder(searchEdit);
        });
    }

    editInfoToolBar->setIconSize(QSize(18, 18));
    // QSS padding on a QToolBar becomes a frame on all sides, so the start gets a spacer instead
    auto startSpacer = new QWidget();
    startSpacer->setFixedWidth(5);
    editInfoToolBar->addWidget(startSpacer);
    editInfoToolBar->addAction(actions.openComicAction);
    editInfoToolBar->addSeparator();
    editInfoToolBar->addAction(actions.editSelectedComicsAction);
    if (YACReader::FeatureFlags::organizeFiles) {
        organizeToolButton = createMenuToolButton({ actions.renameComicsFilesAction, actions.organizeComicsFilesAction },
                                                  tr("Rename or organize files"));
        editInfoToolBar->addWidget(organizeToolButton);
    }
    editInfoToolBar->addAction(actions.getInfoAction);
    editInfoToolBar->addAction(actions.asignOrderAction);

    editInfoToolBar->addSeparator();

    editInfoToolBar->addAction(actions.selectAllComicsAction);

    editInfoToolBar->addSeparator();

    editInfoToolBar->addAction(actions.setAsReadAction);
    editInfoToolBar->addAction(actions.setAsNonReadAction);

    editInfoToolBar->addAction(actions.showHideMarksAction);

    editInfoToolBar->addSeparator();

    setTypeToolButton = createMenuToolButton({ actions.setNormalAction, actions.setMangaAction,
                                               actions.setWesternMangaAction, actions.setWebComicAction,
                                               actions.setYonkomaAction },
                                             tr("Set the type of the selected comics"));
    editInfoToolBar->addWidget(setTypeToolButton);

    editInfoToolBar->addSeparator();

    editInfoToolBar->addAction(actions.deleteComicsAction);

    comicToolbarEntries = editInfoToolBar->actions();

    // unified-library: the entry and the pager are not comic actions, so they stay when
    // those are hidden for a source that is not a folder
    actions.firstPageAction->setVisible(false);
    actions.previousPageAction->setVisible(false);
    actions.nextPageAction->setVisible(false);
    actions.lastPageAction->setVisible(false);
    // the shortcuts must not fire while the unified list is not on screen
    actions.firstPageAction->setEnabled(false);
    actions.previousPageAction->setEnabled(false);
    actions.nextPageAction->setEnabled(false);
    actions.lastPageAction->setEnabled(false);

    gotoPageEdit = new QLineEdit(this);
    gotoPageEdit->setFixedWidth(46);
    gotoPageEdit->setAlignment(Qt::AlignCenter);
    gotoPageEdit->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,9}")), gotoPageEdit));
    gotoPageEdit->setVisible(false);
    gotoPageEdit->setToolTip(tr("Go to page"));

    auto *firstEntry = editInfoToolBar->actions().value(0);
    editInfoToolBar->insertAction(firstEntry, actions.showHistoryAction);
    editInfoToolBar->insertAction(firstEntry, actions.firstPageAction);
    editInfoToolBar->insertAction(firstEntry, actions.previousPageAction);
    editInfoToolBar->insertWidget(firstEntry, gotoPageEdit);
    editInfoToolBar->insertAction(firstEntry, actions.nextPageAction);
    editInfoToolBar->insertAction(firstEntry, actions.lastPageAction);
    editInfoToolBar->insertSeparator(firstEntry);

    auto toolBarStretch = new YACReaderToolBarStretch(this);
    comicToolbarEndAnchor = editInfoToolBar->addWidget(toolBarStretch);

    editInfoToolBar->addAction(actions.toogleShowRecentIndicatorAction);

    // only the history page has something to explain here
    editInfoToolBar->addAction(actions.historyHelpAction);
    actions.historyHelpAction->setVisible(false);
    if (auto *helpButton = qobject_cast<QToolButton *>(editInfoToolBar->widgetForAction(actions.historyHelpAction)))
        helpButton->setIconSize(QSize(13, 13));

    contentViewsManager->comicsView->setToolBar(editInfoToolBar);
}

QMenu *LibraryWindow::createSearchMenu()
{
    auto *menu = createSearchFiltersMenu(this, settings, [this](const QString &query) { applySearchQuery(query); });

    // the macOS search field copies the menu once, so this item is always enabled
    auto *saveAction = menu->addAction(tr("Save as smart list…"));
    connect(saveAction, &QAction::triggered, this, [this] { readingListManagementCoordinator->addSmartList(searchText().trimmed()); });

    return menu;
}

void LibraryWindow::rebuildSearchDropdown()
{
#ifndef Y_MAC_UI
    auto *searchEdit = libraryHeader->contentPart()->searchField();
    if (searchEdit == nullptr)
        return;

    if (searchHistoryPopup != nullptr) {
        QObject::disconnect(searchEdit, nullptr, searchHistoryPopup, nullptr);
        searchHistoryPopup->deleteLater();
        searchHistoryPopup = nullptr;
    }
    if (searchMenu != nullptr) {
        searchMenu->deleteLater();
        searchMenu = nullptr;
    }
    searchEdit->setDropdown(nullptr);

    // Off means the code path the window always had: the plain menu on the chevron, no popup
    // and no recording at all.
    if (!searchHistoryStore->enabled()) {
        searchMenu = createSearchMenu();
        searchEdit->setSearchMenu(searchMenu);
        return;
    }

    searchHistoryPopup = new SearchHistory::Popup(searchEdit, searchHistoryStore.get(), settings, this);
    connect(searchHistoryPopup, &SearchHistory::Popup::queryChosen, this, &LibraryWindow::applySearchQuery);
    connect(searchHistoryPopup, &SearchHistory::Popup::syntaxHelpRequested, this, &LibraryWindow::showSearchSyntaxDialog);
    connect(searchHistoryPopup, &SearchHistory::Popup::saveAsSmartListRequested, this, [this] {
        readingListManagementCoordinator->addSmartList(searchText().trimmed());
    });
    connect(searchEdit, &QLineEdit::textChanged, searchHistoryPopup, &SearchHistory::Popup::filterBy);

    searchEdit->setDropdown(searchHistoryPopup);
#endif
}

void LibraryWindow::recordSearchQuery()
{
#ifndef Y_MAC_UI
    // The feature is off, or the text was put there by the window itself (a quick filter or a
    // history entry): neither is a search the user typed.
    if (suppressSearchHistoryRecording || searchHistoryStore == nullptr || !searchHistoryStore->enabled())
        return;

    const auto query = searchText().trimmed();
    if (query.isEmpty())
        return;

    // The quick filters are searches the popup offers, not something to keep as history.
    for (const auto &filter : searchFilterItems(settings)) {
        if (!filter.query.isEmpty() && filter.query == query)
            return;
    }

    searchHistoryStore->record(query);
    if (searchHistoryPopup != nullptr)
        searchHistoryPopup->refresh();
#endif
}

void LibraryWindow::showSearchSyntaxDialog()
{
    auto *dialog = new SearchSyntaxDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

void LibraryWindow::applySearchQuery(const QString &query)
{
    suppressSearchHistoryRecording = true;
    headerModel->setSearchText(query);
    headerModel->focusSearch();
    suppressSearchHistoryRecording = false;
}

void LibraryWindow::setSearchInputEnabled(bool enabled)
{
    headerModel->setSearchEnabled(enabled);
    if (!enabled && searchHistoryPopup != nullptr)
        searchHistoryPopup->hide();
}

void LibraryWindow::clearSearchInput(bool notify)
{
    headerModel->setSearchText(QString(), notify);
}

void LibraryWindow::focusSearchInput()
{
    headerModel->focusSearch();
}

QString LibraryWindow::searchText() const
{
    return headerModel->searchText();
}

namespace {
// The explanation of the comic types is plain text with paragraphs, and the dialogs of the
// panels are rich text: it is escaped and turned into paragraphs to sit at their end.
QString typesHelpRichText()
{
    auto text = LibraryWindowMenus::typesHelpText().toHtmlEscaped();
    text.replace(QStringLiteral("\n\n"), QStringLiteral("</p><p>"));
    text.replace(QStringLiteral("\n"), QStringLiteral("<br/>"));
    return QStringLiteral("<hr/><p>") + text + QStringLiteral("</p>");
}
}

QString LibraryWindow::folderModesHelpText()
{
    return tr("<p>The folder panel answers where the comics are; the content area answers "
              "which comics they are. The three views are three ways to answer the first "
              "question, from the folder on disk to the comic itself. The library panel "
              "chooses the scope, and the three views follow it.</p>"
              "<p><b>Path tree</b> lists the folders exactly as they are on disk. With "
              "<b>All libraries</b>, each library is the root of its own tree; with one "
              "library, it is that library's tree. Folders that only lead to other folders "
              "are kept, because this is the browsing that matches the file manager.</p>"
              "<p><b>All directories</b> lists only the folders that hold comics themselves. "
              "A folder that only leads to another folder is a step of the path, not a place "
              "to browse, so it is left out. The folders are listed flat under their library. "
              "The library keeps its own row as the group header on purpose: the same folder "
              "name can exist in two libraries, and that row is what tells them apart; it "
              "also keeps the root of a library whose comics sit directly in it reachable. "
              "This is why it is not one single list over every library.</p>"
              "<p><b>All items</b> lists the comics themselves, page by page, in the content "
              "area. The panel only names the page; there are no folder rows, because the "
              "comics are the destination.</p>"
              "<p>At the root of the view, Path tree shows the libraries as cards, All "
              "directories shows the folders as cards, and All items shows the comics. "
              "Opening a row or a card puts the panel and the content on the same place. The "
              "chosen view is remembered across restarts.</p>"
              "<p><b>These three modes are not the comics views.</b> This button only chooses "
              "what the folder panel lists. How the content area draws the comics is a "
              "separate control, the button at the top right of the window, and it is "
              "YACReader's own: it cycles the grid of covers, the 3D cover flow and the cover "
              "flow with the details of the selected comic. As in YACReader, its icon shows "
              "the view it will switch to, not the one on screen. This fork keeps that "
              "behavior unchanged, so the two stay compatible.</p>"
              "<p>The two controls are independent: each of the three panel modes can be "
              "shown in each of the three comics views. Only the grid of covers, and the "
              "table under the 3D cover flow, select several comics with Ctrl and Shift; the "
              "3D flow itself and the cover flow with details show one comic at a time.</p>");
}

void LibraryWindow::createConnections()
{
    actions.createConnections(
            historyController,
            navigationController,
            this,
            had,
            contentViewsManager,
            editShortcutsDialog,
            foldersView,
            optionsDialog,
            serverConfigDialog,
            recentVisibilityCoordinator,
            comicManagementCoordinator,
            readingListManagementCoordinator,
            folderManagementCoordinator,
            organizeFilesCoordinator,
            libraryManagementCoordinator,
            libraryDatabaseMaintenanceCoordinator,
            libraryRepairCoordinator,
            renameLibraryDialog,
            LibraryUpdateScope {
                    [this] { return allLibrariesScope(); },
                    [this] { librariesUpdateCoordinator->requestLibrariesUpdate(); } });
    connect(actions.focusSearchLineAction, &QAction::triggered, this, &LibraryWindow::focusSearchInput);

    connect(importComicsInfoDialog, &QDialog::finished, this, &LibraryWindow::reloadCurrentLibrary);

    // new import widget
    connect(importWidget, &ImportWidget::stop, libraryManagementCoordinator, &LibraryManagementCoordinator::stop);
    connect(importWidget, &ImportWidget::stop, libraryRepairCoordinator, &LibraryRepairCoordinator::stop);

    // load library when selected library changes
    connect(selectedLibrary, &YACReaderLibraryListWidget::currentIndexChanged, this, [this](const QString &name) {
        traceViewState("sidebar");
        const auto index = selectedLibrary->currentIndex();
        const auto kind = selectedLibrary->entryKind(index);

        // The Trash entry is a list of its own: it is not a library, and the panel keeps
        // listing the library it belongs to.
        if (kind == YACReaderLibraryListWidget::EntryKind::Trash) {
            setTrashScope(true);
            setLibraryScope(std::nullopt);
            if (!unifiedMode) {
                setUnifiedMode(true);
            } else {
                if (historyPage.active)
                    leaveHistory();
                else
                    showUnifiedPage();
            }
            return;
        }

        // The library panel is the scope of the window: every library, or the one chosen
        // here. The folder panel lists the scope; the content follows the view.
        const bool everyLibrary = kind == YACReaderLibraryListWidget::EntryKind::AllLibraries;
        const auto scope = everyLibrary ? std::optional<quint32>() : libraryIndexForName(name);

        // Leaving the trash: what replaces it is the view the folder panel names, not the
        // entry that was clicked. An All items panel goes to the list; the two directory
        // views go to their page or to the folder tree.
        const bool leavingTrash = trashScope;
        if (leavingTrash)
            setTrashScope(false);

        if (panelMode == YACReader::FolderPanelMode::AllItems && unifiedMode) {
            // The all-items list is what the scope limits: its folders are not loaded.
            setLibraryScope(scope);
            if (historyPage.active)
                leaveHistory();
            else if (unifiedSearchActive && !unifiedSearchText.isEmpty())
                applyUnifiedSearch(unifiedSearchText); // the same text, the new scope
            else
                showUnifiedPage();
            return;
        }

        if (leavingTrash && unifiedMode) {
            // The panel names folders, so the page or the tree replaces the trash list.
            setLibraryScope(scope);
            setUnifiedMode(false);
            return;
        }

        setLibraryScope(scope);

        // A view that browses folders shows them as cards, and the cards are the folders of
        // the scope that was just chosen: the page is what the root of the view is, whatever
        // folder was on screen before.
        if (folderPanelPage() != UnifiedLibrary::ContentPage::None) {
            const auto scopePath = libraries.getPath(name);
            if (everyLibrary || (hasLoadedLibraryModels() && foldersModel->getDatabase() == LibraryPaths::libraryDataPath(scopePath))) {
                showDirectoryPage();
                return;
            }

            // The library still has to be loaded: its lists, its actions and the folder a
            // card opens belong to it. The page waits for the rows the load reads.
            pendingDirectoryPage = true;
            libraryManagementCoordinator->loadLibrary(name);
            return;
        }

        if (directoryPageActive) {
            // Leaving the cards for the path tree of the chosen library: show its root.
            directoryPageActive = false;
            panelFolderId = FolderModel::RootFolderId;
            if (hasLoadedLibraryModels() && foldersModel->getDatabase() == LibraryPaths::libraryDataPath(libraries.getPath(name))) {
                setRootIndex();
                return;
            }

            libraryManagementCoordinator->loadLibrary(name);
            return;
        }

        if (everyLibrary) {
            // The content stays on the folder that is open: it is a folder of a library
            // that is already loaded, and the panel now lists every library.
            return;
        }

        // Choosing a library shows it: its root when it is not the one that is loaded.
        if (hasLoadedLibraryModels() && foldersModel->getDatabase() == LibraryPaths::libraryDataPath(libraries.getPath(name)))
            return;

        libraryManagementCoordinator->loadLibrary(name);
    });

    // The folder panel answers through one function, whatever it is listing.
    connect(foldersView, &YACReaderTreeView::currentIndexChanged, this, &LibraryWindow::folderPanelSelectionChanged);
    connect(foldersView, &YACReaderTreeView::clicked, this, &LibraryWindow::folderPanelSelectionChanged);
    // The all-libraries views list every library as an expandable folder, and the ones the
    // user closed stay closed when the list is built again.
    connect(foldersView, &QTreeView::expanded, this, &LibraryWindow::directoryRowExpanded);
    connect(foldersView, &QTreeView::collapsed, this, &LibraryWindow::directoryRowCollapsed);

    // folder panel: one control for what the panel lists
    connect(actions.pathTreeModeAction, &QAction::triggered, this, [this] { setFolderPanelMode(YACReader::FolderPanelMode::PathTree); });
    connect(actions.allDirectoriesModeAction, &QAction::triggered, this, [this] { setFolderPanelMode(YACReader::FolderPanelMode::AllDirectories); });
    connect(actions.allItemsModeAction, &QAction::triggered, this, [this] { setFolderPanelMode(YACReader::FolderPanelMode::AllItems); });
    // history: the toolbar action and Ctrl+H toggle the page of what was read
    connect(actions.showHistoryAction, &QAction::triggered, this, &LibraryWindow::toggleHistory);

    // Each panel explains itself where it is used: a "?" in its title bar.
    connect(actions.librariesHelpAction, &QAction::triggered, this, [this] {
        QMessageBox::information(this,
                                 tr("Libraries"),
                                 tr("<p>A library is a folder of comics with its own database, covers and reading lists. "
                                    "Adding one here indexes its comics, and every library keeps its own data.</p>"
                                    "<p><b>All libraries</b> puts every library in the folder panel, each one a folder of "
                                    "its own, and lists the comics of all of them in one list. Choosing one library limits the "
                                    "panel to it. Everything that belongs to one library (reading lists, editing the "
                                    "database, backing it up) works on the library that is open.</p>") +
                                         typesHelpRichText());
    });
    connect(actions.foldersHelpAction, &QAction::triggered, this, [this] {
        QMessageBox::information(this,
                                 tr("Folders"),
                                 tr("<p>The folder panel is where the comics are. The button at the left of the title "
                                    "bar chooses what it lists:</p>"
                                    "<ul><li><b>Path tree</b>: the folders as they are on disk. With <b>All libraries</b> "
                                    "chosen in the library panel, every library is a folder of its own here.</li>"
                                    "<li><b>All directories</b>: only the folders that hold comics, in the same libraries. "
                                    "With one library chosen, its own row is only listed when the comic files of the root "
                                    "folder are comics too.</li>"
                                    "<li><b>All items</b>: the comics themselves, page by page. The panel only names the "
                                    "page; the list is the grid.</li></ul>"
                                    "<p>The choice is remembered. Choosing a library in the library panel limits all three "
                                    "to that library.</p>") +
                                         typesHelpRichText());
    });
    connect(actions.folderModesHelpAction, &QAction::triggered, this, [this] {
        QMessageBox::information(this,
                                 tr("Folder panel modes"),
                                 folderModesHelpText());
    });
    connect(actions.readingListsHelpAction, &QAction::triggered, this, [this] {
        QMessageBox::information(this,
                                 tr("Reading lists"),
                                 tr("<p>The reading lists of the library on screen:</p>"
                                    "<ul><li><b>Favorites</b>, <b>Reading</b>, <b>Recent</b> and the <b>history</b> of "
                                    "what you opened.</li>"
                                    "<li><b>Labels</b>, which you can put on comics and browse here.</li>"
                                    "<li><b>Smart lists</b>, which pick their comics with a query.</li>"
                                    "<li>The lists you make yourself, which can be nested in folders.</li></ul>"));
    });
    connect(actions.historyHelpAction, &QAction::triggered, this, [this] {
        QMessageBox::information(this,
                                 tr("Reading history"),
                                 tr("<p>The comics you opened, the most recent first. Opening a comic again moves it "
                                    "back to the top.</p>"
                                    "<p>A page holds up to a thousand rows and the list stops at ten pages; a comic "
                                    "past that is still in the database and comes back when it is read again.</p>"));
    });

    // The pager is shared by the two paged sources: the unified list and the history. The
    // history wins while it is on screen, because it can be opened from the unified page.
    connect(actions.firstPageAction, &QAction::triggered, this, [this] {
        if (historyPage.active) {
            if (historyPage.page > 0)
                showHistoryPage(0);
        } else if (unifiedMode) {
            if (unifiedSession != nullptr && unifiedSession->firstPage())
                showUnifiedPage();
        }
    });
    connect(actions.previousPageAction, &QAction::triggered, this, [this] {
        if (historyPage.active) {
            if (historyPage.page > 0)
                showHistoryPage(historyPage.page - 1);
        } else if (unifiedMode) {
            if (unifiedSession != nullptr && unifiedSession->previousPage())
                showUnifiedPage();
        }
    });
    connect(actions.nextPageAction, &QAction::triggered, this, [this] {
        if (historyPage.active) {
            if (historyPage.page + 1 < historyPage.pageCount)
                showHistoryPage(historyPage.page + 1);
        } else if (unifiedMode) {
            if (unifiedSession != nullptr && unifiedSession->nextPage())
                showUnifiedPage();
        }
    });
    connect(actions.lastPageAction, &QAction::triggered, this, [this] {
        if (historyPage.active) {
            if (historyPage.page + 1 < historyPage.pageCount)
                showHistoryPage(historyPage.pageCount - 1);
        } else if (unifiedMode) {
            if (unifiedSession != nullptr && unifiedSession->lastPage())
                showUnifiedPage();
        }
    });
    connect(gotoPageEdit, &QLineEdit::editingFinished, this, &LibraryWindow::commitGotoPage);
    connect(actions.openWithinLibraryAction, &QAction::triggered, comicManagementCoordinator, &ComicManagementCoordinator::openCurrentComicWithinLibrary);
    connect(actions.openWithinSearchAction, &QAction::triggered, comicManagementCoordinator, &ComicManagementCoordinator::openCurrentComicWithinSearch);
    connect(actions.showInLibraryAction, &QAction::triggered, comicManagementCoordinator, &ComicManagementCoordinator::showCurrentComicInLibrary);
    connect(comicManagementCoordinator, &ComicManagementCoordinator::showInLibraryRequested, this, &LibraryWindow::showInLibrary);

    // navigations between view modes (tree,list and flow)
    // TODO connect(foldersView, SIGNAL(pressed(QModelIndex)), this, SLOT(updateFoldersViewConextMenu(QModelIndex)));
    // connect(foldersView, SIGNAL(clicked(QModelIndex)), this, SLOT(loadCovers(QModelIndex)));

    // drops in folders view
    // The view lists either the folder proxy or the directories model, and the import maps a
    // folder through the folder proxy: the row is translated first, and a row of another
    // library (which the loaded database cannot import into) is refused.
    connect(foldersView, QOverload<QList<QPair<QString, QString>>, QModelIndex>::of(&YACReaderFoldersView::copyComicsToFolder),
            this, [this](const QList<QPair<QString, QString>> &comics, const QModelIndex &panelIndex) {
                const auto target = panelDropTarget(panelIndex);
                if (target.isValid())
                    comicManagementCoordinator->copyAndImportComicsToFolder(comics, target);
            });
    connect(foldersView, QOverload<QList<QPair<QString, QString>>, QModelIndex>::of(&YACReaderFoldersView::moveComicsToFolder),
            this, [this](const QList<QPair<QString, QString>> &comics, const QModelIndex &panelIndex) {
                const auto target = panelDropTarget(panelIndex);
                if (target.isValid())
                    comicManagementCoordinator->moveAndImportComicsToFolder(comics, target);
            });

    connect(optionsDialog, &YACReaderOptionsDialog::optionsChanged, this, &LibraryWindow::reloadOptions);
    connect(optionsDialog, &OptionsDialog::restartRequested, this, &LibraryWindow::restartApplication);
    connect(optionsDialog, &OptionsDialog::manageTrashRequested, this, &LibraryWindow::showTrashDialog);
    connect(optionsDialog, &YACReaderOptionsDialog::editShortcuts, editShortcutsDialog, &QWidget::show);

    auto searchDebouncer = new KDToolBox::KDStringSignalDebouncer(this);
    searchDebouncer->setTimeout(400);

    // Search filter
    connect(headerModel, &HeaderModel::searchChanged, searchDebouncer, &KDToolBox::KDStringSignalDebouncer::throttle);

    auto *searchEdit = libraryHeader->contentPart()->searchField();
    if (searchEdit != nullptr) {
        // A search is kept when the user commits it: Enter or leaving the field. The debounced
        // search above runs on every keystroke, so it must not be the trigger.
        connect(searchEdit, &QLineEdit::returnPressed, this, &LibraryWindow::recordSearchQuery);
        connect(searchEdit, &QLineEdit::editingFinished, this, &LibraryWindow::recordSearchQuery);
    }
    connect(searchDebouncer, &KDToolBox::KDStringSignalDebouncer::triggered, this, [this](const QString &text) {
        // unified-library: in the unified list the search covers every library
        if (unifiedMode) {
            applyUnifiedSearch(text);
            return;
        }

        // folder panel: the views that list folders of every library filter the panel instead
        // of searching the comics of one library
        if (panelListsDirectories()) {
            directoriesProxy->setFilterFixedString(text);
            return;
        }

        librarySearchCoordinator->search(text);
    });
    // a smart list dialog searches like the search field, and gives the search back to it when it closes
    connect(readingListManagementCoordinator, &ReadingListManagementCoordinator::searchRequested, searchDebouncer, &KDToolBox::KDStringSignalDebouncer::throttle);
    connect(readingListManagementCoordinator, &ReadingListManagementCoordinator::searchFinished, searchDebouncer, [this, searchDebouncer] { searchDebouncer->throttle(searchText()); });
}

void LibraryWindow::setCurrentLibraryAs(FileType fileType)
{
    foldersModel->updateTreeType(fileType);
    // The comics on screen hold the type they were loaded with: read them again so the list
    // and the reader agree on the library that was just written.
    reloadCurrentLibrary();
}

void LibraryWindow::setLibraryAs(const QString &libraryName, FileType fileType)
{
    if (libraryName.isEmpty())
        return;

    const auto libraryPath = libraries.getPath(libraryName);
    if (libraryPath.isEmpty())
        return;

    const auto databasePath = YACReader::LibraryPaths::libraryDataPath(libraryPath);
    if (hasLoadedLibraryModels() && foldersModel->getDatabase() == databasePath) {
        setCurrentLibraryAs(fileType);
        return;
    }

    if (!DBHelper::writeTypeToLibrary(libraryPath, fileType)) {
        QMessageBox::warning(this, tr("Library type"),
                             tr("The type could not be written to %1.").arg(libraryName));
        return;
    }

    // The library may be in the unified order even when its tree is not the one loaded.
    reloadCurrentLibrary();
}

void LibraryWindow::setUnifiedType(YACReader::FileType type)
{
    if (!unifiedMode)
        return;

    // The type override of the page is what the reader follows, and it lives in this window
    // only: the libraries keep the type every comic has.
    unifiedTypeOverride = type;
    unifiedComicsModel->setTypeOverride(type);
}

namespace {
QString comicTypeName(YACReader::FileType type)
{
    ComicInfo info;
    info.type = QVariant::fromValue(type);
    return info.getTypeString();
}
}

void LibraryWindow::applyUnifiedTypeToAllLibraries()
{
    if (!unifiedMode || !unifiedTypeOverride)
        return;

    const auto type = *unifiedTypeOverride;
    const auto libraryList = libraries.getLibraries();
    if (libraryList.isEmpty())
        return;

    const auto question = tr("The type \"%1\" will be written to every comic and folder of all %2 libraries.\n\n"
                             "This changes the libraries permanently. Continue?")
                                  .arg(comicTypeName(type))
                                  .arg(libraryList.size());
    if (QMessageBox::question(this, tr("Apply type to all libraries"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    // one transaction per library, so a library that fails does not leave the others half
    // written
    QStringList failedLibraries;
    for (const auto &library : libraryList) {
        if (!DBHelper::writeTypeToLibrary(library.getPath(), type))
            failedLibraries << library.getName();
    }

    if (!failedLibraries.isEmpty()) {
        QMessageBox::warning(this, tr("Apply type to all libraries"),
                             failedLibraries.size() == 1
                                     ? tr("The type could not be written to %1.").arg(failedLibraries.constFirst())
                                     : tr("The type could not be written to:\n%1").arg(failedLibraries.join('\n')));
    }

    // the page keeps showing the override; the order is rebuilt so the next reads see the
    // type that was just written
    if (unifiedSession != nullptr)
        unifiedSession->rebuild();
}

void LibraryWindow::applyLoadedLibrary(const QString &libraryDataPath, bool readOnly)
{
    // unified-library: the list leaves before every load it asks for (going back to a
    // library, showing a folder in it), so a load that arrives while it is on was started
    // elsewhere: adding, removing, updating or repairing a library. The loaded models are
    // the base of a folder, so the list goes away first; a view that is still All items
    // enters it again below.
    if (unifiedMode) {
        unifiedMode = false;
        teardownUnifiedList();
    }

    foldersModel->setupModelData(libraryDataPath);
    foldersModelProxy->setSourceModel(foldersModel);

    // A load of another library starts at its root. In the all-libraries views the sidebar
    // keeps naming every library, so the library the folders come from is tracked here; a
    // load that a row of the panel asked for keeps the folder of that row.
    const auto loadedName = libraryNameForDataPath(libraryDataPath);
    if (!loadedName.isEmpty() && loadedName != panelLibrary && !pendingUnifiedFolder) {
        panelLibrary = loadedName;
        panelFolderId = FolderModel::RootFolderId;
    }

    listsModel->setupReadingListsData(libraryDataPath);
    listsModelProxy->setSourceModel(listsModel);
    listsView->setModel(listsModelProxy);
    libraryModelsLoaded = true;

    actions.disableFoldersActions(foldersModel->rowCount(QModelIndex()) == 0 && !panelListsDirectories());
    actions.disableLibrariesActions(false);
    applyLibraryReadOnly(readOnly);

    setRootIndex();
    clearSearchInput(true);

    // unified-library: a folder of another library was asked for while the unified list was
    // on screen, so this load is that request
    if (pendingUnifiedFolder) {
        const auto pending = *pendingUnifiedFolder;
        pendingUnifiedFolder.reset();
        if (foldersModel->getDatabase() == LibraryPaths::libraryDataPath(pending.first)) {
            selectFolder(pending.second);

            // A row of the folder panel names its library, and the folder tree of that
            // library only knows the folder name: the title of the row wins.
            if (isFolderPanelView() && !pendingPanelTitle.isEmpty())
                headerModel->setFolderName(pendingPanelTitle);
        }
    } else if (pendingEveryLibraryAtStartup) {
        // The library is loaded, so the page and the panel can be built: entering the list
        // earlier would need the models this load creates. The window was left on every
        // library, so the library panel says every one and not the library this load was about.
        pendingEveryLibraryAtStartup = false;
        const bool deleted = pendingTrashAtStartup;
        pendingTrashAtStartup = false;
        {
            const QSignalBlocker blocker(selectedLibrary);
            selectedLibrary->setCurrentIndex(deleted ? selectedLibrary->trashIndex() : 0);
        }
        if (deleted) {
            setTrashScope(true);
            setUnifiedMode(true);
        } else {
            setLibraryScope(std::nullopt);
            // A view that browses folders roots at the page of them: it is built below,
            // when the panel has the rows of every library.
            pendingDirectoryPage = panelMode != YACReader::FolderPanelMode::AllItems;
        }
    }
    pendingPanelTitle.clear();

    // The view decides what the panel lists and what the content area shows, and both need
    // the models that were just loaded.
    if (panelMode == YACReader::FolderPanelMode::AllItems && !unifiedMode) {
        setUnifiedMode(true); // enters the list and applies the panel model
    }

    applyFolderPanelModel();

    // locate-in-library: the folder the reader asked for is on screen now, so its row can
    // be selected and marked. A load of another library drops the request instead of
    // revealing a row of a folder that is not the one it opened.
    if (pendingLocateComic.has_value()) {
        const auto pending = *pendingLocateComic;
        pendingLocateComic.reset();
        if (foldersModel->getDatabase() == LibraryPaths::libraryDataPath(pending.libraryPath))
            revealComicInCurrentFolder(pending.comicId);
    }

    // A page that waited for this load: the panel now has the rows it is built from.
    if (pendingDirectoryPage) {
        pendingDirectoryPage = false;
        showDirectoryPage();
    }

    // a load that did not leave the mode (a normal library) is one library again
    updateLibraryActionText();
}

void LibraryWindow::applyLibraryReadOnly(bool readOnly)
{
    if (readOnly) {
        actions.updateLibraryAction->setDisabled(true);
        actions.recoverLibraryAccessAction->setDisabled(true);
        actions.repairLibraryAction->setDisabled(true);
        actions.openContainingFolderAction->setDisabled(true);
        actions.rescanLibraryForXMLInfoAction->setDisabled(true);

        setComicActionsDisabled(true);
#ifndef Q_OS_MACOS
        actions.toggleFullScreenAction->setEnabled(true);
#endif
    }
    // The library being read-only means its root is empty, which is the one case
    // where clearing its contents is what the reader may want.
    actions.emptyLibraryAction->setEnabled(readOnly);
    importedCovers = readOnly;
}

void LibraryWindow::recheckLibraryReadOnly()
{
    // The read-only answer is a fact about the disk at one moment, and the disk
    // comes back (a drive plugged in, a share mounted, a folder moved back). It
    // is asked again whenever a menu that can offer the update opens, instead of
    // staying latched from the load that saw the folder empty (U9).
    if (!libraryModelsLoaded)
        return;
    const auto libraryName = loadedLibraryName();
    if (libraryName.isEmpty())
        return;
    const auto libraryPath = libraries.getPath(libraryName);
    if (libraryPath.isEmpty())
        return;

    const bool hasContent = LibraryPaths::libraryRootHasContent(libraryPath);
    const bool readOnly = !hasContent;
    if (readOnly != importedCovers) {
        if (!readOnly) {
            // The load path enables these before it applies the decision; lifting it
            // later has to do the same, in the same order.
            actions.disableLibrariesActions(false);
            actions.disableFoldersActions(foldersModel->rowCount(QModelIndex()) == 0 && !panelListsDirectories());
            setComicActionsDisabled(false);
        }
        applyLibraryReadOnly(readOnly);
    }
    // The last word: clearing is for a root that is there and empty. A drive that
    // vanished is not an empty library, and its database would go with a clear.
    actions.emptyLibraryAction->setEnabled(readOnly && QFileInfo(libraryPath).isDir());
}

void LibraryWindow::showLibraryManagementOnly()
{
    libraryModelsLoaded = false;
    contentViewsManager->comicsView->setModel(nullptr);
    foldersView->setModel(nullptr);
    listsView->setModel(nullptr);
    actions.disableAllActions();
    actions.renameLibraryAction->setEnabled(true);
    actions.removeLibraryAction->setEnabled(true);
    actions.restoreLibraryAction->setEnabled(true);
    actions.recoverLibraryAccessAction->setEnabled(true);
    actions.repairLibraryDatabaseAction->setEnabled(true);
}

void LibraryWindow::setLocalServer(YACReaderLocalServer *server)
{
    localServer = server;

    // unified-library: the window enters the mode while it is being built (start in All
    // libraries), before main() hands the server over, so the provider could not be
    // installed then. Without it the reader falls back to the folder order.
    if (unifiedMode)
        installUnifiedSiblingsProvider();
    if (unifiedMode)
        installUnifiedTypeProvider();
    if (unifiedMode)
        installUnifiedRandomProvider();

    // history: the reader has no library of its own, so the window answers for it
    installHistoryProvider();

    // page-edit: the reader writes an edited copy and asks for its folder to be scanned
    installRegisterComicProvider();

    // locate-in-library: the reader asks the window to show a comic in its folder
    installLocateComicProvider();
}

namespace {

// The rows of a page of the unified order, with the library root and legacy id of each one.
// `position` is where `comicId` ended up; false when it is not part of the rows any more.
bool fillUnifiedSiblings(const QList<UnifiedLibrary::LibraryRef> &libraries,
                         const QList<UnifiedLibrary::RowRef> &rows,
                         quint64 libraryId, qint64 comicId,
                         UnifiedSiblings &siblings)
{
    if (rows.isEmpty())
        return false;

    const auto loaded = UnifiedLibrary::loadRows(libraries, rows);

    siblings.comics.reserve(loaded.size());
    siblings.roots.reserve(loaded.size());
    siblings.libraryIds.reserve(loaded.size());

    for (const auto &row : loaded) {
        // a placeholder has no file, so it is not something the reader can open
        if (row.placeholder)
            continue;

        const auto &library = libraries.at(row.row.libraryIndex);
        if (row.row.comicId == comicId && library.legacyId == libraryId)
            siblings.position = static_cast<qint32>(siblings.comics.size());

        siblings.comics.append(row.comic);
        siblings.roots.append(library.path);
        siblings.libraryIds.append(library.legacyId);
    }

    return siblings.position >= 0;
}

// Runs on the window thread: the order and the search results are not shared with the
// server worker.
std::optional<UnifiedSiblings> makeUnifiedSiblings(UnifiedLibrary::Session *session,
                                                   const QList<UnifiedLibrary::ComicRow> &searchRows,
                                                   quint64 libraryId, qint64 comicId, bool searchOrder)
{
    const UnifiedLibrary::Timing timing("answer the reader with the comics around one");

    if (session == nullptr || !session->hasOrder())
        return std::nullopt;

    const auto libraries = session->libraries();
    QList<UnifiedLibrary::RowRef> rows;

    if (searchOrder) {
        rows.reserve(searchRows.size());
        for (const auto &row : searchRows)
            rows.append(row.row);
    } else {
        quint32 libraryIndex = 0;
        bool known = false;
        for (qsizetype index = 0; index < libraries.size(); ++index) {
            if (libraries.at(index).legacyId == libraryId) {
                libraryIndex = static_cast<quint32>(index);
                known = true;
                break;
            }
        }
        if (!known)
            return std::nullopt;

        // A comic opened from a search result is not on the page on screen, so the page it
        // belongs to is the one the reader follows.
        const int index = session->pager().indexOf(UnifiedLibrary::RowRef { libraryIndex, comicId });
        if (index < 0)
            return std::nullopt;

        rows = session->pager().rowsAround(index);
    }

    UnifiedSiblings siblings;
    if (!fillUnifiedSiblings(libraries, rows, libraryId, comicId, siblings))
        return std::nullopt;

    return siblings;
}

// Runs on the window thread, like makeUnifiedSiblings: the order the reader follows only
// exists here. The database read and the draw happen afterwards on the server worker, so a
// large library never blocks the window.
std::optional<UnifiedLibrary::RandomCandidate> makeUnifiedRandomCandidate(UnifiedLibrary::Session *session,
                                                                          const QList<UnifiedLibrary::ComicRow> &searchRows,
                                                                          quint64 libraryId, qint64 comicId, bool searchOrder)
{
    const UnifiedLibrary::Timing timing("pick a random comic for the reader");

    if (session == nullptr || !session->hasOrder())
        return std::nullopt;

    const auto libraries = session->libraries();

    // The current comic is excluded by (library, comic id), so its index has to be known.
    quint32 currentLibraryIndex = 0;
    bool known = false;
    for (qsizetype index = 0; index < libraries.size(); ++index) {
        if (libraries.at(index).legacyId == libraryId) {
            currentLibraryIndex = static_cast<quint32>(index);
            known = true;
            break;
        }
    }

    UnifiedLibrary::RandomCandidate candidate;
    candidate.libraries = libraries;
    candidate.exclude = UnifiedLibrary::RowRef { currentLibraryIndex, comicId, 0, UnifiedLibrary::RowKind::Comic };

    if (searchOrder) {
        // a search is a list of rows of its own, and the reader is reading that one
        candidate.rows.reserve(searchRows.size());
        for (const auto &row : searchRows)
            candidate.rows.append(row.row);
    } else {
        if (!known)
            return std::nullopt;
        candidate.rows = session->pager().rows();
    }

    return candidate;
}

}

void LibraryWindow::installUnifiedSiblingsProvider()
{
    if (localServer == nullptr)
        return;

    localServer->setUnifiedSiblingsProvider([this](quint64 libraryId, qint64 comicId, YACReader::OpenComicSource::Source source) -> std::optional<UnifiedSiblings> {
        const bool searchOrder = source == YACReader::OpenComicSource::UnifiedSearch;

        if (QThread::currentThread() == thread()) {
            // The session holds whatever list is on screen: it cannot answer for the other one.
            if ((source == YACReader::OpenComicSource::Trash) != trashScope)
                return std::nullopt;
            return makeUnifiedSiblings(unifiedSession, unifiedSearchRows, libraryId, comicId, searchOrder);
        }

        // The provider runs on the connection thread, and the order lives here.
        const UnifiedLibrary::Timing timing("wait for the window to answer with the comics around one");
        std::optional<UnifiedSiblings> answer;
        QMetaObject::invokeMethod(
                this, [&] {
                    if ((source == YACReader::OpenComicSource::Trash) == trashScope)
                        answer = makeUnifiedSiblings(unifiedSession, unifiedSearchRows, libraryId, comicId, searchOrder);
                },
                Qt::BlockingQueuedConnection);
        return answer;
    });
}

void LibraryWindow::clearUnifiedSiblingsProvider()
{
    if (localServer != nullptr)
        localServer->setUnifiedSiblingsProvider({ });
}

void LibraryWindow::installUnifiedTypeProvider()
{
    if (localServer == nullptr)
        return;

    localServer->setUnifiedTypeProvider([this]() -> std::optional<YACReader::FileType> {
        if (QThread::currentThread() == thread())
            return unifiedMode ? unifiedTypeOverride : std::nullopt;

        // the provider runs on the connection thread, and the override lives here
        std::optional<YACReader::FileType> type;
        QMetaObject::invokeMethod(this, [&] { type = unifiedMode ? unifiedTypeOverride : std::nullopt; }, Qt::BlockingQueuedConnection);
        return type;
    });
}

void LibraryWindow::clearUnifiedTypeProvider()
{
    if (localServer != nullptr)
        localServer->setUnifiedTypeProvider({ });
}

void LibraryWindow::installHistoryProvider()
{
    if (localServer == nullptr)
        return;

    localServer->setHistoryProvider([this](quint64 libraryId, int offset, int limit) -> std::optional<HistoryAnswer> {
        // One library id is what the reader is showing; 0 asks for every library, which is what
        // the history panel's second tab shows.
        const QList<qulonglong> libraries = libraryId == 0 ? QList<qulonglong>() : QList<qulonglong> { libraryId };

        const auto makeAnswer = [&libraries, offset, limit]() -> std::optional<HistoryAnswer> {
            const auto rows = DBHelper::history(libraries, limit, offset);
            HistoryAnswer answer;
            answer.comics.reserve(rows.size());
            answer.roots.reserve(rows.size());
            answer.libraryIds.reserve(rows.size());
            answer.coverPaths.reserve(rows.size());
            answer.libraryNames.reserve(rows.size());
            for (const auto &row : rows) {
                answer.comics.append(row.comic);
                answer.roots.append(row.libraryPath);
                answer.libraryIds.append(row.libraryId);
                answer.coverPaths.append(row.coverPath);
                answer.libraryNames.append(DBHelper::getLibraries().getName(static_cast<int>(row.libraryId)));
            }
            return answer;
        };

        if (QThread::currentThread() == thread())
            return makeAnswer();

        // The provider runs on the connection thread, and the libraries belong to the window.
        std::optional<HistoryAnswer> answer;
        QMetaObject::invokeMethod(this, [&] { answer = makeAnswer(); }, Qt::BlockingQueuedConnection);
        return answer;
    });
}

void LibraryWindow::installRegisterComicProvider()
{
    if (localServer == nullptr)
        return;

    localServer->setRegisterComicProvider([this](quint64 libraryId, const QString &libraryRoot, qulonglong folderId,
                                                 const QString &path, qint64 sourceComicInfoId,
                                                 bool inheritMetadata, bool inheritLists, QString *error) -> bool {
        const auto fail = [error](const QString &message) {
            if (error != nullptr)
                *error = message;
            return false;
        };

        // A library id is only meaningful while the process that handed it out is
        // running, so the root the reader sent is the first thing to match.
        QString libraryName;
        QString libraryPath;
        for (const auto &library : libraries.getLibraries()) {
            if (QDir::cleanPath(library.getPath()).compare(QDir::cleanPath(libraryRoot), Qt::CaseInsensitive) == 0) {
                libraryName = library.getName();
                libraryPath = library.getPath();
                break;
            }
        }
        if (libraryName.isEmpty()) {
            const auto loaded = DBHelper::getLibraries();
            const QString byId = loaded.getPath(int(libraryId));
            if (!byId.isEmpty() && (libraryRoot.isEmpty() || QDir::cleanPath(byId).compare(QDir::cleanPath(libraryRoot), Qt::CaseInsensitive) == 0)) {
                libraryPath = byId;
                libraryName = loaded.getName(int(libraryId));
            }
        }
        if (libraryName.isEmpty() || libraryPath.isEmpty())
            return fail(QStringLiteral("The file does not belong to any open library."));

        // The file has to sit inside the library, and the folder has to be one of
        // its own: `LibraryCreator::updateFolder` resolves the id again, but a path
        // outside the root would be rejected only after the scan was set up.
        const QString relative = QDir(libraryPath).relativeFilePath(path);
        if (relative.isEmpty() || relative.startsWith(QStringLiteral("..")) || QDir::isAbsolutePath(relative))
            return fail(QStringLiteral("The file is outside the library."));

        // The scan identifies the copy by the path it computes while walking the
        // folder: a leading slash and '/' separators, relative to the root.
        CopyInheritance inherit;
        inherit.sourceComicInfoId = sourceComicInfoId;
        inherit.copyRelativePath = QDir::cleanPath(QStringLiteral("/") + QDir::fromNativeSeparators(relative));
        inherit.metadata = inheritMetadata;
        inherit.lists = inheritLists;

        if (libraryManagementCoordinator == nullptr)
            return fail(QStringLiteral("The library is not ready."));

        // The scan lives on the window thread; the provider runs on the connection
        // thread.
        const auto start = [this, &libraryName, &libraryPath, folderId, inherit] {
            return libraryManagementCoordinator->updateFolderOfLibrary(libraryName, libraryPath, folderId, inherit);
        };
        bool accepted = false;
        if (QThread::currentThread() == thread()) {
            accepted = start();
        } else {
            QMetaObject::invokeMethod(this, [&accepted, &start] { accepted = start(); }, Qt::BlockingQueuedConnection);
        }

        if (!accepted)
            return fail(QStringLiteral("The library is busy or the folder no longer exists."));
        return true;
    });
}

void LibraryWindow::installLocateComicProvider()
{
    if (localServer == nullptr)
        return;

    localServer->setLocateComicProvider([this](quint64 libraryId, const QString &libraryRoot,
                                               qulonglong comicId, const QString &comicPath,
                                               QString *error) -> bool {
        Q_UNUSED(comicPath)

        // The provider runs on the connection thread; the window is the only side that can
        // navigate. The reader sends its root with the id, because a legacy id is only
        // meaningful while the process that handed it out is running.
        const auto locate = [this, libraryId, &libraryRoot, comicId, error] {
            QString path = libraryRoot;
            if (path.isEmpty())
                path = libraries.getPath(static_cast<int>(libraryId));
            return locateComicInLibrary(path, comicId, error);
        };

        if (QThread::currentThread() == thread())
            return locate();

        bool shown = false;
        QMetaObject::invokeMethod(this, [&shown, &locate] { shown = locate(); }, Qt::BlockingQueuedConnection);
        return shown;
    });
}

void LibraryWindow::installUnifiedRandomProvider()
{
    if (localServer == nullptr)
        return;

    localServer->setUnifiedRandomProvider([this](quint64 libraryId, qint64 comicId, YACReader::OpenComicSource::Source source) -> std::optional<UnifiedRandomComic> {
        const bool searchOrder = source == YACReader::OpenComicSource::UnifiedSearch;

        std::optional<UnifiedLibrary::RandomCandidate> candidate;
        if (QThread::currentThread() == thread()) {
            if ((source == YACReader::OpenComicSource::Trash) != trashScope)
                return std::nullopt;
            candidate = makeUnifiedRandomCandidate(unifiedSession, unifiedSearchRows, libraryId, comicId, searchOrder);
        } else {
            // the provider runs on the connection thread, and the order lives here
            const UnifiedLibrary::Timing timing("wait for the window to pick the random comic");
            QMetaObject::invokeMethod(
                    this, [&] {
                        if ((source == YACReader::OpenComicSource::Trash) == trashScope)
                            candidate = makeUnifiedRandomCandidate(unifiedSession, unifiedSearchRows, libraryId, comicId, searchOrder);
                    },
                    Qt::BlockingQueuedConnection);
        }

        if (!candidate || candidate->libraries.isEmpty())
            return std::nullopt;

        const auto preferences = YACReader::randomComicPreferences();
        const auto picked = UnifiedLibrary::pickRandomComic(*candidate, preferences, *QRandomGenerator::global());
        if (!picked || picked->libraryIndex >= static_cast<quint32>(candidate->libraries.size()))
            return std::nullopt;

        const auto &library = candidate->libraries.at(picked->libraryIndex);
        UnifiedRandomComic random;
        random.libraryId = library.legacyId;
        random.comicId = picked->comicId;
        random.rootPath = library.path;
        return random;
    });
}

void LibraryWindow::clearUnifiedRandomProvider()
{
    if (localServer != nullptr)
        localServer->setUnifiedRandomProvider({ });
}

QString LibraryWindow::libraryNameForDataPath(const QString &libraryDataPath) const
{
    for (const auto &library : libraries.getLibraries()) {
        if (LibraryPaths::libraryDataPath(library.getPath()) == libraryDataPath)
            return library.getName();
    }

    return { };
}

void LibraryWindow::selectFolder(qulonglong folderId)
{
    if (!unifiedMode)
        contentKind = ContentKind::Folder;

    if (folderId == FolderModel::RootFolderId) {
        navigationController->selectedFolder(QModelIndex());
        return;
    }

    const auto index = foldersModel->getIndexFromFolderId(folderId);
    if (index.isValid())
        navigationController->navigateToFolder(index);
}

void LibraryWindow::showInLibrary(const QString &libraryPath, qulonglong folderId)
{
    showFolderInLibrary(libraryPath, folderId, std::nullopt);
}

bool LibraryWindow::locateComicInLibrary(const QString &libraryPath, qulonglong comicId, QString *error)
{
    const auto failWith = [error](const QString &message) {
        if (error != nullptr)
            *error = message;
        return false;
    };

    if (comicId == 0)
        return failWith(tr("The library does not know this comic."));

    const QString libraryName = libraryNameForPath(libraryPath);
    if (libraryName.isEmpty())
        return failWith(tr("The comic does not belong to a library of this window."));

    // Read the folder from the comic's own library: it need not be the one that is loaded.
    const auto comic = DBHelper::getComicInfo(static_cast<qulonglong>(libraries.getId(libraryName)), comicId);
    if (!comic)
        return failWith(tr("The comic is no longer in this library."));

    showFolderInLibrary(libraries.getPath(libraryName), comic->file.folderId.value(), comicId);
    return true;
}

void LibraryWindow::showFolderInLibrary(const QString &libraryPath, qulonglong folderId, std::optional<qulonglong> comicId)
{
    const QString libraryName = libraryNameForPath(libraryPath);
    if (libraryName.isEmpty())
        return;

    raiseWindow();

    // Remember the row to reveal. It is taken only by the load this call starts, so a load
    // of another source cannot reveal a comic of a folder it did not open.
    pendingLocateComic.reset();
    if (comicId.has_value())
        pendingLocateComic = PendingLocate { libraries.getPath(libraryName), *comicId };

    // Showing the folder of a comic is the path tree of its library, which also puts the
    // library panel on that library: the user asked for this one.
    panelMode = YACReader::FolderPanelMode::PathTree;
    settings->setValue(FOLDER_PANEL_MODE, static_cast<int>(panelMode));
    actions.syncFolderPanelMode(panelMode);

    // Leave the list without going back to the library it came from: the target is the one
    // of the comic. teardownUnifiedList() puts the folder tree back in working order.
    if (unifiedMode) {
        unifiedMode = false;
        teardownUnifiedList();
    }
    if (trashScope)
        setTrashScope(false);
    if (historyPage.active)
        resetHistoryPager();
    if (librarySearchCoordinator != nullptr && librarySearchCoordinator->isSearching())
        librarySearchCoordinator->exitSearchMode();
    directoryPageActive = false;
    pendingDirectoryPage = false;
    contentKind = ContentKind::Folder;

    setLibraryScope(libraryIndexForName(libraryName));
    {
        const QSignalBlocker blocker(selectedLibrary);
        const auto index = selectedLibrary->findText(libraryName);
        if (index >= 0)
            selectedLibrary->setCurrentIndex(index);
    }
    panelLibrary = libraryName;
    panelFolderId = folderId;

    // The folder model still belongs to the library that was loaded before, so ask it which
    // library it holds instead of the sidebar, which already points at the target.
    if (hasLoadedLibraryModels() && foldersModel->getDatabase() == LibraryPaths::libraryDataPath(libraryPath)) {
        applyFolderPanelModel();
        selectFolder(folderId);
        const auto pending = pendingLocateComic;
        pendingLocateComic.reset();
        if (pending.has_value())
            revealComicInCurrentFolder(pending->comicId);
        return;
    }

    pendingUnifiedFolder = std::make_pair(libraryPath, folderId);
    libraryManagementCoordinator->loadLibrary(libraryName);
}

void LibraryWindow::raiseWindow()
{
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
    if (auto *handle = windowHandle())
        handle->requestActivate();
}

void LibraryWindow::revealComicInCurrentFolder(qulonglong comicId)
{
    if (comicId == 0 || comicsModel == nullptr || contentViewsManager == nullptr)
        return;

    const auto index = comicsModel->getIndexFromId(comicId);
    if (!index.isValid()) {
        // The folder is still the best answer; the reader is not blocked by this notice.
        QTimer::singleShot(0, this, [this] {
            QMessageBox::information(this,
                                     tr("Locate in library"),
                                     tr("The comic is not in this folder any more."));
        });
        return;
    }

    contentViewsManager->revealComic(index);
}

YACReader::FolderPanelMode LibraryWindow::folderPanelMode() const
{
    return panelMode;
}

void LibraryWindow::setFolderPanelMode(YACReader::FolderPanelMode mode)
{
    traceViewState("setFolderPanelMode");
    if (mode == panelMode) {
        // Choosing the view that is on while the history is showing means "show it again".
        if (mode == YACReader::FolderPanelMode::AllItems && unifiedMode && historyPage.active) {
            leaveHistory();
            return;
        }
        if (contentMatchesPanelMode())
            return;

        // The panel already names this view, but the content does not: the page on screen is
        // not the one this view names. Put the content back to what the panel says instead of
        // ignoring the click.
        if (mode == YACReader::FolderPanelMode::AllItems) {
            // The view that is already on is chosen again: it is the whole Trash again.
            if (trashScope)
                clearTrashNarrowing();
            setUnifiedMode(true);
            if (unifiedMode && historyPage.active)
                leaveHistory();
            else if (unifiedMode)
                // The trash rows and their title belong to the page that is
                // leaving; the no-order branch puts up the empty list and the
                // all-libraries indexing title while the rebuild runs.
                showUnifiedPage();
            applyFolderPanelModel();
        } else if (unifiedMode) {
            setUnifiedMode(false);
        } else {
            applyFolderPanelModel();
            showDirectoryPage();
        }
        return;
    }

    const auto previous = panelMode;

    // The view that is still on answers what is on screen, before the new one is stored.
    const auto previousFolder = previous == YACReader::FolderPanelMode::AllItems
            ? QModelIndex()
            : getCurrentFolderIndex();
    const bool wasDirectoryPage = directoryPageActive;

    panelMode = mode;
    settings->setValue(FOLDER_PANEL_MODE, static_cast<int>(mode));
    actions.syncFolderPanelMode(mode);

    // The Trash page answers all three views: choosing one changes the panel and keeps the
    // page. The sidebar (a library, or All libraries) is the way out, not the toolbar.
    if (trashScope) {
        // All items is every waiting comic, not the library or directory the panel was on:
        // neither row is on screen in that view to show the narrowing, so both are dropped.
        if (mode == YACReader::FolderPanelMode::AllItems)
            clearTrashNarrowing();

        // A load that landed under the Trash can have left the page off; entering the list
        // again reads the content the scope names, which is still the trash.
        if (!unifiedMode) {
            setUnifiedMode(true);
            return;
        }

        applyFolderPanelModel();
        showUnifiedPage();
        updateUnifiedPageTitle();
        return;
    }

    if (mode == YACReader::FolderPanelMode::AllItems) {
        setUnifiedMode(true); // enters the list and applies the panel model
        // The list can already be on (the Trash entry, the reading history), and entering
        // it again returns early: the panel line this view requires is applied here as well.
        applyFolderPanelModel();
        return;
    }

    if (previous == YACReader::FolderPanelMode::AllItems) {
        setUnifiedMode(false); // shows a folder again, and the panel with it
        return;
    }

    // A folder was on screen and stays: the new view only changes how the panel lists it.
    if (previousFolder.isValid()) {
        if (panelLibrary.isEmpty())
            panelLibrary = loadedLibraryName();
        panelFolderId = previousFolder.data(FolderModel::IdRole).toULongLong();
    }

    applyFolderPanelModel();

    // A view whose folders are the page shows them as cards: the folder that was on screen is
    // not what the view asks for, so the rest of this only runs for the path tree of one
    // library.
    if (folderPanelPage() != UnifiedLibrary::ContentPage::None) {
        showDirectoryPage();
        return;
    }

    // Leaving a page for the path tree of one library: the page was not a folder, so the
    // folder the panel was on (or the root) is what the tree shows.
    if (wasDirectoryPage) {
        directoryPageActive = false;
        if (panelFolderId == 0)
            panelFolderId = FolderModel::RootFolderId;
        selectFolder(panelFolderId);
        return;
    }

    if (libraryScope.has_value() && mode == YACReader::FolderPanelMode::PathTree)
        selectFolder(panelFolderId); // the tree of one library: the open folder is its row
    else if (!panelLibrary.isEmpty())
        selectDirectoryRow(panelLibrary, panelFolderId);
}

void LibraryWindow::createDirectoriesModel()
{
    if (directoriesModel != nullptr)
        return;

    directoriesModel = new UnifiedLibrary::DirectoryModel(this);

    // The search box filters the panel. A folder keeps the library row that leads to it, so
    // a match deep in the tree does not hide the tree that holds it.
    directoriesProxy = new QSortFilterProxyModel(this);
    directoriesProxy->setSourceModel(directoriesModel);
    directoriesProxy->setFilterRole(Qt::DisplayRole);
    directoriesProxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    directoriesProxy->setRecursiveFilteringEnabled(true);
}

bool LibraryWindow::panelListsDirectories() const
{
    // All directories lists the folders of every library, and the all-libraries path tree
    // does too: both are the directories model. The path tree of one library is the folder
    // tree that is loaded, which the panel plan answers.
    return folderPanelPlan().kind == UnifiedLibrary::PanelPlan::Kind::Directories;
}

bool LibraryWindow::contentMatchesPanelMode() const
{
    switch (panelMode) {
    case YACReader::FolderPanelMode::AllItems:
        // The Trash page is a list of its own, but its panel answers the All items view as it
        // answers the two directory views. Choosing a view never leaves the Trash; only the
        // sidebar (a library, or All libraries) does.
        return contentKind == ContentKind::AllItems || contentKind == ContentKind::Trash;
    case YACReader::FolderPanelMode::AllDirectories:
    case YACReader::FolderPanelMode::PathTree:
        // A folder, a page of folders, the state before anything is loaded, or the Trash page,
        // whose panel is the directories model in both views.
        return contentKind == ContentKind::Folder || contentKind == ContentKind::FolderPage || contentKind == ContentKind::None || contentKind == ContentKind::Trash;
    }
    return false;
}

QString LibraryWindow::logFilePath() const
{
    return YACReader::getSettingsPath() + QStringLiteral("/yacreaderlibrary.log");
}

void LibraryWindow::traceViewState(const char *where) const
{
    QLOG_TRACE() << "view:" << where
                 << "panel" << static_cast<int>(panelMode)
                 << "content" << static_cast<int>(contentKind)
                 << "trash" << trashScope
                 << "unified" << unifiedMode
                 << "history" << historyPage.active
                 << "scope" << libraryScopePath;
}

void LibraryWindow::applyFolderPanelModel()
{
    const auto plan = folderPanelPlan();

    if (plan.kind == UnifiedLibrary::PanelPlan::Kind::AllItemsRow) {
        // The comics of the page are the grid, so the panel lists one fake directory row that
        // names it. The row is drawn by the folder panel itself, with the collection icon, so
        // it has the row height and the indent of a folder. It is not selectable: it opens
        // nothing, and clicking it must not look like opening a folder.
        createDirectoriesModel();
        const auto &theme = ThemeManager::instance().getCurrentTheme();
        directoriesModel->setIcons(theme.navigationTree.folderIcon, theme.sidebarIcons.libraryIcon, theme.sidebarIcons.allItemsIcon, theme.sidebarIcons.trashIcon);

        UnifiedLibrary::DirectoryRow row;
        row.name = plan.rowNamesHistory ? tr("Reading history") : actions.allItemsModeAction->text();
        row.isAllItems = true;
        directoriesModel->setRows({ row });

        // The search box filters the directories while the panel lists them. This row is the
        // whole page, so it is set on the source model: a filter left from another view cannot
        // hide it.
        foldersView->setModel(directoriesModel);
        foldersView->show();
        foldersView->setAcceptDrops(false);
        return;
    }

    foldersView->show();
    foldersView->setAcceptDrops(true);

    if (plan.kind == UnifiedLibrary::PanelPlan::Kind::FolderTree) {
        // The path tree of one library: the folder tree that is loaded, exactly as the folder
        // panel always listed it. No directory scan and no unified list take part.
        foldersView->setModel(foldersModelProxy);
        return;
    }

    createDirectoriesModel();
    foldersView->setModel(directoriesProxy);
    if (plan.readDirectories)
        reloadDirectoryRows();
}

UnifiedLibrary::PanelPlan LibraryWindow::folderPanelPlan() const
{
    return UnifiedLibrary::planPanel(folderPanelInput());
}

UnifiedLibrary::PanelInput LibraryWindow::folderPanelInput() const
{
    UnifiedLibrary::PanelInput input;

    switch (panelMode) {
    case YACReader::FolderPanelMode::PathTree:
        input.view = UnifiedLibrary::PanelView::PathTree;
        break;
    case YACReader::FolderPanelMode::AllDirectories:
        input.view = UnifiedLibrary::PanelView::AllDirectories;
        break;
    case YACReader::FolderPanelMode::AllItems:
        input.view = UnifiedLibrary::PanelView::AllItems;
        break;
    }

    input.everyLibrary = !libraryScope.has_value();
    input.historyActive = historyPage.active;
    input.trash = trashScope;

    return input;
}

UnifiedLibrary::ContentPage LibraryWindow::folderPanelPage() const
{
    return UnifiedLibrary::contentPage(folderPanelInput());
}

QList<GridListCard> LibraryWindow::directoryCards() const
{
    QList<GridListCard> cards;
    if (directoriesModel == nullptr)
        return cards;

    const auto page = folderPanelPage();
    if (page == UnifiedLibrary::ContentPage::None)
        return cards;

    // The page is the panel's own rows, read once into cards: no database is opened and no
    // cover is looked up here. `cardCount()` is the size of the page, so the number of cards
    // is the number of folders the panel lists.
    const auto &theme = ThemeManager::instance().getCurrentTheme();
    const auto libraryIcon = theme.sidebarIcons.libraryIconUrl;

    const bool libraries = page == UnifiedLibrary::ContentPage::Libraries;
    cards.reserve(directoriesModel->rowCount() + 32);

    directoriesModel->forEachRow([&](const UnifiedLibrary::DirectoryRow &row) {
        if (libraries) {
            // the root of every library is a library card
            if (!row.isLibraryRoot)
                return;
        } else {
            // the folders that hold comics; a library root earns a card only when it holds
            // comics itself, which is what the directory model already decided by its
            // comic count
            if (row.isLibraryRoot && row.comicCount == 0)
                return;
        }

        GridListCard card;
        card.kind = GridListCard::Directory;
        card.name = row.name;
        card.libraryPath = row.libraryPath;
        card.folderId = row.folderId;
        card.isLibraryRoot = row.isLibraryRoot;
        if (!row.coverHash.isEmpty()) {
            // The cover the folder shows comes with the row, so the page reads no cover of its
            // own: the library keeps `firstChildHash` up to date for its folder grid.
            card.cover = QUrl::fromLocalFile(
                    LibraryPaths::coverPathFromLibraryDataPath(LibraryPaths::libraryDataPath(row.libraryPath), row.coverHash));
        }
        if (card.isLibraryRoot) {
            card.icon = libraryIcon;
        } else if (!libraryScope.has_value()) {
            // A folder among the folders of every library says which library it belongs to;
            // with one library in scope every card would repeat the same name.
            card.subtitle = row.libraryName;
        }
        cards.append(card);
    });

    return cards;
}

void LibraryWindow::showDirectoryPage()
{
    if (trashScope || unifiedMode || !panelListsDirectories() || directoriesModel == nullptr)
        return;

    const auto page = folderPanelPage();
    if (page == UnifiedLibrary::ContentPage::None)
        return;

    pendingDirectoryPage = false;

    // Home pressed on the page that is already on screen: the cards did not change, and a
    // reset of the grid for the same rows is the one cost worth skipping. The content has to
    // be the page already: another view can have left the same rows behind.
    if (contentKind == ContentKind::FolderPage && directoryPageActive && directoryPageKind == page && directoryPageRevision == directoriesModel->revision())
        return;

    contentKind = ContentKind::FolderPage;
    directoryPageActive = true;
    directoryPageKind = page;
    directoryPageRevision = directoriesModel->revision();

    // The page is not a row of the panel: nothing is open, and the folder actions have no
    // folder to act on until a card is opened. Clearing the row must not open the first one.
    if (auto *selection = foldersView->selectionModel()) {
        const QSignalBlocker blocker(selection);
        selection->clear();
        selection->setCurrentIndex(QModelIndex(), QItemSelectionModel::NoUpdate);
    }

    const auto cards = directoryCards();
    auto *grid = contentViewsManager->gridView();
    if (cards.isEmpty()) {
        // a page with nothing to open says so instead of showing an empty grid
        if (!libraryScope.has_value())
            contentViewsManager->showEmptyUnifiedLibrary();
        else
            contentViewsManager->showEmptyFolder();
        grid->setListCards({ });
        setComicActionsDisabled(true);
    } else {
        grid->setListCards(cards);
        contentViewsManager->showFoldersOnlyGrid();
        setComicActionsDisabled(true);
    }

    // Home is the root of this page: it stays available even when the library that happens
    // to be loaded has no folders of its own, because the page may list the folders of
    // another library.
    actions.setRootIndexAction->setEnabled(true);

    // The title names the page, not a folder: the page is the root of the view, and leaving
    // it for a folder replaces the title with that folder's.
    QString title;
    if (page == UnifiedLibrary::ContentPage::Libraries) {
        title = tr("All libraries");
    } else {
        title = actions.allDirectoriesModeAction->text();
        if (libraryScope.has_value() && !scopeLibraryName().isEmpty())
            title = scopeLibraryName() + QStringLiteral(" - ") + title;
    }
    headerModel->setFolderName(title);
    headerModel->setFolderNameToolTip({ });
    traceViewState("showDirectoryPage");
}

void LibraryWindow::openDirectoryCard(const QString &libraryPath, qulonglong folderId)
{
    if (directoriesModel == nullptr || !panelListsDirectories())
        return;

    const auto sourceIndex = directoriesModel->indexOfPath(libraryPath, folderId);
    if (!sourceIndex.isValid())
        return;

    // The panel follows the card, but a programmatic selection must not open the row a second
    // time: the card is the one that asked for this folder.
    selectDirectorySourceRow(sourceIndex);
    directoryPageActive = false;
    openDirectoryRow(directoriesProxy->mapFromSource(sourceIndex));
}

void LibraryWindow::reloadDirectoryRows()
{
    if (directoriesModel == nullptr || !panelListsDirectories())
        return;

    // The icons belong to the theme, which lives in the application, so the window hands
    // them over instead of the model reaching for them.
    const auto &theme = ThemeManager::instance().getCurrentTheme();
    directoriesModel->setIcons(theme.navigationTree.folderIcon, theme.sidebarIcons.libraryIcon, theme.sidebarIcons.allItemsIcon, theme.sidebarIcons.trashIcon);

    const auto plan = folderPanelPlan();

    UnifiedLibrary::DirectoryModel::LoadOptions options;
    options.content = libraryContent();
    // All directories answers "which folder has comics", the path tree shows the folders as
    // they are; the scope says which libraries are read, and a single library does not need
    // a row that names it again.
    options.onlyFoldersHoldingComics = panelMode == YACReader::FolderPanelMode::AllDirectories;
    // The Trash page reads every library even when one is in scope: the rows are the way to
    // switch between the trash of the libraries, so narrowing the page must not hide them.
    options.onlyLibrary = trashScope ? std::nullopt : libraryScope;
    options.includeLibraryRoot = plan.includeLibraryRoot;
    // The comic count per folder is only read by the flat list, which needs it to pick and
    // size its rows. The path tree shows no count, and counting every comic of every library
    // would turn a folder scan into a full table scan for nothing.
    options.readComicCounts = options.onlyFoldersHoldingComics;

    const auto libraries = UnifiedLibrary::libraryRefs(libraryContent());
    const bool flat = options.onlyFoldersHoldingComics;
    const quint32 first = options.onlyLibrary.value_or(0);
    const quint32 end = options.onlyLibrary.has_value()
            ? std::min(*options.onlyLibrary + 1, static_cast<quint32>(libraries.size()))
            : static_cast<quint32>(libraries.size());

    QList<UnifiedLibrary::DirectoryRow> rows;
    QStringList failed;
    for (quint32 index = first; index < end; ++index) {
        const auto &library = libraries.at(index);
        const auto key = directoryCacheKey(library, index, flat, plan.includeLibraryRoot);
        const auto stamp = UnifiedLibrary::libraryStamp(library);
        const auto cached = directoryCache.constFind(key);
        if (cached != directoryCache.constEnd() && cached->stamp == stamp) {
            rows.append(cached->rows);
            continue;
        }

        QList<UnifiedLibrary::DirectoryRow> read;
        const UnifiedLibrary::Timing timing("read the folders of a library");
        if (!UnifiedLibrary::DirectoryModel::loadLibrary(library, index, options, read)) {
            failed.append(library.name);
            continue;
        }

        directoryCache.insert(key, CachedDirectoryRows { stamp, read });
        rows.append(read);
    }

    dropMissingDirectoryCache();

    // The Trash page opens on its All libraries row: the row names the page that is on
    // screen, and the rows below it are the trash of each library.
    if (trashScope) {
        int trashedComics = 0;
        for (const auto &row : std::as_const(rows)) {
            // The flat list holds the library rows and their directories side by side; only
            // a library row carries the total, or the directories would count twice.
            if (row.isTrash && !row.isTrashDirectory)
                trashedComics += row.comicCount;
        }

        UnifiedLibrary::DirectoryRow allLibraries;
        allLibraries.name = tr("All libraries");
        allLibraries.folderId = 0;
        allLibraries.comicCount = trashedComics;
        allLibraries.isTrash = true;
        allLibraries.isAllLibrariesTrash = true;
        rows.prepend(allLibraries);
    }

    directoriesModel->setRows(rows);
    if (!failed.isEmpty())
        QLOG_WARN() << "the folder panel could not read:" << failed;

    applyDirectoryExpansion();

    // The page is built from these rows: a rebuild of the panel is a rebuild of its cards,
    // and there is no row to select because the page is not a folder.
    if (directoryPageActive) {
        showDirectoryPage();
        return;
    }

    if (trashScope) {
        // The scope and the restore directory name the row that is current: the All
        // libraries row when no library is chosen, the library row for its whole trash, and
        // the virtual directory row otherwise. The other rows stay on screen.
        selectTrashPanelRow();
    } else if (!panelLibrary.isEmpty()) {
        selectDirectoryRow(panelLibrary, panelFolderId);
    } else if (directoriesModel->rowCount() > 0) {
        selectDirectoryRow({ }, FolderModel::RootFolderId);
    }
}

QString LibraryWindow::directoryCacheKey(const UnifiedLibrary::LibraryRef &library, quint32 libraryIndex, bool flat, bool includeLibraryRoot) const
{
    // The index is part of the key because the rows name it: the panel and the unified list
    // read the library through it, so a list that was reordered has to be read again. The
    // name is part of it because the library row is labelled with it, and renaming a library
    // does not touch its database. The root flag is part of it because the two scopes shape
    // the same library differently: every library keeps its own row as the group header,
    // one library only adds it when the root holds comics itself.
    const auto shape = flat ? QStringLiteral("|flat") : QStringLiteral("|tree");
    const auto root = includeLibraryRoot ? QStringLiteral("|root") : QStringLiteral("|noroot");
    const auto content = library.content == UnifiedLibrary::Content::Trash ? QStringLiteral("|removed") : QStringLiteral("|comics");
    return library.path + '|' + library.name + '|' + QString::number(libraryIndex) + shape + root + content;
}

void LibraryWindow::dropMissingDirectoryCache()
{
    const auto libraries = UnifiedLibrary::libraryRefs();
    for (auto it = directoryCache.begin(); it != directoryCache.end();) {
        const bool known = std::any_of(libraries.cbegin(), libraries.cend(), [&it](const UnifiedLibrary::LibraryRef &library) {
            return it.key().startsWith(library.path + '|');
        });
        if (known)
            ++it;
        else
            it = directoryCache.erase(it);
    }
}

QModelIndex LibraryWindow::folderIndexFromPanelIndex(const QModelIndex &viewIndex) const
{
    if (!viewIndex.isValid() || !isFolderPanelView())
        return QModelIndex();

    if (foldersView->model() == foldersModelProxy)
        return foldersModelProxy->mapToSource(viewIndex);

    if (directoriesModel == nullptr || foldersView->model() != directoriesProxy)
        return QModelIndex();

    const auto row = directoriesModel->rowAt(directoriesProxy->mapToSource(viewIndex));
    if (row.folderId == 0 || row.isLibraryRoot)
        return QModelIndex();

    // A row of another library has no folder in the tree that is loaded, and acting on it
    // with the loaded library's database would hit the wrong folder.
    if (LibraryPaths::libraryDataPath(row.libraryPath) != foldersModel->getDatabase())
        return QModelIndex();

    return foldersModel->getIndexFromFolderId(row.folderId);
}

std::optional<FolderTarget> LibraryWindow::folderTargetFromPanelIndex(const QModelIndex &viewIndex) const
{
    if (!viewIndex.isValid() || directoriesModel == nullptr || foldersView->model() != directoriesProxy)
        return std::nullopt;

    const auto row = directoriesModel->rowAt(directoriesProxy->mapToSource(viewIndex));
    // a library root is a folder of its library too, and its type is the type of the library;
    // the entries that name a page instead of a folder have no type of their own
    if (row.folderId == 0 || row.isAllItems || row.isTrash || row.libraryPath.isEmpty())
        return std::nullopt;

    return FolderTarget { row.folderId, row.libraryPath };
}

std::optional<YACReader::FileType> LibraryWindow::folderTypeAt(qulonglong folderId, const QString &libraryPath) const
{
    if (folderId == 0 || libraryPath.isEmpty())
        return std::nullopt;

    const auto databasePath = YACReader::LibraryPaths::libraryDataPath(libraryPath);
    // The loaded tree already holds the type of this library, including a write made in this
    // session that another connection may not see yet.
    if (hasLoadedLibraryModels() && QDir::cleanPath(foldersModel->getDatabase()) == QDir::cleanPath(databasePath)) {
        if (const auto index = foldersModel->getIndexFromFolderId(folderId); index.isValid())
            return foldersModel->getFolder(index).type;
    }

    QString connectionName;
    std::optional<YACReader::FileType> type;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(databasePath);
        if (db.isValid() && db.isOpen()) {
            connectionName = db.connectionName();
            if (const auto folder = DBHelper::loadFolder(folderId, db))
                type = folder->type;
        }
    }
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);

    return type;
}

QModelIndex LibraryWindow::panelDropTarget(const QModelIndex &panelIndex) const
{
    if (!panelIndex.isValid() || !isFolderPanelView())
        return { };

    // The path tree of one library is the proxy the import already maps through.
    if (foldersView->model() == foldersModelProxy)
        return panelIndex;

    if (directoriesModel == nullptr || foldersView->model() != directoriesProxy)
        return { };

    const auto source = folderIndexFromPanelIndex(panelIndex);
    if (source.isValid())
        return foldersModelProxy->mapFromSource(source);

    // A row that no folder of the loaded library answers: the root row of another library, or
    // a row of a library that is not loaded. The import would write into the wrong database.
    const auto row = directoriesModel->rowAt(directoriesProxy->mapToSource(panelIndex));
    if (row.folderId != 0 && LibraryPaths::libraryDataPath(row.libraryPath) != foldersModel->getDatabase())
        QLOG_WARN() << "a file was dropped on a folder of another library:" << row.libraryPath;

    return { };
}

void LibraryWindow::selectDirectoryRow(const QString &libraryName, qulonglong folderId)
{
    if (directoriesModel == nullptr || !panelListsDirectories())
        return;

    // The row of the folder itself, or the first row of the library when the folder is not
    // listed (All directories only lists the folders that hold comics).
    auto sourceIndex = libraryName.isEmpty()
            ? directoriesModel->index(0, 0)
            : directoriesModel->indexOf(libraryName, folderId);
    if (!sourceIndex.isValid() && !libraryName.isEmpty())
        sourceIndex = directoriesModel->indexOf(libraryName, FolderModel::RootFolderId);

    selectDirectorySourceRow(sourceIndex);
}

void LibraryWindow::selectDirectorySourceRow(const QModelIndex &sourceIndex)
{
    if (!sourceIndex.isValid() || directoriesModel == nullptr)
        return;

    // A row inside a closed library has no index on screen yet: the parents are opened so
    // the row can be shown, like the path tree opens the folder it selects.
    for (auto parent = sourceIndex.parent(); parent.isValid(); parent = parent.parent())
        foldersView->expand(directoriesProxy->mapFromSource(parent));

    // The search box can hide the row: the proxy is the list on screen, so the source index
    // is mapped through it instead of being used as a row of its own.
    const auto index = directoriesProxy->mapFromSource(sourceIndex);
    const QSignalBlocker blocker(foldersView->selectionModel());
    foldersView->setCurrentIndex(index);
    if (index.isValid())
        foldersView->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void LibraryWindow::selectDirectoryFolderRow(qulonglong folderId)
{
    if (directoriesModel == nullptr || !panelListsDirectories() || !hasLoadedLibraryModels())
        return;

    // The folder card belongs to the library the content area is showing; the panel may list
    // every library, and a folder id alone would find the same id in another one.
    const auto libraryName = libraryNameForDataPath(foldersModel->getDatabase());
    if (libraryName.isEmpty())
        return;

    const auto sourceIndex = directoriesModel->indexOfPath(libraries.getPath(libraryName), folderId);
    if (!sourceIndex.isValid())
        return;

    const auto row = directoriesModel->rowAt(sourceIndex);
    selectDirectorySourceRow(sourceIndex);

    // The row names the folder the way the panel does, with its library and the path the
    // database has; the folder tree of the loaded library only knows the folder name.
    headerModel->setFolderName(row.isLibraryRoot
                                       ? row.libraryName
                                       : row.libraryName + QStringLiteral(" - ") + row.relativePath);
    headerModel->setFolderNameToolTip(row.relativePath);
}

void LibraryWindow::applyDirectoryExpansion()
{
    if (directoriesModel == nullptr || !panelListsDirectories())
        return;

    // The libraries the user opened stay open, and the ones they closed stay closed; a
    // library that was never touched is open, so the panel shows the folders it lists.
    const QScopedValueRollback<bool> guard(applyingDirectoryExpansion, true);
    for (int row = 0; row < directoriesModel->rowCount(); ++row) {
        const auto sourceIndex = directoriesModel->index(row, 0);
        const auto panelRow = directoriesModel->rowAt(sourceIndex);
        if (!panelRow.isLibraryRoot)
            continue;

        const auto index = directoriesProxy->mapFromSource(sourceIndex);
        if (collapsedLibraryRows.contains(panelRow.libraryName))
            foldersView->collapse(index);
        else
            foldersView->expand(index);
    }
}

void LibraryWindow::directoryRowExpanded(const QModelIndex &proxyIndex)
{
    if (applyingDirectoryExpansion || !panelListsDirectories())
        return;

    const auto row = directoriesModel->rowAt(directoriesProxy->mapToSource(proxyIndex));
    if (row.isLibraryRoot)
        collapsedLibraryRows.remove(row.libraryName);
}

void LibraryWindow::directoryRowCollapsed(const QModelIndex &proxyIndex)
{
    if (applyingDirectoryExpansion || !panelListsDirectories())
        return;

    const auto row = directoriesModel->rowAt(directoriesProxy->mapToSource(proxyIndex));
    if (row.isLibraryRoot)
        collapsedLibraryRows.insert(row.libraryName);
}

void LibraryWindow::folderPanelSelectionChanged(const QModelIndex &proxyIndex)
{
    if (suppressFolderPanelSelection || !proxyIndex.isValid())
        return;

    // The all-items row names the page that is already on screen. It is not a folder, so
    // choosing it opens nothing, and it does not keep the click either: a current row would
    // draw a focus rectangle around a place that cannot be opened.
    if (folderPanelPlan().kind == UnifiedLibrary::PanelPlan::Kind::AllItemsRow) {
        if (auto *selection = foldersView->selectionModel()) {
            const QSignalBlocker blocker(selection);
            selection->clear();
            selection->setCurrentIndex(QModelIndex(), QItemSelectionModel::NoUpdate);
        }
        return;
    }

    if (!isFolderPanelView())
        return;

    // The user chose a folder: the cards page is not what is on screen any more. It is
    // cleared before the row opens so a background refresh does not put it back.
    directoryPageActive = false;

    // The path tree of one library selects a row of the folder tree; every other view lists
    // directories with the library they belong to, so the row is opened from the directories
    // model.
    if (panelMode == YACReader::FolderPanelMode::PathTree && !panelListsDirectories()) {
        navigationController->selectedFolder(proxyIndex);
        return;
    }

    openDirectoryRow(proxyIndex);
}

void LibraryWindow::openDirectoryRow(const QModelIndex &proxyIndex)
{
    if (directoriesModel == nullptr || !panelListsDirectories())
        return;

    const auto row = directoriesModel->rowAt(directoriesProxy->mapToSource(proxyIndex));
    if (row.name.isEmpty())
        return;

    // A folder is what the content area shows from here on.
    directoryPageActive = false;
    // A page that was waiting for a load is not what this row asks for.
    pendingDirectoryPage = false;

    // The Trash page has no folder tree: the rows are the restore directories of the
    // libraries. The All libraries row brings every library back, a library row its whole
    // trash, and a directory row only the comics restored under that directory.
    if (trashScope) {
        const auto scope = row.isAllLibrariesTrash ? std::nullopt : std::optional<quint32>(row.libraryIndex);
        const auto directory = row.isTrashDirectory ? row.trashDirectory : QString();
        const bool scopeChanged = (libraryScope != scope);

        // The directory goes first: the library filter applies the order again, and it has
        // to see the directory the page was narrowed to.
        trashDirectory = directory;
        if (unifiedSession != nullptr)
            unifiedSession->setTrashDirectoryFilter(directory);

        if (scopeChanged)
            setLibraryScope(scope); // applies the panel and the library filter
        else if (panelListsDirectories())
            selectTrashPanelRow(); // only the selected row moves

        showUnifiedPage();
        // The title names the page and the scope: the library name alone would hide that
        // these are its trashed comics. `showUnifiedPage()` is a no-op while the history is
        // on screen, so the title is set here too.
        updateUnifiedPageTitle();
        return;
    }

    panelLibrary = row.libraryName;
    panelFolderId = row.isLibraryRoot ? FolderModel::RootFolderId : row.folderId;

    // The row names the library and the folder, which is more than the tree row can say.
    const auto title = row.isLibraryRoot
            ? row.libraryName
            : row.libraryName + QStringLiteral(" - ") + row.relativePath;

    // The row may belong to a library that is not loaded. Loading it keeps the view and the
    // scope - the sidebar names the scope, not the library of the folder - and the pending
    // folder is opened once it is.
    if (foldersModel->getDatabase() != LibraryPaths::libraryDataPath(row.libraryPath)) {
        pendingUnifiedFolder = qMakePair(row.libraryPath, panelFolderId);
        pendingPanelTitle = title;
        libraryManagementCoordinator->loadLibrary(row.libraryName);
        return;
    }

    if (panelFolderId == FolderModel::RootFolderId) {
        navigationController->selectedFolder(QModelIndex());
    } else {
        const auto folderIndex = foldersModel->getIndexFromFolderId(panelFolderId);
        if (folderIndex.isValid())
            navigationController->selectedFolder(foldersModelProxy->mapFromSource(folderIndex));
        else
            navigationController->loadFolderContent(QModelIndex());
    }

    headerModel->setFolderName(title);
    headerModel->setFolderNameToolTip(row.relativePath);
}

std::optional<quint32> LibraryWindow::libraryIndexForName(const QString &name) const
{
    const auto libraries = UnifiedLibrary::libraryRefs();
    for (quint32 index = 0; index < static_cast<quint32>(libraries.size()); ++index) {
        if (libraries.at(index).name == name)
            return index;
    }

    return std::nullopt;
}

std::optional<quint32> LibraryWindow::libraryIndexForPath(const QString &path) const
{
    const auto libraries = UnifiedLibrary::libraryRefs();
    for (quint32 index = 0; index < static_cast<quint32>(libraries.size()); ++index) {
        if (libraries.at(index).path == path)
            return index;
    }

    return std::nullopt;
}

QString LibraryWindow::scopeLibraryName() const
{
    if (!libraryScope.has_value())
        return { };

    const auto libraries = UnifiedLibrary::libraryRefs();
    if (*libraryScope >= static_cast<quint32>(libraries.size()))
        return { };

    return libraries.at(*libraryScope).name;
}

void LibraryWindow::setLibraryScope(std::optional<quint32> scope)
{
    const auto refs = UnifiedLibrary::libraryRefs();
    const auto path = scope.has_value() && *scope < static_cast<quint32>(refs.size())
            ? refs.at(*scope).path
            : QString();

    if (libraryScope == scope) {
        // the list may have moved under the same index; the identity follows it
        libraryScopePath = path;
        return;
    }

    libraryScope = scope;
    libraryScopePath = path;
    if (unifiedSession != nullptr)
        unifiedSession->setLibraryFilter(scope);

    // The panel lists the scope: one library's folders, or the folders of every library. It
    // is only rebuilt when the library it would read is the one that is loaded, because a
    // load that is on its way applies it when it lands.
    const auto scopePath = libraries.getPath(scopeLibraryName());
    const bool canRead = !scope.has_value() || (hasLoadedLibraryModels() && LibraryPaths::libraryDataPath(scopePath) == foldersModel->getDatabase());
    if (unifiedMode || canRead)
        applyFolderPanelModel();

    updateLibraryActionText();
}

void LibraryWindow::refreshLibraryScope()
{
    if (libraryScopePath.isEmpty()) {
        if (libraryScope.has_value())
            setLibraryScope(std::nullopt);
        return;
    }

    // The library is the same one by path, wherever the list put it. A path that is gone is
    // a library that was removed: the scope goes back to every library.
    setLibraryScope(libraryIndexForPath(libraryScopePath));
}

QString LibraryWindow::loadedLibraryName() const
{
    // The all-items list holds every library: there is no single one to name, unless the
    // scope is a library, which is the one on screen then.
    if (unifiedMode)
        return scopeLibraryName();

    // The all-libraries views open the folders of any library without moving the sidebar,
    // so the library that is loaded is not the answer of the sidebar there.
    if (!panelLibrary.isEmpty())
        return panelLibrary;

    return selectedLibrary->currentText();
}

void LibraryWindow::showFolderAfterUnifiedList()
{
    // The view that replaces the list can be a page of folders: it is built from the rows of
    // the panel, and no library has to be loaded for it.
    if (folderPanelPage() != UnifiedLibrary::ContentPage::None) {
        applyFolderPanelModel();
        showDirectoryPage();
        return;
    }

    // The folder to come back to: the scope library when the panel names one, otherwise the
    // library the last folder was in.
    auto target = scopeLibraryName();
    if (target.isEmpty())
        target = unifiedReturnLibrary;
    if (target.isEmpty())
        target = UnifiedLibrary::libraryRefs().value(0).name;

    const auto path = libraries.getPath(target);
    if (path.isEmpty()) {
        applyFolderPanelModel();
        return;
    }

    panelLibrary = target;
    if (panelFolderId == 0)
        panelFolderId = FolderModel::RootFolderId;

    if (hasLoadedLibraryModels() && foldersModel->getDatabase() == LibraryPaths::libraryDataPath(path)) {
        applyFolderPanelModel();
        selectFolder(panelFolderId);
        return;
    }

    // The sidebar keeps the scope, so a load in the all-libraries scope is a background one.
    pendingUnifiedFolder = qMakePair(path, panelFolderId);
    libraryManagementCoordinator->loadLibrary(target);
}

void LibraryWindow::setUnifiedMode(bool enabled)
{
    if (enabled == unifiedMode) {
        // The same mode asked for again while the history is on screen means "show the
        // list": the pinned sidebar entry doubles as the way out of the history page.
        if (enabled && historyPage.active)
            leaveHistory();
        return;
    }

    if (enabled) {
        enterUnifiedMode();
        return;
    }

    unifiedMode = false;
    teardownUnifiedList();

    // Back to a folder: the scope library when the panel names one, otherwise the library
    // the last folder was in. The sidebar keeps naming the scope, so it is not touched.
    showFolderAfterUnifiedList();
}

void LibraryWindow::enterUnifiedMode()
{
    if (unifiedSession == nullptr) {
        unifiedSession = new UnifiedLibrary::Session(pagedListPageSize(), this);

        // the order takes one full scan per library, so the first page has to wait for it
        connect(unifiedSession, &UnifiedLibrary::Session::progress, this, [this](int done, int total) {
            // A background refresh has a page on screen already: do not replace its title
            // with the indexing one.
            if (!unifiedMode || unifiedSession->hasOrder())
                return;
            // The page names what it is indexing: the trash comes from another table,
            // and would otherwise be announced as "all libraries".
            headerModel->setFolderName(trashScope
                                               ? tr("Trash - indexing %1/%2").arg(done).arg(total)
                                               : tr("All libraries - indexing %1/%2").arg(done).arg(total));
        });
        connect(unifiedSession, &UnifiedLibrary::Session::failedLibrariesChanged, this, [this](const QStringList &libraries) {
            unifiedFailedLibraries = libraries;
        });
        connect(unifiedSession, &UnifiedLibrary::Session::finished, this, [this](bool cancelled) {
            if (!unifiedMode || cancelled)
                return;

            // Text typed while the order was being built has to win over the page. The
            // field is the text: a search the reader cleared is not run again by a build
            // that finishes after it, which put its page back with an empty field.
            const auto pendingSearch = searchText();
            if (!pendingSearch.trimmed().isEmpty()) {
                unifiedSearchText = pendingSearch;
                unifiedSession->search(pendingSearch);
                return;
            }

            unifiedSearchText.clear();
            showUnifiedPage();
        });
        connect(unifiedSession, &UnifiedLibrary::Session::searchFinished, this, [this](const UnifiedLibrary::SearchResult &result) {
            if (!unifiedMode || result.cancelled)
                return;

            // A half-typed expression is not an empty result: keep the list that is on
            // screen and say why it did not change.
            if (result.invalidFilter) {
                headerModel->setFolderName(tr("All libraries - search expression is not complete"));
                return;
            }

            // The search reads every library; the panel's scope is what the window shows.
            auto rows = result.rows;
            if (libraryScope.has_value()) {
                rows.removeIf([this](const UnifiedLibrary::ComicRow &row) {
                    return row.row.libraryIndex != *libraryScope;
                });
            }
            // A search inside a restore directory shows what the page shows, not the whole
            // library. A row whose directory is not known yet is kept.
            if (trashScope && !trashDirectory.isEmpty()) {
                rows.removeIf([this](const UnifiedLibrary::ComicRow &row) {
                    return !unifiedSession->rowMatchesTrashDirectory(row.row);
                });
            }

            unifiedSearchActive = true;
            unifiedSearchRows = rows;
            contentKind = trashScope ? ContentKind::Trash : ContentKind::AllItems;
            unifiedComicsModel->setRows(unifiedSession->libraries(), rows,
                                        trashScope ? UnifiedLibrary::UnifiedComicModel::RowsKind::Trash
                                                   : UnifiedLibrary::UnifiedComicModel::RowsKind::Page);
            contentViewsManager->comicsView->setModel(comicsModel);
            if (rows.isEmpty())
                contentViewsManager->showNoSearchResults();
            else
                contentViewsManager->showComicsView();

            auto title = (trashScope ? tr("Trash") : tr("All libraries")) + tr(" - %1 results").arg(rows.size());
            if (result.saturated)
                title += tr(" (first %1 per library)").arg(SearchComicsLimit);
            headerModel->setFolderName(title);
            updatePager();
            setComicActionsDisabled(rows.isEmpty());
        });
    }

    // The library the list is entered from, taken before the list takes over: leaving goes
    // back to it. The view still answers for the previous state here.
    unifiedReturnLibrary = loadedLibraryName();
    if (unifiedReturnLibrary.isEmpty())
        unifiedReturnLibrary = UnifiedLibrary::libraryRefs().value(0).name;

    unifiedMode = true;
    // The grid leaves the page of cards behind: the list, or an empty page, replaces it.
    directoryPageActive = false;
    contentKind = trashScope ? ContentKind::Trash : ContentKind::AllItems;
    unifiedSearchActive = false;
    unifiedSearchText.clear();
    // every entry starts following the type of each comic; the override is only ever set
    // from this page and never survives it
    unifiedTypeOverride.reset();
    unifiedComicsModel->setTypeOverride(std::nullopt);

    setPagerVisible(true);

    // The reading lists are sources of the loaded library, not of the unified list: there is
    // no single library whose lists they would be.
    listsView->setModel(nullptr);

    setSearchInputEnabled(true);
    clearSearchInput(false);

    // the old folder content is not this list, and the order is not ready yet
    unifiedComicsModel->clearUnifiedPage();
    comicsModel->setModelData(new QList<ComicItem>(), QString());
    contentViewsManager->comicsView->setModel(comicsModel);
    contentViewsManager->showComicsView();
    headerModel->setFolderName(trashScope ? tr("Trash - indexing...")
                                          : tr("All libraries - indexing..."));
    actions.disableFoldersActions(true);
    updatePager();
    setComicActionsDisabled(true);

    unifiedSession->setLibraries(UnifiedLibrary::libraryRefs(libraryContent()));

    // The scope is the library the panel is on: the list shows that library, or every one.
    // setLibraries drops the order (and its filters) when the list of libraries changed, so
    // both filters are applied after it.
    unifiedSession->setLibraryFilter(libraryScope);
    unifiedSession->setTrashDirectoryFilter(trashDirectory);

    // The setting can change while the order is cached and the session is created only
    // once, so every entry applies the current page size.
    unifiedSession->setPageSize(pagedListPageSize());

    // The order is still valid after a trip to a folder: show it at once. It is only built
    // again when a library changed since the order was read, because a full scan of every
    // library is what made entering the list slow.
    const bool orderUsable = unifiedSession->hasOrder() && !unifiedSession->needsRebuild();
    if (unifiedSession->hasOrder())
        showUnifiedPage();

    if (!orderUsable)
        unifiedSession->rebuild();
    installUnifiedSiblingsProvider();
    installUnifiedTypeProvider();
    installUnifiedRandomProvider();

    // the panel lists the comics of the page now
    applyFolderPanelModel();
    updateLibraryActionText();
}

void LibraryWindow::teardownUnifiedList()
{
    // The history page has no meaning without the mode it was opened from, and all of it
    // belongs to the page that is going away.
    resetHistoryPager();

    unifiedSearchActive = false;
    unifiedSearchText.clear();
    unifiedSearchRows.clear();
    clearUnifiedSiblingsProvider();
    clearUnifiedTypeProvider();
    clearUnifiedRandomProvider();

    // The type override belongs to the page that is going away: a library opened from now
    // on reads its own settings again.
    unifiedTypeOverride.reset();
    unifiedComicsModel->setTypeOverride(std::nullopt);

    if (unifiedSession != nullptr) {
        unifiedSession->cancelSearch();
        // a build of a list that is no longer on screen is wasted work
        unifiedSession->cancel();
    }

    // the same model goes back to holding a folder of the loaded library
    unifiedComicsModel->clearUnifiedPage();

    setPagerVisible(false);

    // The reading lists belong to the library whose folders are loaded, which the list hid.
    if (libraryModelsLoaded)
        listsView->setModel(listsModelProxy);

    updateLibraryActionText();
}

void LibraryWindow::showUnifiedPage()
{
    if (!unifiedMode)
        return;

    // A rebuild of the session finishes in the background while the history is on screen;
    // replacing the page with the order would throw the history away.
    if (historyPage.active)
        return;

    contentKind = trashScope ? ContentKind::Trash : ContentKind::AllItems;

    const UnifiedLibrary::Timing timing("show a page of the unified order");

    unifiedSearchActive = false;
    unifiedComicsModel->setRows(unifiedSession->libraries(), unifiedSession->currentPage(),
                                trashScope ? UnifiedLibrary::UnifiedComicModel::RowsKind::Trash
                                           : UnifiedLibrary::UnifiedComicModel::RowsKind::Page);
    contentViewsManager->comicsView->setModel(comicsModel);

    // The order is read in a worker. A page without a current order is loading, not empty:
    // no order at all, a rebuild in flight, or an order older than the libraries. The old
    // rows stay on screen while a rebuild runs, but an old order with no rows is still a
    // read in progress: announcing an empty Trash there was what made a deleted comic look
    // lost until the build finished. The stamps are only read for an empty page, so a page
    // change does not stat every library.
    if (!unifiedSession->hasOrder() || (unifiedSession->pager().rowCount() == 0 && !unifiedSession->isOrderCurrent())) {
        contentViewsManager->showComicsView();
        headerModel->setFolderName(trashScope ? tr("Trash - indexing...")
                                              : tr("All libraries - indexing..."));
        updatePager();
        setComicActionsDisabled(true);
        traceViewState("showUnifiedPage");
        return;
    }

    // An empty order means no library has a comic at all. A page whose rows all vanished is
    // not that, and an empty comics view already says enough there. A library that could not
    // be read is not an empty Trash either: the title keeps the failure hint.
    if (unifiedSession->pager().rowCount() == 0) {
        if (!unifiedSession->failedLibraries().isEmpty())
            contentViewsManager->showComicsView();
        // The trash has a page of its own: "no comics in any library" is not what
        // an empty `trash` means.
        else if (trashScope)
            contentViewsManager->showEmptyTrash();
        else
            contentViewsManager->showEmptyUnifiedLibrary();
    } else {
        contentViewsManager->showComicsView();
    }

    updateUnifiedPageTitle();
    updatePager();
    setComicActionsDisabled(comicsModel->rowCount() == 0);
    traceViewState("showUnifiedPage");
}

void LibraryWindow::updateUnifiedPageTitle()
{
    if (!unifiedMode || unifiedSession == nullptr)
        return;

    // A page without a current order is indexing, not empty: the title belongs to the
    // indexing message `showUnifiedPage()` put up, and a library row chosen while the order
    // is read must not turn the page into "page 1 of 1 (0 comics)".
    if (!unifiedSession->hasOrder())
        return;
    if (unifiedSession->pager().rowCount() == 0 && !unifiedSession->isOrderCurrent())
        return;

    const auto &pager = unifiedSession->pager();

    // The trash is a page of its own: scoped to one library, its name alone would
    // lose what the page shows. A restore directory is named after the library.
    QString name = trashScope ? tr("Trash") : tr("All libraries");
    if (libraryScope.has_value()) {
        const auto libraries = UnifiedLibrary::libraryRefs();
        if (*libraryScope < static_cast<quint32>(libraries.size()))
            name = trashScope
                    ? tr("Trash") + QStringLiteral(" - ") + libraries.at(*libraryScope).name
                    : libraries.at(*libraryScope).name;
    }
    if (trashScope && !trashDirectory.isEmpty())
        name += QStringLiteral(" - ") + trashDirectory;

    auto title = tr("%1 - page %2 of %3 (%4 comics)")
                         .arg(name)
                         .arg(pager.page() + 1)
                         .arg(pager.pageCount())
                         .arg(pager.rowCount());
    if (!unifiedFailedLibraries.isEmpty()) {
        title += unifiedFailedLibraries.size() == 1
                ? tr(" - one library could not be read")
                : tr(" - %1 libraries could not be read").arg(unifiedFailedLibraries.size());
    }

    headerModel->setFolderName(title);
    headerModel->setFolderNameToolTip(unifiedFailedLibraries.join('\n'));
}

int LibraryWindow::pagedListPageSize() const
{
    // One page size for every paged list. A value saved before the setting was shared lives
    // under the old keys, so the all-libraries one is read first and the history one after it.
    const auto stored = settings->value(LIBRARY_PAGE_SIZE,
                                        settings->value(UNIFIED_PAGE_SIZE,
                                                        settings->value(HISTORY_PAGE_SIZE, YACReader::PageSizeDefault)))
                                .toInt();
    return qBound(YACReader::PageSizeMin, stored, YACReader::PageSizeMax);
}

void LibraryWindow::updatePager()
{
    if (gotoPageEdit == nullptr)
        return;

    // The history shares the pager with the unified list, and the two can be on at the same
    // time (the history of every library is opened from the unified page), so the history
    // is the one that owns the pager while it is on screen.
    const bool unifiedPaging = unifiedMode && unifiedSession != nullptr && unifiedSession->hasOrder() && !unifiedSearchActive;
    const bool historyPaging = historyPage.active && historyPage.pageCount > 0;
    const bool paging = unifiedPaging || historyPaging;

    int page = 0;
    int pageCount = 1;
    bool atFirstPage = true;
    bool atLastPage = true;
    if (historyPaging) {
        page = historyPage.page;
        pageCount = historyPage.pageCount;
        atFirstPage = historyPage.page <= 0;
        atLastPage = historyPage.page + 1 >= historyPage.pageCount;
    } else if (unifiedPaging) {
        const auto &pager = unifiedSession->pager();
        page = pager.page();
        pageCount = pager.pageCount();
        atFirstPage = pager.atFirstPage();
        atLastPage = pager.atLastPage();
    }

    actions.firstPageAction->setEnabled(paging && !atFirstPage);
    actions.previousPageAction->setEnabled(paging && !atFirstPage);
    actions.nextPageAction->setEnabled(paging && !atLastPage);
    actions.lastPageAction->setEnabled(paging && !atLastPage);

    gotoPageEdit->setEnabled(paging);
    if (!paging) {
        if (!gotoPageEdit->hasFocus())
            gotoPageEdit->clear();
        return;
    }

    // Do not overwrite what is being typed: the field only follows the page when it does
    // not have the focus.
    if (!gotoPageEdit->hasFocus())
        gotoPageEdit->setText(QString::number(page + 1));

    gotoPageEdit->setToolTip(tr("Page %1 of %2").arg(page + 1).arg(pageCount));
}

void LibraryWindow::setPagerVisible(bool visible)
{
    actions.firstPageAction->setVisible(visible);
    actions.previousPageAction->setVisible(visible);
    actions.nextPageAction->setVisible(visible);
    actions.lastPageAction->setVisible(visible);
    gotoPageEdit->setVisible(visible);

    if (!visible) {
        actions.firstPageAction->setEnabled(false);
        actions.previousPageAction->setEnabled(false);
        actions.nextPageAction->setEnabled(false);
        actions.lastPageAction->setEnabled(false);
        gotoPageEdit->setEnabled(false);
        gotoPageEdit->clear();
    }
}

int LibraryWindow::historyMaxPages() const
{
    return qBound(YACReader::HistoryMaxPagesMin,
                  settings->value(HISTORY_MAX_PAGES, YACReader::HistoryMaxPagesDefault).toInt(),
                  YACReader::HistoryMaxPagesMax);
}

QString LibraryWindow::historyScopeLibraryPath() const
{
    // The library the history page covers. With the all-libraries list on screen that is
    // every library at once, and there is no single database to name; everywhere else it is
    // the library that is loaded, which is the one the folder panel shows.
    return foldersModel->getDatabase();
}

void LibraryWindow::enterHistory()
{
    // How long the page takes matters most when it is opened: it replaces what is on screen,
    // so the number is logged next to the unified page's.
    const UnifiedLibrary::Timing timing("enter the reading history");

    // Where to go back to is taken now: the views keep their selection while the history is
    // on screen, and leaving asks them for it again.
    historyReturn = HistoryReturn();
    if (!unifiedMode) {
        if (directoryPageActive) {
            // The page under the history is a page of cards, not a folder: closing the
            // history puts it back instead of showing the folder it was last on.
            historyReturn.directoryPage = true;
            historyReturn.valid = true;
        } else {
            const auto selectedLists = listsView->selectionModel() != nullptr
                    ? listsView->selectionModel()->selectedRows()
                    : QModelIndexList();
            if (!selectedLists.isEmpty()) {
                const auto index = selectedLists.first();
                const bool isHistoryRow = index.data(ReadingListModel::TypeListsRole).toInt() == ReadingListModel::SpecialList && index.data(ReadingListModel::SpecialListTypeRole).toInt() == static_cast<int>(ReadingListModel::TypeSpecialList::History);
                historyReturn.fromHistoryRow = isHistoryRow;
                if (!isHistoryRow) {
                    historyReturn.listIndex = index;
                    historyReturn.valid = true;
                }
            } else {
                // The folder the content shows, not the row the panel has current: the panel can
                // list another library or nothing at all, and then closing the history would land
                // on the root instead of the folder the user was reading.
                const auto folderIndex = navigationController->currentFolder();
                historyReturn.folderId = folderIndex.isValid()
                        ? folderIndex.data(FolderModel::IdRole).toULongLong()
                        : FolderModel::RootFolderId;
                historyReturn.valid = true;
            }
        }
    }

    // The all-libraries list asks for every library, so its history is the merged one; the
    // same list filtered to one library asks for that one. Every other source names one
    // library too, and reads it with the single-library page.
    historyPage.active = true;
    contentKind = ContentKind::History;
    historyPage.unified = unifiedMode;
    historyPage.merged = unifiedMode && !libraryScope.has_value();
    historyPage.libraryFilter = unifiedMode ? libraryScope : std::nullopt;
    historyPage.databasePath = historyPage.unified ? QString() : historyScopeLibraryPath();
    historyPage.page = 0;

    // The folder panel names what is on screen: in the all-items view the only thing it can
    // say is that the page is the history now.
    if (panelMode == YACReader::FolderPanelMode::AllItems)
        applyFolderPanelModel();

    const int pageSize = pagedListPageSize();
    int opened = 0;
    {
        const UnifiedLibrary::Timing counting("count the reading history");
        if (historyPage.unified) {
            const auto libraries = UnifiedLibrary::libraryRefs();
            if (historyPage.libraryFilter.has_value()) {
                if (*historyPage.libraryFilter < static_cast<quint32>(libraries.size()))
                    opened = DBHelper::historyCount(libraries.at(*historyPage.libraryFilter).dataPath);
            } else {
                for (const auto &library : libraries)
                    opened += DBHelper::historyCount(library.dataPath);
            }
        } else {
            opened = DBHelper::historyCount(historyPage.databasePath);
        }
    }
    historyPage.totalRows = opened;

    // The last page is usually partial, and the list is capped: a comic past the cap is still
    // in the database and comes back to the list when it is read again.
    historyPage.pageCount = qBound(1, (opened + pageSize - 1) / pageSize, historyMaxPages());

    setPagerVisible(true);
    actions.showHistoryAction->setChecked(true);
    showHistoryPage(0);
}

void LibraryWindow::toggleHistory()
{
    if (historyPage.active)
        leaveHistory();
    else
        enterHistory();
}

void LibraryWindow::leaveHistory()
{
    if (!historyPage.active)
        return;

    const UnifiedLibrary::Timing timing("leave the reading history");

    const auto context = historyReturn;
    historyReturn = HistoryReturn();

    historyPage.active = false;
    historyPage.unified = false;
    historyPage.merged = false;
    historyPage.libraryFilter.reset();
    historyPage.databasePath.clear();
    historyPage.page = 0;
    historyPage.pageCount = 0;
    historyPage.totalRows = 0;
    actions.showHistoryAction->setChecked(false);
    actions.historyHelpAction->setVisible(false);

    // the panel line goes back to naming the page the history was shown over
    if (panelMode == YACReader::FolderPanelMode::AllItems)
        applyFolderPanelModel();

    // The order, its page and the filter of the all-libraries list are still in the session,
    // so showing the page again is all it takes to come back to it.
    if (unifiedMode) {
        showUnifiedPage();
        return;
    }

    if (context.directoryPage && context.valid && panelListsDirectories()) {
        // The history replaced the cards in the content area: the page is built again even
        // if its rows did not change.
        directoryPageActive = false;
        showDirectoryPage();
        return;
    }

    if (!hasLoadedLibraryModels())
        return;

    if (context.valid && context.listIndex.isValid()) {
        navigationController->selectedList(context.listIndex);
        return;
    }

    // A folder, or the History row of the reading lists: closing the page there has no
    // source to go back to, so the library root is the honest answer.
    const qulonglong folderId = (context.valid && !context.fromHistoryRow) ? context.folderId : FolderModel::RootFolderId;
    if (folderId == FolderModel::RootFolderId) {
        navigationController->selectedFolder(QModelIndex());
        return;
    }

    const auto folderIndex = foldersModel->getIndexFromFolderId(folderId);
    if (folderIndex.isValid())
        navigationController->navigateToFolder(folderIndex);
    else
        navigationController->selectedFolder(QModelIndex());
}

void LibraryWindow::showHistoryPage(int page)
{
    if (!historyPage.active)
        return;

    historyPage.page = qBound(0, page, historyPage.pageCount - 1);
    const int pageSize = pagedListPageSize();
    const int offset = historyPage.page * pageSize;

    {
        const UnifiedLibrary::Timing reading("read a page of the reading history");
        if (historyPage.unified) {
            const auto libraries = UnifiedLibrary::libraryRefs();

            QList<qulonglong> ids;
            if (historyPage.libraryFilter.has_value() && *historyPage.libraryFilter < static_cast<quint32>(libraries.size())) {
                ids.append(libraries.at(*historyPage.libraryFilter).legacyId);
            }

            const auto entries = DBHelper::history(ids, pageSize, offset);

            QList<UnifiedLibrary::ComicRow> rows;
            rows.reserve(entries.size());
            for (const auto &entry : entries) {
                // A row is identified by its library and its comic id, like a row of the order,
                // so covers, file paths and the reader all read it the same way.
                int libraryIndex = -1;
                for (int index = 0; index < libraries.size(); ++index) {
                    if (libraries.at(index).legacyId == entry.libraryId) {
                        libraryIndex = index;
                        break;
                    }
                }
                if (libraryIndex < 0)
                    continue;

                UnifiedLibrary::ComicRow row;
                row.row = UnifiedLibrary::RowRef { static_cast<quint32>(libraryIndex),
                                                   static_cast<qint64>(entry.comic.file.id.value()),
                                                   entry.comic.file.folderId.value(),
                                                   UnifiedLibrary::RowKind::Comic };
                row.comic = entry.comic;
                rows.append(row);
            }

            unifiedComicsModel->setRows(libraries, rows, UnifiedLibrary::UnifiedComicModel::RowsKind::History);
        } else {
            // The same model object holds the unified page, so a single-library page has to say
            // that it is not one.
            unifiedComicsModel->clearUnifiedPage();
            comicsModel->setupHistoryModelData(historyPage.databasePath, pageSize, offset);
        }
    }

    {
        const UnifiedLibrary::Timing showing("show the reading history page");
        contentViewsManager->comicsView->setModel(comicsModel);

        // The rows are not reordered while the page is on screen: a comic that is read from here
        // moves to the top of the history in the database, and the next load of the page shows it
        // there. Moving rows under the pointer would make the list impossible to use.

        if (comicsModel->rowCount() > 0) {
            contentViewsManager->showComicsView();
            setComicActionsDisabled(false);
        } else {
            contentViewsManager->showEmptySpecialList(ReadingListModel::TypeSpecialList::History);
            setComicActionsDisabled(true);
        }
    }

    if (historyPage.merged) {
        headerModel->setFolderName(tr("All libraries - history - page %1 of %2").arg(historyPage.page + 1).arg(historyPage.pageCount));
    } else if (historyPage.unified) {
        QString name;
        const auto libraries = UnifiedLibrary::libraryRefs();
        if (historyPage.libraryFilter.has_value() && *historyPage.libraryFilter < static_cast<quint32>(libraries.size())) {
            name = libraries.at(*historyPage.libraryFilter).name;
        }
        headerModel->setFolderName(tr("%1 - history - page %2 of %3").arg(name).arg(historyPage.page + 1).arg(historyPage.pageCount));
    } else {
        headerModel->setFolderName(tr("History - page %1 of %2").arg(historyPage.page + 1).arg(historyPage.pageCount));
    }
    headerModel->setFolderNameToolTip({ });
    actions.historyHelpAction->setVisible(true);
    updatePager();
}

void LibraryWindow::resetHistoryPager()
{
    if (!historyPage.active)
        return;

    historyPage.active = false;
    historyPage.unified = false;
    historyPage.merged = false;
    historyPage.libraryFilter.reset();
    historyPage.page = 0;
    historyPage.pageCount = 0;
    historyPage.totalRows = 0;
    historyPage.databasePath.clear();
    actions.showHistoryAction->setChecked(false);
    actions.historyHelpAction->setVisible(false);

    // the unified list keeps the pager while it is on screen
    if (!unifiedMode)
        setPagerVisible(false);

    updatePager();
}

void LibraryWindow::commitGotoPage()
{
    bool isNumber = false;
    const int typed = gotoPageEdit->text().toInt(&isNumber);
    const int target = typed <= 0 ? 0 : typed - 1;

    // The history owns the pager while it is on screen, even when it was opened from the
    // unified list.
    if (historyPage.active) {
        if (!isNumber || typed == historyPage.page + 1) {
            updatePager();
            return;
        }

        showHistoryPage(target);
        return;
    }

    if (unifiedMode) {
        if (unifiedSession == nullptr || !unifiedSession->hasOrder())
            return;

        const auto &pager = unifiedSession->pager();
        // An empty or non-numeric field, or the page already on screen: just put the number
        // back. `> pageCount` is not an error, it means the last page.
        if (!isNumber || typed == pager.page() + 1) {
            updatePager();
            return;
        }

        if (unifiedSession->setPage(target))
            showUnifiedPage();
        else
            updatePager();
    }
}

void LibraryWindow::applyUnifiedSearch(const QString &text)
{
    if (!unifiedMode)
        return;

    if (text.trimmed().isEmpty()) {
        // The page of a search belongs to its text: with the field empty there is none, and
        // a build that finishes later must not run the search that was cleared.
        unifiedSearchText.clear();
        unifiedSession->cancelSearch();
        showUnifiedPage();
        return;
    }

    unifiedSearchText = text;
    headerModel->setFolderName(tr("All libraries - searching..."));
    unifiedSession->search(text);
}

void LibraryWindow::loadCoversFromCurrentModel()
{
    contentViewsManager->comicsView->setModel(comicsModel);
}

void LibraryWindow::reloadCurrentFolderComicsContent()
{
    navigationController->loadFolderContent(getCurrentFolderIndex());

    enableNeededActions();
}

void LibraryWindow::reloadAfterCopyMove(const QModelIndex &mi)
{
    if (getCurrentFolderIndex() == mi) {
        auto item = static_cast<FolderItem *>(mi.internalPointer());

        if (item == nullptr) {
            foldersModel->reload();
        } else {
            foldersModel->reload(mi);
        }

        navigationController->refreshCurrentSource();
    }

    enableNeededActions();
}

QModelIndex LibraryWindow::getCurrentFolderIndex()
{
    // The directory page lists folders, it is not one: the folder actions have no target.
    if (directoryPageActive)
        return QModelIndex();

    if (!hasLoadedLibraryModels())
        return QModelIndex();

    if (!isFolderPanelView())
        return QModelIndex();

    if (panelListsDirectories()) {
        // The panel lists folders of every library; the one on screen is the last row that
        // was opened, and the folder tree of the loaded library can still name it.
        if (panelFolderId == FolderModel::RootFolderId)
            return QModelIndex();
        return foldersModel->getIndexFromFolderId(panelFolderId);
    }
    if (foldersView->selectionModel()->selectedRows().length() > 0)
        return foldersModelProxy->mapToSource(foldersView->currentIndex());
    else
        return QModelIndex();
}

std::optional<LibraryManagementCoordinator::FolderUpdateTarget> LibraryWindow::currentFolderUpdateTarget()
{
    // The unified page is not a folder: the folder to update is the one of the row the update
    // was asked from, in the library that row comes from. The page can mix libraries, so
    // neither its scope nor the loaded library can name the target.
    if (unifiedMode) {
        if (unifiedComicsModel == nullptr || !unifiedComicsModel->isUnifiedPage())
            return std::nullopt;

        // The row the menu was opened on: the grid focuses the card that was right-clicked,
        // even when another row was selected before it. The selection is the fallback for a
        // view that keeps no current row.
        auto *view = contentViewsManager == nullptr ? nullptr : contentViewsManager->visibleComicsView();
        auto index = view == nullptr ? QModelIndex() : view->currentIndex();
        if (!index.isValid() || index.model() != unifiedComicsModel) {
            const auto selected = getSelectedComics();
            if (selected.isEmpty() || selected.constFirst().model() != unifiedComicsModel)
                return std::nullopt;
            index = selected.constFirst();
        }

        const auto row = index.row();
        const auto libraryPath = unifiedComicsModel->libraryPathForRow(row);
        const auto folderId = unifiedComicsModel->folderIdForRow(row);
        if (libraryPath.isEmpty() || folderId == 0)
            return std::nullopt;

        return LibraryManagementCoordinator::FolderUpdateTarget {
            unifiedComicsModel->libraryNameForRow(row),
            libraryPath,
            folderId
        };
    }

    // The directory page lists folders, it is not one, and its folder actions are disabled.
    if (directoryPageActive || !hasLoadedLibraryModels())
        return std::nullopt;

    const auto libraryName = loadedLibraryName();
    const auto libraryPath = libraries.getPath(libraryName);
    if (libraryPath.isEmpty())
        return std::nullopt;

    if (panelListsDirectories()) {
        // The row of the panel names the folder on screen; its root row is the library.
        if (panelFolderId == 0)
            return std::nullopt;
        if (panelFolderId != FolderModel::RootFolderId && !foldersModel->getIndexFromFolderId(panelFolderId).isValid())
            return std::nullopt;
        return LibraryManagementCoordinator::FolderUpdateTarget { libraryName, libraryPath, panelFolderId };
    }

    // The path tree: the selected folder, or the root of the library when none is selected.
    const auto folderIndex = getCurrentFolderIndex();
    const auto folderId = folderIndex.isValid()
            ? folderIndex.data(FolderModel::IdRole).toULongLong()
            : qulonglong(FolderModel::RootFolderId);
    if (folderId == 0)
        return std::nullopt;

    return LibraryManagementCoordinator::FolderUpdateTarget { libraryName, libraryPath, folderId };
}

void LibraryWindow::enableNeededActions()
{
    if (foldersModel->rowCount(QModelIndex()) > 0)
        actions.disableFoldersActions(false);

    if (comicsModel->rowCount() > 0)
        setComicActionsDisabled(false);

    actions.disableLibrariesActions(false);
}

void LibraryWindow::setComicActionsDisabled(bool disabled)
{
    if (librariesUpdateCoordinator->isRunning())
        disabled = true;

    actions.setComicActionsDisabled(disabled);
    if (!disabled)
        contentViewsManager->applyComicSelectionActions();
    setComicToolbarEntriesVisible(comicsModel != nullptr && comicsModel->rowCount() > 0);
}

void LibraryWindow::setComicToolbarEntriesVisible(bool visible)
{
    if (editInfoToolBar == nullptr || comicToolbarEndAnchor == nullptr)
        return;

    const auto currentActions = editInfoToolBar->actions();
    for (auto *action : std::as_const(comicToolbarEntries)) {
        if (visible && !currentActions.contains(action))
            editInfoToolBar->insertAction(comicToolbarEndAnchor, action);
        else if (!visible && currentActions.contains(action))
            editInfoToolBar->removeAction(action);
    }
}

void LibraryWindow::setToolbarTitle(const QModelIndex &modelIndex)
{
    if (!modelIndex.isValid())
        headerModel->setFolderName(loadedLibraryName());
    else
        headerModel->setFolderName(modelIndex.data().toString());
}

// this methods is only using after deleting comics
// TODO broken window :)
void LibraryWindow::checkEmptyFolder()
{
    // unified-library: the deleted rows came from every library, and the page is paged from
    // the databases. It is rebuilt where it is instead of loading the folder of the loaded
    // library, which is not where the rows came from.
    if (unifiedMode) {
        if (hasLoadedLibraryModels())
            foldersModel->reload();
        reloadCurrentLibrary();
        return;
    }

    if (comicsModel->rowCount() > 0 && !importedCovers) {
        setComicActionsDisabled(false);
    } else {
        setComicActionsDisabled(true);
#ifndef Q_OS_MACOS
        if (comicsModel->rowCount() > 0)
            actions.toggleFullScreenAction->setEnabled(true);
#endif
        if (comicsModel->rowCount() == 0)
            navigationController->reselectCurrentFolder();
    }
}

void LibraryWindow::reloadCurrentLibrary()
{
    if (unifiedMode) {
        // the page is built from every library, so a change in any of them is a rebuild.
        // The history rows are read from the databases, not from the order, so the page
        // stays on screen and is reloaded in place.
        unifiedSession->invalidateOrder();
        unifiedSession->rebuild();
        if (historyPage.active)
            showHistoryPage(historyPage.page);
        return;
    }

    if (!hasLoadedLibraryModels())
        return;

    foldersModel->reload();

    // The history page is not a folder of this library: a folder update has nothing to
    // refresh there, and reloading the source below would replace the page with a folder.
    // The directory page has no folder either: the rows below rebuild its cards.
    if (historyPage.active)
        showHistoryPage(historyPage.page);
    else if (!directoryPageActive)
        navigationController->refreshCurrentSource();

    // The panel lists folders read from the databases, so they are read again.
    if (panelListsDirectories())
        reloadDirectoryRows();

    enableNeededActions();
}

void LibraryWindow::setTrashScope(bool deleted)
{
    if (trashScope == deleted)
        return;

    trashScope = deleted;
    // A directory belongs to the page that was on: the sidebar opens the Trash on All
    // libraries, and no directory filter survives the switch.
    trashDirectory.clear();

    if (unifiedSession != nullptr) {
        // The list is built from a different table, so the order has to be built again. Its
        // rows are indices into the library list, which keeps its shape. The session is kept
        // in step even while the list is off screen: a folder load that lands there must not
        // leave it believing it still reads the trash.
        unifiedSession->setLibraries(UnifiedLibrary::libraryRefs(libraryContent()));
        unifiedSession->setLibraryFilter(libraryScope);
        unifiedSession->setTrashDirectoryFilter(trashDirectory);
        if (unifiedMode)
            unifiedSession->rebuild();
    }

    if (unifiedMode)
        updateUnifiedPageTitle();

    traceViewState("setTrashScope");
}

void LibraryWindow::setTrashDirectory(const QString &directory)
{
    if (trashDirectory == directory)
        return;

    trashDirectory = directory;

    // The order keeps the directory of every waiting comic, so narrowing the page costs no
    // scan; the pager goes back to its first page because the rows are not the same list.
    if (unifiedSession != nullptr)
        unifiedSession->setTrashDirectoryFilter(directory);
}

void LibraryWindow::clearTrashNarrowing()
{
    // Both narrowings belong to rows of the panel, and All items has no row to show them:
    // "all" is every waiting comic of every library.
    setTrashDirectory(QString());
    setLibraryScope(std::nullopt);
}

void LibraryWindow::selectTrashPanelRow()
{
    if (!trashScope || directoriesModel == nullptr || !panelListsDirectories())
        return;

    const auto libraries = UnifiedLibrary::libraryRefs();
    if (libraryScope.has_value() && *libraryScope < static_cast<quint32>(libraries.size())) {
        const auto &library = libraries.at(*libraryScope);
        auto source = trashDirectory.isEmpty()
                ? QModelIndex()
                : directoriesModel->indexOfTrashDirectory(library.path, trashDirectory);
        if (!source.isValid() && !trashDirectory.isEmpty()) {
            // The directory lost its last waiting comic, so its row is gone: clear the filter
            // with it, or the page would be an empty directory under a library row.
            trashDirectory.clear();
            if (unifiedSession != nullptr)
                unifiedSession->setTrashDirectoryFilter(QString());
        }
        if (!source.isValid())
            source = directoriesModel->indexOfPath(library.path, FolderModel::RootFolderId);
        selectDirectorySourceRow(source);
        return;
    }

    selectDirectorySourceRow(directoriesModel->index(0, 0));
}

void LibraryWindow::showTrashDialog()
{
    TrashDialog dialog(this);
    bool changed = false;
    connect(&dialog, &TrashDialog::changed, this, [&changed] { changed = true; });
    dialog.exec();

    if (!changed)
        return;

    if (trashScope && unifiedMode && unifiedSession != nullptr) {
        unifiedSession->invalidateOrder();
        unifiedSession->rebuild();
    } else {
        navigationController->refreshCurrentSource();
    }

    if (panelListsDirectories())
        reloadDirectoryRows();

    // The dialog may have emptied a row of the page that is on screen: the old order is
    // shown as indexing until the rebuild replaces it, not as an empty Trash. A page of
    // search results is not the order and stays until its search runs again.
    if (trashScope && unifiedMode && !unifiedSearchActive)
        showUnifiedPage();
}

void LibraryWindow::loadLibraries()
{ // unified-library: the pinned entries are not libraries, so they go in once and stay
    if (!unifiedEntryAdded) {
        selectedLibrary->addPinnedItem(tr("All libraries"), YACReaderLibraryListWidget::EntryKind::AllLibraries,
                                       YACReaderLibraryListWidget::PinnedPosition::Front);
        unifiedEntryAdded = true;
    }

    const auto storedLibraries = libraryManagementCoordinator->loadLibraries();
    for (const auto &[name, path] : storedLibraries)
        selectedLibrary->addItem(name, path);

    // The trash is added last, so it stays at the bottom however many libraries there are.
    if (!trashEntryAdded) {
        selectedLibrary->addPinnedItem(tr("Trash"), YACReaderLibraryListWidget::EntryKind::Trash,
                                       YACReaderLibraryListWidget::PinnedPosition::Back);
        trashEntryAdded = true;

        auto *manageTrash = new QAction(tr("Manage trash…"), this);
        connect(manageTrash, &QAction::triggered, this, &LibraryWindow::showTrashDialog);
        selectedLibrary->setTrashActions({ manageTrash });
    }
}

void LibraryWindow::addLibraryToSelector(const QString &libraryName, const QString &libraryPath)
{
    {
        const QSignalBlocker blocker(selectedLibrary);
        selectedLibrary->addItem(libraryName, libraryPath);
        selectedLibrary->setCurrentIndex(selectedLibrary->findText(libraryName));
    }
    // The sidebar answers with a signal that is blocked here, so the scope is set by hand.
    setLibraryScope(libraryIndexForName(libraryName));
    addLibraryDialog->close();
    libraryManagementCoordinator->loadLibrary(libraryName);
}

void LibraryWindow::handleLibraryRemoved(const QString &libraryName, bool librariesEmpty)
{
    const auto index = selectedLibrary->findText(libraryName);
    if (index >= 0)
        selectedLibrary->removeItem(index);

    // The cache, the folder the panel has open and a load that is on its way can still name
    // the library that is gone: drop them before the panel or the list is built again.
    dropMissingDirectoryCache();
    if (panelLibrary == libraryName) {
        panelLibrary.clear();
        panelFolderId = 0;
    }
    if (pendingUnifiedFolder.has_value()) {
        const auto refs = UnifiedLibrary::libraryRefs();
        const bool known = std::any_of(refs.cbegin(), refs.cend(), [this](const UnifiedLibrary::LibraryRef &ref) {
            return ref.path == pendingUnifiedFolder->first;
        });
        if (!known)
            pendingUnifiedFolder.reset();
    }

    // The scope is an index into the list of libraries, which just changed: the path is what
    // survives it, and a path that is gone goes back to every library.
    refreshLibraryScope();
    traceViewState("libraryRemoved");

    if (librariesEmpty) {
        // nothing is left to browse, so the list and its pager have to go away too
        if (unifiedMode) {
            unifiedMode = false;
            teardownUnifiedList();
        }
    } else if (unifiedMode) {
        // the list is built from the configured libraries, so it has to be built again. The
        // new list drops the filter with the old order, and the scope it names is still the
        // one the sidebar shows.
        unifiedSession->setLibraries(UnifiedLibrary::libraryRefs(libraryContent()));
        unifiedSession->setLibraryFilter(libraryScope);
        unifiedSession->setTrashDirectoryFilter(trashDirectory);
        unifiedSession->rebuild();
    } else if (panelListsDirectories()) {
        // a library row went away with the library
        reloadDirectoryRows();
    }

    if (!librariesEmpty)
        return;

    contentViewsManager->comicsView->setModel(nullptr);
    foldersView->setModel(nullptr);
    listsView->setModel(nullptr);
    libraryModelsLoaded = false;
    actions.disableAllActions();
    showNoLibrariesWidget();
}

void LibraryWindow::setRootIndex()
{
    // The all-items list is not a folder of a library: its page is the list's own, and a
    // load that happens under it (a library opened from a folder row) finishes in
    // applyLoadedLibrary, which puts the panel model back.
    if (unifiedMode)
        return;

    // The first load is about to put the window on every library: the page of the view is
    // built once that is done (applyLoadedLibrary), so a folder of the library this load was
    // about would only flash here first.
    if (pendingEveryLibraryAtStartup && panelMode != YACReader::FolderPanelMode::AllItems)
        return;

    if (!libraries.isEmpty()) {
        // The root of a view that browses folders is the page of those folders - every
        // library, or the folders that hold comics - not a folder of the library that
        // happens to be loaded. The first load builds the page after the panel model, so the
        // request waits for it.
        if (folderPanelPage() != UnifiedLibrary::ContentPage::None) {
            pendingDirectoryPage = true;
            showDirectoryPage();
            return;
        }

        const auto libraryName = loadedLibraryName();
        QString path = LibraryPaths::libraryDataPath(libraries.getPath(libraryName));
        QDir d; // TODO change this by static methods (utils class?? with delTree for example)
        if (d.exists(path)) {
            // The folder on screen: the root, or the one the panel had selected. A load that
            // a row of the panel asked for opens the folder of that row right after this.
            const bool panelFolder = panelListsDirectories() && panelFolderId != FolderModel::RootFolderId;
            const auto folderIndex = panelFolder
                    ? foldersModel->getIndexFromFolderId(panelFolderId)
                    : QModelIndex();

            if (folderIndex.isValid())
                navigationController->loadFolderContent(folderIndex);
            else
                navigationController->selectedFolder(QModelIndex());

            // The row of the panel names its library, which the folder tree of that library
            // cannot say.
            if (panelFolder && folderIndex.isValid())
                headerModel->setFolderName(libraryName + QStringLiteral(" - ") + foldersModel->getFolderPath(folderIndex));
            else if (panelListsDirectories())
                headerModel->setFolderName(libraryName);
        } else {
            contentViewsManager->comicsView->setModel(nullptr);
        }

        auto selectionModel = foldersView->selectionModel();
        if (selectionModel != nullptr)
            selectionModel->clear();
    }
}

void LibraryWindow::toggleFullScreen()
{
    fullscreen ? toNormal() : toFullScreen();
    fullscreen = !fullscreen;
}

void LibraryWindow::toFullScreen()
{
    fromMaximized = this->isMaximized();

    sidebarColumn->hide();
    libraryHeader->setVisible(false);

    contentViewsManager->toFullscreen();

    geometryBeforeFullScreen = saveGeometry();
    showFullScreen();
}

void LibraryWindow::toNormal()
{
    sidebarColumn->show();

    contentViewsManager->toNormal();

    if (fromMaximized)
        showMaximized();
    else
        showNormal();

    libraryHeader->setVisible(true);
}

void LibraryWindow::reloadOptions()
{
    contentViewsManager->comicsView->updateConfig(settings);

    trayIconController->updateIconVisibility();

    recentVisibilityCoordinator->updateTimeRange();

    // search history: the master switch decides which dropdown the field carries, and the cap
    // is enforced by the store when rebuilding it
    rebuildSearchDropdown();

    // paged lists: the page size can change while a page is on screen. The history owns the
    // pager while it is on, and its page count follows the new size, so it is loaded again.
    const auto pageSize = pagedListPageSize();
    const bool unifiedSizeChanged = unifiedSession != nullptr && unifiedSession->setPageSize(pageSize);
    if (historyPage.active) {
        historyPage.pageCount = qBound(1,
                                       (historyPage.totalRows + pageSize - 1) / pageSize,
                                       historyMaxPages());
        showHistoryPage(qMin(historyPage.page, historyPage.pageCount - 1));
    } else if (unifiedSizeChanged && unifiedMode) {
        showUnifiedPage();
    }
}

QString LibraryWindow::currentRowLibraryPath() const
{
    if (!unifiedMode || unifiedComicsModel == nullptr)
        return { };

    const auto current = contentViewsManager->comicsView->currentIndex();
    if (!current.isValid())
        return { };

    return unifiedComicsModel->libraryPathForRow(current.row());
}

QString LibraryWindow::currentOcrLibraryRoot() const
{
    if (unifiedMode) {
        if (contentViewsManager != nullptr && contentViewsManager->comicsView != nullptr) {
            const QString rowPath = currentRowLibraryPath();
            if (!rowPath.isEmpty())
                return rowPath;
        }
        if (!libraryScopePath.isEmpty())
            return libraryScopePath;
        if (hasLoadedLibraryModels()) {
            const QString databasePath = foldersModel->getDatabase();
            if (!databasePath.isEmpty())
                return LibraryPaths::libraryRootFromPath(databasePath);
        }
        return { };
    }

    if (!panelLibrary.isEmpty()) {
        const QString path = libraries.getPath(panelLibrary);
        if (!path.isEmpty())
            return path;
    }
    if (hasLoadedLibraryModels()) {
        const QString databasePath = foldersModel->getDatabase();
        if (!databasePath.isEmpty())
            return LibraryPaths::libraryRootFromPath(databasePath);
    }
    return { };
}

bool LibraryWindow::allLibrariesScope() const
{
    // The library panel names the scope, whatever the folder panel lists: every library, or
    // one. A window scoped to one library updates that one only.
    return !libraryScope.has_value();
}

void LibraryWindow::updateLibraryActionText()
{
    const bool everyLibrary = allLibrariesScope();
    actions.updateLibraryAction->setText(everyLibrary ? tr("Update all libraries") : tr("Update library"));
    actions.updateLibraryAction->setToolTip(everyLibrary ? tr("Update every library, one after another")
                                                         : tr("Update current library"));
}

qulonglong LibraryWindow::currentLibraryId()
{
    if (!unifiedMode)
        return static_cast<qulonglong>(libraries.getId(loadedLibraryName()));

    // the sidebar shows the pinned entry, so the library comes from the selected row
    const auto path = currentRowLibraryPath();
    if (path.isEmpty())
        return 0;

    for (const auto &name : libraries.getNames()) {
        if (libraries.getPath(name) == path)
            return static_cast<qulonglong>(libraries.getId(name));
    }

    return 0;
}

QString LibraryWindow::currentPath()
{
    if (unifiedMode) {
        const auto path = currentRowLibraryPath();
        if (!path.isEmpty())
            return path;
    }

    return libraries.getPath(loadedLibraryName());
}

QString LibraryWindow::libraryNameForPath(const QString &libraryPath) const
{
    const auto target = QDir::cleanPath(libraryPath);
    if (target.isEmpty())
        return { };

    for (const auto &name : libraries.getNames()) {
        if (QDir::cleanPath(libraries.getPath(name)).compare(target, Qt::CaseInsensitive) == 0)
            return name;
    }

    return { };
}

void LibraryWindow::showExportComicsInfo()
{
    exportComicsInfoDialog->source = LibraryPaths::libraryDatabasePath(currentPath());
    exportComicsInfoDialog->open();
}

void LibraryWindow::showImportComicsInfo()
{
    importComicsInfoDialog->dest = LibraryPaths::libraryDatabasePath(currentPath());
    importComicsInfoDialog->open();
}

void LibraryWindow::closeEvent(QCloseEvent *event)
{
    if (!trayIconController->handleCloseToTrayIcon(event)) {
        event->accept();
        closeApp();
    }
}

void LibraryWindow::prepareToCloseApp()
{
    httpServer->stop();

    libraryManagementCoordinator->stop();
    librariesUpdateCoordinator->stop();
    libraryRepairCoordinator->stop();

    settings->setValue(MAIN_WINDOW_GEOMETRY, fullscreen ? geometryBeforeFullScreen : saveGeometry());
    settings->setValue(MAIN_WINDOW_STATE, saveState());

    // The sidebar entry the window was left on, so the next start comes back to the same
    // scope, in the list or in a folder. The mode is saved when it changes.
    settings->setValue(LIBRARY_SCOPE_PATH, libraryScopePath);
    settings->setValue(LIBRARY_SCOPE_TRASH, trashScope);

    contentViewsManager->prepareToClose();
    sideBar->close();

    QApplication::instance()->processEvents();
}

void LibraryWindow::closeApp()
{
    prepareToCloseApp();

    qApp->exit(0);
}

void LibraryWindow::restartApplication()
{
    // The single-instance check connects to this socket, and the HTTP server holds its port,
    // so both have to be free before the new process starts: otherwise it exits thinking
    // this instance is still running, or it cannot serve the web UI.
    const auto wasServing = httpServer->isRunning();
    httpServer->stop();
    if (localServer != nullptr)
        localServer->close();

    // The same arguments, without the executable: a --loglevel or a data directory has to
    // survive the restart. The environment does too, which is what the helper script sets.
    const auto arguments = QCoreApplication::arguments().mid(1);
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments)) {
        // Only the two listeners were closed, so undoing that leaves the window working.
        if (wasServing)
            httpServer->start();
        if (localServer != nullptr)
            localServer->listen();
        QMessageBox::warning(this, tr("Restart"), tr("YACReader Library could not be started again."));
        return;
    }

    prepareToCloseApp();

    qApp->exit(0);
}

void LibraryWindow::showNoLibrariesWidget()
{
    actions.disableAllActions();
    setSearchInputEnabled(false);
    contentKind = ContentKind::None;
    mainWidget->setCurrentIndex(1);
}

void LibraryWindow::showRootWidget()
{
    headerModel->setEnabled(true);
    setSearchInputEnabled(true);
    mainWidget->setCurrentIndex(0);
}

void LibraryWindow::showImportingWidget()
{
    actions.disableAllActions();
    importWidget->clear();
    headerModel->setEnabled(false);
    setSearchInputEnabled(false);
    mainWidget->setCurrentIndex(2);
}

bool lessThanModelIndexRow(const QModelIndex &m1, const QModelIndex &m2)
{
    return m1.row() < m2.row();
}

QModelIndexList LibraryWindow::getSelectedComics()
{
    // avoid selection.count()==0 forcing selection in comicsView
    auto *view = contentViewsManager->visibleComicsView();
    if (view == nullptr || view->selectionModel() == nullptr)
        return { };

    QModelIndexList selection = view->selectionModel()->selectedRows();
    QLOG_TRACE() << "selection count " << selection.length();
    std::sort(selection.begin(), selection.end(), lessThanModelIndexRow);

    // Nothing selected is not "the first comic": the actions work on the current comic, and
    // when there is none they have nothing to act on.
    if (selection.isEmpty()) {
        const auto current = view->currentIndex();
        if (current.isValid())
            selection.append(current);
    }
    return selection;
}

void LibraryWindow::updateViewsOnLibraryContentChanged(const QUuid &libraryId)
{
    if (unifiedMode) {
        // any library can change while the unified list is showing
        unifiedSession->rebuild();
        return;
    }

    if (libraryId != libraries.getUuid(loadedLibraryName())) {
        return;
    }

    foldersModel->reload();
    comicsModel->reload();
    contentViewsManager->updateCurrentComicView();
    navigationController->reloadRootContinueReading();
}

void LibraryWindow::updateViewsOnComicRemoved(quint64 libraryId, quint64 comicId)
{
    QLOG_DEBUG() << "[deleted] library" << libraryId << "comic" << comicId
                 << "loaded" << loadedLibraryName() << "unified" << unifiedMode;
    Q_UNUSED(comicId)

    if (unifiedMode) {
        // any library can have lost the comic while the unified list is showing. The write
        // calls for a rebuild of the order and a fresh directory panel, like trashChanged.
        unifiedSession->invalidateOrder();
        unifiedSession->rebuild();
        if (trashScope && !unifiedSearchActive)
            showUnifiedPage();
        if (panelListsDirectories())
            reloadDirectoryRows();
        return;
    }

    // The All directories page lists counts from every library, so a comic removed by
    // the reader changes its cards even when the loaded library is another one.
    if (panelListsDirectories())
        reloadDirectoryRows();

    if (libraryId != (quint64)libraries.getId(loadedLibraryName())) {
        QLOG_DEBUG() << "[deleted] nothing to reload: the comic is not in the library on screen";
        return;
    }

    foldersModel->reload();
    comicsModel->reload();
    contentViewsManager->updateCurrentComicView();
    navigationController->reloadRootContinueReading();
}

void LibraryWindow::updateViewsOnComicUpdateWithId(quint64 libraryId, quint64 comicId)
{
    if (unifiedMode) {
        // The page mixes every library and the comic can belong to any of them, so the
        // update is a rebuild. Looking up the loaded library would silently do nothing.
        unifiedSession->rebuild();
        return;
    }

    if (libraryId == (quint64)libraries.getId(loadedLibraryName())) {
        auto path = libraries.getPath(libraryId);
        if (path.isEmpty()) {
            return;
        }
        QString connectionName = "";
        {
            QSqlDatabase db = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(path));
            bool found;
            auto comic = DBHelper::loadComic(comicId, db, found);
            if (found) {
                updateViewsOnComicUpdate(libraryId, comic);
            }

            qDebug() << db.lastError();
            connectionName = db.connectionName();
        }
        QSqlDatabase::removeDatabase(connectionName);
    }
}

void LibraryWindow::updateViewsOnComicUpdate(quint64 libraryId, const ComicDB &comic)
{
    if (unifiedMode) {
        // The local server sends this when the reader saves its progress: the page, the read
        // flag, the rating and the bookmarks, none of which is a sort key (series, volume,
        // number, file name), so the order on screen is still the right one. The row is
        // refreshed in place, as a folder page does. A rebuild here would rescan every
        // library and replace the whole page and its 500 rows of the view, every time the
        // reader saves, which is what made the unified list feel slow the moment a comic
        // was opened, closed or jumped away from.
        //
        // Only the comic the server reports is refreshed: the next comic it marked as
        // opened in the database is left to the next load of its page (see updateComic()).
        const auto path = libraries.getPath(libraryId);
        if (!path.isEmpty())
            comicsModel->refreshRowFromDatabase(LibraryPaths::libraryDataPath(path), comic.info.id);

        // The save just touched the row the server reported, and the only other row it may
        // have written is the one it marked as opened; neither changes a sort key, so the
        // order stays valid and does not have to be read again.
        unifiedSession->revalidateOrder();
        return;
    }

    if (libraryId == (quint64)libraries.getId(loadedLibraryName())) {
        comicsModel->reload(comic);
        contentViewsManager->updateCurrentComicView();
        navigationController->reloadRootContinueReading();
    }
}

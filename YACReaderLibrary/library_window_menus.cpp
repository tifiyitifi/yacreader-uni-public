#include "library_window_menus.h"

#include "comic_management_coordinator.h"
#include "comic_model.h"
#include "feature_flags.h"
#include "folder_management_coordinator.h"
#include "folder_model.h"
#include "grid_comics_view.h"
#include "library_window.h"
#include "library_window_actions.h"
#include "organize_files_coordinator.h"
#include "reading_list_item.h"
#include "reading_list_model.h"
#include "theme.h"
#include "yacreader_content_views_manager.h"
#include "yacreader_folders_view.h"
#include "yacreader_global_gui.h"
#include "yacreader_library_list_widget.h"

#include <QAction>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>

#include <utility>

QString LibraryWindowMenus::typesHelpText(bool unified)
{
    QString text = LibraryWindowMenus::tr(
            "Comic - normal pages, read left to right.\n\n"
            "Manga - right to left: in double page the current page is on the right and the next one on the left, "
            "the page counter reads 5-4, the page arrows and the page flow follow the same direction, and the "
            "previous/next comic arrows are swapped.\n\n"
            "Western manga - a label only: the reader treats it like Comic.\n\n"
            "Web comic - the reader scrolls the pages continuously instead of turning them.\n\n"
            "4-koma - a label only: the reader treats it like Comic.\n\n"
            "A type set on a folder (or on a library) also applies to every comic inside it, recursively. "
            "Comics imported later inherit the type of their folder.\n\n"
            "When a comic is opened from a library its type decides the mode and hides the reader's own "
            "\"Double page manga mode\" setting; a file opened directly uses that setting instead.");

    if (unified) {
        text += QStringLiteral("\n\n") + LibraryWindowMenus::tr("In All libraries the type of a comic or of a folder is written to the library it belongs to, the same way "
                                                                "it is in a folder. The type of the \"All libraries\" entry itself only changes how the page is "
                                                                "shown: to write it to every library, use \"Apply this type to all libraries\".");
    }

    return text;
}

namespace {
struct TypeActions {
    QAction *comic;
    QAction *manga;
    QAction *westernManga;
    QAction *webComic;
    QAction *yonkoma;
    // unified-library only: the explicit "write this type to every library" entry
    QAction *applyToAllLibraries = nullptr;
};

void showTypesHelp(QWidget *parent, bool unified)
{
    QMessageBox box(parent);
    box.setWindowTitle(LibraryWindowMenus::tr("Comic types"));
    box.setIcon(QMessageBox::Information);
    box.setTextFormat(Qt::PlainText);
    box.setText(LibraryWindowMenus::typesHelpText(unified));
    box.exec();
}

// The explanation of the types, as a menu entry. Every menu that shows the types ends with
// it, and so does the menu of a row whose folder belongs to another library.
QAction *addTypesHelpAction(QMenu *menu, QWidget *dialogParent, const std::function<bool()> &isUnified = { })
{
    auto *action = new QAction(LibraryWindowMenus::tr("About these types..."), menu);
    menu->addAction(action);

    // the dialog runs its own event loop, so the menu is gone first; the window outlives
    // both the menu and the dialog
    QObject::connect(action, &QAction::triggered, dialogParent, [dialogParent, isUnified] { showTypesHelp(dialogParent, isUnified && isUnified()); }, Qt::QueuedConnection);
    return action;
}

TypeActions addTypeActions(QMenu *menu, QWidget *dialogParent,
                           const std::function<bool()> &isUnified = { },
                           const std::function<bool()> &hasUnifiedType = { })
{
    TypeActions typeActions {
        new QAction(LibraryWindowMenus::tr("comic"), menu),
        new QAction(LibraryWindowMenus::tr("manga"), menu),
        new QAction(LibraryWindowMenus::tr("western manga (left to right)"), menu),
        new QAction(LibraryWindowMenus::tr("web comic"), menu),
        new QAction(LibraryWindowMenus::tr("4koma (top to bottom)"), menu)
    };

    const QList<QAction *> actions { typeActions.comic, typeActions.manga, typeActions.westernManga, typeActions.webComic, typeActions.yonkoma };
    for (auto *action : actions) {
        action->setCheckable(true);
        menu->addAction(action);
    }

    if (isUnified) {
        // Only the unified page can write a type to every library: it is the one page whose
        // type is an override instead of the type of a comic.
        auto *applySeparator = menu->addSeparator();
        typeActions.applyToAllLibraries = new QAction(LibraryWindowMenus::tr("Apply this type to all libraries..."), menu);
        typeActions.applyToAllLibraries->setEnabled(false);
        menu->addAction(typeActions.applyToAllLibraries);

        // The same menu is reused by a library and by the pinned "All libraries" entry, so
        // the entry follows the mode instead of being built once for it.
        QObject::connect(menu, &QMenu::aboutToShow, menu, [isUnified, hasUnifiedType, applySeparator, apply = typeActions.applyToAllLibraries] {
            const bool unified = isUnified();
            applySeparator->setVisible(unified);
            apply->setVisible(unified);
            apply->setEnabled(unified && hasUnifiedType && hasUnifiedType());
        });
    }

    menu->addSeparator();
    addTypesHelpAction(menu, dialogParent, isUnified);

    return typeActions;
}

void setCheckedType(const TypeActions &actions, const std::optional<YACReader::FileType> &type)
{
    actions.comic->setChecked(type == YACReader::FileType::Comic);
    actions.manga->setChecked(type == YACReader::FileType::Manga);
    actions.westernManga->setChecked(type == YACReader::FileType::WesternManga);
    actions.webComic->setChecked(type == YACReader::FileType::WebComic);
    actions.yonkoma->setChecked(type == YACReader::FileType::Yonkoma);
}

void connectTypeActions(const TypeActions &actions, QObject *context, const std::function<void(YACReader::FileType)> &handler)
{
    QObject::connect(actions.comic, &QAction::triggered, context, [handler] { handler(YACReader::FileType::Comic); });
    QObject::connect(actions.manga, &QAction::triggered, context, [handler] { handler(YACReader::FileType::Manga); });
    QObject::connect(actions.westernManga, &QAction::triggered, context, [handler] { handler(YACReader::FileType::WesternManga); });
    QObject::connect(actions.webComic, &QAction::triggered, context, [handler] { handler(YACReader::FileType::WebComic); });
    QObject::connect(actions.yonkoma, &QAction::triggered, context, [handler] { handler(YACReader::FileType::Yonkoma); });
}
}

LibraryWindowMenus::LibraryWindowMenus(QMainWindow *window,
                                       LibraryWindowActions &actions,
                                       YACReaderLibraryListWidget *selectedLibrary,
                                       YACReaderFoldersView *foldersView,
                                       YACReaderContentViewsManager *contentViewsManager,
                                       FolderModel *foldersModel,
                                       FolderModelProxy *foldersModelProxy,
                                       ReadingListModel *listsModel,
                                       FolderManagementCoordinator *folderManagementCoordinator,
                                       ComicManagementCoordinator *comicManagementCoordinator,
                                       OrganizeFilesCoordinator *organizeFilesCoordinator,
                                       ComicSelectionProvider comicSelectionProvider,
                                       LibraryIdProvider libraryIdProvider,
                                       LibraryPathProvider libraryPathProvider,
                                       ThemeProvider themeProvider)
    : QObject(window), window(window), actions(actions), selectedLibrary(selectedLibrary), foldersView(foldersView), contentViewsManager(contentViewsManager), foldersModel(foldersModel), foldersModelProxy(foldersModelProxy), listsModel(listsModel), folderManagementCoordinator(folderManagementCoordinator), comicManagementCoordinator(comicManagementCoordinator), organizeFilesCoordinator(organizeFilesCoordinator), comicSelectionProvider(std::move(comicSelectionProvider)), libraryIdProvider(std::move(libraryIdProvider)), libraryPathProvider(std::move(libraryPathProvider)), themeProvider(std::move(themeProvider))
{
}

void LibraryWindowMenus::setUnifiedTypeProvider(UnifiedTypeProvider provider)
{
    unifiedTypeProvider = std::move(provider);
}

void LibraryWindowMenus::setUnifiedModeProvider(UnifiedModeProvider provider)
{
    unifiedModeProvider = std::move(provider);
}

void LibraryWindowMenus::setLibraryTypeProvider(LibraryTypeProvider provider)
{
    libraryTypeProvider = std::move(provider);
}

void LibraryWindowMenus::setupMenus()
{
    connect(foldersView, &QWidget::customContextMenuRequested, this, &LibraryWindowMenus::showFoldersContextMenu);
    auto gridView = contentViewsManager->gridView();
    connect(gridView, &GridComicsView::openFolderContextMenu, this, [this, gridView](const QPoint &point, const Folder &folder) {
        showGridFoldersContextMenu(gridView->mapToGlobal(point), folder);
    });
    connect(gridView, &GridComicsView::openContinueReadingComicContextMenu, this, [this, gridView](const QPoint &point, const ComicDB &comic) {
        showContinueReadingContextMenu(gridView->mapToGlobal(point), comic);
    });

    foldersView->addAction(actions.addFolderAction);
    foldersView->addAction(actions.renameFolderAction);
    foldersView->addAction(actions.deleteFolderAction);
    YACReader::addSperator(foldersView);

    foldersView->addAction(actions.openContainingFolderAction);
    foldersView->addAction(actions.updateFolderAction);
    YACReader::addSperator(foldersView);

    foldersView->addAction(actions.setFolderAsNotCompletedAction);
    foldersView->addAction(actions.setFolderAsCompletedAction);
    YACReader::addSperator(foldersView);

    foldersView->addAction(actions.setFolderAsReadAction);
    foldersView->addAction(actions.setFolderAsUnreadAction);
    YACReader::addSperator(foldersView);

    foldersView->addAction(actions.setFolderAsNormalAction);
    foldersView->addAction(actions.setFolderAsMangaAction);
    foldersView->addAction(actions.setFolderAsWesternMangaAction);
    foldersView->addAction(actions.setFolderAsWebComicAction);
    foldersView->addAction(actions.setFolderAsYonkomaAction);
    YACReader::addSperator(foldersView);

    foldersView->addAction(actions.setFolderCoverAction);
    foldersView->addAction(actions.deleteCustomFolderCoverAction);

    selectedLibrary->addAction(actions.updateLibraryAction);
    selectedLibrary->addAction(actions.emptyLibraryAction);
    selectedLibrary->addAction(actions.renameLibraryAction);
    selectedLibrary->addAction(actions.removeLibraryAction);
    YACReader::addSperator(selectedLibrary);

    // One menu serves every entry of the sidebar, so it has to ask which entry was
    // right-clicked. A library stays a library while the unified page is showing, and its
    // type has to be written to that library's own database. Only the pinned "All libraries"
    // entry has a type that is a view override of the page.
    // The page override only exists while the unified list is on screen; the pinned entry is
    // the only place that may offer it.
    const auto unifiedPage = [this] {
        return unifiedModeProvider && unifiedModeProvider();
    };

    // The libraries keep their own type menu: it is the one a library entry opens, and it
    // writes the type to that library.
    auto typeMenu = new QMenu(tr("Set type"), selectedLibrary);
    const auto typeActions = addTypeActions(typeMenu, window);
    connectTypeActions(typeActions, this, [this](YACReader::FileType type) {
        const QString libraryName = selectedLibrary->currentText();
        if (!libraryName.isEmpty())
            emit libraryTypeChangeRequested(libraryName, type);
        else
            emit currentLibraryTypeChangeRequested(type);
    });
    connect(typeMenu, &QMenu::aboutToShow, this, [this, typeActions] {
        const QString libraryName = selectedLibrary->currentText();
        if (!libraryName.isEmpty() && libraryTypeProvider) {
            if (const auto type = libraryTypeProvider(libraryName)) {
                setCheckedType(typeActions, type);
                return;
            }
        }
        setCheckedType(typeActions, foldersModel->getRootFolder().type);
    });

    // The pinned "All libraries" entry owns the session override of the page, and only while
    // that page is the unified list. On the other pages of every library the entry names a page
    // of libraries, not a list of comics: a type there would have nothing to apply to, so the
    // menu is not offered instead of closing without doing anything.
    auto pageTypeMenu = new QMenu(tr("View this page as..."), selectedLibrary);
    const auto pageTypeActions = addTypeActions(pageTypeMenu, window, unifiedPage, [this] { return unifiedTypeProvider && unifiedTypeProvider().has_value(); });
    connectTypeActions(pageTypeActions, this, [this](YACReader::FileType type) { emit unifiedTypeChangeRequested(type); });
    connect(pageTypeActions.applyToAllLibraries, &QAction::triggered, this, [this] { emit applyUnifiedTypeToAllLibrariesRequested(); }, Qt::QueuedConnection);
    connect(pageTypeMenu, &QMenu::aboutToShow, this, [this, pageTypeActions] {
        setCheckedType(pageTypeActions, unifiedTypeProvider ? unifiedTypeProvider() : std::nullopt);
    });

    // The pinned entry only offers the menu on the unified list. The list widget names the
    // entry it is building the menu for, because a right click does not select it.
    connect(selectedLibrary, &YACReaderLibraryListWidget::contextMenuAboutToShow, this, [this, unifiedPage, pageTypeMenu](int index) {
        pageTypeMenu->menuAction()->setVisible(unifiedPage() && selectedLibrary->entryKind(index) == YACReaderLibraryListWidget::EntryKind::AllLibraries);
    });

    // The read-only answer of a library can change while the window is open (a drive or a
    // share comes back, a folder is moved back): ask the disk again before the menu that
    // can offer Update is built, instead of showing the answer of the load that saw it
    // empty (U9).
    connect(selectedLibrary, &YACReaderLibraryListWidget::contextMenuAboutToShow, this, [this](int) {
        if (auto *libraryWindow = qobject_cast<LibraryWindow *>(window))
            libraryWindow->recheckLibraryReadOnly();
    });

    selectedLibrary->addAction(typeMenu->menuAction());
    // The pinned entries have no library of their own. "All libraries" carries the type of
    // the page, which is a view override; the trash is not a library at all.
    selectedLibrary->setPinnedActions({ actions.updateLibraryAction, pageTypeMenu->menuAction() });
    YACReader::addSperator(selectedLibrary);

    selectedLibrary->addAction(actions.rescanLibraryForXMLInfoAction);
    selectedLibrary->addAction(actions.repairLibraryAction);
    YACReader::addSperator(selectedLibrary);

    selectedLibrary->addAction(actions.backupLibraryAction);
    selectedLibrary->addAction(actions.restoreLibraryAction);
    selectedLibrary->addAction(actions.repairLibraryDatabaseAction);
    selectedLibrary->addAction(actions.recoverLibraryAccessAction);
    YACReader::addSperator(selectedLibrary);

    selectedLibrary->addAction(actions.exportComicsInfoAction);
    selectedLibrary->addAction(actions.importComicsInfoAction);
    YACReader::addSperator(selectedLibrary);

    selectedLibrary->addAction(actions.exportLibraryAction);
    selectedLibrary->addAction(actions.importLibraryAction);
    YACReader::addSperator(selectedLibrary);

    selectedLibrary->addAction(actions.openLibraryFolderAction);
    selectedLibrary->addAction(actions.showLibraryInfo);

#ifdef Q_OS_MACOS
    auto menuBar = window->menuBar();

    auto libraryMenu = new QMenu(tr("Library"), menuBar);
    libraryMenu->addAction(actions.updateLibraryAction);
    libraryMenu->addAction(actions.emptyLibraryAction);
    libraryMenu->addAction(actions.renameLibraryAction);
    libraryMenu->addAction(actions.removeLibraryAction);
    libraryMenu->addSeparator();
    libraryMenu->addMenu(typeMenu);
    libraryMenu->addSeparator();
    libraryMenu->addAction(actions.rescanLibraryForXMLInfoAction);
    libraryMenu->addAction(actions.repairLibraryAction);
    libraryMenu->addSeparator();
    libraryMenu->addAction(actions.backupLibraryAction);
    libraryMenu->addAction(actions.restoreLibraryAction);
    libraryMenu->addAction(actions.repairLibraryDatabaseAction);
    libraryMenu->addAction(actions.recoverLibraryAccessAction);
    libraryMenu->addSeparator();
    libraryMenu->addAction(actions.exportComicsInfoAction);
    libraryMenu->addAction(actions.importComicsInfoAction);
    libraryMenu->addSeparator();
    libraryMenu->addAction(actions.exportLibraryAction);
    libraryMenu->addAction(actions.importLibraryAction);
    libraryMenu->addSeparator();
    libraryMenu->addAction(actions.openLibraryFolderAction);
    libraryMenu->addAction(actions.showLibraryInfo);
    // Same recheck as the sidebar menu: the answer can change while the window is open.
    connect(libraryMenu, &QMenu::aboutToShow, this, [this] {
        if (auto *libraryWindow = qobject_cast<LibraryWindow *>(window))
            libraryWindow->recheckLibraryReadOnly();
    });

    auto folderMenu = new QMenu(tr("Folder"), menuBar);
    folderMenu->addAction(actions.openContainingFolderAction);
    folderMenu->addAction(actions.renameFolderAction);
    folderMenu->addAction(actions.updateFolderAction);
    folderMenu->addSeparator();
    folderMenu->addAction(actions.rescanXMLFromCurrentFolderAction);
    folderMenu->addSeparator();
    folderMenu->addAction(actions.setFolderAsNotCompletedAction);
    folderMenu->addAction(actions.setFolderAsCompletedAction);
    folderMenu->addSeparator();
    folderMenu->addAction(actions.setFolderAsReadAction);
    folderMenu->addAction(actions.setFolderAsUnreadAction);
    folderMenu->addSeparator();
    folderMenu->addAction(actions.setFolderAsNormalAction);
    folderMenu->addAction(actions.setFolderAsMangaAction);
    folderMenu->addAction(actions.setFolderAsWesternMangaAction);
    folderMenu->addAction(actions.setFolderAsWebComicAction);
    folderMenu->addAction(actions.setFolderAsYonkomaAction);
    folderMenu->addSeparator();
    folderMenu->addAction(actions.setFolderCoverAction);
    folderMenu->addAction(actions.deleteCustomFolderCoverAction);

    auto comicMenu = new QMenu(tr("Comic"), menuBar);
    comicMenu->addAction(actions.openContainingFolderComicAction);
    // compare: the shortcut is shown here, so the entry is found without the context menu
    comicMenu->addAction(actions.compareComicsAction);
    comicMenu->addAction(actions.compareCutCopiesAction);
    comicMenu->addSeparator();
    comicMenu->addAction(actions.resetComicRatingAction);

    menuBar->addMenu(libraryMenu);
    menuBar->addMenu(folderMenu);
    menuBar->addMenu(comicMenu);
#endif
}

void LibraryWindowMenus::showComicsViewContextMenu(const QPoint &point)
{
    showComicsContextMenu(point, true);
}

void LibraryWindowMenus::showComicsItemContextMenu(const QPoint &point)
{
    showComicsContextMenu(point, false);
}

QMenu *LibraryWindowMenus::createComicsContextMenu(bool showFullScreenAction)
{
    const auto selection = comicSelectionProvider();
    const bool trashPage = comicManagementCoordinator->isTrashPage();
    auto menu = new QMenu(window);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);

    // unified-library: a row of the unified list can be opened with the order of its own
    // library, with the search results, or shown in its folder
    if (comicManagementCoordinator->isUnifiedPage()) {
        menu->addAction(actions.openWithinLibraryAction);
        if (comicManagementCoordinator->isUnifiedSearch())
            menu->addAction(actions.openWithinSearchAction);
        menu->addAction(actions.showInLibraryAction);
        menu->addSeparator();
    }

    QMenu *typeMenu = nullptr;
    if (!trashPage) {
        // The type of a row of the page is written to the library of that row, the same action
        // a folder uses. Only the "All libraries" entry of the sidebar keeps a type of its own,
        // and that one is a view override, so the row menu never offers it. A row of the trash
        // is on its way out: the write would have nothing to name.
        typeMenu = new QMenu(tr("Set type"), menu);
        const auto typeActions = addTypeActions(typeMenu, window);
        connectTypeActions(typeActions, menu, [this](YACReader::FileType type) { comicManagementCoordinator->setSelectedComicsType(type); });
        if (selection.size() == 1)
            setCheckedType(typeActions, selection.constFirst().data(ComicModel::TypeRole).value<YACReader::FileType>());
    }

    menu->addAction(actions.openComicAction);
    // compare: greyed unless the view holds exactly two comics. A unified page resolves the
    // library of each row when the pair is opened.
    menu->addAction(actions.compareComicsAction);
    menu->addAction(actions.compareCutCopiesAction);
    menu->addAction(actions.saveCoversToAction);
    menu->addSeparator();
    menu->addAction(actions.openContainingFolderComicAction);
    menu->addAction(actions.updateCurrentFolderAction);
    menu->addSeparator();
    menu->addAction(actions.editSelectedComicsAction);
    menu->addAction(actions.getInfoAction);
    if (!comicManagementCoordinator->isUnifiedPage() && comicManagementCoordinator->canMatchSelectionToLibraryComic()) {
        auto matchAction = menu->addAction(tr("Match to library comic..."));
        // the dialog runs its own event loop, so the menu is gone first
        connect(matchAction, &QAction::triggered, comicManagementCoordinator, &ComicManagementCoordinator::matchSelectedToLibraryComic, Qt::QueuedConnection);
    }
    menu->addAction(actions.asignOrderAction);
    if (const auto folderId = comicManagementCoordinator->shownFolderId();
        folderId && !comicManagementCoordinator->isUnifiedPage()) {
        auto trackAction = menu->addAction(tr("Track missing issues..."));
        connect(trackAction, &QAction::triggered, comicManagementCoordinator, [coordinator = comicManagementCoordinator, folderId = *folderId] { coordinator->trackMissingIssues(folderId); }, Qt::QueuedConnection);
    }
    if (const auto readingListId = comicManagementCoordinator->shownReadingListId()) {
        auto trackAction = menu->addAction(tr("Track missing issues..."));
        connect(trackAction, &QAction::triggered, comicManagementCoordinator, [coordinator = comicManagementCoordinator, readingListId = *readingListId] { coordinator->trackMissingIssuesInReadingList(readingListId); }, Qt::QueuedConnection);
    }
    if (YACReader::FeatureFlags::organizeFiles) {
        menu->addSeparator();
        menu->addAction(actions.renameComicsFilesAction);
        menu->addAction(actions.organizeComicsFilesAction);
    }
    menu->addSeparator();
    menu->addAction(actions.selectAllComicsAction);
    menu->addSeparator();
    menu->addAction(actions.setAsReadAction);
    menu->addAction(actions.setAsNonReadAction);
    menu->addSeparator();
    if (typeMenu != nullptr) {
        menu->addMenu(typeMenu);
        menu->addSeparator();
    }
    menu->addAction(actions.resetComicRatingAction);
    menu->addSeparator();
    menu->addAction(actions.deleteMetadataAction);
    if (comicManagementCoordinator->hasCustomCoverInSelection() && !comicManagementCoordinator->isUnifiedPage()) {
        auto resetCustomCoverAction = menu->addAction(tr("Delete custom cover"));
        connect(resetCustomCoverAction, &QAction::triggered, menu, [this] { comicManagementCoordinator->resetSelectedCustomCovers(); });
    }
    menu->addSeparator();
    if (trashPage) {
        // The Trash page has two deletions and no plain one: the warning-only Delete entry
        // of the other pages would sit next to them with nothing to do. The two entries are
        // built here so their wording stays local to this menu and no shortcut is registered.
        if (comicManagementCoordinator->canRecycleSelectedComics()) {
            auto *recycleAction = menu->addAction(tr("Delete to the computer recycle bin"));
            connect(recycleAction, &QAction::triggered, comicManagementCoordinator, &ComicManagementCoordinator::recycleSelectedComics);
            auto *permanentAction = menu->addAction(tr("Delete permanently (cannot be recovered)"));
            connect(permanentAction, &QAction::triggered, comicManagementCoordinator, &ComicManagementCoordinator::permanentlyDeleteSelectedComics);
        }
        menu->addAction(actions.restoreComicsAction);
    } else {
        menu->addAction(actions.deleteComicsAction);
        menu->addAction(actions.deleteComicsPermanentlyAction);
        menu->addAction(actions.restoreComicsAction);
    }
    menu->addSeparator();
    menu->addAction(actions.addToMenuAction);
    auto subMenu = new QMenu(menu);
    setupAddToSubmenu(*subMenu);

#ifndef Q_OS_MACOS
    if (showFullScreenAction) {
        menu->addSeparator();
        menu->addAction(actions.toggleFullScreenAction);
    }
#else
    Q_UNUSED(showFullScreenAction);
#endif

    return menu;
}

void LibraryWindowMenus::showComicsContextMenu(const QPoint &point, bool showFullScreenAction)
{
    QMenu *menu = createComicsContextMenu(showFullScreenAction);
    menu->popup(contentViewsManager->comicsView->mapToGlobal(point));
}

void LibraryWindowMenus::showGridFoldersContextMenu(const QPoint &point, const Folder &folder)
{
    auto menu = new QMenu(window);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);

    const auto folderId = folder.id.value();
    const auto libraryPath = libraryPathProvider();
    const auto &theme = themeProvider();

    auto openContainingFolderAction = new QAction(tr("Open folder..."), menu);
    openContainingFolderAction->setIcon(theme.menuIcons.openContainingFolderIcon);
    auto updateFolderAction = new QAction(tr("Update folder"), menu);
    updateFolderAction->setIcon(theme.menuIcons.updateCurrentFolderIcon);
    auto renameFolderAction = new QAction(tr("Rename folder"), menu);
    renameFolderAction->setIcon(theme.sidebarIcons.renameListIcon);
    auto renameFilesAction = new QAction(tr("Rename files..."), menu);
    auto organizeFilesAction = new QAction(tr("Organize into folders..."), menu);
    auto rescanLibraryForXMLInfoAction = new QAction(tr("Rescan library for XML info"), menu);
    auto setFolderAsNotCompletedAction = new QAction(tr("Set as uncompleted"), menu);
    auto setFolderAsCompletedAction = new QAction(tr("Set as completed"), menu);
    auto setFolderAsReadAction = new QAction(tr("Set as read"), menu);
    auto setFolderAsUnreadAction = new QAction(tr("Set as unread"), menu);
    auto setFolderCoverAction = new QAction(tr("Set custom cover"), menu);
    auto deleteCustomFolderCoverAction = new QAction(tr("Delete custom cover"), menu);
    auto trackMissingIssuesAction = new QAction(tr("Track missing issues..."), menu);

    menu->addAction(openContainingFolderAction);
    menu->addAction(renameFolderAction);
    menu->addAction(updateFolderAction);
    menu->addSeparator();
    menu->addAction(trackMissingIssuesAction);
    if (YACReader::FeatureFlags::organizeFiles) {
        menu->addSeparator();
        menu->addAction(renameFilesAction);
        menu->addAction(organizeFilesAction);
    }
    menu->addSeparator();
    menu->addAction(rescanLibraryForXMLInfoAction);
    menu->addSeparator();
    menu->addAction(folder.completed ? setFolderAsNotCompletedAction : setFolderAsCompletedAction);
    menu->addSeparator();
    menu->addAction(folder.finished ? setFolderAsUnreadAction : setFolderAsReadAction);
    menu->addSeparator();

    // A folder is always written to the library that holds it, also while the unified page is
    // showing: the page's own type belongs to the pinned "All libraries" entry, not to a
    // folder of one library.
    auto typeMenu = new QMenu(tr("Set type"), menu);
    const auto typeActions = addTypeActions(typeMenu, window);
    setCheckedType(typeActions, folder.type);
    menu->addMenu(typeMenu);

    connect(openContainingFolderAction, &QAction::triggered, menu, [this, folderId, libraryPath] { folderManagementCoordinator->openFolder(folderId, libraryPath); });
    connect(updateFolderAction, &QAction::triggered, menu, [this, folder] { emit folderUpdateRequested(foldersModel->getIndexFromFolder(folder)); });
    connect(renameFolderAction, &QAction::triggered, menu, [this, folderId, libraryPath] { folderManagementCoordinator->renameFolder(folderId, libraryPath); });
    connect(renameFilesAction, &QAction::triggered, menu, [this, folder] { organizeFilesCoordinator->renameFolder(foldersModel->getIndexFromFolder(folder)); });
    connect(organizeFilesAction, &QAction::triggered, menu, [this, folder] { organizeFilesCoordinator->organizeFolder(foldersModel->getIndexFromFolder(folder)); });
    connect(rescanLibraryForXMLInfoAction, &QAction::triggered, menu, [this, folder] { emit folderXmlRescanRequested(foldersModel->getIndexFromFolder(folder)); });
    connect(setFolderAsNotCompletedAction, &QAction::triggered, menu, [this, folderId, libraryPath] { folderManagementCoordinator->setFolderCompleted(folderId, libraryPath, false); });
    connect(setFolderAsCompletedAction, &QAction::triggered, menu, [this, folderId, libraryPath] { folderManagementCoordinator->setFolderCompleted(folderId, libraryPath, true); });
    connect(setFolderAsReadAction, &QAction::triggered, menu, [this, folderId, libraryPath] { folderManagementCoordinator->setFolderRead(folderId, libraryPath, true); });
    connect(setFolderAsUnreadAction, &QAction::triggered, menu, [this, folderId, libraryPath] { folderManagementCoordinator->setFolderRead(folderId, libraryPath, false); });
    connectTypeActions(typeActions, menu, [this, folderId, libraryPath](YACReader::FileType type) { folderManagementCoordinator->setFolderType(folderId, libraryPath, type); });
    connect(setFolderCoverAction, &QAction::triggered, menu, [this, folderId, libraryPath] { folderManagementCoordinator->selectAndSetCustomCover(folderId, libraryPath); });
    connect(deleteCustomFolderCoverAction, &QAction::triggered, menu, [this, folderId, libraryPath] { folderManagementCoordinator->resetCustomCover(folderId, libraryPath); });
    connect(trackMissingIssuesAction, &QAction::triggered, comicManagementCoordinator, [coordinator = comicManagementCoordinator, folderId] { coordinator->trackMissingIssues(folderId); }, Qt::QueuedConnection);

    menu->addSeparator();
    menu->addAction(setFolderCoverAction);
    if (!folder.customImage.isEmpty())
        menu->addAction(deleteCustomFolderCoverAction);

    menu->popup(point);
}

void LibraryWindowMenus::showContinueReadingContextMenu(const QPoint &point, const ComicDB &comic)
{
    QMenu menu;
    auto goToLocationAction = new QAction(tr("Go to location"), &menu);
    menu.addAction(goToLocationAction);
    auto setAsReadAction = new QAction(tr("Set as read"), &menu);
    setAsReadAction->setIcon(themeProvider().comicsViewToolbar.setAsReadIcon);
    menu.addAction(setAsReadAction);
    auto setAsUnreadAction = new QAction(tr("Set as unread"), &menu);
    setAsUnreadAction->setIcon(themeProvider().comicsViewToolbar.setAsUnreadIcon);
    menu.addAction(setAsUnreadAction);

    connect(goToLocationAction, &QAction::triggered, &menu, [this, comic] { emit comicLocationRequested(comic); });
    connect(setAsReadAction, &QAction::triggered, &menu, [this, comic] { comicManagementCoordinator->setComicRead(libraryIdProvider(), comic); });
    connect(setAsUnreadAction, &QAction::triggered, &menu, [this, comic] { comicManagementCoordinator->setComicUnread(libraryIdProvider(), comic); });
    menu.exec(point);
}

void LibraryWindowMenus::setupAddToSubmenu(QMenu &menu)
{
    menu.addAction(actions.addToFavoritesAction);
    actions.addToMenuAction->setMenu(&menu);

    const auto labels = listsModel->getLabels();
    if (!labels.isEmpty())
        menu.addSeparator();
    for (auto *label : labels) {
        auto action = new QAction(label->getIcon(), label->name(), &menu);
        menu.addAction(action);

        const auto labelId = label->getId();
        connect(action, &QAction::triggered, comicManagementCoordinator, [coordinator = comicManagementCoordinator, labelId] { coordinator->addSelectedComicsToLabel(labelId); });
    }
}

void LibraryWindowMenus::showFoldersContextMenu(const QPoint &point)
{
    const auto clicked = foldersView->indexAt(point);
    const auto sourceIndex = static_cast<LibraryWindow *>(window)->folderIndexFromPanelIndex(clicked);

    // The panel can list folders of libraries that are not loaded - and the rows of the
    // All items mode are libraries, not folders. The folder actions would write to the wrong
    // database there; the type of a folder of another library is written by opening that
    // library, and the explanation of the types belongs to every row.
    if (!sourceIndex.isValid()) {
        if (!clicked.isValid())
            return;

        QMenu menu;
        // A library root is a folder too, and its type is the type of the library. The row
        // names the library, so the folder ids of the loaded tree are not needed.
        if (const auto target = static_cast<LibraryWindow *>(window)->folderTargetFromPanelIndex(clicked)) {
            auto typeMenu = new QMenu(tr("Set type"), &menu);
            const auto typeActions = addTypeActions(typeMenu, window);
            // The row knows where its folder is, so the menu checks the type stored for that
            // folder - the same type the same command writes.
            setCheckedType(typeActions, static_cast<LibraryWindow *>(window)->folderTypeAt(target->folderId, target->libraryPath));
            connectTypeActions(typeActions, &menu, [this, target = *target](YACReader::FileType type) {
                folderManagementCoordinator->setFolderType(target.folderId, target.libraryPath, type);
            });
            menu.addMenu(typeMenu);
            menu.addSeparator();
        }
        addTypesHelpAction(&menu, window);
        menu.exec(foldersView->mapToGlobal(point));
        return;
    }

    const auto folder = foldersModel->getFolder(sourceIndex);

    QMenu menu;
    menu.addAction(actions.openContainingFolderAction);
    menu.addAction(actions.renameFolderAction);
    menu.addAction(actions.updateFolderAction);
    menu.addSeparator();
    auto trackAction = menu.addAction(tr("Track missing issues..."));
    connect(trackAction, &QAction::triggered, comicManagementCoordinator, [coordinator = comicManagementCoordinator, folderId = folder.id.value()] { coordinator->trackMissingIssues(folderId); }, Qt::QueuedConnection);
    if (YACReader::FeatureFlags::organizeFiles) {
        menu.addSeparator();
        menu.addAction(actions.renameFilesAction);
        menu.addAction(actions.organizeFilesAction);
    }
    menu.addSeparator();
    menu.addAction(actions.rescanXMLFromCurrentFolderAction);
    menu.addSeparator();
    menu.addAction(folder.completed ? actions.setFolderAsNotCompletedAction : actions.setFolderAsCompletedAction);
    menu.addSeparator();
    menu.addAction(folder.finished ? actions.setFolderAsUnreadAction : actions.setFolderAsReadAction);
    menu.addSeparator();
    // The folder is written to the library that holds it, and the menu checks the type stored
    // for that folder. The shared current-folder actions are not used here: this menu belongs
    // to the row that was right-clicked, which is not always the row the content is on.
    auto typeMenu = new QMenu(tr("Set type"), &menu);
    const auto typeActions = addTypeActions(typeMenu, window);
    setCheckedType(typeActions, folder.type);
    connectTypeActions(typeActions, &menu, [this, folderId = folder.id.value(), libraryPath = libraryPathProvider()](YACReader::FileType type) {
        folderManagementCoordinator->setFolderType(folderId, libraryPath, type);
    });
    menu.addMenu(typeMenu);
    menu.addSeparator();
    menu.addAction(actions.setFolderCoverAction);
    if (!folder.customImage.isEmpty())
        menu.addAction(actions.deleteCustomFolderCoverAction);

    menu.exec(foldersView->mapToGlobal(point));
}

#ifndef LIBRARY_WINDOW_ACTIONS_H
#define LIBRARY_WINDOW_ACTIONS_H

#include "qaction.h"
#include "yacreader_global_gui.h"

#include <QAction>
#include <QCoreApplication>
#include <QModelIndex>
#include <QSettings>

#include <functional>

class LibraryWindow;
class YACReaderHistoryController;
class YACReaderNavigationController;
class EditShortcutsDialog;
class HelpAboutDialog;
class YACReaderContentViewsManager;
class YACReaderFoldersView;
class YACReaderOptionsDialog;
class ServerConfigDialog;
class RecentVisibilityCoordinator;
class ComicManagementCoordinator;
class ReadingListManagementCoordinator;
class FolderManagementCoordinator;
class OrganizeFilesCoordinator;
class LibraryManagementCoordinator;
class LibraryDatabaseMaintenanceCoordinator;
class LibraryRepairCoordinator;
class RenameLibraryDialog;
struct Theme;

class ComicModel;

// What the libraries part of the window can offer: with every library on screen there is no
// current library to update, so the entry updates all of them instead.
struct LibraryUpdateScope {
    std::function<bool()> showsEveryLibrary;
    std::function<void()> updateEveryLibrary;
};

class LibraryWindowActions
{
    Q_DECLARE_TR_FUNCTIONS(LibraryWindowActions)
public:
    QAction *backAction;
    QAction *forwardAction;

    QAction *openComicAction;
    QAction *createLibraryAction;
    QAction *openLibraryAction;

    QAction *exportComicsInfoAction;
    QAction *importComicsInfoAction;

    QAction *exportLibraryAction;
    QAction *importLibraryAction;

    QAction *rescanLibraryForXMLInfoAction;

    QAction *updateLibraryAction;
    // Removes every comic and folder of the current library, for a root that is
    // empty on purpose. Only offered when the root is there and holds nothing.
    QAction *emptyLibraryAction;
    QAction *backupLibraryAction;
    QAction *restoreLibraryAction;
    QAction *repairLibraryDatabaseAction;
    QAction *recoverLibraryAccessAction;
    QAction *repairLibraryAction;
    QAction *removeLibraryAction;
    QAction *helpAboutAction;
    QAction *renameLibraryAction;

    QAction *openLibraryFolderAction;
    QAction *showLibraryInfo;

#ifndef Q_OS_MACOS
    QAction *toggleFullScreenAction;
#endif
    QAction *optionsAction;
    QAction *serverConfigAction;
    QAction *toggleComicsViewAction;
    // Checkable and exclusive; the content views manager checks the current view.
    QAction *gridViewAction;
    QAction *flowViewAction;
    QAction *infoViewAction;

    // folder panel: one button with the three ways of listing where the comics are
    QAction *folderPanelModeAction;
    QAction *pathTreeModeAction;
    QAction *allDirectoriesModeAction;
    QAction *allItemsModeAction;
    // the menu entry below the three modes: why the panel is built the way it is
    QAction *folderModesHelpAction;
    // the icon and the check mark follow the mode the window is in
    void syncFolderPanelMode(YACReader::FolderPanelMode mode);
    // history: the page of the comics that were opened, toggled by the same key as the reader
    QAction *showHistoryAction;
    // the "?" of the libraries, folders, reading lists and history panels
    QAction *librariesHelpAction;
    QAction *foldersHelpAction;
    QAction *readingListsHelpAction;
    QAction *historyHelpAction;
    QAction *firstPageAction;
    QAction *previousPageAction;
    QAction *nextPageAction;
    QAction *lastPageAction;
    // unified-library: open a row with the order of its own library, or go to its folder
    QAction *openWithinLibraryAction;
    QAction *openWithinSearchAction;
    QAction *showInLibraryAction;

    // tree actions
    QAction *addFolderAction;
    QAction *renameFolderAction;
    QAction *deleteFolderAction;
    //--
    QAction *setRootIndexAction;
    QAction *expandAllNodesAction;
    QAction *colapseAllNodesAction;

    QAction *openContainingFolderAction;
    QAction *renameFilesAction;
    QAction *organizeFilesAction;
    QAction *saveCoversToAction;
    //--
    QAction *setFolderAsNotCompletedAction;
    QAction *setFolderAsCompletedAction;
    //--
    QAction *setFolderAsReadAction;
    QAction *setFolderAsUnreadAction;
    //--
    QAction *setFolderAsMangaAction;
    QAction *setFolderAsNormalAction;
    QAction *setFolderAsWesternMangaAction;
    QAction *setFolderAsWebComicAction;
    QAction *setFolderAsYonkomaAction;
    //--
    QAction *setFolderCoverAction;
    QAction *deleteCustomFolderCoverAction;

    QAction *openContainingFolderComicAction;
    QAction *renameComicsFilesAction;
    QAction *organizeComicsFilesAction;
    // compare: the two comics selected in the view, side by side in one reader window
    QAction *compareComicsAction;
    // page-edit: the same two comics, but in the comparison window that walks a
    // copy against its original page by page. No shortcut and no menu outside
    // the comic context menus.
    QAction *compareCutCopiesAction;
    QAction *setAsReadAction;
    QAction *setAsNonReadAction;

    QAction *setMangaAction;
    QAction *setNormalAction;
    QAction *setWesternMangaAction;
    QAction *setWebComicAction;
    QAction *setYonkomaAction;

    QAction *showHideMarksAction;
    QAction *getInfoAction; // comic vine
    QAction *resetComicRatingAction;

    QAction *toogleShowRecentIndicatorAction;

    // edit info actions
    QAction *selectAllComicsAction;
    QAction *editSelectedComicsAction;
    QAction *asignOrderAction;
    QAction *forceCoverExtractedAction;
    QAction *deleteComicsAction;
    QAction *deleteComicsPermanentlyAction;
    QAction *restoreComicsAction;
    QAction *deleteMetadataAction;

    QAction *focusSearchLineAction;
    QAction *focusComicsViewAction;

    QAction *showEditShortcutsAction;

    QAction *quitAction;

    QAction *updateFolderAction;
    QAction *updateCurrentFolderAction;
    QAction *rescanXMLFromCurrentFolderAction;

    // reading lists actions
    QAction *newListMenuAction;
    QAction *addReadingListAction;
    QAction *importReadingListsAction;
    QAction *addSmartListAction;
    QAction *addListFolderAction;
    QAction *deleteReadingListAction;
    QAction *addLabelAction;
    QAction *renameListAction;
    //--
    QAction *addToMenuAction;
    QAction *addToFavoritesAction;

    LibraryWindowActions();
    void createActions(LibraryWindow *window, QSettings *settings);
    void createConnections(YACReaderHistoryController *historyController,
                           YACReaderNavigationController *navigationController,
                           LibraryWindow *window,
                           HelpAboutDialog *had,
                           YACReaderContentViewsManager *contentViewsManager,
                           EditShortcutsDialog *editShortcutsDialog,
                           YACReaderFoldersView *foldersView,
                           YACReaderOptionsDialog *optionsDialog,
                           ServerConfigDialog *serverConfigDialog,
                           RecentVisibilityCoordinator *recentVisibilityCoordinator,
                           ComicManagementCoordinator *comicManagementCoordinator,
                           ReadingListManagementCoordinator *readingListManagementCoordinator,
                           FolderManagementCoordinator *folderManagementCoordinator,
                           OrganizeFilesCoordinator *organizeFilesCoordinator,
                           LibraryManagementCoordinator *libraryManagementCoordinator,
                           LibraryDatabaseMaintenanceCoordinator *libraryDatabaseMaintenanceCoordinator,
                           LibraryRepairCoordinator *libraryRepairCoordinator,
                           RenameLibraryDialog *renameLibraryDialog,
                           const LibraryUpdateScope &updateScope);

    void setComicActionsDisabled(bool disabled);
    void setComicSelectionActionsEnabled(bool enabled);
    // each action is enabled when a selected row supports it; open and open folder use the current row
    void setComicSelectionActionsEnabled(const ComicModel &model, const QModelIndexList &selection, const QModelIndex &current);
    void disableLibrariesActions(bool disabled);
    void disableNoUpdatedLibrariesActions(bool disabled);
    void disableFoldersActions(bool disabled);
    void disableAllActions();
    QAction *comicsViewAction(YACReader::ComicsViewStatus status) const;
    void setUpShortcutsManagement(EditShortcutsDialog *editShortcutsDialog);
    void updateTheme(const Theme &theme);
};

#endif // LIBRARY_WINDOW_ACTIONS_H

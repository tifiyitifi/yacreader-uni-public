#ifndef LIBRARY_WINDOW_MENUS_H
#define LIBRARY_WINDOW_MENUS_H

#include "comic_db.h"
#include "folder.h"
#include "yacreader_global.h"

#include <QModelIndex>
#include <QObject>

#include <functional>
#include <optional>

class ComicManagementCoordinator;
class FolderManagementCoordinator;
class FolderModel;
class FolderModelProxy;
class LibraryWindowActions;
class OrganizeFilesCoordinator;
class QMainWindow;
class QMenu;
class QPoint;
class ReadingListModel;
struct Theme;
class YACReaderContentViewsManager;
class YACReaderFoldersView;
class YACReaderLibraryListWidget;

class LibraryWindowMenus : public QObject
{
    Q_OBJECT

public:
    using ComicSelectionProvider = std::function<QModelIndexList()>;
    using LibraryIdProvider = std::function<qulonglong()>;
    using LibraryPathProvider = std::function<QString()>;
    using ThemeProvider = std::function<const Theme &()>;
    // unified-library: the type the unified page is being read with, empty when the page
    // follows the type of every comic
    using UnifiedTypeProvider = std::function<std::optional<YACReader::FileType>()>;
    // unified-library: whether the window is in the mode, also while the page is indexing
    using UnifiedModeProvider = std::function<bool()>;
    // The type a named library has on disk, used to check the right-click menu of that
    // library even while the window is showing the All libraries page.
    using LibraryTypeProvider = std::function<std::optional<YACReader::FileType>(const QString &libraryName)>;

    explicit LibraryWindowMenus(QMainWindow *window,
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
                                ThemeProvider themeProvider);

    void setupMenus();

    // The explanation of the comic types, which the type menus and the "?" of the panels
    // show. `unified` adds the paragraph about the All libraries page: a folder's type is
    // written to its own library, while the page's own type is only a view override.
    static QString typesHelpText(bool unified = false);

    // Builds the comics context menu without showing it; the caller owns the returned menu.
    QMenu *createComicsContextMenu(bool showFullScreenAction = false);

    // unified-library: the checked type of the unified page, which is not stored anywhere
    void setUnifiedTypeProvider(UnifiedTypeProvider provider);
    void setUnifiedModeProvider(UnifiedModeProvider provider);
    void setLibraryTypeProvider(LibraryTypeProvider provider);

public slots:
    void showComicsViewContextMenu(const QPoint &point);
    void showComicsItemContextMenu(const QPoint &point);
    void showGridFoldersContextMenu(const QPoint &point, const Folder &folder);
    void showContinueReadingContextMenu(const QPoint &point, const ComicDB &comic);
    void showFoldersContextMenu(const QPoint &point);

signals:
    void currentLibraryTypeChangeRequested(YACReader::FileType type);
    // A library of the sidebar, including while the All libraries page is showing: this is a
    // write to that library's database, not a view override of the page.
    void libraryTypeChangeRequested(const QString &libraryName, YACReader::FileType type);
    // unified-library: the type of the "All libraries" entry itself, a view override of the
    // page. It is emitted by that entry of the sidebar and by the folder menus of the unified
    // page; writing the type to every library is applyUnifiedTypeToAllLibrariesRequested.
    void unifiedTypeChangeRequested(YACReader::FileType type);
    void applyUnifiedTypeToAllLibrariesRequested();
    void folderUpdateRequested(const QModelIndex &folder);
    void folderXmlRescanRequested(const QModelIndex &folder);
    void comicLocationRequested(const ComicDB &comic);

private:
    void showComicsContextMenu(const QPoint &point, bool showFullScreenAction);
    void setupAddToSubmenu(QMenu &menu);

    QMainWindow *window;
    LibraryWindowActions &actions;
    YACReaderLibraryListWidget *selectedLibrary;
    YACReaderFoldersView *foldersView;
    YACReaderContentViewsManager *contentViewsManager;
    FolderModel *foldersModel;
    FolderModelProxy *foldersModelProxy;
    ReadingListModel *listsModel;
    FolderManagementCoordinator *folderManagementCoordinator;
    ComicManagementCoordinator *comicManagementCoordinator;
    OrganizeFilesCoordinator *organizeFilesCoordinator;
    ComicSelectionProvider comicSelectionProvider;
    LibraryIdProvider libraryIdProvider;
    LibraryPathProvider libraryPathProvider;
    ThemeProvider themeProvider;
    UnifiedTypeProvider unifiedTypeProvider;
    UnifiedModeProvider unifiedModeProvider;
    LibraryTypeProvider libraryTypeProvider;
};

#endif // LIBRARY_WINDOW_MENUS_H

# Comic types of a library - design

## Two targets, two menus

The sidebar keeps one type menu for the libraries and one for the pinned All
libraries entry, so neither borrows the other's meaning:

- a real library → `libraryTypeChangeRequested(name, type)`, a write to that
  library's own database;
- the pinned All libraries entry → `unifiedTypeChangeRequested(type)`, a
  window-local `unifiedTypeOverride` that is reset when the unified page is
  entered or left.

Only the pinned All libraries entry carries the type menu of the page, and only
while the unified list is the page on screen. On the path-tree and All
directories pages of every library the entry names a page of library cards, not
a list of comics: the menu is hidden there instead of closing without writing
anything. The list widget emits `contextMenuAboutToShow` before it builds the
pinned menu, which is where the visibility of the pinned type menu is decided.
The unified mode is not a substitute for the entry kind: a library keeps its
own type while the All libraries page is showing, and the sidebar can change
that library's scope without leaving the page.

## Folders

The folder panel builds a fresh type menu for the row that was right-clicked,
in every view. It writes through `FolderManagementCoordinator::setFolderType`
to the folder the row names and the library that holds it, and it checks that
folder's stored type: the loaded tree answers when it holds the library, and
`LibraryWindow::folderTypeAt` opens a short-lived connection otherwise. The
shared current-folder actions are not used there, so the menu belongs to the
row and not to whatever the content area happens to have open.

## The write

`LibraryWindow::setLibraryAs` resolves the name to a library path. If that
library's folders are loaded, the existing `setCurrentLibraryAs` path updates
the model and the database together; otherwise `DBHelper::writeTypeToLibrary`
opens that library's database, updates `folder.type` and `comic_info.type` in
one transaction and closes the connection. `applyUnifiedTypeToAllLibraries`
uses the same helper once per library, so a failure in one library does not
leave the others half written.

`FolderModel::updateTreeType` emits `dataChanged` for the whole tree after a
write, so the folder panel and the menus read the new type without a reload.
The comics on screen hold the type they were loaded with, so both the library
write and `FolderManagementCoordinator::folderTypeWritten` call
`LibraryWindow::reloadCurrentLibrary`: the list reads the rows again, and the
unified order is rebuilt when that page is showing.

## The checkmark

`LibraryWindowMenus` asks a `LibraryTypeProvider` for the type of the clicked
library. The provider reads the loaded `FolderModel` when that library is the
one loaded, and a short-lived connection to its database otherwise. The pinned
entry instead checks the session override. Without an override the library's
stored type is the answer; a type that is only being shown for the page never
appears as a library's type.

## The reader's mode

The library sends the comic's type, and on the unified page the page override
as a separate field. `MainWindowViewer::open` applies the override when there
is one, otherwise the comic's type. Both go through
`setMangaWithoutStoringSetting`, so the reader's own `DOUBLE_MANGA_PAGE`
setting is never overwritten: a direct file open still uses that setting.

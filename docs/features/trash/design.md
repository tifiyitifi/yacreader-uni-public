# The trash of a library - design

## The store

`deleteComicFromLibrary()` (`YACReaderLibrary/db/comic_deletion.cpp`) moves the
file under `<library>/.yacreaderunilibrary/trash`, keeping the relative path of
the comic, and adds a ` (deleted N)` marker when a file is already there. In one
transaction it inserts a `trash_comic` row (the metadata id, the original path and
folder, the stored path, the deletion time and the size) and deletes the `comic`
row. The `comic_info` row stays: it is what the page, the covers and the reading
lists read. The trash lives inside the library's data folder, so a backup or a
move of that folder carries it.

The row is the record and the file is the content. The page lists a row only while
its file still resolves inside that library's trash folder
(`trashComicExists()`), so a file moved away by hand cannot be opened from a row
that names it. `Manage trash…` still shows those rows so they can be cleaned up.

Every operation here that moves a file or writes a row (the normal delete, a
folder delete, a permanent delete, a recycle and a restore) takes the library
`LibraryMaintenanceLock` first, the same lock a folder scan, a library update or
a restore holds. The delete waits up to three seconds for it: the reader
registers a new copy, which starts a folder scan, and deletes the original right
after, so the short wait lets that scan finish before the original moves. If
another maintenance operation still holds the lock after the wait, the deletion
refuses with the lock error and leaves the file, the comic row and the Trash
row untouched (`Z21`, `D:0007`). A batch restore, recycle or permanent delete
groups the selection by library and takes the lock once for each library's
batch, so a held lock costs one wait and one error per library rather than one
per comic (`Z23`).

## Which table a page reads

`Content::Comics` and `Content::Trash` are part of `LibraryRef`: the same library
list, read once from `comic`/`comic_info` and once from
`trash_comic`/`comic_info`. The row identity stays (library index, id), so the
pager, the library filter and the search are unchanged.

## The page state

A page has three states, not two: no current order yet, a current order with no
rows and a current order with rows. `Session::hasOrder()` tells the first apart;
`Session::isOrderCurrent()` also covers a rebuild in flight and a library written
since the order was built. An empty `Pager` is only an empty page when the order is
current. `LibraryWindow::showUnifiedPage()` keeps the comics view and an "indexing"
title while the order is not current and has no rows, and reserves the empty Trash
message for a current order with no rows and no library that could not be read. An
old order with rows stays on screen while it is rebuilt, so a refresh does not
empty the view.

`Session::setLibraries()` drops the order when the list or the content changed,
because a row identity is an index into that list. The build that was running for
the old page is asked to stop (`Session::rebuild()` sets `cancelled` when
`buildingFor` is not `refs`), and `readSortKeys()` checks that flag while it reads
one library. A cancelled read leaves the database scope before it returns, so the
named connection it opened is removed; an early return from inside that scope
leaked one connection per page change. The pending build starts as soon as the
cancelled one returns, so opening the Trash does not wait for a scan of every
library that is no longer on screen.

`onBuildFinished()` reads the stamps after the build, so it cannot tell on its
own whether a write landed while the libraries were read. `invalidateOrder()`
therefore remembers that it was called during a build, and that build does not
stamp its result as current: the rows stay, `isOrderCurrent()` is false and the
next build (the one the invalidation asked for) reads the files again.
`revalidateOrder()` only accepts an order that still has stamps, so it cannot
revive one that was invalidated.

A deletion made by the reader only reports `comicDeleted`, not the library's
`trashChanged`. In the unified list it takes the same refresh path: the order is
invalidated and rebuilt, the Trash page is shown again unless a search owns it,
and the directory panel is reloaded so the waiting comic is counted without
reopening the window. A finished folder scan does the same panel refresh for
any library: `folderUpdateFinished()` reloads `directoriesModel` whenever
`panelListsDirectories()` is true (even when the scanned library is not the
one whose folder model is loaded), rebuilds the unified order in unified mode
and reloads the loaded folder model when a single-library Path tree shows that
library, before restoring the library actions (`Z22`).

A search page is the page of its text. Clearing the field cancels the search,
and `cancelSearch()` moves the search generation, so a result the worker had
already read is dropped when it arrives instead of being shown under an empty
field. The remembered text is cleared with the field, and a build that finishes
later only runs a search the field still holds.

## Where a waiting comic will be restored

`trashRestoreDirectory()` (`db/comic_deletion.cpp`) answers the directory a row
will go back to: the current path of its `originalFolderId` when that folder still
exists, and `QFileInfo(originalPath).path()` when it is gone. The folder wins
because `restoreTrashComic()` follows the folder by id; a folder renamed while the
comic waited already points somewhere else, and the path recorded at deletion time
is the fallback restore recreates. `trashRestorePath()` adds `originalName`.

`DBHelper::renameFolder()` keeps the folder id and rewrites `folder.path`,
`comic.path` and `trash_comic.originalPath` with the new prefix, so the fallback
record follows the rename as well. The page, the reader and the restore all read
the same rule, so a row cannot name one place and be put back in another.

## The Trash page and the folder panel

`PanelInput::trash` carries the page to `planPanel()`. While it is set, the plan is
`Kind::Directories` for the path tree and the flat list, and `contentPage()` is
`None` because the content is the list of comics. All items keeps its single page
row.

The rows are virtual directories built from where the comics will be restored, not
from the live `folder` table: the folders may have been renamed, moved or removed
since the comics were deleted. `readTrashLibrary()` reads
`trash_comic` joined with the current `folder.path` and counts each directory and
its ancestors, so a folder row counts the comics restored under it. The library row
is the whole library; its children are the directories that hold waiting comics.
The flat list puts the same directories after their library row.

`LibraryWindow::reloadDirectoryRows()` does not apply `libraryScope` to the read:
every library is read, and a synthetic `DirectoryRow` with `isAllLibrariesTrash` is
put first, so the panel can switch libraries. A directory row carries `isTrash` and
`isTrashDirectory`, no `folderId`, and the relative `trashDirectory`; choosing it
sets the scope and a directory filter (`openDirectoryRow()`) and the order is
filtered by the directory prefix, so its subdirectories stay. Choosing a library
row clears the directory filter. The synthetic row carries the total count and the
library icon; the rows below it carry the recycle bin.

The three toolbar views are panel layouts, not a way out of the page:
`setFolderPanelMode()` keeps `trashScope` and only rebuilds the panel, so Path tree
and All directories list the restore directories and All items lists every waiting
comic. All items has no row that would show a narrowing, so choosing it clears
both the library scope and the directory filter (`clearTrashNarrowing()`): "all"
means every waiting comic of every library. The sidebar (a library, or All
libraries) is the way back to a library. `contentMatchesPanelMode()` treats the
Trash as matching every view.

## The Trash page context menu

`LibraryWindowMenus::createComicsContextMenu()` builds the comics context menu and
`showComicsContextMenu()` pops it up. On the Trash page, when
`ComicManagementCoordinator::canRecycleSelectedComics()` says the selection holds
waiting rows, the menu adds two menu-local actions: **Delete to the computer recycle
bin** (`recycleSelectedComics()`, which confirms and calls
`recycleTrashComicFromLibrary()` on each row's own library) and **Delete permanently
(cannot be recovered)** (`permanentlyDeleteSelectedComics()`). The warning-only
`deleteComicsAction` and the shared `deleteComicsPermanentlyAction` are left out on
this page; every other page keeps the usual menu. The local entries carry no
shortcut: `Shift+Delete` stays on the window's existing action, and no shortcut is
added. `ComicAction::Recycle` is supported only by Trash rows of
`UnifiedComicModel`. A successful recycle emits `trashChanged()`, so the page and the
directory rows are invalidated and read again; a cancelled or failed recycle leaves
the row waiting.

## The pinned context menu

`YACReaderLibraryListWidget` owns a `Qt::CustomContextMenu`. `contextActions(index)`
answers with the list of the entry kind: `trashActions` for the Trash, `pinnedActions`
for All libraries, and the library commands the window added to the widget for a
library row. A right click on a pinned entry does not select it or change the page; a
library row is selected first, because the library commands read the window's current
library. `createContextMenu()` is the one place both the right click and the options
button build the menu, so the two cannot drift.

## The confirmation

The deletion confirmations in `common/delete_warning.cpp` are built from
`QMessageBox`, and all are always shown: there is no stored preference that can
silence them, and the delete options only choose the policy. `ConfirmOnDelete`, an
event filter on the box, answers a `Delete` key press with **Yes**; an auto-repeated
press is ignored, so holding the key does not confirm the dialog that the first press
opened.

Nothing else is overridden. The box starts on its default button, the arrow keys
move the focus between the buttons, and the focused auto-default button becomes
the dialog's default, so Enter presses whichever answer has the focus. The
normal confirmation defaults to **Yes**; the permanent one and the two Trash page
menu confirmations default to **No**.

## What stays out

The system recycle bin is not a second store: a file handed to it leaves the
library and no `trash_comic` row stays. The reader's save panel names this
destination in its option that removes the original when that policy is selected
(`docs/features/page-cut` S13). With the system recycle bin as the delete
policy, `deleteComicFromLibrary()` writes no trash row; the Trash page's menu action
uses `recycleTrashComicFromLibrary()`, which moves the waiting file to the computer
recycle bin and drops its row. The Trash page cannot show, restore or delete such a
file afterwards, and the delete options say so. `Manage trash…` keeps its own
unchanged dialog and wording.

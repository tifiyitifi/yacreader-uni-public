# Missing comic files - mechanism

## The seam

The check lives in `ComicManagementCoordinator::startReader()`, after the
library path is known and before `markAsOpened()` or either reader launcher.
Every library entry that opens a comic goes through it: the grid, the folder
page, Continue reading, a reading list, the history and the unified pages.

`YACReader::MissingFiles::classifyPath()` turns `(library root, row path)` into
one of five states:

| State | Meaning |
| --- | --- |
| `Present` | The path exists, file or folder; open normally |
| `FileMissingFolderPresent` | The path is gone but its parent is a directory |
| `FolderMissing` | Neither the path nor its parent exists |
| `LibraryUnavailable` | The library root itself is not a directory |
| `LibraryEmpty` | The root holds its data folder and no other entry |

The root is checked first. This is the invariant that keeps an unplugged drive
from looking like a deleted book. `LibraryEmpty` is the same case one step
later: the root exists, but only `.yacreaderunilibrary` is left in it, so the
comics are as unreachable as on a disconnected drive. `LibraryPaths::libraryRootHasContent()`
is the one test for it, shared by the classification, the read-only decision of
a loaded library and the scan guard below.

## The dialog

`MissingComicDialog` owns the words and the buttons. It is a `QMessageBox` with
plain, selectable text: the full path, the state, what an update will do, and
what leaving it means.

`choicesFor(state)` decides the buttons:

- `FileMissingFolderPresent`: **Update this folder**, **Update library**, **Leave it**
- `FolderMissing`: **Update library**, **Leave it**
- `LibraryUnavailable`: **Leave it** only
- `LibraryEmpty`: **Leave it** only
- `Present`: no dialog

`defaultAction()` is `Action::None`, and the dialog makes that the default and
escape button. Closing the window returns the same answer.

## Repair

The coordinator does not scan. It emits `repairFolderRequested(libraryPath,
folderId)` or `repairLibraryRequested(libraryPath)`; `LibraryWindow` resolves the
configured library name and calls the existing
`LibraryManagementCoordinator::updateFolderOfLibrary()` or `updateLibrary()`.
The folder id is the row's own `parentId`. `0` and the root folder become a
library update, which is what the panel's own update does.

`libraryCreator->isRunning()` is checked first so a second scan is reported, not
queued. The maintenance lock, the backup and the progress widget are the ones
those methods already use.

## Read-only, and the guard before a scan

A loaded library whose root holds no entry besides its data folder is read-only:
the window disables Update, Recover access, Repair, Open folder and the XML
rescan. The answer is a fact about the disk at one moment, not a latch: a drive,
a share or a folder can come back while the application runs. `LibraryWindow::recheckLibraryReadOnly()`
asks again whenever the library menu is about to open, and `LibraryWindow::applyLibraryReadOnly()`
is the one place that sets or lifts the restrictions (and the `importedCovers` flag).

The decision is not the last line of defence. `LibraryCreator::run()` refuses an
update when the root has no content besides its data folder, before the backup
and the walk, and reports it through the ordinary failure path. That covers the
missing-comic repair, the panel action, the all-libraries update and the
headless server, even when a stale action or another caller starts the scan
anyway. A truly empty new library is still created: the guard is on updates only.

The refusal is not a dead end. When the root is there and empty, the library menu
offers **Clear library contents...**, the one request that may run the scan on an
empty root: `LibraryCreator::emptyLibrary()` sets its two own answers and the
rest of the update path is unchanged (maintenance lock, backup, walk, commit).
The scan removes every comic and folder row, and the entries of the reading
lists and labels that point at the removed comics go with them
(`DBHelper::removeListEntriesOfRemovedComics()`); the entries of a comic waiting
in the trash stay, like its metadata. The dialog also offers to delete the
metadata the removed comics leave behind; without it the comic info, its covers
and its cut plans stay, and `LibraryCreator::cleanup()` is skipped for that run.
A normal scan keeps the entries: a file deleted on purpose keeps its place in a
list, and only this explicit clear says otherwise.

## No automatic repair

Nothing is scanned, removed or refreshed by the act of detecting a missing file.
The row stays in the database, in the history and in its lists. That is
deliberate: a path can be absent because an external drive is disconnected, a
network location is away, or a permission changed. The next click repeats the
read-only check, so the same row opens again when the path returns.

A manual update still refreshes the page the way the existing scan does. That is
the result of the reader's choice, not a background reaction.

## Not in this feature

- The reader's direct-open path (`YACReader` opened from a file manager or a
  recent file) keeps its own error handling; it has no library row to repair.
- The comparison launcher resolves two comics separately and is not routed
  through this seam.
- No background "missing" badge is computed for a page. The check is lazy so a
  network library does not pay for a stat per row on every load.

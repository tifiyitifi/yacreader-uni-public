# 0004 - The Trash has its own Path tree, All directories and All items

Date: 2026-12-05
Status: accepted

## Context

The folder panel of the Trash page listed one row per library. Its rows came from
the library list, not from the waiting comics, because a deleted comic's folder
may be renamed, moved or removed while it waits. The three toolbar views were a
way out of the page: choosing any of them cleared the trash scope and showed the
comics or a folder again.

That left two problems. The Trash could not be browsed by the folder a comic came
from, although every row records `originalPath` and `originalFolderId`; and a view
change restarted the trash read instead of only changing the panel, which is part
of why the page spent so long looking empty.

The recorded path and the restore could also disagree. `restoreTrashComic()`
prefers the current path of `originalFolderId` so that a renamed folder keeps its
comics, while the page read `originalPath` from the row. An in-app rename keeps
the folder id and rewrites `folder.path` and `comic.path`, but nothing rewrote
`trash_comic.originalPath`.

## Decision

The Trash panel is built from where the waiting comics will be restored:

- `trashRestoreDirectory()` is the one rule: the folder's current path when
  `originalFolderId` still exists, otherwise `QFileInfo(originalPath).path()`,
  which restore recreates. `trashRestorePath()` adds `originalName`.
- The order carries that directory for every trash row, so the page can narrow to
  a directory without reading a library again.
- The panel rows are virtual directories, not `folder` rows: the library row is
  the whole library, its children are the restore directories, and a directory
  row counts the comics restored under it and its subdirectories. Choosing one
  filters the page by the directory prefix. All directories is the same rows without
  the nesting; All items is every waiting comic and clears the directory filter
  (0005 supersedes this part for the library narrowing: All items clears both).
- The three toolbar views change the panel, not the page. Only the sidebar (a
  library, or All libraries) leaves the Trash.
- `DBHelper::renameFolder()` rewrites `trash_comic.originalPath` for the waiting
  comics under the old path, so the recorded path stays a correct fallback.
- A page with no current order is indexing, not empty: `Session::isOrderCurrent()`
  is false while a rebuild runs and when a library was written since the order.
  The empty Trash message is reserved for a current order with no rows and no
  library that could not be read.

## Consequences

- A waiting comic is found where it will go back, and the page, the tree and the
  restore cannot name different folders.
- A folder row with no comic of its own still appears when a subfolder has one;
  its count is the subtree.
- Switching views no longer cancels and restarts the trash read.
- A deleted comic is never announced as lost because an old, empty order is still
  on screen while its rebuild runs.
- A library whose folder table no longer holds the deleted comic's folder still
  gets a row for it, because the row is built from the trash table.

## Alternatives rejected

- Keep one row per library: a comic deleted from a named folder could not be
  found by that folder, which is how readers remember it.
- Read the live `folder` tree: the folders may be gone, renamed or moved, and the
  tree would not contain the waiting comics.
- Build the tree from `originalPath` alone: it is stale after a rename that keeps
  the folder id, and restore follows the id.
- Leaving the Trash on a toolbar view: the trash page already defines a shape for
  every view, so the view was doing two jobs. The sidebar is the way back.
- Show "Trash is empty" whenever the pager is empty: an order that is being
  rebuilt, or one older than the libraries, has not answered yet.

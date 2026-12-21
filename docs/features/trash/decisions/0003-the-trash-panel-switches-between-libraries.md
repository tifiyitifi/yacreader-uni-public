# 0003 - The Trash panel switches between libraries

Date: 2026-12-02
Status: accepted

## Context

The folder panel of the Trash page listed one library trash row per library. The
panel plan only knew the three views and the scope, so it treated the Trash like
a folder page: choosing a library row changed the scope to that library, which
made the path tree fall back to `Kind::FolderTree`. The panel then showed the
real folder tree of the loaded library while the content still showed the trash,
and the rows of the other libraries were gone.

The report was that the Trash could not be used to look at one library's trash:
the lower panel jumped to the real library instead.

## Decision

While the Trash page is on, the folder panel is always the directories model, in
every view except All items:

- it reads every library, whatever the scope is, so the rows are the way to
  switch between libraries;
- the first row is the synthetic **All libraries** row, then one trash row per
  library;
- choosing the first row clears the scope and shows every library's trash;
  choosing a library row sets the scope to that library and leaves the panel and
  the page on the Trash.

The panel keeps the whole list after a library is chosen. A scope filters the
content, not the list of places the reader can go.

The pinned sidebar entries follow the same rule: their context menu is the list
their kind owns (Manage trash for the Trash, the page actions for All
libraries), never the library commands the window added to the list widget.

## Consequences

- The Trash page, its title and its panel always name the same page.
- Switching libraries is one click, and the All libraries row is the way back.
- A library whose folders no longer exist still has a trash row.
- The library commands are no longer offered where they cannot act; the empty
  `Remove library` confirmation is gone as well.

## Alternatives rejected

- Keep the old `Kind::FolderTree` fallback for a scoped Trash: this is the bug,
  and the folders of a deleted comic may not exist any more.
- Narrow the panel to the chosen library: the other rows disappear, so the
  reader has to leave the Trash entry and come back to switch.
- Show the trash as folder cards in the content area: the Trash page is a list
  of comics, not a root of folders.

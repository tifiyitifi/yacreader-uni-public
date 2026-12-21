# 0005 - All items is the whole Trash

Date: 2026-12-08
Status: accepted
Supersedes: the directory-only narrowing of `0004` for the All items view

## Context

`0004` gave the Trash panel its own restore-directory rows and made the three
toolbar views panel layouts instead of a way out. All items kept one page row and
cleared the directory filter, but it kept the library the page had been narrowed
to by a library row.

That narrowing is invisible in All items: the panel has a single row, so nothing
on screen names the library the page is limited to. A reader who had chosen a
library row and then switched to All items saw the comics of that library only,
or an empty page with "0 comics" when its trash was empty, while the Trash of
every other library was still there. The README already promises that All items
lists every waiting comic.

## Decision

Choosing All items on the Trash page clears both narrowings, the library scope
and the restore directory (`LibraryWindow::clearTrashNarrowing()`), in the
toolbar path and when the view that is already on is chosen again. All items is
every waiting comic of every library.

## Consequences

- The page and the panel agree: the single row names everything the page shows.
- A library row is still the way to read one library's trash; it is just not kept
  once its row is gone from the panel.
- Path tree and All directories keep the narrowing, because they keep the rows
  that show it.

## Alternatives rejected

- Keep the library narrowing and name it in the All items row: the row would
  have to carry a scope the view does not otherwise have, and the row is also
  used outside the Trash where the scope is the sidebar's.
- Drop the narrowing only when the panel is rebuilt: the view switch is the
  moment the rows disappear, and a later rebuild is not guaranteed.

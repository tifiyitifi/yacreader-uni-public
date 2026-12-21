# 0035 — Two histories, and a walk never re-cuts the page

Date: 2026-11-20
Status: accepted

## Context

One history per book meant that an undo inside a manual cut could walk a browsing
step or a step of a session that had already been saved. Saving a session did not
close its steps either, so `Ctrl+Z` after saving put the book back into a draft and
marked it dirty again. The panel listed the book's steps while the reader was
drawing, so the list and the buttons described another surface.

Undo and redo also forced a new freeze of the sliced page: `applyWebtoonHistoryState`
called `refreshWebtoonCutFreeze()`, `updatePage()` set the recomposed page and laid
it out again. Undoing a line therefore displayed the slice the new table made —
larger or smaller than the page the session opened on — and read as "the undo saved
the cut". Drawing a line had always preserved that page; the history walk did not.

## Decision

- Browsing and the manual cut keep separate `WebtoonEditHistory` instances.
  - The browsing history is the book's: it starts at the state the book was opened
    with, and every browsing gesture records there. Browsing saves each gesture as
    it is made, so a browsing undo/redo restores the snapshot and writes it, and
    the reader stays on the page they were looking at.
  - The manual cut's history starts at the layer the session opened on and records
    each gesture of the session. It is dropped when the session ends.
- `Ctrl+Z`, `Ctrl+Shift+Z` / `Ctrl+Y`, the two window actions and the panel's pairs
  (one on the browsing page, one on the drawing page) walk the active history; the
  panel's list shows the active one.
- Saving a session appends exactly one browsing step (`Manual cut`); discarding
  appends nothing and leaves the browsing history, its index and its redo tail
  untouched. A discarded session can never be reached with `Ctrl+Z`.
- A history walk never re-cuts or re-freezes the frozen sliced page: it moves lines
  and marks on the page the session opened on. Only a direct edit that changes which
  rows a page shows (a keep, a drop, an edge, a box, `Restore hidden bands`) takes a
  new freeze, and that path is the same from the page and from the strip.
- `captureWebtoonCutFreeze()` also updates `webtoonFrozenBands`, so the whole-page
  view opens on the slice the last freeze belongs to.

## Alternatives rejected

- One history with a session boundary flag: the panel and the two surfaces would
  still share a list, and a browsing step would stay one undo away from a cut.
- Recording every session gesture into the browsing history: saving a session would
  then take as many undos as it had gestures, where the reader thinks of it as one
  act.
- Re-freezing on undo only when the rows changed: the reader asked for the page the
  session opened on, and the row test would still repaint it after a drop or an
  edge; the marks and the strip already show those steps.
- Disabling undo outside the manual cut: join and rotation are browsing gestures and
  have always been undoable; the browsing history is where they belong.

## Consequences

- Rules W55, W70, W72 and W73 and the fixtures
  `webtoonUndoKeepsTheSliceAndRedoesTheLine`, `webtoonCutUndoIsItsOwnHistory` and
  `webtoonSavedCutIsOneBrowsingStep` hold this.
- It refines `0013-leaving-can-discard-the-draft.md`: a discarded session is still
  not reachable with `Ctrl+Z`, but because its own history is dropped, not because
  the book's history is reset. The browsing history, its index and its redo tail
  survive a discard.
- A step that changes the rows (a keep, a drop, an edge) shows its effect in the
  sliced page when it is made; undoing it moves the marks and the strip, and reaches
  the picture when the session ends. That is the price of a page that never changes
  under the reader's undo.

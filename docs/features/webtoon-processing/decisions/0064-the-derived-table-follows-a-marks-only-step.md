# 0064 - The derived table follows a marks-only step

Date: 2026-12-03
Status: accepted; it refines `0062` and `W117`.

## Context

`0062` made undo, redo and a history jump in the sliced manual cut a layer-only
transaction: the frozen canvas keeps its picture, its rows and its scroll, and
`Render::applyWebtoonLayerOnly()` assigns the normalized `UserMarks`, sets the
dirty flag and emits its change. That removed the book-wide rebuild and the
re-anchor of a step that only touched the reader's marks.

The derived table was left out with them. `webtoonRunSlices` is the automatic
table with the layer applied, and every other edit path rebuilds the affected
run (`editWebtoonUserMarks()` calls `rebuildWebtoonRunFromAutomatic()` and
`rebuildWebtoonNumbering()`). A marks-only undo did not, so after drawing a line
and undoing it the layer said "no cut" while the table still held the split:
the page count, the strip, the page flow and the OCR note read the stale table,
and `Save and exit` wrote the reverted layer. The book showed one cut until it
was reopened and another afterwards. Cancelling the session rebuilt the layer
and hid the defect, which is why the fixture did not catch it.

## Decision

- `Render::applyWebtoonLayerOnly()` keeps its contract from `0062`: no
  re-anchor, no `invalidate()`, no synchronous `render()`, no page or slicing
  change signal, and the frozen canvas is not touched.
- It no longer skips the derived table. When the normalized layer differs from
  the one it replaces, it collects the pages named by both layers (cuts,
  discards, disabled cuts, keeps and unfolds), rebuilds the run that owns each
  page from the automatic table, and renumbers the book once.
- The work follows the reader's marks, not the length of the book: a book with
  no mark on a run does not read that run again. This is the same bounded pass
  `editWebtoonUserMarks()` already performs for a drawn line.
- `W117` keeps the frozen-canvas promise and now says "not rebuilt book-wide";
  `W119` holds the table side of the same step.

## Alternatives rejected

- **Rebuild every run on every undo.** That is the book-wide pass `0062`
  rejected; it also waits on page renders the frozen canvas does not need.
- **Leave the table until the session ends.** `Save and exit` writes the layer
  and returns to browsing through the same table; a deferred rebuild has no
  owner at that point, and the page count is already visible in the panel and
  the flow before the save.
- **Drop the derived table and recompute it on every read.** The table is read
  by layout, the strip, the flow and the note many times per turn; rebuilding on
  read would move the cost to every one of them.

## Consequences

- Undoing a line returns the page count with it, at once, and `Save and exit`
  writes the layer the reader sees.
- `undoingADraftLineKeepsTheFrozenCanvas` now also asserts the page count goes
  up with the line and comes back with the undo, while the slicing-change spy
  stays at zero.

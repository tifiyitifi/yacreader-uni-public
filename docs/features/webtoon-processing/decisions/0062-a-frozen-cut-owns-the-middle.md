# 0062 - A frozen cut owns the middle

Date: 2026-12-01
Status: accepted; it refines `0041` and `0061`.

## Context

W116 / `0061` stopped the two paths that were seen replacing the frozen sliced
page: a loading or unavailable message, and a line anchored on Render's re-cut
slice. Both were guards at the call site. The middle itself still had no owner:

- `updatePage()` attached `content` with `setActiveWidget()` before it asked
  whether the page was frozen. `QScrollArea::setWidget()` resets the scrollbar,
  so a message that was already in the middle made the next `updatePage()` jump
  to the top even though the frozen picture was kept afterwards.
- The message methods returned without touching the middle. During a pending
  refresh (`webtoonFreezeRefresh`) the old condition was false, so a background
  message could still take the label while the previous frozen picture was the
  canvas on screen.
- Manual-cut undo went through `Render::restoreWebtoonLayer()`: rebuild every
  run from the automatic table, call `rebuildWebtoonSlices()` again, wait for
  every `PageRender` in `invalidate()`, run `render()` synchronously, and
  re-anchor Render's current slice. A step that only changes `UserMarks` paid
  book-wide work, and the re-anchor could move what a later `updatePage()` shows.

## Decision

- One predicate answers who owns the middle while the manual cut is on its
  sliced page: `Viewer::webtoonCanvasOwnedByDraft()` is true while the cut is
  active, the whole page and the preview are off, a frozen picture is valid and
  `content` exists. A pending refresh does not end that ownership: the old
  picture is still the canvas.
- One helper performs the only sanctioned attach: `Viewer::ensureFrozenCanvasActive()`
  saves the scrollbar value, re-attaches `content` when another widget took the
  middle, restores the value and repaints the marks. `updatePage()` asks the
  predicate before attaching, and the two message methods call the helper
  instead of returning with a message label in the middle.
- A slicing-change signal is filtered by the same predicate rather than by a
  second local condition.
- `Render::applyWebtoonLayerOnly()` is the manual cut's history transaction: it
  normalizes and assigns `webtoonUserMarks`, sets the dirty flag and emits its
  change, and nothing else. It does not rebuild a run, renumber, re-anchor,
  invalidate, render, or emit a page or slicing change.
- `Viewer::applyWebtoonHistoryState()` chooses that entry point only while the
  draft owns the middle. The caller then repaints the overlay from the frozen
  bands and updates the panel and history. Whole page, preview, browsing, save
  and leaving keep `Render::restoreWebtoonLayer()`.
- `Render::restoreWebtoonLayer()` no longer calls `rebuildWebtoonSlices()`
  unconditionally: the branch that changed the automatic table already does,
  and the branch that only reapplies the layer already rebuilt each run.

## Alternatives rejected

- **Restore the scroll after a message.** While the label is in the middle the
  scrollbar's maximum is zero, so there is no position to restore; the overlays
  were also laid out against a label that had left. The canvas must not leave.
- **Keep one guard per call site.** That is what W116 shipped, and it is exactly
  the shape that grows a new hole with each signal path. The condition has to be
  asked, not copied.
- **Rebuild the table on every undo.** The snapshot is deterministic, but a
  marks-only step does not change the machine's cut; rebuilding and waiting for
  the page renders is book-wide work on the UI thread for a change the frozen
  canvas already shows.
- **A second boolean family for "owned" and "refresh pending".** One predicate
  owns the middle; "a new picture is pending" is read only by the layout branch
  that is allowed to take it.

## Consequences

- W116 and W117 carry the behaviour. `aBackgroundMessageCannotReparentTheFrozenCutCanvas`
  forces a pending refresh, sends both messages and asserts the middle and the
  scroll did not move. `undoingADraftLineKeepsTheFrozenCanvas` draws on a zoomed
  canvas, undoes and asserts the frozen rows, the scroll, the file page and the
  middle are unchanged and no slicing change was announced.
- Undo, redo and a history jump in the sliced manual cut no longer wait on
  `Render::invalidate()` or the synchronous `update()`; the cost follows the
  reader's marks, not the book.
- Preview, Whole page, browsing, save and leaving still rebuild and anchor; they
  are view ends where the layer has to be laid out.

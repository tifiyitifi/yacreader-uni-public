# 0014 - A strip edit shows its window before it is released

- Date: 2026-11-18
- Status: superseded by `0018-the-middle-stays-frozen-while-an-edge-moves.md`

## Context

The strip beside the page moves the two cuts of the page on screen. Its own box
followed the pointer, but the page in the middle stayed on the frozen slice, so
the reader dragged an edge and saw nothing change until the mode was left and
the book was cut again. Re-cutting the run on every mouse move is not possible:
a run can be tens of pages long and the recut touches all of them.

The reader objected to calling this "re-cutting the middle", which suggested that
the page was being cut again under the pointer.

## Decision

The strip emits `bandPreview(page, top, bottom)` while an edge or the box is
dragged, with the whole prospective window. The viewer keeps the full source page
of the slice, scaled once to the middle's width, and crops it to that window; the
crop is what the frozen overlay paints. The overlay's own line edits keep the
frozen page, because the page under the pointer must not move while a line is
being placed.

On release the strip emits the real `bandMoved` / `bandBoxMoved` /
compressed-range signal. The viewer runs the usual `editWebtoonUserMarks`
transaction, records one history step, and then refreshes the freeze from the
current cut and the new page pixmap: the middle stays on the slice the cut made,
with the page's own picture, not the preview. `bandPreview(-1, 0, 0)` clears the
preview when the drag ends with no change.

## Consequences

- A drag costs one crop per move and one scale per drag, not a recut.
- The picture the reader sees during the drag is the real page content for any
  window, including rows outside the captured slice.
- The committed state is the recut one; preview and result cannot disagree about
  the rows, because both name the same stored pixels.
- The overlay's own edits still do not reload the page under the pointer.

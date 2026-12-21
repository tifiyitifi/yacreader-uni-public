# 0017 - A trimmed page keeps the page above it

- Date: 2026-11-19
- Status: accepted

## Context

Dragging the bottom edge of the strip's box up by a few pixels made the reader
jump to the blank the cut had just removed: the middle showed a white page and
the panel named the rows below the new line. The strip's preview was right while
the pointer was down, so the jump happened on release, not during the drag.

A slice is a half-open range `[top, bottom)`, and `webtoonSliceForRow` returns the
first slice with `row < bottom`. Committing the moved line anchored the view on
the new cut row itself, so a bottom cut at row `r` fell into the slice that
starts at `r`, the rows the reader had just trimmed away. A top cut is the start
of the slice below it, and a box drag anchors at the new top, so those two stayed
on the page they left in view and did not show the problem.

The same commit also re-cut the run from the new row. Re-cutting a bottom trim
from the cut row rebuilds only the rows below it, so moving the cut back down
created a slice between the old bottom and the new one instead of growing the
page above: the page stayed at its old bottom and a phantom slice appeared.

## Decision

`Viewer::moveWebtoonLine` asks whether the line being moved is the bottom of the
bands on screen (`currentWebtoonBands().last()`), which is the slice's real end
even when the slice joins two file pages. If it is, the commit:

- anchors one row above the new cut (`max(0, newRow - 1)`), so the reader stays
  on the slice above it;
- names the displayed slice's first band as the resume point of the rebuild
  (`resumePage` / `resumeRow` of `Render::editWebtoonUserMarks`), so the slice is
  re-cut from its own top and moving the cut down grows the same page instead of
  leaving a slice between the old and the new line.

A top edge, a box drag and a line inside the page keep their existing anchor: the
slice below the new line, the new box, and the rows below the line respectively.

## Consequences

- Trimming either end of a page keeps the page being edited on screen; the old
  cut is turned off and the rows that leave the page are compressed, not shown.
- Moving the cut up and back down is symmetric: the page returns to its previous
  bottom without leaving a slice behind.
- The strip preview and the committed slice agree about the top of the page and
  about which rows it holds.
- Only the run of the edited page is rebuilt, from the displayed slice's top; the
  pages above it stay frozen.
- A line added inside the page still re-cuts from that line as before; changing
  that case is a separate question.

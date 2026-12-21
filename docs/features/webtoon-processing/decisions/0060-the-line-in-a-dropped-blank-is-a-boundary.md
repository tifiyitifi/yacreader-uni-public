# 0060 - A line in a dropped blank is a boundary

- Date: 2026-11-28
- Status: accepted

## Context

A page rule compresses the blank between two drawings of one file page: the rows
leave the table and the two drawings stay one virtual page, with the bands
stacked. The manual cut let the reader draw a line anywhere on the file page, and
`applyUserLayer` only looked for lines inside a band. A line drawn in the blank,
or on the first row of the band below it, was stored in the layer, painted in the
strip, saved in the sidecar, and changed no page at all.

The row the reader sees the blank end at is the band's own top. The cut loop
consumed every line at or above a band's first row before it emitted anything, so
even a line exactly on that row was invisible to the table. A reader who wanted
two drawings read as two pages had to find the "Cancel the join" entry, which
takes apart every fold of the page at once, and had no way to split only the one
they were pointing at.

## Decision

A line that falls outside every band of its file page, between two bands of that
page, is a page boundary at that gap; a line on the first visible row of the band
below the blank is the same boundary. Both end the piece above and start a new
page at the band.

- The boundary is the same one `UserUnfold` names: the blank the machine dropped
  is already a separation, so the line only says "a page starts here".
- A line that falls before the first band of a page, or after its last one, still
  changes nothing: there is no second drawing to start a page with. The rows are
  already compressed, so the line is not refused and not lost; it stays in the
  layer.
- Rows that are contiguous bands of one page (a cut with no blank between them)
  get the same treatment: a line at the exact row where the next band starts used
  to be consumed by the same loop and now breaks the piece there.

## Consequences

- The reader's line means one thing wherever it is drawn on the page: the page
  ends at that row. The machine's table is untouched, so a change of the page rule
  keeps the line at the drawing.
- A line already saved in a session that showed no effect becomes effective when
  the book is opened with this rule; the reader does not have to redraw it.
- The "Cancel the join" entry keeps its own job: it takes apart every fold of the
  page at once, including folds the reader did not point at.

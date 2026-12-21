# 0019 - A top edge moves the slice above it

- Date: 2026-11-19
- Status: accepted

## Context

The top edge of a slice is not a line of its own: it is the end of the slice
above it. Dragging it made the strip and the panel grow a new blue line on every
gesture while the boundary stayed where it was, so the cut had to be found by
starting again, and the line count only ever went up.

`Viewer::moveWebtoonLine` removed `UserCut(page, oldRow)` and then appended
`UserCut(page, newRow)`. That works only while the old boundary is the reader's
own line on the same page. A top boundary can also be a machine cut, the start of
a file page, or a line stored on the page above, so the removal missed it and the
append added another line. The rebuild then started at the new row, so the rows
above it could not be cut again at all, and the view could land in a slice the
cut had just made between the two rows.

## Decision

A top edge moves one boundary. `Webtoon::moveTopSliceBoundary` removes every way
the old boundary can be stored on that page - the reader's line, the dropped
range of an earlier trim - and writes exactly one line at the new row. The
machine cuts the move takes back are turned off in the same edit.

The two directions mean different things:

- **Down.** The rows between the old top and the new row leave the page. They
  become a dropped range, the same mark as `Mark as compressed`, so they are not
  a page of their own and the slice above does not grow over them.
- **Up.** The rows come back to the slice below. The page above is cut at the new
  row and its tail joins this slice, which then shows that drawing above its own.

A top edge can move at most to the top of the slice above it: past that point the
move would swallow a whole page without saying so. The first slice of a run has
nothing above it, and the start of a file page cannot move up.

A box drag uses the same rule for its top and the bottom rule for its bottom.

The run is rebuilt from the row the edit asks for, even when that row is above the
top of the slice being trimmed. Without that, the rows a move up takes back would
stay dropped: the rebuild would start at the old slice top and never see the cut.
The disabled cut has to join two automatic pages, which the layer applies one page
at a time, so `Render::joinDisabledWebtoonCuts` does that join once the table of
the run is built.

## Consequences

- However many times the top edge is dragged, the layer keeps one line for it.
- The rows a move takes off are recoverable: they are a dropped range in the
  strip, and dragging the edge back brings them to the slice below.
- Moving up across a blank band joins two drawings in one slice, as a joined page
  does; the overlay says the joined slice cannot be drawn on and the original page
  is where its lines are moved.
- A disabled cut that no longer has a machine cut to name is kept in the layer but
  not drawn, so a stale mark cannot look like a new boundary.

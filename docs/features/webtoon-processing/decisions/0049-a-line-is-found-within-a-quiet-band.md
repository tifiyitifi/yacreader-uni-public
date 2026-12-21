# 0049 - A line is found within a quiet band

Date: 2026-11-23
Status: accepted.

## Context

The manual cut is a session over a **frozen** picture. The editor reports the row
of the band edge it drew the mark on (`WebtoonCutOverlay::lineMoved`,
`WebtoonSourceMap::bandMoved`), and `Viewer::moveWebtoonLine()` and
`Viewer::moveWebtoonBox()` used that row to decide whether they were moving a
line the reader had already drawn. The test was `cut.row == oldRow`, exact.

The row a band reports and the row a line is stored at are not always the same.
A top edge that moves down also writes a dropped range, a band can start at the
end of a compressed blank rather than at the line, and a frozen picture keeps the
rows it froze. When the two were a single row apart, the line was not recognised:
the edit appended `UserCut { page, newRow }` and left the old one in place. One
drag could leave the same line twice; five drags left five lines, and the panel
counted them (`22 cuts`). `Webtoon::normalizeUserMarks()` only folded marks that
were identical, so nothing collapsed them later.

`Webtoon::isDisabledBoundary()` already matched a disabled cut within
`kQuietBandRows` (0037): the same distance, for the same reason.

## Decision

- `Webtoon::nearestUserCut(marks, page, row)` returns the reader's line on the
  page nearest `row` within `kQuietBandRows` rows, or -1. A move replaces that
  line; `Render::webtoonCutKeyForLine()` finds the machine boundary the same way,
  and returns the table's own row as the key.
- `Webtoon::normalizeUserMarks()` folds two lines of one page that are within
  `kQuietBandRows` of each other into the lower row. A slice shorter than a quiet
  band is not a page, so nothing visible is merged; a book that already piled up
  cuts is repaired when it is read.
- `Viewer::selectWebtoonLine()` and `setSelectedWebtoonLineEnabled()` ask the same
  question, so the panel and the menu call the line the reader's line.
- The distance is `kQuietBandRows` (16 stored rows), not a pixel distance: a
  margin, a dropped edge and a frozen band all sit inside the band the slicer
  cannot cut into anyway.

## Alternatives rejected

- Snap every reported row to the nearest cut: a drag of a few rows would then
  silently do nothing, and a line at a genuine new row could not be drawn.
- Only repair on load: the pile would come back on the next drag, in the same
  session, which is where the reader saw it.
- Compare with a tolerance only in `moveWebtoonLine()`: the box drag and the top
  edge write the same marks through `moveTopSliceBoundary()`, so they need the
  same rule or they keep stacking.

## Consequences

- `aMovedLineLeavesOneLine`, `aMovedBoxDoesNotStackCuts`,
  `nearDuplicateCutsAreMerged` and `aLineReportedAFewRowsOffIsStillTheSameLine`
  hold the rule.
- A line dragged by fewer than 16 rows stays at its stored row: the difference is
  invisible at the zoom the reader cuts at.
- A book whose layer already holds a pile of cuts reads back with one line per
  band, without writing anything until the reader saves.

# 0024 - A margin-only tail is not a page

- Status: accepted
- Applies to: `Webtoon::sliceRunSegment` (`webtoon_slicer.cpp`), `D14`

## Context

The page rule cuts a run from the top: it places a blade, then asks where the
next page may start. When a blade ends on the last drawing row before a blank
the reader may drop, the next window starts on that row, and the placement
inside the blank keeps `gapMargin` rows on the upper side. If the rest of the
window is blank as well, the first piece of that window is a page of 6-9 rows
that shows the margin of the blank and one row of drawing.

The gate has counted these pages since it existed (`strip`: slices under 48
rows that are not the first of a run: 40 in one 1825-page book). The reader's
own marks say what they are worth: 40 of the 44 small discards of that book
cover exactly one such page.

The blank fold at the end of `sliceRunSegment` already merges a piece with no
picture into a neighbour, but it only runs when the window holds more than one
part. The margin-only page is the first and only part of its window, so it
survives every pass.

## Decision

After the fold passes, the first part is left out when

- it carries no picture (`drawingHeight == 0`) and no text;
- it does not start at the top of the window (`cut.top > 0`), so a blank cover
  keeps its page;
- every row below it is a row the reader may drop (a compressed blank).

The rows are droppable by the same map the geometry already uses (I4), and the
caller finds no content below and ends the run there - both the gate's loop and
the reader's `cutWebtoonRun` already break on an empty slice. The one row of
drawing such a piece may hold is a speck by the rules' own floor
(`speckFloor`), which is why `drawingHeight` is 0 for it.

The rows are not re-shown whole, and no page above is extended: a published
page is final (I11), and putting rows back is the `appendRaw` defect the
geometry layer removed (design §7).

## Consequences

- On the two books of the local corpus that carry a measurement: `strip`
  40 -> 0, pages 7897 -> 7855, and no blocking counter rises (`m1a` 65,
  `m1b` 1166, `m12` 64, `m3` 3864 unchanged; `m10` 526 -> 522, `m10b`
  17149 -> 17096, `m11` 3555 -> 3537). The 18-page book is unchanged.
- `kSlicingVersion` 32 -> 33: every book is re-cut.
- The six sampled books were not re-run on the machine this was made on; the
  slicer suite (`webtoon_slicer_test`) is green, and the fixture
  `aMarginOnlyTailIsNotAPage` fails without the change.

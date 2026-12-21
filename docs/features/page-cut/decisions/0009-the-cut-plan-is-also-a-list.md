# 0009 - The cut plan is also a list

- Date: 2026-11-17
- Status: accepted
- Amended by [0010](0010-a-two-page-range-can-be-split.md): the split now accepts
  the last page of a closed range, so a range of two pages can be split. The
  "strictly inside" wording below is kept as written.

## Context

The plan could only be read on the pages: the rail painted the teal bands, the
red signs and the IN/OUT corners, and the only count was a line in its header.
A reader who set three ranges and marked five pages had to scroll the rail to
find out what they had decided, and a page marked for removal was a single dot
among thumbnails, not a row that could be found, jumped to or taken back.

LosslessCut's segment list solves the same problem for a video: one row per cut
segment, in time order, with the current segment highlighted, a click that seeks
to it, PageUp / PageDown that walk the list and a minus that removes a row.

## Decision

- The plan gets a second view, a list of cut segments on the right of the page,
  shown only in cut mode. The rail stays: one view is the pages, the other is the
  decisions.
- One list holds both kinds of mark. An in/out range is a row numbered in light
  blue, a run of consecutive removal marks a row numbered in red. Each kind
  counts from 1 on its own, as LosslessCut numbers its cuts: the badge makes a
  row something the reader can refer to, and the colour says which table it
  belongs to. A page can be in both, and then it is two rows, the range first.
- Removal marks are rows of runs, not of pages: 7, 8 and 9 are one row `7–9`. The
  run is built from the sorted marks by `pageRuns`; the marks themselves stay
  one page each in `Marks`.
- The list is a view, never a store. Every refresh rebuilds the rows from
  `Segments` and `Marks` with `buildCutSegments`, and no save reads a row. This
  keeps the panel and the writer on one source of truth. The numbers are
  computed from the row's place in the list, not stored on the plan.
- A click jumps to the first page of a row. The row of the page on screen is the
  current one, and the list scrolls to keep it visible.
- `PageUp` / `PageDown` move to the previous / next row's first page, exactly as
  LosslessCut's segment keys do; `Shift+Left` / `Shift+Right` go to the first and
  last page of the current row. The four keys are enabled only in cut mode and
  only with a plan, so the reader keeps PageUp / PageDown for scrolling.
- The tools are a 2 x 2 grid at the top of the panel, not a row of text buttons
  at the bottom: the in and out points, the split of the current range and the
  removal of the current row, each tile with the name on top and its key
  underneath. It is the same shape as the comparison's side column, so the two
  panels of the reader are read the same way.
- The minus of a row removes that row: a range goes from `Segments`, a run is
  unmarked page by page. A right-click on a row opens a menu with the same
  actions for that row, plus a jump to its first and last page; the split still
  cuts at the page on screen and is disabled when the page is not inside the
  row. A split needs the page strictly inside, because a boundary has no two
  sides.
- Rows are ordered by their first page. Nothing can be reordered or duplicated:
  the writer copies the source order and entry names, so a reorder would not be a
  cut, and a duplicate would write one page twice.
- The panel's buttons and tiles are `NoFocus`, like the rail's: a click on the
  plan must not take the page keys away.

## Consequences

- `page_edit_plan` gains `CutSegment`, `pageRuns` and `buildCutSegments`; the
  panel and the window's segment keys both read that one list.
- `Segments` gains `removeRange` (exact bounds) and `splitRangeAt`; the viewer
  wraps both and keeps the save/refresh/signal path the keys already use.
- `PageUp` / `PageDown` / `Shift+Left` / `Shift+Right` are new shortcut ids. They
  are enabled in `syncCutModeKeys`, which now also runs when the plan changes, so
  an empty plan has no keys and the first mark gives them back.
- The panel follows the page on `currentPageChanged`, not only when the row
  changes: the split tile depends on where inside the row the page is.
- `segmentNumber` and `createRowMenu` are part of the panel's public surface: the
  number is the row's place among its kind and the menu is built on demand, so a
  test can read and trigger an entry without a popup.
- The Features tab names the numbers, the top tiles and the row menu, and the
  page-cut document gains the L rules and invariant I12.

## Rejected alternatives

- A second panel for removal marks: one list in reading order is what the reader
  actually consults; two columns would make "the third row" mean two things.
- One row per marked page: a long plan becomes a wall of rows, and the row no
  longer matches the run the reader thinks in.
- Drag to reorder, or duplicate a row, as LosslessCut does: both describe an
  export order, and this writer has none. Pages keep their source order and
  names; a list that suggests otherwise would lie.
- Storing the rows: a second model would drift from the plan the save uses, and
  the marks already have one home.
- One sequence over both kinds: the reader counts the ranges to keep and the runs
  to remove as two tables, and a single number would make "the third segment"
  ambiguous between them.
- A tab in the rail instead of a column: the rail is the page browser, and a tab
  would hide the list exactly when the reader wants to compare it with the page.

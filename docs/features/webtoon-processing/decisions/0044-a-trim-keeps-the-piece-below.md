# 0044 - A trim keeps the piece below

Date: 2026-11-22
Status: accepted; it supersedes the anchor half of
`0042-the-current-cut-region-and-the-anchor-above.md`.

## Context

0042 gave an edit its own lookup, `Webtoon::sliceForAnchor`, which preferred the
nearest band **above** a dropped range. The intention was a bottom trim: the
reader hides rows at the end of the piece on screen, and the piece above is the
one they were editing.

The same anchor row is also the **top** of the piece a top trim removes. The
reader draws a line near the top of the slice and marks the part above it
compressed; the edit is anchored on the old top of the piece, which that edit has
just dropped. The band above it ends exactly at that row, so
`band.bottom <= row` matched, and the anchor moved to the cut above the rows the
reader had just hidden. The frozen page of the manual cut kept the wrong slice
invisible: `finishWebtoonLineCut(true)` cleared the freeze and `updatePage()`
showed the previous cut, two edits later.

`Webtoon::sliceForRow` already had the right rule, including 0038's fix that a
row at or past the page's end falls back to the last band above, never the first
one. Before 0042, `Render::anchorWebtoonToRow` used exactly that rule, and saving
a top trim landed on the continuation of the drawing.

## Decision

- One lookup serves a jump and an edit, `Webtoon::sliceForRow`: the band that
  holds the row, otherwise the next band below it, otherwise the last band that
  shows the page for a row at or past its end.
- `Webtoon::sliceForAnchor` is removed; `Render::anchorWebtoonToRow` uses
  `sliceForRow`.
- 0042's `anchorPage` stays: a joined slice is two file pages, and an edit
  belongs to the page of the current cut, not to the band the pointer landed on.
- The current cut region follows the piece the anchor leaves in view: a
  sliced-page edit sets `webtoonFrozenBands` to `currentWebtoonBands()`, so the
  whole page and a later preview name the piece that was edited. The frozen
  picture is not touched by that.
- The rule holds a top trim saved in the manual cut on the same drawing and file
  page, below the rows that were hidden.

## Alternatives rejected

- Keep `sliceForAnchor` and pass the dropped range's bottom as the anchor row
  from `Viewer::toggleWebtoonRegion`: it needs the same judgement in every edit
  path, and a whole piece that is gone still has to land on the next piece; the
  lookup already did that.
- Change `sliceForRow` to prefer the band above: that is the defect, and it
  would also move a jump to a hidden row.
- Keep two functions with the same body for readability: two names for one rule
  invite a third difference.

## Consequences

- A top trim saved from the sliced page opens the continuation of the same
  drawing, not the cut above it.
- The bottom trim that 0042 wanted to protect still works: its anchor row
  (`newRow - 1`) is inside the upper piece, and a row past the page's end still
  falls back to the last band above (0038).
- `sliceForRowKeepsTheNearestCut` and `theTopTrimSavesOnThePieceBelow` hold the
  rule.

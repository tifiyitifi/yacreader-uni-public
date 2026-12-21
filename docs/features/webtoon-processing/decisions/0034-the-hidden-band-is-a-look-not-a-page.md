# 0034 — A hidden band is a look, not a page

Date: 2026-11-20
Status: accepted

## Context

The machine's compressed bands were reported only for the page of the current
slice, and only as the gaps between two pieces of the same page. Every other page
of the strip had no lines and no bands, a right click on one of them built one
region out of the whole page, and the rows the cut hid above the first piece or
below the last piece of a file page were reported nowhere. A keep only filled a
gap inside one automatic page, so it hid the grey reminder without giving the
rows back.

The strip's click landed on the nearest slice, so a row the machine compressed
could be reached but never seen. The whole-page and original-page views opened
at the top of the file page when their own width made the page taller than the
viewport. Undo rebuilt the table and anchored on row 0 of the file page, which
moved the reader off the cut they were editing and made the undo look broken; the
panel had no redo.

## Decision

- A machine band is every row of the file page the automatic table does not
  show: above the first piece, between two pieces, below the last one. The table
  is still never edited. A page below the cut's progress answers no ranges
  instead of pretending the whole page is hidden.
- The strip is fed the machine's lines and ranges of every page it shows, not
  only of the current slice. Each page keeps its own rows; a new book drops
  them.
- The machine's band carries the reader's badge in grey. The shape says
  "hidden", the colour says who hid it.
- A keep gives its rows back: inside one page it fills the gap, at an edge it
  grows the first or last piece, and across two automatic pages of the same file
  page the two pieces are joined again.
- Browsing, a click on a hidden band (a machine band or the reader's discard)
  opens a peek: the middle shows those rows only, the strip boxes them, and the
  next turn lands on the slice after the band, the previous turn on the slice
  before it. The peek is not a page of the book, not a mark, not a history step
  and not stored.
- Opening the whole page or the original page lands on the current cut, even
  when the band did not move and the view has its own width.
- Undo and redo stay on the cut, take a new freeze and refresh every surface.
  The panel offers both directions and follows the history index.

## Alternatives rejected

- Adding the peek to the cut table as a temporary slice: a keep merges the band
  with its neighbours, so the "page" would show more than the band and the
  navigation would have to undo a mark the reader never made.
- Erasing the machine's ranges: the table is what the cutter is tuned with, and
  a discarded session would lose it.
- Reporting the whole page as compressed when the cut stopped above it: an
  unmeasured page would show a full-page grey band.
- Forcing the source view's follow on every update: the reader scrolls that view
  to adjust the book, and it must not be dragged back. Only opening it follows.
- A redo menu item only: the panel is where the mode's steps are, and the undo
  button already sits there.

## Consequences

- Rules W65–W71 and the fixtures `compressedRangesOfAPageIncludeItsEdges`,
  `aKeepAtThePageEdgeGivesTheRowsBack`,
  `theMachineBandCarriesTheSameBadgeInGrey`, `webtoonStripMarksEveryVisiblePage`,
  `webtoonPeekShowsTheHiddenBand`, `webtoonSourceViewOpensOnTheCut` and
  `webtoonUndoKeepsTheSliceAndRedoesTheLine` hold this.
- The grey reminder now appears on every page of the strip, page edges included,
  and a keep can restore those edges.
- The history of one session still does not reach edits made before it opened.

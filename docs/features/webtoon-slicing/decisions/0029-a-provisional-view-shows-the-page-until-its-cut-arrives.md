# 0029 - A display-only table shows the page on screen until its cut arrives

- Status: accepted
- Applies to: `Render::rebuildWebtoonProvisional`, `Render::displaySliceBandsOf`,
  `Render::isWebtoonProvisionalView`, `H41`, `W139`

## Context

A long webtoon opened on a later page kept showing the whole file page until the
formal table reached it. The formal cut of a run is sequential from its first
row: a page inside a long run cannot be cut until every page above it in the
run has been measured and cut. The foreground measurement of the page on screen
and its neighbours could not help, and a measured page far from the reader that
the sequential cut was waiting for did not even schedule a rebuild. The reader
saw a whole page, sometimes for minutes, until a page turn moved the index and
made the view look again.

Determinism (I7) says the same measurement with the same previous blade and
three-page window produces the same cut. A page inside a run has no blade of its
own at its top: the blade above can lie in another file page. A local table
rooted at the page on screen can therefore only be a look until the formal
table reaches it. It is explicitly outside the final-table rule (I11): a cut
made at the file page's top when the seam above is not measured is the defect
that produced I11 in the first place, and the seam above can later turn out to
continue the drawing.

## Decision

While the formal table has no slice for the page on screen, `Render` builds a
display-only provisional table rooted at that file page. It covers that page
and the next `WEBTOON_VIEW_WINDOW_PAGES` file pages (default 10, 0 turns the
feature off, clamped to 0..20). Each page is cut by the same `Webtoon::sliceRun`
with the same settings, measurement and effective seams as the formal cut,
starting at the root page's top; it extends as the measured pages and seams
arrive and never changes the run's table or any stored state.

The table is a look, not a page of the book:

- it is never written to `webtoonRunSlices`, the state, the cache, the
  measurement log, the sidecar, the reading position or a bookmark, and it
  creates no anchor;
- while it is shown for the page on screen (`Viewer::isWebtoonProvisionalView`)
  the manual cut does not open, line/region edits, joins, unjoins, undo and redo
  of the layer, and source-strip band edits are refused, and the notice says
  the page is still being sliced;
- when the formal table gets a slice on the page, the view hands over to the
  formal table at the same file page and the row of the displayed slice (the
  cut is allowed to settle once); the provisional table is discarded.

The cut frontier is also repaired: a content measurement of the page where a
run's sequential cut stopped (or of the page below it) marks that run dirty and
schedules the rebuild, wherever the reader is. Before this, only pages within
40 rows of the reader or the end of the whole book could advance a run that was
waiting on a far page.

The left source strip no longer lays the whole book out when an image arrives
for a page whose stored size is already known; it repaints the strip instead.

## Consequences

- A book opened in the middle of a run shows slices of that page and a few
  pages below within a few foreground measurements, instead of waiting for the
  run from its first row or for the whole sweep.
- The provisional slices can differ from the formal cut at the top edge and
  can move once at hand-off, because the seam above the root page is not part
  of the provisional window. This is the accepted price of showing a page
  before its cut is final; the formal hand-off keeps the file page and anchors
  on the visible row.
- The default is on (`WEBTOON_VIEW_WINDOW_PAGES` = 10). Setting it to 0 returns
  the reader to showing the whole page until the formal table reaches it. The
  value is a saved preference and the viewer test starts from the default.
- No new measurement is requested for the window: it lies inside the existing
  +-20 page pre-scan, and the foreground page +-1 and both seams stay the only
  foreground requests. The walk over the book, its storage and its log are
  unchanged.
- Fixtures: `webtoonMiddlePageShowsProvisionalSlicesUntilItsCutArrives` holds
  the window, the edit lock, the hand-off and the page; `theSamePagesAreNotLaidOutAgain`
  and `anImageWithAKnownSizeOnlyRepaintsTheStrip` hold the source strip layout.

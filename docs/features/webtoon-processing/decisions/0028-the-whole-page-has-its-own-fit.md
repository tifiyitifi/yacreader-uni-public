# 0028 - The whole page has its own fit, and it is painted like a page

- Date: 2026-11-20
- Status: superseded by `0030-the-whole-page-is-the-browsing-strip.md`; the
  whole page is no longer a view of its own. Kept as the record of the fit and
  zoom part of `0027-the-whole-page-is-the-book.md`.

## Context

The first whole-book view was reported as "several layers drawn together", and a
spread whose whole page "did nothing". The view had three defects that only
showed once pages were centred with a margin:

- nothing painted the ground. `WebtoonSourceMap`, its `QScrollArea`, the
  viewport and the `Canvas` all opt out of the background, and `paintCanvas`
  only painted page rectangles. The reader's page and the previous frame showed
  through every margin and page boundary. The old spotlight had hidden it by
  covering the whole viewport.
- the page width was measured on the scroll area's viewport. The vertical bar
  comes and goes with the total height, so the width moved, the heights of the
  pages were cached from another width, and the view kept re-laying itself out.
- the fit was measured on the bands on screen, so every scroll that changed the
  session's page re-measured the whole book.

The fit keys also changed the reading fit and the reading zoom, because the
toolbar actions write `Configuration` and act on the visible reader.

## Decision

- The view paints the reader's own background colour first, over the whole
  canvas, and every page is drawn on top of it. The pages touch: the full view
  has no gap and no per-page frame.
- The layout width is taken from the scroll area's width minus the vertical bar,
  which the full view keeps on. It never depends on whether a bar is visible. The
  width and the left edge the layout was built with are stored and used for
  painting, so a rectangle can never mix a new width with old heights.
- The fit is measured on the page the view opened on, once, for the whole visit.
  Scrolling to another page does not re-measure the book.
- The fit and the zoom are the view's own: `WEBTOON_WHOLE_PAGE_FIT` and
  `WEBTOON_WHOLE_PAGE_ZOOM`. W / V / A / `+` / `-` / Ctrl+0 change them, they
  come back the next time the view opens, and the reading fit mode and reading
  zoom are never written. The toolbar keeps showing the reading mode.
- The slice follows the row in the middle, not only the page: a slice that joins
  two files covers two pages as one region, and scrolling into its second page
  must keep it. Past the spread, the row names another slice.
- PageUp / PageDown, the wheel, Up / Down and Left / Right act on the view while
  it is up; the hidden reader page is never moved.

## Consequences

- A page can be adjusted on screen whole, at the size the reader last chose, on
  the reader's own background, without the margins or the pages showing anything
  from underneath.
- Fitting and zooming the whole page no longer changes how the book reads
  afterwards, and the view remembers the size the reader prefers.
- A spread opens as its two original pages, touching, and stays one slice while
  the view is inside either of them.

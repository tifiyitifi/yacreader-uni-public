# 0030 — The whole page is the browsing strip

Date: 2026-11-20
Status: accepted; its "the strip's zoom lives for the session only" part is
superseded by `0032-five-display-states.md` (the strip's width is stored with
the view). The strip, the cut layer and the Render rule stand.

## Context

The manual cut's whole page was a widget of its own (`WebtoonSourceMap` in its
full-view mode): its own scroll area, its own fit and zoom, its own page window,
its own decoding. It looked like a second reader and behaved like one. Two things
followed from that:

- the left source strip was hidden while it was open, because the window's strip
  is taken off when the middle shows the whole book;
- the box and the view were rebuilt from the bands around the viewport middle, so
  a re-cut that left no band to name closed the view and dropped the reader back
  on the sliced page.

The reader offered a whole book, one originals under the other, but not the
reader's own way of reading one.

## Decision

The manual cut's whole page is the reader's own continuous strip, with the cut
layer on top of it.

- One `WebtoonCutOverlay` per visible file page, a child of the strip, so it
  scrolls with it. `(page, row)` maps onto the page's rectangle, and the drawing,
  dragging, region toggling and hit tolerance are the code the sliced page uses.
- The strip is a look: it opens for the session without writing the continuous
  scroll setting, and the reader's mode, rotation and zoom are put back when it
  closes.
- Render keeps its paged mode while it is open. The cut tables of a webtoon exist
  only while Render is sliced (`Render::isWebtoonActive`); the strip only needs
  the file pages and their raw data, which the paged pipeline already loads.
  `Viewer::applyContinuousScrollMode` is the one entry with the choice.
- It is a strip because a joined slice spans two files: only a strip across the
  two pages shows the join and both sides of it in one editable surface.
- The left strip and the panel stay up; they keep consuming `currentWebtoonBands`.
- The strip opens fitted so that one original page is whole, on the slice's page,
  or centred on the join of a joined pair with the farther side fitting. Every
  page is laid out from the stored sizes before decoding, so nothing resizes
  under the pointer, and the scale is exact (`ContinuousViewModel::setFixedScale`)
  because the integer zoom percent is too coarse for very tall pages.
- Scrolling never moves the slice. `Set as the current cut region` does, and a
  joined pair stays together because Render names the slice that contains the
  row.
- Pages are shown upright: the cut rows are rows of the drawn page.
- An edit refreshes the cut layer and the strip and leaves both where the reader
  put them.

## Alternatives rejected

- Keeping the full view and making it hide less: it is still a second reader, and
  everything it does (fit, zoom, page window, decoding, centre) has to be kept in
  step with the strips that already work.
- Turning the reader's continuous mode on through
  `Render::setContinuousMode`: slicing goes away with it, and with slicing go the
  tables the cut layer draws.
- A fit mode of the continuous model: the model fits width and multiplies an
  integer zoom; the cut needs a measured scale, which is a smaller change.

## Consequences

- `WEBTOON_WHOLE_PAGE_FIT` and `WEBTOON_WHOLE_PAGE_ZOOM` are gone; they are
  ignored in an old profile.
- `WebtoonSourceMap`'s full-view mode stays for the browsing `Original page` only.
- The manual cut page has one switch, and its label follows the state.
- `ContinuousViewModel` gained `setPageNaturalSizes` and `setFixedScale`; both are
  additive and have no effect on reading.
- Rules W32–W37 and the whole-page fixtures in `tests/main_window_viewer_test`
  describe this model.

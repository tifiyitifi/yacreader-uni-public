# 0027 - The whole page is the book

- Date: 2026-11-19
- Status: superseded by `0030-the-whole-page-is-the-browsing-strip.md`. The book,
  the reader's background, the continuous stack and the page turns survive in the
  strip; the view they were painted in does not.

## Context

The first version of `Show the whole page` showed the source pages of the slice
through `WebtoonSourceMap`'s full view. The view always fitted the page to the
width of the reader, so a webtoon page several screens tall looked like a
full-screen zoom with no way out, and the reader's fit keys (W, V, A, `+` / `-`)
acted on the hidden page label instead of the view. The wheel had been turned
into a region step, so the page could not even be scrolled. Adjusting a whole
page therefore felt unlike reading the book.

## Decision

The manual cut's `Show the whole page` is the whole book's original pages, one
under the other, and it is read like the book:

- It opens at fit page, so the page being adjusted is on screen whole, centred,
  with a margin. It starts on the page of the current slice.
- The reader's fit and zoom keys act on it: W is 100%, V is fit page, A
  switches fit width and fit height, `+` / `-` zoom and Ctrl+0 resets. The
  switch reopens at fit page; the global reading fit mode is not rewritten by
  opening it.
- Up, Down and the wheel scroll the pages continuously. Left and Right jump to
  the previous or next original file page.
- The page in the middle becomes the slice the session is on once scrolling
  settles (`syncWebtoonSourceCenter`); the panel names that slice and `Restore
  hidden bands` acts on it. Turning the switch off lands the sliced view on the
  same slice.
- Only the pages in and around the viewport are decoded, and the window is
  trimmed as the reader moves. If the whole book would be taller than a widget
  may be at the current fit and zoom, the view lays out a window of pages around
  the current one and moves it on a page jump (`updatePageWindow`).
- The full view has no spotlight: dimming every page but the slice would darken
  the book the reader came to adjust. The slice keeps its box.
- The region frame and the `Region i/n` panel row go away. A slice already is
  the interval between two cut lines; the panel's page/rows line names it.

The sliced view keeps its own page turns: Left and Right move to the previous or
next slice and the frozen page follows, while Up, Down and the wheel scroll the
frozen page. The browsing page's `Original page` keeps its slice-scoped look.

## Consequences

- A page can be inspected whole and then read at width or at 100% with the keys
  the reader already uses, instead of a view that only fits the width.
- The whole book can be scanned from the manual cut without leaving it; a page
  turned with Left/Right is one original page, not one slice.
- The panel, the strip box and the sliced view all agree on the slice after
  scrolling, which is what makes the data usable for tuning the cut rule.
- A book too tall for one widget is shown as a window of pages rather than
  losing its tail; a page jump recentres that window.

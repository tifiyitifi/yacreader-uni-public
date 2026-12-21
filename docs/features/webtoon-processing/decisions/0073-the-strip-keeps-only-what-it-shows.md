# 0073 - The strip keeps only what it shows

Date: 2026-12-14
Status: accepted; it adds `W129`.

## Context

`WebtoonSourceMap` decodes a page for every page its viewport shows and keeps
the picture in `images`. `retainPageImages` is the function that lets the rest
go, and only the browsing source view called it. The strip beside the page
never did: every page the reader scrolled past stayed decoded for the whole
session. A page of this library is easily tens of megabytes (800 x 10000), so a
long webtoon read end to end holds gigabytes that nothing will ever read
again.

The strip already knows exactly what it needs: the pages of its visible range
and the pages of the band (which can be outside the viewport right after a
turn).

## Decision

`MainWindowViewer::feedWebtoonSourceImages` calls `retainPageImages` with the
visible range after it has fed the pages, so the strip keeps the pages it
shows and the band's pages, and drops the rest. A page dropped this way is
decoded again when it is scrolled back into view: the source bytes are the
book's, and the decode is what the strip does for a page it shows anyway.

## Alternatives rejected

- Capping `images` by a byte budget with an LRU order: the visible range is
  already the exact answer, and a second policy could evict a page that is on
  screen.
- Letting the strip keep the whole book and relying on the decoded-page cache:
  the strip's copy is a second cache with no cap at all.

## Consequences

`W129` holds it and `theStripKeepsOnlyThePagesItShows` holds the row: the
first page is gone once the reader is ten pages away, and the band's page is
still there.

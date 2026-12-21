# 0017 - The stored measurement is read in bulk

- Status: accepted
- Applies to: `Webtoon::decodeContent`, `Render::startWebtoonAnalysis`

## Context

After the sweep started completing, a 307-page strip stored a 27 MB cache of its
measurement (`<cache>/webtoon/<key>.bin`). Opening that book showed
`Loading… please wait!` with no page for about 40 s: the window was not
responding, and a stack of the GUI thread sat in `Webtoon::decodeContent` inside
`QList<quint8>::append` / `QList<quint16>::append`.

Two separate costs were behind the report:

1. **The cache was decoded one value at a time.** `decodeContent` streamed every
   profile byte through `QDataStream::operator>>`, and every ink mask as a
   `quint16`; on a 20+ MB blob in a debug build that is tens of seconds, on the
   GUI thread, before the first page.
2. **The cut table is rebuilt on adoption.** `adoptWebtoonState` calls
   `rebuildWebtoonSlices`, which runs the slicer over the book. That is the
   price of an exact table from the measurement; it is a few seconds in a
   release build and much slower in a debug one. It is not removed here.

## Decision

- The profile arrays are read with one `readRawData` into a resized vector; the
  ink masks are read the same way and byte-swapped (they are written big-endian,
  two bytes each). The format does not change.
- `requestWebtoonContent` / `requestWebtoonSeam` read a page on demand only for a
  **foreground** request. The pre-scan used to do it too, which opened a second
  archive for every page ahead of the reader while the sequential loader was
  already reading the book.
- Both sweeps (content and seam) wait for `webtoonSourceLoadingFinished`. The
  loader gets the machine's cores while it is extracting; the reader's own
  window is still measured at foreground/pre-scan priority.

## Consequences

- The release build opens the measured book in about five seconds; the debug
  build still spends the slicer's pass (unoptimised Qt containers) and is the
  wrong build in which to judge opening speed. Real-book checks use
  `.ai_tmp/run/run-yacreader-release.cmd`.
- The first open of a book with no cache still pays the full measurement; the
  status says `Ready · refining the cuts` while that runs, and the page is
  readable from the first second.
- `H34` holds the bulk-read rule.

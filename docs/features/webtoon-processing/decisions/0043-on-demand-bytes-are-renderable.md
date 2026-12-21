# 0043 - On-demand bytes are renderable

Date: 2026-11-21
Status: accepted

## Context

A webtoon may be opened on a page the sequential loader has not reached. The
reader reads that page on its own (`Render::requestWebtoonPageBytes`) so its
shape can be measured and its slice rendered. The bytes went into
`webtoonLoadedPages`, and `rawDataForPage` served them, but `pageIsReady` still
asked only `pagesReady`, which is set by `Comic::imageLoaded` from the
sequential loader. A book could therefore be fully measured (every page header
known) while `render()` refused the page on screen and emitted `processingPage`
forever. The reader saw "Loading...please wait!" on a page whose drawing had
already been read. A page the loader could not extract had no terminal state
either: no `imageLoaded`, no bytes, and the same wait.

## Decision

- There is one readiness rule: a page is renderable when its bytes have arrived,
  from the sequential loader or from a read on demand. `onWebtoonPageBytesLoaded`
  marks the page in the same `pagesReady` table `pageRawDataReady` uses.
- The end of the sequential load is an event: `Comic::imagesLoaded` sets
  `webtoonSourceLoadingFinished` on `Render`.
- After that event, a page with no bytes and no pending read is not "loading".
  `render()` emits `currentPageReady` instead of `processingPage`, and the
  Viewer shows its stable "Page not available!" message.
- A slice whose render finished with an empty buffer is remembered in
  `webtoonFailedSlices`; `render()` does not start another worker for it on every
  update. The entry is cleared when bytes for that page arrive or the book is
  measured again.
- The terminal state is limited to `isWebtoonActive()`: the page-manga path keeps
  the behaviour it had.

## Alternatives rejected

- Make `pageIsReady` consult `webtoonLoadedPages` in place: the table is guarded
  by a lock and is one more place to remember; the loader already writes
  `pagesReady`, so both sources should write the same table.
- Keep emitting `processingPage` when the loader is done: a spinner that never
  ends is not a state the reader can act on.
- Retry a failed decode on every `update()`: a corrupt page would keep a worker
  and a repaint alive for as long as the reader stays on it.

## Consequences

- Opening a long webtoon at a page the loader has not reached shows the page
  instead of the loading message, and a broken page settles on "Page not
  available!".
- `theOnDemandPageRenders` and `anUndecodablePageSaysSoOnce` hold the rule.
- `webtoonSourceLoadingFinished` is reset for a new book, not for a re-measure of
  the same one: the source is still loaded when the measurement is repeated.

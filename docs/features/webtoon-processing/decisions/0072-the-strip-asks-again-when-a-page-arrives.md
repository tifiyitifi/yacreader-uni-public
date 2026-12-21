# 0072 - The strip asks again when a page arrives

Date: 2026-12-14
Status: accepted; it adds `W128`.

## Context

The strip beside the page decodes the pages its viewport shows, but nothing it
draws is what asks for them: `MainWindowViewer::feedWebtoonSourceImages` runs
when the *view* moves (a page turn, a book, a band, a marks step) and from a
60 ms timer that a change of the visible range starts. A page's bytes are not a
view change. When the reader opened a measured book at a stored position, the
strip was laid out and fed while the pages were still being read; the page
appeared in the middle, the strip kept its placeholder, and only the next turn
asked it again.

The reader's conclusion was right: it is a synchronisation problem, not a
painting one. `Render::pageRendered(page)` was already emitted when a page's
picture is ready, and `Render::imageLoaded(page)` when its bytes are, but
neither reached the window.

## Decision

- `Render::onWebtoonPageBytesLoaded` announces the page through the same
  `imageLoaded(int)` the sequential loader uses, and `Viewer` forwards it as
  `webtoonPageBytesReady(int)`.
- The window restarts the strip's image timer for a page that is in the
  visible range or in the band, and only when the timer is idle: a burst of
  arrivals must not starve it. The timer keeps its 60 ms debounce.
- The strip skips pages it already has, so a notification costs a decode only
  for a page that was missing.

## Alternatives rejected

- Polling the pages while the strip is visible: a timer with no event behind
  it decodes every missing page again and again, and a page that can never be
  decoded would spin forever.
- Feeding on `webtoonProgressChanged`: it is throttled to four a second while
  the sweep runs and it is not emitted for every arrival after the book is read.
- Decoding synchronously inside the notification: the decode of a long page is
  exactly the stall the 60 ms debounce exists to avoid.

## Consequences

`W128` holds it. `theStripFillsInWhenThePageArrives` is the reader's outcome
(the strip shows the page without a turn); it does not isolate this change,
because other events of a measuring book can feed the strip too, and no fixture
can make bytes late in a book small enough for a test. The reason is stated
here instead of pretending the slot fails without the fix.

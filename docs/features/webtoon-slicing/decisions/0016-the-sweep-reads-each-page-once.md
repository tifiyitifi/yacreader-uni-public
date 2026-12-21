# 0016 - The sweep reads each page once

- Status: accepted
- Applies to: `Webtoon::Scanner`, `Render`'s content and seam sweeps

## Context

Opening a 463-page strip with a stored measurement the current analysis version
cannot use took about seven minutes before the page count was exact. The reader
saw "measuring" the whole time, and the apparent page total grew from ~460 to
1666 as the sweep advanced.

Three costs had stacked:

1. **The sweep asked for pages itself.** `requestWebtoonContent` called
   `requestWebtoonPageBytes` whenever the page's bytes were not in the loader's
   array yet. On a solid RAR that opens a second archive and decompresses every
   page before the wanted one, so page N was read twice and cost O(N) the second
   time — while the sequential loader was already reading the book.
2. **One worker for the whole book.** Each content page is a decode plus a
   measurement of roughly a second, and the sweep pool had one thread.
3. **Every measured page re-cut the run.** The run rebuild starts at the frozen
   row and cuts to the last measured page, so a sweep that runs ahead of the
   reader repeated that work per page.

## Decision

- The sweep **waits for the sequential loader**. Only a foreground or pre-scan
  request (a jump, the reader's window) may read a page on demand.
- The sweep tier runs on a few workers (`qBound(2, idealThreadCount / 2, 3)`) and
  keeps several content pages in flight. The foreground and pre-scan tiers keep
  one worker each and their priority.
- One small LRU of the 192-pixel analysis image is shared by the content and the
  seam measurement, keyed by page: both decode the same page, and the seam of a
  pair almost always finds both of its pages there. It is the only state the
  workers share, so it has a mutex.
- A measured page far from the reader (`2 * kWebtoonLookaheadPages`) updates the
  measurement without re-cutting the run. When the content sweep completes, every
  run is cut once and the state is stored.

## Consequences

- The same book opens in about a minute instead of seven on this machine, and the
  page is readable from the first second (it always was; the status now says
  `Ready · refining the cuts` rather than `Measuring the strip…`).
- A second open of the same book adopts the stored state and is immediate.
- The intermediate page total is still an estimate until the sweep ends; that is
  the price of reading while the book is measured, and the exact count arrives
  with the completion.
- `H33` holds the rule; a real book is the only corpus that shows it (`C`).

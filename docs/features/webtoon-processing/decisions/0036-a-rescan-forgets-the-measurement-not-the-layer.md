# 0036 - A rescan forgets the measurement, not the layer

Date: 2026-11-21
Status: accepted

## Context

`0002` says "Measure this comic again" keeps the marks, and the action did keep
them, in memory. On disk it did the opposite: it deleted the library row and the
sidecar before the analysis restarted, and `Render::refreshWebtoonSlicing`
cleared the per-user cache too. Nothing wrote the layer back until the book was
measured to its last page: `Sidecar::write` is reached through
`webtoonSliceDocument`, which refuses a table that is not complete, and
`saveWebtoonState` returns while `webtoonDetectionDone` is false. On a book of a
thousand pages the sweep takes minutes, so closing the reader in that window
lost every line, join, disabled cut and seam the reader had placed. The default
storage is the sidecar alone, so the default reader had no other copy.

## Decision

- A rescan is "forget the measurement", never "forget the layer". Before the
  analysis restarts, the current state is reduced to a rescan state and written
  to the stores the reader has chosen, with the same policy `storeWebtoonState`
  uses. Nothing is deleted.
- The rescan state carries `analysisVersion = 0` and `complete = false`, keeps
  the page sizes, the reader's layer, rotations, manual joins, seam overrides and
  kept colours, and is written through a document with no cuts and no
  measurement. `analysisVersion = 0` is what makes the next open drop the stored
  content tables; `complete = false` is what keeps `fromJson` from demanding a
  cut table.
- The measurement arrays stay in the state handed to `WebtoonStore::save`, not
  because they are trusted but because the content blob is also where the
  database keeps the reader's manual joins and seam answers. They are dropped by
  `adoptWebtoonState` on the next open and overwritten by the sweep.
- The cache is still cleared: it holds the old measurement under the same key and
  `startWebtoonAnalysis` would merge it back in.

## Alternatives rejected

- Write a `.bak` copy beside the sidecar: a second file no code reads, that goes
  stale, and that the reader has to clean up by hand.
- Keep the sidecar and mark it stale: the loader refuses the whole file, so the
  layer is ignored with the measurement.
- Rely on the cache: it is capped at 64 books, `Cache::clear()` wipes it, and the
  key moves with the analysis version.
- Keep the marks only in memory until the sweep ends: that is the defect.

## Consequences

- A rescan can be interrupted at any point; reopening the book re-measures it
  and applies the layer that is on disk.
- An adopted state whose page sizes are all known is complete for shapes
  (`webtoonComplete`), whatever content it still has to read. A rescan state
  keeps every size, so without this the reopen would wait for a shape scan that
  never runs, and the content sweep would never start.
- The classification is kept, not re-run, when a rescan state is adopted: a
  rescan forgets how the pages were measured, not what kind of book it is. The
  session that asked for it decides again from scratch, and the state it saves
  carries the new decision; a reader who closes before that decision is reached
  keeps the old one, with the layer intact.
- The sidecar written by a rescan is not a cut table: it has no `cuts` and no
  `measurement`, and `kind.complete` is false. The next complete sweep rewrites
  it with the new table.
- The reading position is not in this state (I12); it stays in
  `comic_info.currentPage`.

# 0020 - The measurement is appended, not rewritten

- Date: 2026-11-28
- Status: accepted

## Context

The measurement of a book — the content of every page and the answer of every
seam — was kept in one per-user cache file next to the cut table: a single
`QDataStream` blob, 26 MB for a 1825-page book, rewritten from the top every time
it was saved. Two costs came with that shape:

- a save that happened to land while the sweep ran rewrote every page measured so
  far, and an explicit save in the manual cut did the same on the thread that
  draws the page;
- the cache keeps the last 64 books and deletes the rest. A measurement that had
  taken twenty minutes was lost when the book left that window, and the next open
  measured it again.

The measurement is per page and per pair by nature. A page's rows do not depend
on any other page, and a seam answer does not depend on any other seam. Only the
virtual numbering depends on the whole book, and that is derived when the table is
cut, not stored with the measurement.

## Decision

The same measurement is stored as an append-only log, one record per page or per
seam answer, under the cache directory with the book's key and a `.measure`
suffix.

- A record is written when a burst of measurements is stored (the existing 1.5 s
  debounce) or when the reader saves; one open, one flush, one small append. A
  second answer for the same page costs a second record, not a rewrite; the last
  record wins on reading.
- The reader of the log ignores an incomplete last record, so a session killed
  while appending keeps everything before it. A header that does not name the
  current analysis and slicing versions and the open book's page count is not
  read at all.
- The cache file keeps the small state (sizes, seams, layer, background) and
  writes the page blob only when the log could not take it. A book whose log
  cannot be written still measures and still reopens from the cache.
- "Measure this comic again" deletes the log with the cache: a re-measure must
  not be undone by the old records. The log has its own size budget (200 books or
  2 GB, oldest first) because it is no longer bounded by the cache's 64-book
  window.
- The sidecar is unchanged: it stays the small snapshot that travels with the
  book, and its optional measurement blob is still what another machine reads.

## Consequences

- A session that stops, is closed, or loses its cache entry resumes from the last
  page it measured: the progress the reader watched is the progress that survives.
- A save no longer rewrites pages that were measured in an earlier burst.
- The measurement now exists twice for a book that has both a log and a sidecar
  with the blob. That is deliberate: the log is the working copy, the blob is the
  portable one, and neither is derived from the other.
- The log outlives the cache, so a book deleted from disk leaves a `.measure`
  file behind until the budget collects it.

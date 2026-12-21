# 0001 — The automatic spread scan is stored with the comic

Status: accepted (2026-12-05)

## Context

The scan of a page manga decodes every candidate page at 1024 rows and compares
its inner edges with the page before it. It runs in the background, so the
reader rarely waits for it, but it was recomputed from page 0 on every open. A
long book paid the whole decode again each time, and entering and leaving a
comparison did too, because the comparison switches the feature off and back on.

The result is a pure function of the stored pixels and two reader settings, so
it can be kept: at most a few dozen kilobytes per book for the page shapes and
one verdict per adjacent pair.

## Decision

The scan is stored per comic, in the database of its library, keyed by the
`comic_info` row:

- `spread_state` holds the page count, the last measured page, the aborted
  flag, the detector version, the two settings it was measured with, and one
  blob with the page shapes and the pairs.
- A complete row is adopted on open: no page is decoded and no progress is
  shown.
- A partial row is a prefix: the grouping is rebuilt from it and the scan
  resumes at the page after it.
- The row is used only when the page count, the detector version, the
  sensitivity and the overlap limit match. A mismatch measures the book again
  and replaces the row.
- A comic opened on its own, or a database that cannot take the write, keeps the
  same blob in the reader's cache; the next load that can reach a database moves
  it in.
- The scan is written in bursts while it runs, at the end, and on close, so a
  reader that closes mid-scan resumes instead of starting again.

The manual verdicts are a separate record and are never written by this one; a
rescan clears only `spread_state`.

## Consequences

- The second open of a page manga is cheap, and the comparison switch no longer
  costs a rescan.
- Changing Sensitivity or the overlap limit still costs one measurement, which
  is the visible effect the settings are supposed to have.
- A stored row can be stale for a book replaced in place; the library gives a
  replaced file a new `comic_info` row, and the old row goes with the old one.
- The detector version is now a schema obligation: a change to the thresholds
  or the verdict must bump `kSpreadAnalysisVersion`, or a book keeps the old
  answer.

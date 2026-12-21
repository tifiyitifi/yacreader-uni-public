# 0022 - The sweep consumes what the loader delivers

- Status: accepted
- Applies to: `Render::sampleWebtoonJoins`, `Render::sampleWebtoonContent`,
  `Render::requestWebtoonSeam`, `Render::requestWebtoonContent`

## Context

Both background walks waited for `Comic::imagesLoaded` before asking for the
first page of the rest of the book. The reason was real: a second archive read
of a solid book decompresses every page before the one wanted, and the sweep's
workers would take cores from the loader that is producing the page the reader
is waiting for. The pre-scan and the sweep were already asking only for pages
whose bytes were in `rawDataForPage`; the gate was a second, coarser version of
the same rule.

The cost was that a read in progress was invisible in the counters. After
H38 was fixed a 1825-page book reads in about 12–14 s, but a solid archive on a
slow disk can still take minutes, and the two counters stayed at the stored
values for the whole read. A read that is moving and a sweep that has stopped
looked the same, which is exactly what the reader reported.

## Decision

The sweep consumes pages **as the loader delivers them**. The P2 walk no longer
checks `webtoonSourceLoadingFinished`:

- A seam pair is asked for only when both pages have bytes, which is already
  what `sampleWebtoonJoins` checks.
- A content page is asked for only when its bytes are here; one page is in
  flight while the file is still being read, `kWebtoonSweepJobs` after it. The
  sweep tier runs at the lowest priority.
- The pre-scan is unchanged: it still asks only for delivered pages, and only a
  foreground jump opens the archive on its own (`requestWebtoonPageBytes`).
- The end of the load still kicks the sweep, for the last page that may arrive
  after the last walk.
- The 45 s watchdog still waits for `imagesLoaded` before it replaces a job or
  gives a pair up: a pair whose page the loader has not produced yet is not a
  stalled pair, and a give-up during the read would settle a seam the loader is
  about to make measurable.

## Consequences

- The seam and content counters move during the read. On the reference 1825-page
  book the read takes about 12–14 s and the sweep has already started when the
  panel changes from "Reading the file" to "Measuring the cuts"; on a solid
  archive the same is true for however long the read takes.
- The loader still owns its cores: at most one sweep page is in flight while it
  runs, and the scan tier is the lowest one. The load time measured on the
  reference book is unchanged (12.3 s with the sweep running against 14.1 s
  before it).
- The panel's read line and bar (H37) say how far the read is; the counters are
  no longer frozen while it runs.
- A page the loader never produces is still settled only after `imagesLoaded`,
  as H36 says.

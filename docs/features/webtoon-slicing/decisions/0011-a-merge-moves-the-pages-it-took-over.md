# 0011 — A merge moves the pages it took over

Status: accepted (2026-11-17)

## Context

I11 says a shown page is final. Two paths broke it without any cut rule changing,
because they changed *which run* a page belongs to:

1. `buildWebtoonRuns` rebuilds the runs from the seams on every measurement. When a
   seam turns one run into the continuation of the run above it, the absorbed run
   stopped being a run start, and the branch that clears it also set
   `webtoonRunWindowRow` to 0: the pages it had already published were cut again
   from the seam. The v28 text rule (`textStraddlesSeam`) makes that merge happen
   on its own, and a hand join (`82fa5695`) makes it happen when the reader asks.
2. A hand join and a hand break set `webtoonAllRunsDirty`, so the next rebuild cut
   the whole book from row 0 — every shown page of every run, not only the two the
   reader touched.

The seam that turned `0`/`2` into `1` is the one structural change I11 allows a
re-cut for, behind `WEBTOON_RECUT_ON_SEAM`. The defect was that even with the
switch **off** — "off keeps every page you have already seen as it is" — a merge
moved pages.

## Decision

A merge is not a cut. The absorbed run moves onto the run that took it over:

- its table (`webtoonRunSlices`) is appended to the absorbing run's table, and its
  origins and rejected cuts follow, with the rows shifted by
  `webtoonRowOfPage(newStart, oldStart)`;
- its frozen row is mapped the same way and written to the absorbing run as the
  **maximum** of what was already there and the mapped value, so a chain of
  merges keeps the furthest published boundary;
- its table end (`webtoonRunTableLast`) follows the same maximum.

The move happens only when the absorbing run has nothing left to cut before the
absorbed one: its table reached its own last file page. A run that stopped earlier
has a hole between its table and the absorbed one, and lifting its frozen row over
that hole would drop the pages in it; in that case the merged run re-cuts from its
own frozen row, as before.

A page that is no longer a run start is never rebuilt, even if a stale dirty flag
still names it. `rebuildWebtoonSlice` asks `webtoonRunFirst` before cutting.

A hand join or break no longer marks every run dirty. `buildWebtoonRuns` already
dirties the run whose last page moved, and the run that is new again after a break
is dirty because it is a start it was not before. The one case that keeps the
old shape is a join *inside* a run: the page it opens is the page on screen, the
reader asked for that boundary to go, and `applyManualWebtoonEdit` still lowers
the run's frozen row to it.

## Consequences

- With `WEBTOON_RECUT_ON_SEAM` off, a hand join across a file seam records the
  seam and changes no page: the seam applies to the rows below the frozen row and
  to the next cut of that run. That is what the panel's tooltip promises.
- With the switch on (the default), the same join still re-cuts that run once from
  its first page, through `changedPairs`.
- The v28 text-straddle merge no longer re-cuts the absorbed run.
- A hand join or break no longer costs a whole-book re-cut: only the two runs the
  seam touches are cut again. The 727-page book's timing is recorded in the
  commit.
- The fallback (a hole in the run above) still moves the absorbed run's pages. It
  needs a run whose cut stopped at an earlier page while the run below was
  already published, which takes a jump into unmeasured territory.
- No cutting rule changed, so `kSlicingVersion` stays at 31 and no stored cut
  table becomes invalid.

## Update (2026-11-25)

The consequence above, that a hand join across a seam still re-cuts the run from
its first page through `changedPairs` with the switch on, is superseded for a seam
the reader set: that seam is a page boundary on the table (webtoon-processing
decision `0052`), cut in segments and joined afterwards, so it never re-cuts the
page above it. The re-cut from row 0 remains the answer to a seam the
*measurement* moved after publication. The switch-off behaviour is unchanged.

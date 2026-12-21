# 0076 - A slice reopens on the page it was read on

Date: 2026-12-18
Status: accepted; it adds `W135`.

## Context

Closing a sliced webtoon stored `comic_info.currentPage`, which is the file page
the reader's `Render::currentIndex` named. While slices of one run turn,
`currentIndex` stays on the run's first file page; `Render::renderAt` then
rebuilt the opening position from that file page and
`webtoonSliceCoveringPage` landed on the first slice showing it. A reader who
closed on virtual page n reopened at n-x, sometimes far earlier than the file
page on screen.

The `webtoon_state` table already had `slice_index` and `virtual_page` columns,
but `WebtoonStore::load` never read them and only a full measurement save wrote
them. The default storage is the sidecar, not the database, so normal turns and
closes did not update those columns at all; old rows carried measurement-time
values that could not be trusted. `comic_info.currentPage` also has to keep a
file page for the library lists and for leaving slicing off.

## Decision

- The reading position gets its own table, `webtoon_position`
  (`DB_VERSION 10.10.8`), keyed by `comic_info_id` with a cascading foreign key.
  It stores the 0-based source page of the slice's first band, the slice index
  inside its run, the global virtual page, `analysis_version`, `slicing_version`
  and `updated`. It is independent of whether the measurement is stored in the
  database or in the sidecar, and it does not touch the measurement blob.
- `WebtoonStore::save()` no longer writes a position; `savePosition`,
  `loadPosition` and `clearPosition` are the one writer and reader. A position
  is stored directly from the reader process on close and debounced while
  turning, without waiting for the local socket answer.
- `Viewer::updateComic` keeps a file page in `comic_info.currentPage`, using
  the slice's first band source page when browsing sliced pages. The saved
  `sourcePage` is therefore the file page the reader actually saw, and a slice
  on the last file page still marks the comic read.
- The pending position is restored once after the initial open: `Render` cuts
  the run holding the saved slice first (`H35`), then applies the position when
  its table has the slice. Opening, navigating, or leaving the stored state
  makes it invalid and falls back to the file page.
- The position is restored only when both stored versions match the running
  analysis and slicing versions and the saved slice still opens on its source
  page. While the cut table is still being built the numbering is provisional;
  once it is final the saved virtual page must also match. Otherwise the
  slice is dropped and the file page is used.
- `Viewer::webtoonReadingPosition` returns a position only while the sliced page
  view is active in normal or manual-cut browsing. Closing on the original page
  strip, continuous scroll, or with slicing off clears the stored position so a
  newer file page is never overridden by an older slice next time.
- A re-measure clears the stored position; the reader's own `comic_info` page
  remains the fallback.

## Alternatives rejected

- **Reuse `webtoon_state.slice_index` / `virtual_page` as they are.** Existing
  rows were written at measurement time and cannot be told apart from real
  positions; the default sidecar path never updated them. A new table also
  lets the position be stored when the measurement is kept in the sidecar.
- **Write the position into the sidecar document.** That rewrites the
  measurement file on every page turn (`I12`); the library table is small and
  updated in place.
- **Store only the virtual page.** A re-cut or re-measured book keeps a valid
  integer that names another slice; the source page, slice, versions and final
  virtual-page check give the fallback a way to reject it. The file page stays
  in `comic_info.currentPage` for the rest of the application.
- **Change `currentIndex` on every slice turn instead of the saved page.** The
  slice's first band already answers the file page; keeping `currentIndex` as
  the run anchor leaves the existing cut/navigation code alone.

## Consequences

`W135` holds the behaviour. `webtoon_position_test` covers the version rule and
the SQLite upsert/load/clear, `database_migration_test` covers the new table
from 10.10.7, and `main_window_viewer_test:theReaderReturnsToTheSavedVirtualPage`
covers the saved slice, the file page of the slice inside a joined run, and the
reopened slice. A real library opened after this change has no old position
rows for the new table, so the first close saves one and the next open restores
it.

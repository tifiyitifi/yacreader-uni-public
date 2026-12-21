# 0015 - Cut mode edits the sliced page set

- Date: 2026-12-03
- Status: accepted

## Context

A webtoon is browsed as virtual pages: one drawing per page, cut and joined
from the stored strips. A reader who wants to remove a slice had to leave the
sliced view, and the cutter only knew the archive pages. Turning slicing off
renumbered everything, so the marks could not be kept across the change.

## Decision

- Cut mode can be entered while slicing is active. Its page set is then the
  virtual pages the reader is browsing, not the archive entries.
- The page set is locked when the mode opens. A change to slicing leaves the
  mode instead of renumbering a mark.
- Entering cut mode leaves the webtoon processing mode, whose tool window and
  manual cut own the pointer; slicing itself stays on.
- The save panel is gated on the cut table being final. A page without a table
  would be a whole source page in the place of a slice.
- The sliced copy is written from the bands of each virtual page and encoded as
  PNG, one `pNNNN.png` entry per page. It is a new comic: it cannot be compared
  page by page with the original, because its pages are composed rather than
  copied from the archive.
- The sliced plan is a session plan in v1. It is kept apart from the file-page
  plan of the same book but is not written to `cut_plan`; the page set is
  derived from the cut table, and storing it would make a recut silently move a
  mark. The file-page plan keeps its row and its history.

## Consequences

- `Viewer` holds a page set and routes the mark, range, selection and overlay
  calls through it. `markTargetPage()` returns the virtual page while the sliced
  set is active.
- The rail, the segment list and the save panel are fed the virtual count and
  the composed thumbnails.
- `PageEdit::SliceUnit` is the writer's page: bands plus orientation. The
  archive writer is untouched; `writeSlicedCopy()` is a second path.
- The `M4` rule changes from "the cutter and the slicer are mutually exclusive"
  to "the cutter may run on the slicer's page set; the processing mode and the
  cutter still refuse each other".

## Rejected alternatives

- Reusing the file-page plan for virtual pages: the same integer would name an
  archive entry and a slice, and a recut would move every mark.
- Storing the virtual plan in `cut_plan` in v1: it needs a page-set column, a
  unit snapshot and a rebase rule, and none of them is needed to export a book
  the reader has just browsed.
- Comparing a sliced copy with the original: the pair window matches entry names
  and compares bytes. A composed page has neither.

# 0010 - A two-page range can be split

- Date: 2026-11-17
- Status: accepted

## Context

`Segments::splitRangeAt` refused any split point that was not strictly inside
the closed range: `page <= first || page >= last`. The rule read as "a boundary
has no two sides", and it was right for the first page: splitting at `first`
would leave a head from `first` to `first - 1`, which is empty.

The last page is not the same case. Splitting at `last` gives `[first, last - 1]`
and `[last, last]`: both halves hold pages. The strict test made the smallest
range impossible to split at all. A comic of two pages, marked `1-2` for keep,
has no page between its ends, so the reader could not separate its two pages
even though that is the one cut the book needs.

The panel already described the split as "cut at the page on screen"; only the
model refused the end of the range.

## Decision

- The split point may be any page after the range's first page and no later than
  its last one: `page > first && page <= last`.
- The page on screen becomes the first page of the second half. Splitting `[0,1]`
  at page 1 gives `[0,0]` and `[1,1]`.
- The first page stays refused: the head before it would be empty, and a
  one-page range therefore cannot be split.
- The two gates in `CutSegmentPanel` use the same condition as the model, so the
  Split tile and the row menu's entry are enabled exactly when a split would
  succeed.
- The split is still a plan edit: it goes through the viewer, which saves the
  plan and refreshes both views.

## Consequences

- `tests/page_edit_test` asserts the new result of splitting at the last page and
  keeps the refusal of the first page; the old "last page is a boundary" case is
  gone.
- `tests/main_window_viewer_test` gains a two-page comic whose single range is
  split from the panel.
- `rules.md` L7 and L12 and `design.md` describe the new condition instead of the
  old one.

## Rejected alternatives

- **Keep the strict test and add a special case for two-page ranges.** Two rules
  for one operation; the reader would have to know the length of the range to
  predict whether Split works.
- **Accept the first page too, writing the head as a one-page range.** That
  duplicates the first page into both halves. The writer copies pages once, in
  source order, so a duplicate would either be dropped or written twice; neither
  is the split the reader asked for.
- **Refuse the split of a two-page range and tell the reader to remove one of
  the pages.** Removing a page is a different decision: it drops a page from the
  copy, while a split keeps both and only starts a new range.

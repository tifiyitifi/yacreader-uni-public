# 0002 - The comparison is its own window

- Date: 2026-11-15
- Status: accepted

## Context

The reader already had a two-comic comparison for duplicate detection: two
independent panes, each free to open another comic, with the duplicate tools and
the merge action. A copy and its original are not two independent books. They
share page names, they are walked pair by pair, and one side may have no page
where the other does.

## Decision

The copy comparison is its own window, `PairCompareWindow`:

- left is the original, right is the copy, and neither side can be replaced by
  an arbitrary comic;
- `PairAlignment` pairs by archive entry name and produces a step for every page
  of both files, including the pages one side lacks;
- a missing side shows a placeholder with the count and the range, not an empty
  pane;
- every pair is compared byte for byte, because the writer copies bytes;
- the whole walk is counted on a worker, and the footer offers the first
  difference and the first missing page;
- the two page rails are one walk: scrolling either moves both to the same step.

## Consequences

- The window is not a second copy of the reader's comparison, but it repeats the
  page rail and the on-demand page reader; those two are the shared parts.
- The alignment is meaningless for two unrelated books. The window says so with
  a banner below 10% of matching pages instead of hiding the comparison.
- The window has no editing, no merge and no library: it only answers whether
  the copy holds what it should.

## Rejected alternatives

- Reuse the two-comic comparison: its panes are independent by design, and its
  merge action would be a second, unrelated destructive operation in a window
  opened to check a save.
- Compare page by index: a removed page shifts every later page and turns the
  whole comparison into "different".

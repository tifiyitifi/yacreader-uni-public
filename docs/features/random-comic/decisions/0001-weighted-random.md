# 0001 - Weighted random with reading state read at pick time

## Context

The random comic jump was uniform over the order the reader followed. A large
library with many comics already read therefore kept opening read comics,
which was the reported problem: the chance of a read comic is simply its share
of the list.

## Decision

- The pick has three reading-state tiers: unread (default weight 1.0), opened
  but not finished (0.25), and finished (0.02). A comic is finished when it is
  marked read or its stored page reached its last page. Every default weight
  is positive, so a finished comic remains reachable.
- The mode is selectable: Weighted (default) or Uniform, where Uniform keeps
  the old behaviour and ignores the weights. The three weights are editable in
  Options > General > Random comic.
- The preference lives in `YACReaderCommon.ini` (shared by the reader and the
  library) so the library process picks the unified order with the same mode
  and weights as the reader.
- Reading state is not added to the unified order. The window hands the rows
  and libraries to the server worker; the worker queries the state from each
  library database at pick time. Reading a page does not rebuild the order, so
  a state stored in the order would become stale.
- A failed state query still lets the library's rows take part as unread, and
  a zero or unusable total weight falls back to uniform.

## Rejected options

- **Bake the state into the order**: every page turn writes `read` /
  `currentPage`, which would force a full rebuild of the unified order for a
  non-sort-key change.
- **Only exclude read comics**: a library where nearly everything is read
  would then have nothing to pick, and the reader asked for read comics to
  stay reachable at a low weight.
- **A per-app preference**: the reader's Options writes it, the library
  process uses it; a reader-only file would make the unified pick still
  uniform.

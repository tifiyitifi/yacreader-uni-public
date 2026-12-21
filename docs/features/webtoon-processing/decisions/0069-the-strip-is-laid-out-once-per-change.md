# 0069 - The strip is laid out once per real change

Date: 2026-12-13
Status: accepted; it adds `W126`.

## Context

Saving a cut felt like it slowed the next page down. Saving emits
`webtoonStateChanged`, and the window answered it with
`updateWebtoonSourceMap()`. That call fed the strip the whole book again:
`setSourcePages` always invalidated the layout (a full `rebuildLayout` plus the
page-window walk over every page of the book), and `setBands` always did the
same even when the bands had not moved. The strip then repainted itself.

Nothing the strip draws had changed. The save, the marks step and the dirty
flag all describe the same pages and the same band; the strip only needs a new
pass when the book or the band really moves.

## Decision

- `setSourcePages` returns at once when the page count and every stored page
  size are the ones it already has.
- `setBands` returns at once when the bands are equal, unless the caller forces
  the follow (the reader asked for the jump).
- `WebtoonSourceMap::layoutBuilds()` counts the passes that really happened, so
  a test can tell a no-op from a rebuild without a clock.

## Alternatives rejected

- Filtering the signals in the window only: every other caller of the strip
  (the full view, the manual cut, the tests) would keep paying for the same
  redundant pass, and the strip is the one that knows what it already has.
- Dropping the refresh entirely on a save: a save can follow a change that did
  move a page, and the strip would then show the old table.

## Consequences

`W126` holds it and `theSamePagesAreNotLaidOutAgain` holds the row with the
layout counter. The paint is still triggered by the band and the book, as
before; only the redundant layout pass is gone.

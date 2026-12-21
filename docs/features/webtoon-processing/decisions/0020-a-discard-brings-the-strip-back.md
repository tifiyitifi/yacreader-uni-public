# 0020 - A discard brings the strip back to the restored slice

- Date: 2026-11-19
- Status: accepted

## Context

`WebtoonSourceMap::setBands` scrolls to the band only when its `(page, top)`
changes, so an edit that leaves the top of the slice alone does not pull the
strip away from the reader. That is right while reading or editing: a strip the
reader scrolled by hand has to stay where it was put.

A discarded session ends differently. The layer goes back to the snapshot, the
view is anchored on the row the session started on, and the strip is told about
the restored bands - which are usually the bands it was told about before the
edit. The pair `(page, top)` has not changed, so the strip does not scroll. A
reader who had scrolled the strip away during the session was left with the
middle on the restored slice and the strip somewhere else.

## Decision

Ending a manual cut asks the strip to follow the slice on screen, whether the
session was discarded or saved and left. `Viewer` emits
`webtoonStripFollowRequested` after the layer is restored and the view anchored;
the window refreshes the strip and calls `WebtoonSourceMap::followCurrentBand`,
which scrolls to the current band and repaints its box even when the band is the
one it already had.

The forced follow is a separate call, not a change to `setBands`: an update
driven by reading or by an edit must not drag the strip back while the reader is
looking elsewhere in the book.

## Consequences

- A discarded session leaves the middle and the strip on the same slice.
- Saving and leaving the editor does the same, so the two exits agree.
- Scrolling the strip by hand still survives ordinary page turns and edits.
- The follow is one scroll to the viewport middle, the same place
  `scrollToCurrentBand` already uses.

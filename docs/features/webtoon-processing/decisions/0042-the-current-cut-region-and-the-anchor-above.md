# 0042 - The current cut region, and the anchor above

Date: 2026-11-21
Status: accepted for the current cut region; its anchor half is superseded by
`0044-a-trim-keeps-the-piece-below.md`, which also makes a sliced-page edit move
the current region to the piece the anchor leaves in view.

## Context

The sliced page of a manual cut is one view of a draft. The whole page is
another. When the reader leaves the whole page, the sliced page has to open on
the piece the session is on, not on the top of the file page: the session
already carries that piece in `webtoonFrozenBands`. The field was written when
the session opened and when the reader used `Set as the current cut region`, but
the direct edit path had no rule for it, and a joined slice could re-anchor the
session on the other file page.

The anchor lookup also had one meaning for two jobs. A jump to a hidden row
(`Render::goToSourceRow`) should land on the band that holds the row, or on the
next band below a dropped range: that is what the reader will see next. An edit
should land on the band that holds the row, or on the nearest band **above** a
range that was just dropped: the reader was editing that piece, and the piece
below a dropped range is a different drawing.

## Decision

- `webtoonFrozenBands` is the current cut region of the session.
  - It starts as the slice the manual cut opened on.
  - `Set as the current cut region` replaces it.
  - A whole-page edge edit replaces it by direction: a top edge keeps the lower
    piece, a bottom edge keeps the upper piece. The direction comes from
    `Viewer::moveWebtoonLine`, which already anchors a bottom trim on `newRow - 1`
    and a top trim on `newRow`.
  - An edit on the sliced page does not replace it; the sliced page is already
    showing it.
- Leaving the whole page uses `webtoonCutWholeBands()`, which prefers
  `webtoonFrozenBands`, re-freezes on that slice, and lands there.
- `Webtoon::sliceForAnchor` is the edit anchor: the band containing the row,
  otherwise the last band whose bottom is at or above the row, otherwise the
  first band of the page, otherwise `-1`.
- `Webtoon::sliceForRow` keeps its jump meaning: the first band whose bottom is
  below the row, otherwise the last band of the page. `goToSourceRow`, the peek
  of a hidden band and `Set as the current cut region` still use it.
- `Render::editWebtoonUserMarks` takes an `anchorPage`. The Viewer passes the
  page of the current cut; the internal callers keep the edited page.

## Alternatives rejected

- Change `sliceForRow` to fall back upwards: it would also change where a jump
  to a hidden row lands, which is a different question.
- Force the sliced page onto the last edited region instead of the current one:
  the reader can name any region, and the named one is the one the session is on.
- Store the current region as a slice index: a re-cut renumbers slices; the rows
  are what survive.

## Consequences

- A top trim keeps the lower piece and a bottom trim keeps the upper piece, on
  the whole page and after coming back to the sliced page.
- An edit that removes its own anchor rows lands on the nearest piece above,
  never on the page's first cut.
- `theSlicedPageLandsOnTheCurrentRegion`, `theTopEdgeKeepsTheLowerPiece`,
  `theBottomEdgeKeepsTheUpperPiece` and
  `sliceForAnchorKeepsThePieceTheReaderWasOn` hold the rule.

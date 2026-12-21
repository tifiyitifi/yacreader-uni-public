# 0071 - A mark shows the drawing it marks

Date: 2026-12-14
Status: accepted; it rewrites `W14` and adds to `W65`.

## Context

The strip is where the reader checks what the automatic cut hid: a band the
machine compressed, a region the reader dropped. Both were painted as a
transparent wash over the page and a minus badge at its centre. On a white page
the wash read as "this band is hidden"; over a dark drawing it flattened the
picture into a plain block, and the reader could no longer tell whether the
band held artwork or nothing. A report put it plainly: the marked region shows
only the icon, and the content underneath is what has to be seen.

The wash was never what carried the meaning: the badge's shape says "hidden"
and its colour says who hid it (grey the machine, red the reader).

## Decision

- The strip paints no wash at all for a compressed band or a dropped range: the
  page is drawn as it is, and the minus badge is the whole mark.
- The manual cut's whole page keeps a very light wash (alpha 20) and adds a
  dashed outline in the mark's colour, because it is an editor: the reader has
  to see the edge of a range to drag it. The badge may cover a small part of the
  content there, and does so in the strip too.
- The colours do not change: grey for the machine's compressed band, red for
  the reader's drop.

## Alternatives rejected

- Keeping the wash and lowering its alpha: at any alpha it still changes the
  hue of the drawing, and a dark region still reads as a block.
- An outline only in the strip: the strip has no editing gesture on a marked
  range (the browse menu acts on the row under the pointer), so the badge is
  enough and the drawing is the point.
- Drawing the mark *under* the page: an opaque page hides it completely.

## Consequences

`W14` now says the drawing stays readable and `aDiscardedRangeKeepsItsPicture`
holds it; `W65` gains `theMachineBandKeepsItsPicture`. The two old tests that
asserted the wash (`aDiscardedRangeIsPaintedDimmed`, `aDroppedRegionIsPaintedDimmed`)
were rewritten to hold the opposite. Decision `0008`, which described the
strip's tint, is superseded on this point.

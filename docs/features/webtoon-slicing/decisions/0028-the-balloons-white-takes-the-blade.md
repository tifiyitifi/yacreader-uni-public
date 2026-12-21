# 0028 - The balloon's white takes the blade, its outline does not

- Status: accepted
- Applies to: `Webtoon::sliceRunSegment` (`webtoon_slicer.cpp`), `B15`

## Context

`boundaryEvidence` asks the row ink first (I2′). A row inside a balloon always
crosses its outline on both sides, and the row ink counts those strokes exactly
like a line drawn across the fill - the measurement's own comment says so. No
row of a balloon's white could therefore ever be a page edge, and after `0027`
the dialogue separator had nothing left to use inside a balloon: it either cut
on the frame's leaked edge (now refused) or did not cut at all.

`inkBins` has been measured since content 22 for exactly this question: it keeps
the sixteenth of the width each strong step falls in, so the outline is two
narrow groups and a stroke across the white is one wide group or several. The
slicer did not read it.

## Decision

A row whose layer is a balloon's ring or fill may take the blade even when the
row ink is not clear, when every analysis row within `inkPad` carries exactly two
groups of set sixteenths and no group is wider than two sixteenths. That is the
balloon's own outline and nothing else. A row with any other pattern keeps the
whole-row rule: a stroke across the white, a line of type, a drawing under the
fill, or a burst balloon refuses the edge.

`inkPad` rows of margin are required on both sides of the mask, so the row next
to the outline is not enough: the mask has to hold over the whole blade.

## Consequences

- `kSlicingVersion` 35 -> 36: every book is re-cut. `kAnalysisVersion` does not
  move: `inkBins` is already in every content-22 measurement.
- The fixtures `theBalloonWhiteTakesTheBladeBetweenItsOutline` (fails without
  the rule) and `aWideStrokeAcrossTheBalloonWhiteIsNotAPageEdge` (guards the
  group test: with it weakened the page is cut).
- Only rows the layer already calls a balloon's ring or fill are widened. A row
  of a drawing keeps its layer, so a frame that grew over the picture stays
  refused even when its bins look narrow.
- A balloon narrower than about four sixteenths has no slice wholly inside it
  and reads as two groups only if its sides are distinct; when they merge into
  one group the row stays refused, which is the safe side.
- On a real book the blade now lands in the middle of the white between the
  outline and the words, instead of on the drawing above the balloon.

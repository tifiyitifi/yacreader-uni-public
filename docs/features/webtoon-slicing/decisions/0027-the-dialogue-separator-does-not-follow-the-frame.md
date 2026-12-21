# 0027 - The dialogue separator does not follow the frame

- Status: accepted
- Applies to: `Webtoon::sliceRunSegment` (`webtoon_slicer.cpp`), `G17`

## Context

The dialogue separator ends a very tall block at a balloon that touches the
drawings above and below it. It finds the balloon as a flat run of bands, and
then matches that run to a detected frame: from the frame's edge it places the
blade `protectedMargin` outside it, or on the edge itself when the margin is a
drawing.

A frame is the bounding box of a white region, not the balloon. It grows over
the drawing whenever the white around the words is wide - 64-77 % of frames are
taller than their balloon, and `decisions/0001` already says a frame is a
clustering hint that supplies no edge. The separator was the one path that took
a frame edge as a cut.

On two real pages of one book the frame reached about fifty rows into the
drawing above (the balloon's own top was the drawing's edge), and the blade was
placed on the frame's top. The row was dense artwork. The reader joined the
machine cut by hand and moved it into the balloon's white; the same shape came
back on a second page, below the balloon.

## Decision

The separator reads no frame row:

- the margin candidate is `regionTop - protectedMargin` or
  `regionBottom + protectedMargin`, the flat run's own edges;
- the white inside the run is searched between the run's edge and the words,
  and the blade goes to the middle of the longest legal run nearest the words;
- the run's own edge is the last candidate;
- a candidate is used only when it passes `isLegalCutRow` (edge evidence:
  no ink, and a blank, the paper, or the balloon's own one tone) and is clear
  of the words.

When none of the three is legal the separator is dropped: the page stays long
and the aspect rule, which has the evidence, decides. It never reaches back to
a frame edge to fill the height.

## Consequences

- `kSlicingVersion` 34 -> 35: every book is re-cut.
- The fixture `aFrameGrownOverTheDrawingIsNotAPageEdge` fails without the
  change: the blade lands on the frame's top, inside the drawing.
- A balloon whose white carries its own outline is still not cut through by
  this rule alone - the row ink counts the outline. `0028` is the change that
  makes the inside of the white legal; this one only removes the frame as a
  shortcut into the picture.
- The frame stays a clustering hint for the rest of the slicer (ownership, the
  padding a balloon keeps, `isDialogueFrame`). The last-resort repairs that move
  a cut out of a balloon still ask `isEdgeRow` first, and keep the frame edge
  only as a place that leaves the balloon whole on one page (I1); they are not
  part of this defect.

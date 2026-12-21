# 0001 — A text frame is not geometry

Status: accepted (2026-11-14)

## Context

Every cut and every compression guard asked the text regions for their
`frameTop`/`frameBottom`. Two problems showed up together:

- a frame is a guess: measured on real pages, 64–77 % of them are taller than
  their balloon, and one frame can enclose three balloons;
- a frame covers what it cannot see: a tall frame over a blank made the blank
  uncuttable and uncompressible, and a frame wrapped around a whole drawing
  made the drawing look like type.

The result was a rule set that was correct about text and wrong about
everything the text detector guessed.

## Decision

A frame is a **clustering hint only**. It says which text blocks belong to the
same balloon; it never supplies an edge. Page edges come from measured blanks,
or from `text ± textPadding`. Compression guards use the same.

The one place a text edge may be used as a cut is the padding edge of an
*unframed* balloon, when the page has no other legal row (T5, I1's exception).

## Consequences

- A blank under a tall frame is cuttable and compressible again; the black-band
  reports stop being "frame guards" in disguise.
- Balloon ownership becomes undecidable from the frame alone. It needs a tail
  direction, which the measurement does not provide yet (`design.md` §9).
- The `separatorRows` path that later exempted itself from the frame guard was
  contradicting this decision; it belongs to the slice that deletes the
  temporary candidates.

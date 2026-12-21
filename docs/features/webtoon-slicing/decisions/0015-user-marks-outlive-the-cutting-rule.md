# 0015 - The reader's marks outlive the cutting rule

- Date: 2026-11-18
- Status: accepted

## Context

A hand-made cut lived in `forcedSplits`, a list of (page, row) marks tied to
`kSlicingVersion`: a change of the rule that makes the cut rows changed what a
row means, so the blob of another version was dropped, silently (D8, G11). The
new reader layer adds lines and dropped ranges that the automatic table must
not absorb: they are the reader's own decision about a drawing, and the drawing
does not move when a rule changes. Keeping them in the same versioned blob
would discard them for a reason that no longer applies.

## Decision

- The reader's lines and dropped ranges live in `userMarks`
  (`webtoon_user_layer.h`) with their own `kUserCutVersion`. The rows are the
  stored pixels of a file page, the same coordinates as a slice.
- `Render::cutWebtoonRun` applies the layer to the page the slicer produced, so
  the automatic table, its determinism (I7) and the offline gate never see it.
  An empty layer returns the automatic pages unchanged.
- The layer is stored in `webtoon_state.user_cuts` (schema 10.10.4), as a
  top-level `userMarks` member of the sidecar (an older build writes unknown
  top-level members back), and in the per-user cache (format 17).
- A `forcedSplits` mark of an older build is migrated into the layer once when
  the state is adopted; the old field is written empty. Only a change of
  `kUserCutVersion` drops the layer.
- "Measure this comic again" keeps the layer: the rows name the drawing, and
  the drawing did not move. Opening another book still clears it.

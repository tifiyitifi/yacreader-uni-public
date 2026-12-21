# 0068 - A history step rebuilds only what it changed

Date: 2026-12-13
Status: accepted; it adds `W125`.

## Context

Joining a page and pressing `Ctrl+Z` froze the reader on a long book. The undo
went through `Render::restoreWebtoonLayer`, which compared the marks, the hand
joins, the seams and the rotations of the snapshot with the live layer and then
took one of two paths:

- any difference in the joins, the seams or the rotations marked *every* run
  dirty and cut the whole book again on the GUI thread (2.7 s on a 463 page book
  by the code's own note, more on a larger one);
- an equal set still looped over every run and rebuilt it from the automatic
  table.

Both are more than the step needs. A line, a range or a kept band is applied by
`appendWebtoonAutomaticSlice` on top of the automatic table, and a hand join is
applied there too. A rotation is only read when the slice is drawn
(`sliceTransform`). None of them changes the machine's cut or the run
structure; only a seam override does.

The join itself was already cheap for the same reason: `applyManualWebtoonJoinEdit`
rebuilds the one run, and a seam join goes through `rebuildWebtoonSlices`, which
lets the seam rule decide what is cut again.

## Decision

- `restoreWebtoonLayer` reads the old layer before replacing it and diffs it with
  the new one.
- When only marks, hand joins or rotations changed, the runs named by the pages
  of either layer (and by the join marks) are rebuilt from the automatic table,
  and the numbering follows. A rotation-only step rebuilds no run at all.
- A seam change takes the seam path: the run structure is rebuilt and no
  `webtoonAllRunsDirty` is set.

## Alternatives rejected

- Keeping the full re-cut: correct, but it is exactly the freeze the reader
  reported, and the step already has its table.
- Storing the run tables in the history snapshot: the table of a measured book
  is megabytes per step, to save work that the diff avoids.
- A timeout or a background thread for the re-cut: the table under the reader
  would change while they look at it (W117).

## Consequences

`W125` holds the scope and `anUndoneJoinDoesNotCutTheBookAgain` holds it with the
two diagnostics: the number of cut passes and the rows they walked. A seam undo
still follows the conservative seam rule, which may cut the affected run from
its top; that is the seam rule's cost, not the layer's, and it is unchanged.

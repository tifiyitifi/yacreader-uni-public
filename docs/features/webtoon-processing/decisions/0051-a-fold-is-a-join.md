# 0051 - A fold is a join

Date: 2026-11-24
Status: accepted.

## Context

A reader stopped on a page of a real book whose two bands both came from one file
page: the drawing and the "to be continued" credit, with the blank between them
compressed away. The page was one virtual page, and the Join group offered no way
back. 0050 had called this page "not a join" because no seam and no hand mark held
it, and had sent the reader to the manual cut.

The reader disagreed, and the book shows why. The page rule did join the two
drawings: it dropped the measured blank between them and kept both bands on one
page. That blank is the machine's own boundary. Taking the fold apart does not ask
the machine to guess a split: it restores a boundary the measurement already
found. The same reader reported a second defect that made the first one worse: a
join above a page could pull in a band from the page above it, because the run was
cut again from a frozen row inside that page.

## Decision

- A folded page is a machine join and offers `Dismantle the join`, the same words
  the seam join uses. One click takes every gap of the page apart: each gap between
  two drawings of the same file page becomes a page boundary, so a page of three
  drawings becomes three pages. This is not `splitCurrentPage()` coming back: the
  action names a measured gap and never chooses a new row.
- Every drawing beside the dismantled fold offers `Restore the automatic join`.
  The machine's folded slice is only marked, never cut again, so the restore puts
  the fold back without measuring anything. The new mark is a `UserUnfold`
  (`page`, `row` = the first row of the dropped blank); it is stored in the user
  layer, its own version, and in the sidecar as `userMarks.unfolds`.
- A join or a fold edit is applied to the automatic table the machine already
  produced (`Render::applyManualWebtoonJoinEdit` → `rebuildWebtoonRunFromAutomatic`).
  The run is not cut again; the pages the reader already saw stay in their
  tables. Re-cutting the run from the frozen row was the defect that produced a
  three-band page whose first band came from the page above the join.
- The machine's data stays whole: the automatic slices, their `folded` flag, the
  seam answers and the measurement are not rewritten by a dismantle or a restore.
  The reader's data stays whole and semantic: a fold the reader disagreed with is
  `unfolds`, not a plain `UserCut`, so a later corpus can tell a machine fold the
  reader rejected from a line the reader drew.

## Alternatives rejected

- Keep 0050's answer (a manual line in the manual cut): it asks the reader to draw
  a line on a boundary the machine had already measured, and leaves no way to put
  the fold back.
- Store the dismantle as a plain `UserCut` at the gap: the layer would work, but
  the real data would not say whether the row was a machine fold the reader
  rejected or a line the reader drew. That distinction is what the next automatic
  pass needs.
- Store the dismantle in `forcedSplits`: it is a slicer input, so a restore would
  have to cut the run again and the automatic table would move.
- Re-cut the run from the frozen row on a join: that is the defect that produced a
  three-band page whose first band came from the page above the join.

## Consequences

- W105 is revised, W107 (the fold) and W108 (the join's exact bands) are added.
- `aFoldedPageOffersAWayBack`, `anUnfoldSplitsAFoldedSlice`,
  `anUnfoldTakesEveryGapOfAFoldedSlice` and `aJoinDoesNotDragThePageAbove` hold the
  rule. 0050's `aFoldedPageOffersNoWayBack` no longer exists.
- The user layer is version 3 only when it holds an unfold; a layer without one is
  still written as version 2, so a build that knows only the earlier marks can
  read it. `DB_VERSION` does not move: this is the layer's own blob, not a
  database schema.

## Update (2026-11-25)

The words about a button label above are superseded by decisions/0053-one-boundary-one-answer.md: taking a join apart is always `Cancel the join` and putting it back is an ordinary join click. The mark and the mechanism (UserUnfold, the automatic table, no re-cut) stay as they are.

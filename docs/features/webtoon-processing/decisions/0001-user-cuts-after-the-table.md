# 0001 - The reader's cuts are applied after the automatic table

- Date: 2026-11-18
- Status: accepted

## Context

The slicing rules turn the measurement into pages and the offline gate compares
that table byte for byte. A line drawn by the reader, or a range they drop, is
not a rule: it is a decision about a drawing. Passing it into `sliceRun` would
let the balloon repair move it, let a fold absorb it, and make the gate count it
as a rule error. It would also break the requirement that the automatic data is
always kept for a later comparison.

## Decision

`Render::cutWebtoonRun` applies `UserMarks` to each page the slicer produces, and
nothing else reads them. An empty layer returns the page unchanged, so a book
without marks keeps the table it had. The manual joins are sought on the pieces
that result, not on the automatic page.

## Consequences

- The gate and every stored automatic table stay untouched by this mode.
- A line is expressed in the rows of a file page, so it survives a rebuild and
  can be drawn from either view.
- The layer needs its own version and storage; see
  [`../../webtoon-slicing/decisions/0015-user-marks-outlive-the-cutting-rule.md`](../../webtoon-slicing/decisions/0015-user-marks-outlive-the-cutting-rule.md).

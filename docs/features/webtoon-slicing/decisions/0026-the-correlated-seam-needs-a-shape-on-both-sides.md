# 0026 - The correlated seam needs a shape on both sides

- Status: accepted
- Applies to: `Webtoon::seamState` (`webtoon_detector.cpp`), `C11`

## Context

`C11` joins a seam when `difference <= 35` and the gradient correlation is
`>= 0.5`. On the 1825-page book it matches 12 seams: the 11 the reader joined by
hand and one they left alone. The false one has a band on one side that is
almost flat (std 13.9 against 92.1); a correlation between a flat band and a
textured one is decided by noise, and its normalized column-profile
correlation is -0.16 while the 11 real joins are all >= 0.35.

The column profile is already measured for the loose path (median difference
and matching slices), but its *correlation* is not: the median can be 0 on a
pair whose shape is inverted (the false seam matches 11 of 16 slices).

## Decision

A seam also continues on the correlated path only when the Pearson
correlation of the 16-slice column profiles is `>= 0`
(`kSeamProfileCorrelation`): after removing each side's mean, the shapes must
still point the same way. On the corpus this keeps all 11 joins and drops the
one false join.

## Consequences

- `kAnalysisVersion` 23 -> 24: every book is re-measured (as for 0025).
- The fixture `aFlatSideIsNotAProfileMatch` fails without the guard: the
  brightness and the row gradients agree, but one side has almost no shape, so
  its profile is inverted.
- The guard is fitted against one counter-example. It is kept because it costs
  nothing on the corpus and its meaning is independent of the example (a
  correlation needs two shapes), but a bigger corpus may show a valid join
  with a flat side.

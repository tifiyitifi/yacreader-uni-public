# 0025 - The seam reads the shape when the brightness is off

- Status: accepted
- Applies to: `Webtoon::seamState` (`webtoon_detector.cpp`), `C11`

## Context

The reader joined 51 seams by hand in the 1825-page book (and split 5 the
machine had joined). The seam compares the last rows of one page with the first
rows of the next, and the strict threshold is a mean grey difference of 30. A
drawing that continues across a file boundary usually passes it, but the two
files may come from different exports, and a brightness shift of the export
pushes the mean difference just over the threshold while the shape of the rows
still lines up.

Measured on the real pages (thumbnail at 192 wide, as the reader measures them,
`webtoon_detector.cpp` at `f5cb8d5d`):

- of the 101 Break seams, 36 were joined by the reader; the correlation of the
  two bands is the one field that separates them (joined median 0.61, untouched
  0.5, but the low-difference end is joined almost only);
- `difference <= 35 and correlation >= 0.5` catches 11 of the 51 joins and
  matches 1 of the 56 Break seams the reader left alone;
- 12-row bands and mean-removed pixel or column-profile correlations did not
  separate them better, so the rule stays with the fields the seam already
  computes.

The reader's corrections are not ground truth: a seam left alone may just not
have been looked at. The rule is kept narrow for that reason, and because a
wrong join (two drawings stitched) reads worse than a wrong break (one drawing
split) - the reader said so when the round started.

## Decision

After the strict check, a seam also continues when

- `difference <= 35` (`kCorrelatedSeamDifference`), and
- `correlation >= 0.5` (`kCorrelatedSeamCorrelation`).

The existing loose path is unchanged and still requires the column profile;
this one is narrower on the difference and the correlation and does not read the
column profile, which did not separate the joins.

## Consequences

- `kAnalysisVersion` 22 -> 23: every book is re-measured. The stored seam
  answers change, so the page grouping of a book changes; manual cuts, joins,
  discards and seam overrides are the reader's layer and stay.
- The fixtures `aBrightnessShiftAcrossASeamStillContinues` (fails without the
  rule) and `aScrambledSeamStaysApart` (guards the correlation half: a pair
  whose brightness matches but whose shape is scrambled stays apart).
- Most of the reader's joins stay manual: this removes 11 of 51, not the practice
  of joining.

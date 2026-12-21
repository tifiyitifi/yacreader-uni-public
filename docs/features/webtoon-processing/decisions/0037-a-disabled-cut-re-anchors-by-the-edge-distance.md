# 0037 - A disabled cut re-anchors by the edge distance

Date: 2026-11-21
Status: accepted

## Context

W42 and `0010` join the two pages above and below a cut the reader turned off.
The mark names the first band of the page below the cut, and it was matched by
exact row. W75 keeps the reader's rows across a cutting-rule change, but a
disabled cut is not a row the reader placed: it names a row the machine chose.
A rule change, a settings change or a re-measure can put that boundary a few
pixels away, and the mark then matches nothing: the cut comes back while the
mark stays in the file, inert. Manual joins have always matched within
`kQuietBandRows`, and so does the hit test that finds a line under the pointer.

## Decision

- A disabled cut matches its boundary when the file page is the same and the
  machine's row is within `kQuietBandRows` (16) of the stored row. Both merge
  sites use one helper, `isDisabledBoundary`.
- The stored row is not rewritten. It is the row the reader chose, it stays the
  record of that choice, and rewriting it on open would rewrite the file every
  time the rule moved a row (I22).
- `kUserCutVersion` does not move: the mark means the same thing. Only its
  application is tolerant.

## Alternatives rejected

- Store a range instead of a row: a format change for a tolerance the code can
  apply, and it would suppress a boundary the reader never saw.
- Re-anchor and write the new row on open: opening must not rewrite (I22), and it
  would move the corpus record away from what the reader pointed at.
- Widen the tolerance to a page band: a boundary 200 rows away is a different
  cut, and suppressing it would hide a real one.

## Consequences

- A re-cut within 16 rows keeps the merge. A boundary further away is a
  different cut and comes back; the reader sees it and can turn it off again.
- The rule is about a row the machine made, so it is held by the layer tests, not
  by the slicer's register.

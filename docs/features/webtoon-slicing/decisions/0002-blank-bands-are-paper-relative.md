# 0002 — A blank is measured against the page's own paper, not against white

Status: accepted (2026-11-14)

## Context

"Blank" was decided from `paperShare`, the share of a band that matched a light
tone. On a book printed on black paper that share is 0 on every band, so no
blank was ever blank: 1368 bands of 200+ rows in one book were shown at full
height, twice, because two different layers each trusted the same statistic.

At the same time the geometry layer restored compressed rows (`appendRaw`) with
the comment "they are white" — true for one book, the opposite of the other.

## Decision

The reference tone is the **page's own paper**, measured per page, not "light".
A band is blank when it agrees with that tone within `bandDrift`, and
`neutral`/`fill`/`dominant` decide whether the tone is the paper or a flat
colour inside the drawing.

Compression is a property of a *blank*, and a blank on black paper is a blank.

## Consequences

- Both extremes are first class: black paper with huge black gaps, white paper
  with huge white gaps.
- Anything tuned on one book has to be re-checked on the other; `testing.md`
  names the pair.
- A rule that asks "is this close to white" is now a bug, not a heuristic.
- Removing the restore path is what makes this hold: rows taken out of the
  middle of a blank can no longer reappear as a wall.

# 0006 — Type split by a file boundary belongs to the seam, not to the page

Status: accepted (2026-11-15)

## Context

A webtoon is often delivered as one image per slice of the strip, so a line of
type can be delivered in two halves: the bottom of one file and the top of the
next. The seam was treated as "two drawings unless they obviously continue", and
type is exactly the case where the structure signature says `Different`, so the
page edge landed between two halves of the same title.

The reader saw a headline cut into two pages. Nothing in the cut rules was
wrong: the seam decision was.

## Decision

A seam joins when there is type within 16 rows of the bottom of the upper file
**and** type within 16 rows of the top of the lower one. The joined strip is
then cut by the ordinary rules, which will not put an edge through the type.

A manual break still wins over this: the reader asked for it.

## Consequences

- Joining is now automatic where it used to need a manual join, which is why the
  frozen-row problem at a merging run head had to be fixed in the same round
  (see `rules.md` H27).
- The 16-row window is a measurement constant, not a rule: it matches the band
  size the rest of the pipeline already uses.
- A page that is *not* text but has a decorative border near the seam can now
  join when it should not; that needs a tail-direction field, not a wider rule.

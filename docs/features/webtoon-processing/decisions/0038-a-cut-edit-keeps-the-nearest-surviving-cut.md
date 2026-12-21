# 0038 - A cut edit keeps the nearest surviving cut

Date: 2026-11-21
Status: accepted

## Context

A view anchor names a row, not a slice: the rows survive a re-cut and a slice
index does not. `Viewer::toggleWebtoonRegion` and `toggleWebtoonKeep` take the
current slice's first band top as the anchor, and `Render::anchorWebtoonToRow`
turns that row back into a slice through `webtoonSliceForRow`.

That lookup had a fallback that contradicted its comment. For a row below every
band of the page (the reader marked the bottom piece of the page compressed, so
the anchor row itself is gone) it kept the *first* slice that shows the page.
The view therefore jumped to the page's upper drawing, two cuts away from the
one the reader was editing. The comment already said "the last slice that shows
the page"; only the condition was wrong.

## Decision

- The anchor rule is a pure function, `Webtoon::sliceForRow`: the first band
  whose bottom is below the row (the band that holds it, or the band below a
  dropped range), and, when every band of the page ends above the row, the last
  band that shows the page. `Render::webtoonSliceForRow` only looks up the run
  and keeps the old `0` for a page with no band.
- The stored mark, the table and every version stay as they are. This is a view
  anchor, not a cutting rule.
- The fallback is the last band, not the nearest by distance: the rule is only
  reached when nothing of the page is below the anchor, and the last surviving
  band is the one above it. For a gap in the middle the lookup still lands on the
  band below, which is what the reader sees next.

## Alternatives rejected

- Anchor on the row under the pointer: every edit would move the session away
  from the slice it is editing, which is what the anchor exists to prevent.
- Store a slice index: a re-cut, a measurement or a settings change renumbers
  it; the rows are what survive.
- Keep the first band as the fallback: that is the reported jump (W82).

## Consequences

- A discard that reaches the bottom of a page leaves the reader on the piece
  above it, not on the page's first cut. The same lookup serves "show this
  compressed band" and the strip's "set as the current cut region", so a row in
  a compressed band at the bottom also lands on the nearest cut.
- `sliceForRowKeepsTheNearestCut` holds the rule without a window or a sweep.

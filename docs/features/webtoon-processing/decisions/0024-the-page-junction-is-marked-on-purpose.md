# 0024 - The page junction is marked on purpose

- Date: 2026-11-19
- Status: accepted

## Context

A slice that joins two file pages is one frozen image shown band by band, one
overlay per band. Each overlay painted a thin frame around its own page rectangle
while the manual cut was open. At the junction the upper band's bottom edge and
the lower band's top edge landed on adjacent rows, so the reader saw a pale blue
line across the page that looked like a cut but was not one. The line was
measured on a real book: two rows of `#5B9BD5` at alpha 110 over white, stopping
at the page edges with no overhang, while the reader's own lines sat elsewhere on
the page. Nothing in the layer could explain it, because it was the editor's
frame and not a mark.

The strip had the opposite problem. It laid every page edge to edge and wrote a
file-page number only for a page whose image had not decoded yet, so the reader
had no way to tell which page a band of the strip came from, other than by
guessing from the drawing.

## Decision

The junction is a mark of its own, and the frame belongs to the page, not to the
band.

- Each overlay can leave frame edges out. `Viewer` gives the first band the top
  edge, the last band the bottom edge, and both middle edges to nobody, so one
  joined page gets one frame instead of two frames meeting.
- The junction between two file pages is drawn once, by the upper band: a long
  dash just inside its bottom edge, in the theme's foreground colour with a thin
  casing in the opposite colour so it reads on white paper and on a dark
  drawing. A small `above│below` label names the two file pages. It is drawn only
  while the manual cut is open, and only for bands that come from different
  files; a cut inside one page has no junction.
- The strip has a page-number slot on its right, between the page and the drag
  handle. Each file page writes its number there, a separator is drawn per page,
  and the page on screen is brighter. The slot is outside the page rectangle, so
  it takes no line, no band and no click, and the fit width counts it.

The first press after the window comes back is also treated as a focus press:
the click that brings the reader window forward must not leave a line where the
pointer happened to be. The guard is explicit state on the viewer, armed when the
window loses the activation and consumed by the first press on an editing
surface. It is not inferred from `isActiveWindow()`, which cannot be relied on by
the offscreen tests and is not what the reader means anyway.

## Consequences

- A joined page shows one frame and one deliberate junction; the pale double line
  is gone.
- The junction can be read at a glance, including which file page is above and
  which is below, without opening the original page.
- The strip says which file page a band belongs to, and a click near the numbers
  cannot be mistaken for a line.
- The first click after switching back to the reader draws nothing. That is
  deliberate: a line made by the click that only brought the window forward is
  noise in the reader's layer and in the data collected from it.

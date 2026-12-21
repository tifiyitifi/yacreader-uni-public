# 0022 - A joined slice is cut band by band

- Date: 2026-11-19
- Status: accepted

## Context

A page of a long strip can be made of two bands: the bottom of one file page
above the top of the next one, when the cut continued across the seam or the
reader joined the pages by hand. The middle kept such a slice read-only and the
panel told the reader to move its lines on the Original page.

That was a shape inherited from the layer: a line is stored as a row of one file
page, and a click on the joined image could not say which of the two pages it
meant. But a strip made of two files is not rare - it is what a chapter seam and
a blank-band cut produce - so the most common page of such a book could not be
cut in the middle at all. The panel's notice was the only feedback, and to a
reader clicking the page it looked like the editor had stopped working.

## Decision

A page that joins two files is cut band by band in the middle.

- The frozen page is one image, and each band of it gets its own overlay, laid
  out over the part of the image the band was made from. The overlay keeps its
  own file page, its own row window and its own marks, so a click, a drag, a
  right click and Delete name the page of the band under the pointer. A line can
  never be written between two files.
- A click on either band of a joined page is ordinary: it adds a line to that
  band's page and selects it. Selecting, moving, the right click menu and the
  compressed bands work as they do on a single-band page.
- The Original page keeps its place: it is still the view that shows both file
  pages whole, and the only surface for a turned slice.

## Consequences

- The line editor has one overlay per band, not one per page. Everything above
  the band (selection, the frozen image, the pointer ownership) is shared, so the
  two overlays cannot disagree about which gesture is in progress.
- The panel's "this page shows two files" notice is gone: there is nothing to
  explain to a reader whose click now cuts the page.
- A turned or mirrored slice is still read-only in the middle. Its rows do not map
  to the screen along the vertical axis, and the notice says so.
- The band a line lands on is the band the pointer is over, not the page the
  virtual page starts on. Adding a line to the lower band of a page whose upper
  band is being read is allowed and stored on the lower file page.

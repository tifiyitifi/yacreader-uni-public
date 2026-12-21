# 0001 - The frame names the pair on screen

Date: 2026-12-04

The comparison already says which pane has the keyboard with a bulb and which page each pane
shows with its title. The reader still had to look at two file names to know whether the two
pages belong to one book. The frame answers that question at the page instead of in the header.

## The decision

- A same-comic comparison draws one red rectangle around the union of the two visible pages.
  Two separate frames would read as two books, which is exactly what the reader is being told
  is not the case. The frame is allowed to cross the divider because that line is what the two
  copies share.
- A different-comic comparison draws one blue rectangle around the visible page of the pane
  that has the keyboard. The bulb already names that pane; the frame repeats it on the artwork,
  where the eye is, and it moves with the bulb when the control changes.
- The title of a same-comic comparison names the file between two same-comic marks with a left
  and right arrow, so the frame and the title describe the same fact in the two places the
  reader looks.

## Why not one colour for both cases

A red frame for the same file and a blue frame for the active page are different statements,
not different decorations. Red is not used for the active page, so a red frame always means
"both panes are the same book"; blue is not used around the pair, so a blue frame always means
"this is the page the keys are on".

## What it is measured against

The frame follows `Viewer::visiblePageRect()`, the page on screen, not the pane and not the
splitter. That is why a zoom, a scroll or a fit-mode change moves the line with the paper, and
why a page scrolled partly out of view is framed where it can be seen. The line is paint only:
the overlay is transparent to the mouse and never takes the keys from the page.

## Rejected

- Drawing the frame inside each pane. A pane is clipped by its own widget, so the same-comic
  frame could not cross the divider and the two halves would leave a gap at the handle.
- Framing the pane instead of the page. The pane includes the letterboxing around a fitted
  page, which would make the frame say nothing about the artwork.

# 0046 - The selected line is not just a thicker line

Date: 2026-11-22
Status: accepted

## Context

The selected line was drawn as the same accent line with a 7-pixel halo of the
same colour at alpha 80. On a light drawing, or on one busy enough that the
accent does not stand out, the result reads as "the line is a little thicker",
not as "this line is selected". The hit distance is four screen pixels, the
pointer is a cross everywhere on the page, and the only other confirmation is the
panel's `Selected line: row N` label, which is away from the pointer. A reader who
misses the click cannot tell whether Delete will remove the line they meant.

The page seam already solved the same problem: a casing in the opposite colour
under a thin core reads on white paper and on dark ink.

## Decision

- The selected line gets a casing sampled from the frozen page under it: a
  6-7 pixel band in white or black, whichever contrasts with the local drawing,
  under the 2-pixel accent core.
- A handle is drawn at each end of the selected line, in the overhang outside the
  page: a small accent marker with a contrasting ring, at the same row. The
  selection is visible even when the line crosses a busy area.
- The pointer becomes `Qt::SizeVerCursor` when it is within the line hit distance,
  and stays a cross elsewhere, so the page says what can be dragged before the
  click.
- The panel's selected-line row keeps its label and buttons; no new key and no new
  selection mode.
- The other lines keep their own colours and widths; the casing distinguishes the
  selection without dimming the drawing.

## Alternatives rejected

- An animated dashed outline ("marching ants"): it pulls the eye away from the
  drawing and does not fit the static page-editor badges.
- A row chip with the number on the page: more noise than a handle at each end,
  and the panel already names the row.
- Dimming the other lines: the reader needs the other cuts to see where the
  selected one sits.
- A panel-only emphasis: the reader is looking at the page, not at the panel.
- A larger hit distance: it would make a click near a line move it instead of
  adding a line where the reader pointed.

## Consequences

- The selection survives a white page, a dark drawing and a photograph, and it
  reads at a glance whether a line is selected.
- `theSelectedLineIsMarkedInTheMargins` holds the pixels in the margins and the
  casing; the shape is also an eye check (`M`), named by W91.

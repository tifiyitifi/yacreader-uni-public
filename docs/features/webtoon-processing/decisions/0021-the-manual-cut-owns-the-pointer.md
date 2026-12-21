# 0021 - The manual cut owns the pointer

- Date: 2026-11-19
- Status: accepted

## Context

The manual cut had two pointer rules that read as a broken editor:

- A click inside a region switched it between kept and dropped, and only a drag
  added a line. A webtoon page is mostly regions and blank bands, so the reader
  clicked the drawing, saw a region dim (or nothing) and concluded that the
  middle could not draw. The rule had been inherited from the cut editor, where
  a page was one region at a time; once the middle started showing a full page
  with many regions, the most common click was the one that added nothing.
- The bottom page flow opened as soon as the pointer entered the last 15 px of
  the window. It rose over the frozen page, took the focus and the next click,
  and turned the page under the manual cut. The overlay ignored mouse moves while
  no button was pressed, so the move reached the viewer. A right click could
  also turn the page in `LeftRightNavigation`, below the frozen image.

## Decision

While the manual cut is open it owns the pointer.

- A left click on the page adds one line at the row it is released on and selects
  it. A click on a line selects that line instead; a press on a line and a drag
  still move it, and a drag that starts on empty page still adds a line at the
  release row. A click and the release of a drag share the guard that refuses the
  page edges and rows the page is already cut at, so no gesture stacks a line
  that changes nothing.
- Keeping and dropping a region moved to the right click, the same menu the strip
  and the original page already offer. A hidden band is offered back, not
  dropped again.
- The overlay takes the mouse buttons and the moves even on a page it cannot
  draw on, and the viewer ignores pointers on the background around the page.
  The page below the frozen image does not turn.
- The bottom page flow is not opened by the pointer or by its action while the
  manual cut is open. Entering the mode closes it. Leaving the mode gives it
  back.

## Consequences

- The most natural gesture - point at the row, click - now does the most
  frequent edit. This is the rule decision 0011 described as "drawing is a
  mode"; the pointer no longer needs a drag to mean a line.
- Dropping a region needs a right click in the middle as well as in the strip.
  The middle keeps the exact menu text of the strip, so the two surfaces agree.
- A line added by a click is selected, so `Delete` and the next drag act on it
  without a second click and without touching any other line.
- A page that shows two files is still read-only in the middle: the click is
  consumed (the page does not turn) and the panel says to move its lines on the
  Original page.
- The flow remains one action away for every other mode; only the manual cut
  waits for the session to end.

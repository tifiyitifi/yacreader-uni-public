# 0003 - The source strip covers the page instead of taking a column

- Date: 2026-11-18
- Status: accepted

## Context

A splitter column beside the reader would move the page: its centring, its fit,
and every zoom anchor would be computed against a narrower area, and the page a
reader was looking at would jump when the strip appeared.

## Decision

The strip is a child of the window, laid over the reader area, with a drag
handle on its right edge. The page keeps the whole window to centre itself in.
The strip's width and visibility are settings; while the middle shows the source
page, the strip is hidden because the page is already there.

## Consequences

- The page geometry is unchanged by the strip.
- The strip has to follow the reader area on resize, and it is raised above the
  page.
- A reader who zooms or scrolls keeps the page under the strip, which is the
  point of an overlay.

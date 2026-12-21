# 0012 - The strip box moves cuts, the region menu compresses

- Date: 2026-11-18
- Status: accepted

## Context

The strip boxes the part of the source the page on screen comes from. The
reader wanted to adjust that page directly from the strip, and also to say
whether a region is shown or compressed. Doing both with one drag would make an
edge drag mean two different things.

## Decision

While the drawing page is on, the strip box is a cut handle: dragging its top or
bottom edge moves that cut, and dragging the box moves both. The new positions
are a disabled machine cut plus the reader's line. A right click on a region is
the separate compression action: it writes a user discard, or removes one. A
compressed blank shows as a band with a plus; a click on it adds a keep.

A joined page is one region for the compression toggle: the toggle writes a
discard for every band of the virtual page. The top and bottom cuts still name
the pages above and below, so a joined page's limits can be moved like any
other.

## Consequences

- The strip never turns a cut move into a hidden range by accident; hiding is
  the menu's job.
- A box move leaves the automatic table alone and can be undone in one step.
- A joined page is compressed as a unit, even though the rows are stored per
  file page.

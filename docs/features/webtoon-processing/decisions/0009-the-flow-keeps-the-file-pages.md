# 0009 - The page flow keeps the file pages

- Date: 2026-11-18
- Status: accepted

## Context

The page flow at the bottom of the reader is a 3D strip of page cards. In a
sliced comic the natural unit is the sliced page, and a flow of sliced pages
would match the numbers in the status label. It would also need a thumbnail per
sliced page, rendered from the cut table, for a book that can have thousands of
sliced pages.

The reader asked for the file pages: the flow is how they find a page of the
comic, and the real page is what they recognise. A card whose image is the whole
webtoon page is not usable either, because the flow lays a card out by the
aspect of its image: a page several screens tall made a card several times
taller than wide, and the flow of a sliced comic looked like an empty area.

## Decision

The flow stays one card per file page, with the real page as the thumbnail. A
tall page keeps the top of itself in a portrait card, so the 3D layout can frame
it. The bar names the file page and shows the page after slicing beside it. The
flow is on the page the current slice starts on: when a drawing joins two files,
that is the earlier one, and choosing the later card lands on the same slice.

## Consequences

- No thumbnail renderer and no per-slice images in the flow.
- The status label (sliced pages) and the flow (file pages) name different
  things; the bar says "File page" so the reader can tell them apart.
- A page that is cut into several pages shows them all on one card; the reader
  reaches the others by turning the page, not by the flow.

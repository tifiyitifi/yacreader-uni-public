# 0008 - The source strip is the whole book

- Date: 2026-11-18
- Status: accepted

## Context

The strip started as the source page of the page on screen: one or two file
pages, laid out as the reader arrived. It did not answer the question the strip
exists for, "where does the page in the middle come from in the strip", because
the reader could not look at the neighbouring drawings without turning a page,
and a strip that fades everything but the band is only convincing when there is
something around the band to fade.

## Decision

The strip is the whole book: every file page is laid out by its stored size, the
strip opens on the band on screen and scrolls to any page of the comic. Only the
pages the viewport shows are painted and decoded, with the page number as a
placeholder until the image arrives. Everything outside the band is dimmed by
60 %, the band itself by a little, and a dropped range keeps its tint and its
badge. The strip floats over the reader area, so the page keeps the whole window
to centre itself in.

Because a webtoon page is tall, a fixed strip width would make the reader scroll
inside the page. The strip follows the page on screen instead: its width is the
one that shows the page whole in the room it has, between 96 pixels and the
width the reader chose. Dragging the edge is a manual width; a double click on
it turns the fit back on.

## Consequences

- The strip needs the file page count and the stored sizes, not only the bands;
  `MainWindowViewer` feeds the pages the viewport shows after scrolling stops.
- The layout is proportional to the book: a few thousand pages are fine, and the
  canvas is capped at twelve million pixels so a pathological book cannot make
  an invalid widget.
- Following the band is tied to the band moving, not to every update, so an edit
  does not pull the strip away from where the reader scrolled it.

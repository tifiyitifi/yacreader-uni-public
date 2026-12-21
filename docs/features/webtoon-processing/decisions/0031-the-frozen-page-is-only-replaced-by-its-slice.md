# 0031 — The frozen page is only replaced by its slice

Date: 2026-11-20
Status: accepted

## Context

Turning one slice of the manual cut sometimes repeated the slice that was
already on screen and then skipped the next one. The left strip and the panel
moved on; the middle stayed behind.

The middle of the sliced page is a frozen picture (`webtoonCutFreeze`), and the
session's "refresh" flag (`webtoonFreezeRefresh`) says a new page has to be taken
as the frozen one. A turn set the flag, asked Render for the next slice, and
then repainted the page at once — before the band of that slice existed:

- `Viewer::goToVirtualPage()` calls `updatePage()` right after
  `Render::goToSlice()`, which only changes the index and starts the band's
  worker;
- at that moment the buffer holds the previous band (a worker still running
  makes `Render::render()` return early) or nothing at all;
- `updatePage()` painted that picture, froze it, and cleared the flag;
- when the real band arrived, the frozen page looked valid, so the new picture
  was dropped.

`Render::prepareAvailablePage()` compared only the file page, not the slice, so
a band that finished after the reader had already moved was announced as "the
page ready" too, and nothing rendered the slice that was actually on screen.

## Decision

- `Render::currentPageHoldsCurrentSlice()` answers whether the buffer holds the
  band `currentSliceIndex` names: not while its worker runs, not while the slot
  is empty, and not when the finished worker built another slice.
- `Viewer::updatePage()` does nothing to the manual cut's page while that answer
  is false: the previous frozen picture stays on the label and the refresh stays
  pending. When the band arrives it is painted, frozen with its own rows, and
  the flag is cleared.
- `Viewer::captureWebtoonCutFreeze()` refuses a picture that is not the current
  slice, so a freeze can never combine one band's image with another band's rows.
- `Render::prepareAvailablePage()` does not announce a band that is not the
  current slice; it schedules `update()` so the wanted band is built, and only
  that one is announced.

## Alternatives rejected

- Removing only the synchronous `updatePage()` from `goToVirtualPage()`: the
  in-flight band would still be announced as the page, and a turn made while the
  previous band renders would still leave the wanted slice unrendered.
- Making the frozen page always follow the buffer: the frozen page exists
  precisely so an edit inside it does not repaint the drawing under the marks;
  the freeze has to change on a turn, not on every buffer write.

## Consequences

- A turn never leaves the sliced page blank and never skips a slice: the old
  picture is held until its successor is ready.
- Rule W64 and the fixture `webtoonSliceTurnShowsEverySlice` hold this.
- The readiness check is also what a prefetched band needs; it changes nothing
  for a book that is not sliced.

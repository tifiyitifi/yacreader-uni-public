# 0018 - An open cuts the run on screen, not the book

- Status: accepted
- Applies to: `Render::adoptWebtoonState`, `Render::cutPendingWebtoonRuns`,
  `Render::runScheduledWebtoonRebuild`, `Webtoon::cutOrder`

## Context

A 307-page strip stores its measurement (27 MB) but not its cut table. The table
is a function of the measurement, so `adoptWebtoonState` rebuilt it on every
open: 250 runs, the longest seven pages, 1612 ms of slicer in a release build
and roughly half a minute in a debug one, all of it on the GUI thread before the
first page could be painted. The window showed `Loading… please wait!` and a
constant `1/1814` that was actually cut in one go.

The cut loop stops at the first page whose window is not measured, so before the
sweep completed a partial book opened quickly. A complete measurement removed
that stop: the more the book knew about itself, the slower it opened. That is
the opposite of what "stored data" should buy.

## Decision

The page on screen is the only table the first paint reads. Opening therefore
cuts **one run**: the run that holds `currentIndex`, on the opening turn,
whatever the time budget. The other runs are marked dirty and cut after it, one
event-loop turn at a time, in a time slice of `kWebtoonCutSliceMs` (8 ms), in the
order `Webtoon::cutOrder` gives: nearest run first, a tie going to the run above
so the order is the same on every open. A jump moves the focus, and the run of
the page jumped to is cut at the head of the next slice.

The same slice applies to the other paths that used to cut the whole book in one
call: `measureWebtoonPage` (a burst of pages is now one deferred rebuild) and the
`webtoonContentComplete` pass (every run is still cut once with the complete
measurement, a slice at a time). The stored cut data is not written while a run
is still waiting (`webtoonCutPending`), and the published total keeps the `≈` it
already used while the measurement is incomplete.

The table is still not stored. A repeat open cuts one run of at most a few pages
instead of a whole book; storing the automatic table would make even that free
and can be added as a later trailer without changing this decision.

## Consequences

- Opening is normal load plus one run: release window ~1.8 s and page ~2 s on
  the reference book, debug responsive from the first second instead of frozen
  for 30–40 s.
- The virtual total starts small and grows for the two to four seconds the rest
  of the runs take; it is marked `≈` until the last run is cut. The first open
  of a book with no cache already behaved this way.
- A run cut in a later slice is the same table a one-shot cut would have made:
  the cut of a page is still a function of the row above it and its two
  neighbours (`I7`), and the frozen row still holds every page already shown
  (`I11`).
- `webtoonCutDataChanged` is no longer emitted merely because a complete book was
  adopted; the table it would have written is the one storage already holds.
- An explicit re-cut (a setting change, a join, a rotation) still cuts every run
  in one call, as before. That is the reader asking for the whole table at once;
  it keeps its cost and is not part of the open.

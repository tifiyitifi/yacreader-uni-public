# 0070 - The sweep lets a saved page be turned

Date: 2026-12-13
Status: accepted; it adds `W127`.

## Context

Saving the manual cut and turning the next page felt much slower than a plain
page turn. Leaving the cut ends in `Render::setWebtoonSweepSuspended(false)`,
which resumes the background measurement at once: the seam and content sweeps
queue the pages around the reader and the rest of the book in the same event
loop turn. Each measured page comes back to the GUI thread, where the runs it
belongs to are cut again. The page the reader just saved and wants to look at
next shares that thread and that CPU time with the whole book.

The sweep is background work by definition. Nothing it produces is needed to
show the page the reader is on: its own page and its two neighbours are asked
for at the foreground tier, which runs on its own worker and is not part of the
sweep's walk.

## Decision

- Leaving the manual cut holds the book-wide part of the sweep for a moment
  (`kWebtoonSweepHoldMs`, 2 s) instead of kicking it immediately.
- The hold gates only the sweep sections of `sampleWebtoonJoins` and
  `sampleWebtoonContent`; the foreground and pre-scan requests above them keep
  running, so the page on screen is still measured.
- The hold is a deadline, not a pause: a single timer waits for it and kicks the
  sweep when it passes, and an extended hold moves the same timer. The panel is
  not told the sweep is paused, because it is not: it is about to run.
- The watchdog is unaffected: the clocks are reset when the hold starts, so a
  2 s hold can not look like a stuck sweep (H36, H37).

## Alternatives rejected

- Pausing the sweep until the reader stops turning pages: a reader who keeps
  reading would never get the book measured, and the panel would say paused for
  the whole session.
- Lowering the sweep's thread priority further: it already runs on the lowest
  tier, and the cost that remains is on the GUI thread, not in the worker.
- Blocking the sweep while the manual cut is open (it already is): the report is
  about the moment after it closes.

## Consequences

`W127` holds it; `theSaveKeySavesAndStaysOrLeaves` asserts that the hold is set
when the session ends and that it expires on its own. Two seconds is a delay,
not a value a test can read: the flag is what is asserted, the duration is the
decision.

# 0067 - An empty buffer is not a missing page

Date: 2026-12-12
Status: accepted; it adds `W124` and refines `W89`.

## Context

Opening a webtoon could show `Page not available!` for seconds before the page
appeared. The message is the reader's terminal state, but it was set from a
state that is not terminal: `Viewer::updatePage()` asked for the current
pixmap, got a null one, and said the page was missing. Between that copy and the
verdict, a `PageRender` worker can fill the same buffer slot from its own
thread, and the cut measurement can ask for the page again later, so the same
call could see an empty slot and the picture right after it.

`Render` already knows the difference: a worker owns the slot, the page's bytes
may be pending, and `W89`'s terminal rule is the only settled "no". `Viewer`
had no way to ask it, so it treated every empty buffer as the end.

## Decision

- `Render::currentPageIsUnavailable()` answers the question the reader asks:
  true only when the page cannot be shown any more - the slot is out of the
  buffer, a failed page or a finished worker left it empty, the loader finished
  without the page, or the webtoon terminal rule of `W89` holds.
- An image in the slot answers false even if the caller's pixmap was copied
  before it arrived: the worker fills the slot directly, so the two reads are
  not one.
- `Viewer::updatePage()` shows the wait message (or keeps the old picture) while
  that is false, and `Page not available!` only when it is true. The manual
  cut's preview keeps its own wait, as before.

## Alternatives rejected

- Changing `W89`'s terminal rule: the rule is right, and R10 was a reader
  waiting forever. The defect was who read an empty buffer as terminal, not
  when the terminal state is decided.
- Making the wait a timeout in `Viewer`: a second, guessed copy of the rule,
  and a slow render would still be declared missing.
- Locking the buffer for the whole of `updatePage`: the worker holds the same
  lock while it decodes, so the reader would block on the render.

## Consequences

`W124` holds the behaviour; `aPageThatIsStillComingIsNotSaidToBeMissing` holds
it, and `anUndecodablePageSaysSoOnce` keeps the terminal state honest. The
message text and its translations do not change: the wait already had its own
string.

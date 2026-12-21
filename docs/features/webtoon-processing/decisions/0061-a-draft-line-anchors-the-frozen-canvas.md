# 0061 - A draft line anchors the frozen canvas

Date: 2026-12-01
Status: accepted; it refines `0041`.

## Context

The manual cut's sliced page is a frozen canvas: W87 and `0041` keep its picture
and rows while a draft edit changes the layer, and W112 / `0058` keep the same
picture when the reader zooms. Two paths were still allowed to replace it:

- A background report — the measurement sweep, a run rebuild, a page decode —
  can call `setLoadingMessage()` or `setPageUnavailableMessage()`. Those take the
  label out of the scroll area for a message and put it back. `setWidget()`
  resets the scrollbar, so on a zoomed page the reader saw the view jump to the
  top even though the frozen picture had not changed.
- A line edit rebuilt the run and then anchored on `currentWebtoonCut()`, which
  after the draft is the piece Render happens to name. On a joined slice the
  clicked band's page and the current cut's top could even come from different
  file pages. A later refresh then froze that other piece and showed the draft's
  new slice before the session was saved.

The reader reported both as one symptom: at `+` zoom, with the page scrolled
away from its top, drawing a cut line jumped the picture up and sometimes showed
the new sliced result. It was unstable because the background reports arrive at
different moments.

## Decision

- While the sliced cut canvas is valid, `setLoadingMessage()` and
  `setPageUnavailableMessage()` leave it alone and report the page as available.
- A slicing-change signal from the measurement does not lay the page out while
  the manual cut is a draft. Only the preview asks for a live page; the whole
  page has its own strip and the source view its own layer.
- A line drawn, removed or selected on the sliced canvas anchors on the frozen
  session's page and top row (`webtoonCutFreeze`), not on Render's re-cut current
  slice. Edge and box edits keep their own anchor, because the direction rule
  must choose the piece they leave in view (`0044`).

## Alternatives rejected

- **Keep the message and restore the scroll afterwards.** The label is already
  out of the scroll area, and its maximum is zero; a saved value can be clamped
  away. The frozen page should never leave.
- **Freeze again after each background report.** It replaces the drawing under
  the marks and is exactly the "draft reads as a save" defect of `0041`.
- **Anchor on the clicked band's page.** On a joined slice the clicked band and
  the current cut's top are different file pages, so the row is meaningless on
  the page it is applied to.

## Consequences

- W116 carries the behaviour. `aDraftLineKeepsTheZoomedSlicedPage` zooms, scrolls
  away from the top, draws a line during the background measurement, and asserts
  the scroll, the frozen top and the file page do not move.
- A page turn, a strip edit, Preview, Whole page, Save and exit and leaving the
  cut still ask for a new page; the message guard only covers a canvas that is
  already frozen.

# 0041 - A draft edit does not move the view

Date: 2026-11-21
Status: accepted

## Context

A manual cut is a draft: the layer changes as the reader works, and the session
is saved or discarded at the end. The surfaces were not treating the edits as a
draft. Every edit that could change which rows a page shows called
`Viewer::refreshWebtoonCutFreeze`, which set the pending refresh and made
`updatePage` replace the frozen picture and lay it out again. The reader who
marked a band "do not show" on the sliced page therefore lost the page they were
editing: the picture was re-cut under their hands, and when the edit was made on
a joined slice the anchor could also move Render to the other file page. The
source view called `scrollToCurrentBand` after every edit, and the whole page was
only kept still because `onRenderPageChanged` already returned early for it.

This is the same complaint as R1 (an undo read as a save) and it has the same
cause: a surface followed the layer while the layer was still a draft.

## Decision

- While an edit is a draft, the surface the reader is editing does not move.
  - The sliced page keeps its frozen picture, its rows and the page it is on.
  - The whole page keeps its scroll offset and the file pages it shows.
  - The source view keeps its scroll position.
- An edit changes the layer and the marks painted on that surface. It does not
  call `refreshWebtoonCutFreeze` from the sliced page.
- The new cut is laid out when the view is switched, or when the session is
  saved or left. Switching the whole page off already asks for a new freeze, and
  leaving the session restores the live page.
- `Render::editWebtoonUserMarks` still rebuilds the run and re-anchors, so the
  buffer and the tables are current when the surface changes. The Viewer only
  stops the layout from following that re-anchor during the draft.
- `Render::editWebtoonUserMarks` takes the page of the current cut as its anchor
  page, not the page of the band the reader clicked. A joined slice is two file
  pages, and the session belongs to the cut, not to the second page.

## Alternatives rejected

- Freezing a new page on release, as W51 and W55 used to say: that is exactly the
  picture moving under the marks.
- Passing "keep the view" into `Render::editWebtoonUserMarks` and skipping the
  re-anchor: the buffer would then be stale when the session ends or the view is
  switched, and the first paint after leaving would show the old slice.
- Keeping the whole page and the source view live while the sliced page is
  frozen: the reader is editing one of three surfaces, and the same draft rule
  has to hold on all three.

## Consequences

- A keep, a top edge or a box that gives rows back does not grow the frozen
  picture: the rows it adds are visible when the view is switched or the session
  ends. That is the price of a canvas that never moves under the marks.
- The whole page still updates its current cut region while it is edited, by the
  direction rule of W88 and by `Set as the current cut region`; that is the
  region the sliced page opens on.
- `webtoonMarkKeepsTheFrozenPage`, `wholePageEditKeepsItsScroll` and
  `sourceEditKeepsItsScroll` hold the rule; `webtoonStripEditKeepsTheFrozenPage`
  replaces the old `webtoonStripEditShowsInTheMiddle`.

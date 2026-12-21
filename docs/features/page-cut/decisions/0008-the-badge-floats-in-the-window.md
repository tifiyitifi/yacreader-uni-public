# 0008 - The removal badge floats in the reader window

- Date: 2026-11-17
- Status: accepted

## Context

The red minus that marks a page for removal was painted by the page label, and
the page label is exactly as large as the page. Its place could be moved and its
size changed, but both were clamped to the page, so the badge always covered
some of the drawing: on a page whose art reaches the edges there was nowhere to
put it. The continuous strip painted its own copy from the same page-relative
values.

Telling the reader to drag it somewhere harmless was not possible while the
painting rectangle was the page.

## Decision

- The badge is a widget of its own (`MarkBadgeWidget`), parented to the reader's
  viewport. The page label and the continuous strip no longer draw it; they keep
  the shade, the in/out border and the IN/OUT corner.
- Its place is one fraction of the viewport (`pageEditMarkWindowX`,
  `pageEditMarkWindowY`), shared by every book and every page, and it is clamped
  only so the disc stays inside the window. The badge can sit on the margin,
  over the toolbar's lower edge, or anywhere else the drawing is not.
- Its size is still a share of the current page's shorter side
  (`pageEditMarkScale`), so it looks the same relative to the page at any zoom and
  on any page.
- The badge is shown only while cut mode is on and the page on screen is marked.
  It is hidden for an unmarked page and when the mode ends; a hidden badge takes
  no pointer, so it never blocks a page turn.
- The drag and the corner handle work as before. A page that finishes loading
  while the badge is being dragged does not move it: the reader leaves the
  geometry alone until the drag ends.
- The old page-relative keys are not migrated. This fork has not shipped them,
  and a page fraction and a window fraction mean different things; reading one as
  the other would put the badge in a random place on every window size.

## Consequences

- `ComicPageLabel` and `ContinuousPageWidget` lose the badge members, their
  drawing and their mouse handling; the page label no longer takes a click in cut
  mode, which keeps page turns and the magnifier working there.
- `page_edit_overlay` works on a rectangle and a diameter instead of a page and an
  offset: `markBadgeCircleIn`, `markBadgeCenterFor`, `markBadgeForCircle`,
  `markBadgeScaleFor` and the two drawing functions.
- The unit test now checks the window clamp, not a page clamp; the window test
  drives the real badge: it is visible on a marked page, can be dragged outside a
  page-sized rectangle, stores a window fraction, hides on an unmarked page and
  on leaving cut mode.
- The Features tab says the badge can be moved anywhere in the window.

## Rejected alternatives

- Keep painting the badge on the page and remove the clamp: the painter is
  clipped to the label, so a badge outside the page is not drawn at all.
- Keep the page-relative keys and rescale them: the same number would be a
  different place in every window, and the badge would jump on every resize.
- One badge per page: a double page shows one mark at a time now, and two floating
  badges that can overlap would need a rule for which one a drag means.

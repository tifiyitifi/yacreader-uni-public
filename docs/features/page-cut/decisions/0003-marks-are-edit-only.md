# 0003 - The marks belong to cut mode

- Date: 2026-11-16
- Status: accepted

## Context

The removal marks were painted whenever a book had any, and the red minus was a
fixed decoration. A reader who closed cut mode still saw the marks on the page,
and the mark could not be moved away from a face or a panel it covered.

## Decision

- The marks are drawn only while cut mode is on. A comic being read shows its
  pages as they are.
- The badge can be dragged, and its corner resized, like a magnifier. Its place
  and size are reader settings (`pageEditMarkOffsetX`, `pageEditMarkOffsetY`,
  `pageEditMarkScale`), not per book: a reader who moves it once expects it
  there on the next page.
- The place and the size are clamped to the page, so a page smaller than the
  saved place still shows the badge. (0008 supersedes this part: the badge is now
  a floating widget of the window and may sit on the margin.)
- The preview is a separate state from cut mode: it browses the kept pages and
  does not draw the marks either.

## Consequences

- The overlay checks the mode, not only the marks; `pageEditMarksThePage...`
  holds that.
- The badge settings are global, so a test that changes them must restore them.
- The 3D flow has no badge of its own; its corner signs mean read/unread, and a
  new texture there is a separate feature.

## Rejected alternatives

- Marks always visible: the page being read is not an edit surface.
- Per-book badge place: the reader moves the badge for their eyes, not for one
  book, and a new book would put it back over the same kind of drawing.

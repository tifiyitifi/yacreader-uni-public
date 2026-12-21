# 0018 - The middle stays frozen while a strip edge moves

- Date: 2026-11-19
- Status: accepted
- Supersedes: `0014-a-strip-edit-previews-live.md`

## Context

Decision 0014 had the strip ask the middle to show the prospective window while
an edge was under the pointer. The preview cropped the frozen page to the new
rows but painted it into the geometry of the old slice, with the old widget
height divided by the new row count. A shorter window was therefore stretched
vertically: the drawing changed shape under the pointer, which reads as the page
being deformed rather than as the cut moving.

Cutting the run on every move is not possible (a run can be tens of pages), and
showing a crop that is not the page the cut will produce was not the change the
reader asked for either.

## Decision

A strip drag does not touch the middle. Pressing an edge, dragging it and
dragging it again all leave the frozen page of the session exactly as it was;
the strip draws the edge under the pointer as its own feedback. Releasing
commits one transaction and takes the frozen page again from the slice the cut
made, so the middle changes once, to the result.

The `bandPreview` signal and the crop in the viewer are removed rather than
fixed: there is no preview to keep consistent with the committed page.

## Consequences

- The page in the middle never changes shape under the pointer, so the reader
  cannot mistake a resize for the edge moving.
- A drag costs one recut on release, not one per move; the strip stays smooth.
- The committed slice and the next frozen page are the same page by
  construction, because both come from the same cut.
- The line editor inside the page keeps the frozen page it already had; only the
  strip's live window is gone.

# 0045 - The preview is a look at the draft

Date: 2026-11-22
Status: accepted

## Context

0041 made an edit on the sliced page a draft: the frozen picture, its rows and the
file page stay where the reader put them, and the new cut is laid out when the
view is switched or the session ends. The whole page was the only other view, and
it is the wrong one for checking the result: it is the continuous strip of the
original pages with the cut marks on it, a surface for adjusting cuts, not a
clean look at what the layer produces. The reader who wanted to see the new cut
either saved, or switched the whole page on and off and came back to a frozen page
they had to find again.

## Decision

- The manual cut has a third view, `Preview the current cut`: the sliced page
  with the draft's cuts laid out, read-only.
- Entering it releases the frozen page and hides the cut overlays, so the middle
  is the live slice the layer makes. It opens on the current cut region.
- Turning slices is allowed and moves the current region with the view; it is the
  same unit as the sliced page.
- It is read-only: no pointer edit, no strip drag, no source-page drawing, and
  the line actions are not offered. Panel undo/redo stay available and refresh
  the live page.
- It borrows the cut sliced page's fit and width. It is a look, not a sixth
  display state, and nothing is stored for it.
- It is exclusive with the whole page: entering one leaves the other.
- Leaving the preview is a view switch: the slice that was previewed is frozen as
  the editing canvas, with the marks on it (W87).
- The preview writes nothing, adds no history step and does not change the dirty
  flag. `Save and stay`, `Save and exit` and discard work as they do from the
  sliced page.
- Escape keeps its meaning: it leaves the cut (asking about unsaved work), as it
  does from the whole page. The panel button is the way back.

## Alternatives rejected

- Use the whole page as the preview: it carries the cut marks and is an editing
  surface; the point of the preview is the result without them.
- Make the sliced editing page live: an edit would move the picture under the
  marks, which is exactly what 0041 rules out.
- A separate window: another surface to place, size and translate, for a look
  that lasts one click.
- A new display state with its own stored fit: the preview uses the cut sliced
  page's shape; a sixth remembered size would split one canvas into two.

## Consequences

- A reader can check a draft without saving and without leaving the cut.
- Going back freezes the previewed cut, so the preview doubles as the sanctioned
  way to lay a draft out on the editing canvas.
- `thePreviewShowsTheDraftCut`, `thePreviewLeavesTheWholePage` and
  `theDrawingPagePreviewsTheCut` hold the rule; W90 names it, and the panel, the
  feature guide, the panel help and the three locales describe it.

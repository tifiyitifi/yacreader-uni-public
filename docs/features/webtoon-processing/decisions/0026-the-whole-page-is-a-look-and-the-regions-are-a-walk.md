# 0026 - The whole page is a look, and the regions are a walk

- Date: 2026-11-19
- Status: superseded in part by `0027-the-whole-page-is-the-book.md`; the switch
  and the separate recovery button stay, the region walk does not.

## Context

`Show the whole page` changed the reader's layer and then stopped: the manual cut
keeps a frozen slice image, `updatePage` refuses a new page while that image is
valid, and the action never asked for a new freeze. The data changed and the
middle did not. When the page happened to be cut into several slices, the action
could not show the whole page even with a new freeze: it only restored the
compressed bands inside the current slice and cleared that page's dropped
ranges, so the rest of the file page stayed in the other slices.

The compressed bands are the other half of the problem. A slice has no pixels for
a band it compressed, and the whole page is the only view where every region
between two cut lines is visible. The keys and the wheel still moved the hidden
reader page, or scrolled the frozen slice, so a compressed region could not be
reached at all.

## Decision

The drawing page's `Show the whole page` is a switch to the whole source page of
the slice, not an edit:

- It shows the whole file page (both pages of a joined slice) through the same
  source view the browsing page uses, with the machine's cuts, the compressed
  bands and the reader's marks. Switching it off returns to the frozen slice.
- It is a look, not a stored reading preference: the manual cut always opens on
  the sliced page, a whole-page view the reader was browsing comes back when the
  session ends, and the switch never writes `WEBTOON_VIEW_SOURCE`.
- The old recovery action stays as `Restore hidden bands`: it clears the page's
  dropped ranges and keeps every compressed band in one step, and it asks for a
  new freeze so the sliced page shows the result immediately. If there is
  nothing to restore, the panel says so instead of doing nothing.

A region is the interval between two cut lines on a file page, compressed or not
(`Webtoon::CutRegion`, `buildPageRegions`). In the whole page view:

- Up and Down walk the regions including the compressed ones.
- Left and Right walk only the visible ones.
- The wheel walks them including the compressed ones.
- The current region is framed, the view scrolls to it, and the panel names it
  (`Region i/n · file page · rows · shown/compressed`).
- Navigation changes no data. A compressed region is brought back with the
  existing right-click action.

The sliced view keeps its own page turns: Left and Right move to the previous or
next slice and the middle follows, while Up, Down and the wheel scroll the frozen
page. The keys never move the hidden reader page while the frozen page is on
screen.

The drawing page keeps no operation text of its own. The instructions live in the
`How to use this mode` fold, in a selectable label inside a limited-height scroll
area, so the reader can copy the sentence they are reporting and the fold cannot
grow the panel past the window.

## Consequences

- `Show the whole page` now shows what its name says on a normal page and on a
  joined page, and the sliced page comes back with one click.
- A compressed region can be reached with the keyboard and the wheel, and the
  panel says which region is current.
- The recovery action is visible on the sliced page at once, which is what the
  old button was meant to do.
- The reading preference for the Original page is no longer changed by opening a
  manual cut, and the help text can be quoted in a bug report.

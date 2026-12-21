# 0058 - The display keys do not lay out the draft

Date: 2026-11-27
Status: accepted; it refines
`decisions/0031-the-frozen-page-is-only-replaced-by-its-slice.md`.

## Context

The manual cut freezes the sliced page so a line cannot resize or repaint the
drawing under the pointer (W87). The freeze was a picture of the page on screen
plus the rows it was made from. The display keys (`+` / `-`, `Ctrl+0`, `W`, `V`
and `A`) were routed through the same freeze refresh as a strip edit: the zoom
was written, `webtoonFreezeRefresh` was set and `updatePage()` asked Render for
the current slice again.

That was harmless before a draft edit and wrong after one. A line drawn inside
the slice re-cuts the run in Render and anchors the session on the piece that
holds the anchor row, which is the piece above the new line when the line is
below it. The next display key asked for that piece, took it as the frozen page
and replaced the drawing: the reader saw the upper half of the page after
pressing `+`, as if the key had cut the page.

The cut is still a draft at that moment. Nothing the reader did asked for the
new cut to be laid out; the preview, the whole page, the save and the exit are
the four places that do. A display key has to change the size of the same
picture, not ask which picture is current.

## Decision

- `WebtoonCutFreeze` stores the frozen slice as Render made it, at its own
  resolution, not the label's already scaled pixmap. The overlays still crop and
  place their own part of it.
- A fit, zoom or reset key in the manual cut's sliced page lays that picture out
  again at the new fit and width: the label is resized, the same picture is
  scaled to it, and the overlays are laid out from the new rectangle. The rows,
  the band list, the marks and the draft are not touched.
- The freeze refresh still exists for the paths that do ask for a new page: a
  strip edit, a turn, leaving the preview, and a cut edit made while previewing.
  Those keep `webtoonFreezeRefresh` and `updatePage()`.
- The zoom anchor is restored after the frozen page has been resized, so the
  point under the pointer stays under it.

## Alternatives rejected

- **Keep the refresh and re-freeze.** It is the current behaviour and the
  defect: Render answers with the slice the draft leaves current, not the slice
  the reader is drawing on.
- **Scale the label's pixmap only.** Cheap, but `webtoonCutFreeze.image` is
  already the screen-resolution copy; repeated zooming would compound the blur.
  The native picture is kept once and scaled from it each time.
- **Ask Render for a named row range.** It would need a second slice request
  that bypasses the cut tables, duplicating the page scheduler for one preview
  command. The frozen picture is already the exact drawing.
- **Write the cut when a display key arrives.** The key would save work the
  reader did not ask to save, and leaving the session could no longer discard
  it.

## Consequences

- W112 carries the display keys. `theDisplayKeysNeverRecutTheManualCut` presses
  `+` and a fit key after drawing a line and checks the frozen row, the row
  under the middle of the page and the page's aspect.
- The cut owns two pictures of the page at its own resolution: Render's live
  slice and the frozen copy. That copy is the session's working image and goes
  away with the freeze.
- The comment in `reapplyCutSliceDisplay()` no longer says a fit change asks for
  a new freeze; the preview still does.

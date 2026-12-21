# 0059 - The rare commands have two doors

Date: 2026-11-27
Status: accepted; it refines
`decisions/0057-the-mode-owns-the-menu.md`. Normal reading keeps its one flat
list; a mode gets up to two submenus, `File` and `More`, and neither nests.

## Context

`0057` gave every mode a short first level and one `More` submenu. The reader
used it and found two problems.

The first was the second level. `More` held the whole generic pane block (file,
bookmarks, tools, history, window and help) plus the mode's rare commands, in
pane order. A reader looking for `Open…` and a reader looking for `Options` were
sent to the same long column. The rake of file commands also pushed the mode's
own rare commands below a block that is not about the mode.

The second was order. In the strip, a right click is most often the start of a
manual cut, but `Manual cut` sat after the joins. In the manual cut, the region
toggle (`Mark as compressed` / `Mark as shown`) is the most used command while
drawing, but the session block came first and the region action came after the
undo/redo block. The reader asked for the pointer's action first, then the save
block, with a separator between them.

The one-`More` rule is not what makes the menu short; it is what made the second
level long. A second door costs one more entry on the first level and keeps the
file block and the mode extras apart.

## Decision

- Normal reading is unchanged: the pane's whole list, in the pane's order, with
  no submenu.
- A book mode (cut mode, strip browsing, the manual cut) has up to two flat
  submenus at the end of its first level: `File` first, `More` last.
  - `File` is the book: open, open folder, open containing folder, save image,
    extract pages, open left/right, previous/next in a new window, random,
    delete and permanently delete.
  - `More` is the mode's rare extras first, then bookmarks, dictionary, page
    flow, information, OCR, history, fullscreen, toolbars, shortcuts, options,
    about and close.
  - Neither submenu nests. Compare and OCR keep only `More`: their file block is
    still reachable there, and opening another book is not a command of those
    modes.
- The strip's first level starts with `Manual cut`, then the joins, the layer's
  undo/redo, the processing surface and source map, the page, the two fits and
  the switch that turns slicing off.
- The manual cut's first level is the action under the pointer first: the line's
  delete/disable/use, the region's show/hide and current region, or a compressed
  band's show. A separator follows, then `Save and exit`, `Save and stay` and
  `Discard`, then a separator and undo/redo. The region action is offered when
  the pointer is on a region or a compressed band, not on a line, because the
  line's own action is what that click is for.
- Cut mode keeps its plan, history, segment walk and page turn, then `File` and
  `More`.
- The OCR actions stay out of `More` where the mode refuses capture, as `0057`
  already said.

## Alternatives rejected

- **Keep one `More`.** It is `0057`, and it is the long second level the reader
  reported. The file block has a natural name of its own.
- **Three submenus (`File`, `View`, `More`).** The first level would be three
  rare entries plus the mode verbs. The mode extras fit in `More` after the
  reorder; a third door is added only if use shows the column is still too long.
- **A permanent `Mark as compressed` entry in every manual-cut menu.** It would
  act on the region under the pointer even when the pointer is on a line or in
  the margin, which is how a click hides a band the reader did not mean to hide.
- **Move the whole file block to the menu bar only.** The page menu is where the
  reader works; the block stays one click away under `File`.

## Consequences

- W110 carries the two submenus, the strip's `Manual cut` first and the manual
  cut's pointer-first order. The existing menu slots gain the `File` and `More`
  checks; `theDisplayKeysNeverRecutTheManualCut` is W112, not this decision.
- `File` and `More` need the three fork locales. `More` already exists; `File`
  is a new page-menu string.
- A new generic action is classified as `File` or `More` by `menuGroupOf()`;
  a mode that wants it at the first level adds it explicitly.

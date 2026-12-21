# 0048 - The processing tools are the sections of one window

- Status: accepted
- Applies to: `WebtoonTools`, the tool window of a reading pane

## The decision

The controls of the processing mode are the sections of one tool window, not the
pages of one floating panel and not a window per tool:

| Section | Holds |
| --- | --- |
| Page | The joins, the orientation of the slice, the jump |
| Cut | The manual cut, the whole page, the preview, the selected line, and the save/exit controls while the session is open |
| View | Original page / Sliced page |
| History | The undo and redo of the active history, and its list |
| Settings | The measurement, the storage, the fade and the help, behind the gear |

The window is the one `panels/` describes: dragged by its own title, sections
folded, ordered and remembered by id. This record is about what the processing
mode puts in it.

## Why

The panel had grown two stacked pages and a collapsible fold at the bottom, all
inside one window it painted, sized and faded itself. A single-page operations
panel was about to be added beside it, with the same drag, the same clamp and the
same "where was I" question. Two windows of tools over one page is how the reader
loses the page.

The split also gives each group somewhere to say what it is: `Page` holds what a
page-level operation means everywhere, `Cut` holds the editor, `View` holds the
two looks of the same page, `History` holds the two histories. The measurement
and the storage are not tools; they are opened on purpose, so they stay behind
the gear.

## Options that were rejected

**Keep the panel and add a second one.** The cheapest change, and the one that
puts two floating windows over the drawing with positions that have to be
reconciled. The reader asked for one window by default.

**One section per widget row.** A window with twelve headings is a list, not a
grouping; the sections are the reader's groups, not the layout's.

**Put the settings inline at the bottom.** They are read once and rarely changed;
they would take the room of the tools and push the history out of the window.

**Keep the browsing/drawing page switch as the section's own two pages.** The Cut
section keeps a stack internally (the browsing controls and the save controls),
but it is one section: the reader never has to find which page of the panel holds
the button they need.

## Consequences

- `WebtoonPanel` is gone; `WebtoonTools` builds sections and keeps the same
  signals, so the viewer's wiring did not move.
- The panel's place and size keys are replaced by the `panels/` store; the old
  keys are read once, when the window first opens, and the old "the reader set
  this size" flag decides whether the size is adopted.
- The gear is the window's, not the mode's: any later section-based tool can have
  a settings block behind it.
- The page keys are forwarded by the window, so a button in any section still
  turns the page.

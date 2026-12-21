# 0054 - The page menu groups its commands

Date: 2026-11-26
Status: accepted; the group presentation is superseded by
`decisions/0055-the-page-menu-stays-one-list.md`. The session block and the
overlay report stay.

## Context

The page's right-click was the pane's whole action list, put into one menu in
the order the actions were registered. It had grown to the file commands, the
page display, the comparison tools, the two cut modes, the OCR tools and the
window settings: one column of seventy entries with no shape and no order of
use. The reader could not find the command they wanted without reading all of
it, and every new feature made the column longer.

The manual cut was worse. The frozen page is covered by
`WebtoonCutOverlay`, and its own right click offered two entries: keep or drop
the region under the pointer. The session's commands (save, leave, discard)
were only in the tool window, on the other side of the page. Drawing a line and
then saving it was a trip across the drawing after every line, which is the
complaint this record answers.

Moving the tool window to the pointer, or hiding it after every click, was
considered and rejected: the window's place is stored as a fraction of the
reader (`panels/`), the rule is "where a panel was is where it comes back", and
a surface that moves or disappears while the reader is drawing breaks the
spatial memory the window is built on. A context menu is the transient surface
the task wants: it opens at the pointer and closes after one click, and the
tool window keeps its place.

## Decision

- A right click on the page is a page menu, not a copy of the pane's action
  list. It has a short block of the commands the current task needs at the
  pointer, then six groups: **Page**, **Cut**, **View**, **Tools**, **File** and
  **More**. In a comparison a seventh group, **Comparison**, is added; "Give the
  keyboard to this pane" stays at the top level of that menu.
- The menu offers what the pane offers in that state. The manual cut's session
  replaces the browsing rows in the tool window, so the session's page menu is
  `Save and stay`, `Save and exit` and `Discard`, then undo/redo, the line or
  region under the pointer and the groups that remain (View, Tools, File,
  More). Page turning, joining and the cut preview are not invented for the
  session: the frozen page has nothing to step, join or preview.
- Browsing a webtoon lifts `Manual cut`, the two join verbs (`Join above`,
  `Join below`, `Cancel the join`) and undo/redo above the groups. They are the
  same two verbs and the same one way back as the tool window; the old
  `Join this page with the next one` action stays out of the menu because it
  does both jobs under a third name.
- The page plan's mode lifts `Mark in`, `Mark out`, `Mark this page` and `Save`
  above the groups while it is on.
- `WebtoonCutOverlay` no longer builds a menu. Its right click reports the row
  it is on and what it found there (`Webtoon::MenuContext`: the line and its
  kind, a compressed band, a dropped region, whether the region can be named)
  and the window builds the same page menu at the pointer. A turned page that
  cannot be edited still asks for the menu: saving and leaving the session are
  page commands too.
- An action is added to one group at most (`QSet<QAction *>` in the builder).
  The pane's action list stays the shortcut table; grouping changes the
  presentation, not which key fires.
- The session's commands are local `QAction`s of the menu, bound to the pane
  the menu was opened on. They are not shared with the other pane, and the
  panel's buttons keep their own state.

## Alternatives rejected

- **Move the tool window to the pointer.** It destroys the stored place and
  makes the next click land on a window that is no longer where it was.
- **Hide the tool window after each action.** A cut is a run of edits; the
  window would have to be reopened between every line.
- **Keep the flat list and append the session commands.** The list is already
  seventy entries; the new commands would be lost in it, and the next feature
  would make it worse.
- **A marking menu or a radial menu.** It is fast for four to eight commands a
  reader has memorised, but it cannot describe the page's commands and cannot
  be discovered. The context menu is the conventional surface for this.
- **A second floating toolbar next to the line.** It covers the drawing and
  duplicates the menu; it is a later option only if the menu proves too slow.
- **Offer the cut preview from the session.** The session is a draft on a
  frozen page; the preview is a browsing view. Letting it in would change
  W83/W90, not this menu.

## Consequences

- W110 carries this rule; the fixtures
  `aRightClickInTheManualCutOffersTheSessionCommands`,
  `aRightClickOnALineOffersThatLinesActions`,
  `thePageMenuGroupsEveryCommand` and
  `thePageMenuNeverOffersAnActionTwice` hold it.
- The page menu no longer mirrors `pane->actions()` one for one. A command
  added to the pane has to be put in a group (or deliberately left out), and
  the session's commands are built with the menu.
- The strings `Save and stay`, `Save and exit`, `Discard`, `Join above`,
  `Join below` and the group titles are new in the window's translation
  context; the reader's feature guide and the panel help describe the menu.
- The tool window keeps its place and its fade; the menu is the only surface
  that appears at the pointer.

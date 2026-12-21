# 0055 - The page menu stays one list

Date: 2026-11-26
Status: accepted; it supersedes the group presentation of
`decisions/0054-the-page-menu-groups-its-commands.md`. Its no-submenu rule is
refined by `decisions/0057-the-mode-owns-the-menu.md`: normal reading stays one
flat list, and the other modes keep their rare commands in one `More` submenu.

## Context

`0054` turned the page menu into six submenus (Page, Cut, View, Tools, File,
More, plus Comparison) with a short block above them. It answered a real
complaint: the flat menu had grown to the pane's whole action list, most of it
greyed, and the manual cut's frozen page only offered the region toggle.

The reader used it and rejected the shape: every command now takes two clicks,
and a two-level menu at the pointer is slower than the list it replaced. The
state the menu needs is already in the reader, and the tool window already
hides or disables its rows from that state. A submenu is not what carries the
state; the filter is.

The first-level list is also what upstream shows: the pane's own actions, in
the order the pane registers them. The fork had only replaced Qt's
`ActionsContextMenu` with a custom list to keep the split key out; the content
was the same one-level list.

## Decision

- A right click is one flat list. Every entry is the command itself; there is no
  submenu, for the cut, the joins, the comparison or anything else.
- The list keeps the pane's order. A scope (`Always`, `Reading`, `PagePlan`,
  `Plan`, `WebtoonBook`, `WebtoonView`, `Compare`) says whether an entry exists
  in the state the reader is in; the `QAction`'s enabled and checked state say
  whether it can run now. The scope filters the list and is never shown.
- The state is taken once per popup from the predicates the window and the pane
  already publish. The menu does not keep a second table of what is allowed:
  `WebtoonTools::setDrawingActive()` hides the page, turn, join and cut rows in
  a session, and the menu hides the same scopes; `setPageActions()` hides the
  verb a page cannot take, and the menu does the same.
- The manual cut keeps its block at the top: `Save and stay`, `Save and exit`,
  `Discard`, undo/redo and the action of the line, region or compressed band
  under the pointer. Then come the file, window and tool commands, which the
  session also needs. Page turning, the plan and the joins are not offered.
- `Join above` and `Join below` are two flat entries beside `Cancel the join`,
  with the same visibility as the tool window's buttons. The old
  `Join this page with the next one` is deleted with its `unsplit` chain: it is
  a third join-shaped entry and its click deletes a line instead of joining.
- The page plan's marks, the preview and the cut switches are entries of the
  same list while their scope applies. The plan's own Save stays on the panel
  and on its key, as it was before `0054`.

## Alternatives rejected

- **Keep the six groups.** Rejected by the reader after use: every command is
  two clicks, and the pointer menu is meant to be faster than the tool window.
- **Use the raw `pane->actions()`.** It is what upstream does, but most entries
  stay visible while only `isEnabled()` changes, so the menu is the same long
  column of grey entries that started the complaint. The state filter keeps
  the one-level shape and drops the entries that do not belong to the state.
- **Open a second menu on a double right click.** The first right click already
  opens the menu and takes the pointer, so the second click is consumed by it.
  Telling a single from a double click means delaying every menu by the system
  double-click interval, which makes the ordinary right click feel broken.
- **Move the tool window to the pointer.** Rejected in `0054`; the window's
  stored place is part of the panel rules and it must not move while the
  reader draws.

## Consequences

- W110 carries the list, the scopes and the session block; W103 carries the
  removal of the third join entry. The fixture slots are
  `thePageMenuIsOneFlatList`, `thePageMenuNeverOffersAnActionTwice`,
  `aRightClickInTheManualCutOffersTheSessionCommands`,
  `aRightClickOnALineOffersThatLinesActions`,
  `theJoinVerbsSitFlatBesideCancelTheJoin` and `theOldUndoSplitActionIsGone`.
- A new action has to be given a scope, or it falls into `Always`. The test that
  reads the menu keeps the order and the uniqueness; it does not pin every
  action, so a new one is a deliberate classification, not a build failure.
- The `Comparison` group title and the group labels are no longer used. The
  session and join strings stay.
- The tool window keeps its place, its fade and its rows; the menu is still the
  only surface that appears at the pointer.

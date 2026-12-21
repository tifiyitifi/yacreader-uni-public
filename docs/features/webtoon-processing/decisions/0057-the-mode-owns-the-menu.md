# 0057 - The mode owns the menu

Date: 2026-11-27
Status: accepted; it refines
`decisions/0055-the-page-menu-stays-one-list.md`. The one-level reading list,
the session block and the flat join verbs stay; the rule that no mode may nest
anything is replaced by one `More` submenu per mode. Its one-`More` rule and
the manual cut's save-first order are refined by
`decisions/0059-the-rare-commands-have-two-doors.md`.

## Context

`0055` made the page menu one flat list again, filtered by the state. Normal
reading was right: the pane's own actions, in the pane's order, with the state
removing what the reader could not use. The other modes were not. The filter
kept the `Always` block, so the manual cut, cut mode, the strip, the comparison
and OCR each carried the whole file, window, help, bookmark and options column
beside their own commands.

The reader could draw a line, but `Delete this line` sat between `Open…` and
`Delete comic…`. Cut mode was worse in the other direction: its own plan
history and segment walk have no pane action, so the flat list never offered
them, while `Set in point` and `Set in point (Ctrl+Up)` both appeared. The strip
offered both `Go To` and `Go to virtual page…`.

The reader asked for a frequency split rather than another group tree: the
commands most likely needed at the first level, and the rarely used ones at a
second level, kept as they were. That is two clicks for the rare command and one
for the frequent one, and the mode verbs are no longer buried.

## Decision

- Normal reading keeps the pane's whole list, in the order the pane registers
  it, with the state hiding only the commands of a mode the reader is not in.
  It has no submenu.
- Every other mode has a short, explicit first level of the commands it may need
  now, and **one** `More` submenu with the rare commands. `More` is the only
  nesting; nothing nests inside it.
- The mode is taken from one snapshot, in this order: manual cut, cut mode,
  comparison, OCR capture, strip browsing, reading. A mode that owns the pointer
  owns the menu. OCR may sit over a strip and then wins, because capture is what
  the left button does.
- `More` holds the generic pane actions (file, window, help, bookmarks, history
  panel, fullscreen, toolbars, shortcuts, options, close) and the mode's own
  rare set, in the pane's order with the pane's separators. A mode that refuses
  capture (cut mode, manual cut, comparison, OCR) leaves the OCR actions out
  instead of offering a click that would be refused.
- Cut mode's first level is `Cut mode`, `Set in point`, `Set out point`,
  `Mark this page for removal`, the segment walk, `Undo/Redo cut edit` and
  `Previous/Next/Go To`. It carries the plan history because those actions have
  no pane of their own. It shows one point pair: the arrow spellings are keys,
  not a second pair of entries. `Preview cut` and the row split stay out: the
  rail's Preview leaves the mode first, and the segment panel owns Split.
- Strip browsing's first level is the joins, `Manual cut`, `Undo/Redo the cut`,
  `Webtoon processing`, the source map, `Previous/Next`, `Go to virtual page…`,
  `Fit Width/Height` and `Convert webtoons to pages`. `More` holds the rare
  webtoon settings and the remaining view commands.
- The manual cut's first level is the session block (`Save and stay`,
  `Save and exit`, `Discard`, undo/redo when the history has a step) and the
  action of the line, region or compressed band under the pointer. The page,
  the plan, the joins and the file block are not in it.
- The comparison's first level is its own verbs and the keyboard hand-over; the
  generic block is in `More`. OCR's first level is `Leave OCR capture`, the note
  switch and the page turn; the capture action is the way in and is not repeated
  as an entry that would silently close the panel.

## Alternatives rejected

- **Keep the flat list and only filter harder.** It is what `0055` did. The
  `Always` block is not a mode command, and no filter can make `Delete comic…`
  belong to a frozen page without a frequency split.
- **Rebuild the six groups.** Rejected in `0055` after use: every command is two
  clicks and the group titles are a second menu tree to keep in step. One `More`
  bucket costs a second click only on the commands that are rare by definition.
- **Put the mode's own rare commands nowhere.** They are still reachable from
  the menu bar and the keys, but the right click is where the reader works; the
  `More` submenu keeps them beside the mode instead of sending the reader away.
- **Show every remaining pane action in `More`.** The actions of a mode the
  reader is not in, and the ones the mode refuses, would come back greyed or as
  silent no-ops. `More` is a curated rare set, not the old list.

## Consequences

- W110 carries the modes, the first-level lists, `More` and the session block.
  `thePageMenuIsOneFlatList` becomes `normalBrowsingKeepsTheWholePageMenu`;
  `cutModeOnlyOffersThePlanCommands`,
  `webtoonBrowsingKeepsTheStripCommandsFirst` and
  `ocrModeOnlyOffersTheCaptureCommands` are new; `comparisonMenusOfferTheTools`
  gains the same checks.
- A new action has to be given a group and, if a mode needs it at the pointer, a
  place in that mode's first level or its rare set. `More` is built from the
  group, so a new generic action needs no per-mode edit.
- The `More` string and `Leave OCR capture` need the three fork locales
  (`zh_CN`, `zh_TW`, `zh_HK`).
- The tool window keeps its place, its fade and its rows; the menu is still the
  only surface that appears at the pointer.

# 0065 - The manual cut switch is a reader action

Date: 2026-12-12
Status: accepted; it adds `W122`.

## Context

The manual cut is entered from the panel's `Manual cut` button, from the page
menu and from the View menu. The panel only exists while the processing mode is
on, and the menu entry is a pointer trip, so a reader who is cutting a page has
no key to step in or out of the session. The reader asked for `Shift+X`, and for
the key to be changeable like every other reader key.

The comparison used `Shift+X` twice in its history: first for swapping the two
comics, later for leaving it. It now uses `Shift+O` and `Shift+K`, so the key is
free in the current defaults, but a value stored by an older build would still
sit in `YACReader.ini` and would collide with the new switch.

## Decision

- `drawLineAction` is the one owner of the switch. It carries
  `WEBTOON_MANUAL_CUT_ACTION_Y` in its data and in the default shortcut table
  (`Shift+X`), exactly like the other reader actions.
- It is registered in the `Reading` group of the shortcut editor, so the key is
  listed, rebindable and part of the conflict check. A hard-coded key would be
  none of those.
- The panel does not read the shortcut settings. `MainWindowViewer` pushes the
  action's current key on `QAction::changed` to every pane, and `Viewer` hands
  it to `WebtoonTools::setManualCutKey`, which puts it in the button's tooltip
  and in one short help sentence. Pushing from the action, not from the
  settings file, is what makes a rebind visible before the editor writes it.
- The button keeps the label `Manual cut`; the key lives in the tooltip and the
  help. The label is what the layout and the tests name.
- The switch stays disabled while no sliced webtoon is on screen. A start that
  is refused (continuous scroll, a turned page, no cut table) unchecks it and
  shows `webtoonLineCutNotice()` instead of leaving a checked switch over a
  session that never opened.
- `ShortcutsManager::migrateCompareShortcuts()` drops a stored `Shift+X` from
  the two compare actions once, guarded by a marker, so an old comparison key
  cannot make the new switch ambiguous. Any other stored compare key is kept.

## Alternatives rejected

- A `QShortcut` inside `Viewer`: it would not appear in the editor, would not be
  conflict-checked, and the page menu and the F1 guide would not show it.
- Reading `YACReader.ini` from `WebtoonTools`: the panel would depend on the
  settings and on `shortcuts_reader`, which its own test target does not link.
- Putting the key in the button text (`Manual cut (Shift+X)`): the label is the
  identity of the button in the layout and in two test suites, and a longer
  label would change the panel's size.
- Rewriting the long help paragraph: a separate short sentence leaves the
  existing translations of that paragraph valid.
- Not migrating the old compare values: only readers who had rebound the
  comparison would notice, and they would notice as a key that does nothing.

## Consequences

`W122` holds the behaviour; `theManualCutSwitchIsTheSameEverywhere` and
`theManualCutButtonNamesItsKey` hold it. The one new translatable string is the
help sentence `Manual cut key: %1`.

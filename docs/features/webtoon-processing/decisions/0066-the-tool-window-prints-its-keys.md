# 0066 - The tool window prints its keys

Date: 2026-12-12
Status: accepted; it adds `W123`.

## Context

The reader's tool window is a flat surface of buttons, and several of them are
run by a key: the manual cut (`Shift+X`), undo and redo (`Ctrl+Z`,
`Ctrl+Shift+Z`), the save key (`Ctrl+S`) and the delete key of a selected line.
Only the manual cut named its key, and only in its tooltip and in the help
paragraph at the bottom, which starts folded. A reader who does not already
know a key has no way to find it, and the comparison's side column already
solves the same problem: its tiles carry the name on top and the key under it.

The keys are not equally movable. The manual cut and the save key are actions
of the shortcut editor; undo and redo are not listed there because cut mode
already owns `Ctrl+Z` / `Ctrl+Shift+Z`, and the editor refuses a duplicate
binding. The delete keys exist only while the manual cut is open and are not in
the editor at all. So the panel cannot offer one "bind this" gesture for all of
them - it can only show what the window has.

## Decision

- Every tool tile is two lines: its name, and the key that runs it. A tool
  without a key keeps an empty second line of the same height, so the tiles of
  a row stay level and nothing reads "unbound".
- The panel stays a view. `MainWindowViewer::webtoonKeyHints()` builds a map of
  button object name to key from the actions (`QAction::shortcut()`, in
  `QKeySequence::NativeText`) and `pushWebtoonKeys()` gives it to both panes.
  `WebtoonTools::setKeyHints()` only writes the text.
- The map is pushed when an action changes, when the save key's setting
  changes, and when a pane is set up. Pushing from the action, not from the
  settings file, is what makes a rebind visible before the editor writes it.
- The one save key is printed on the button it will run: `Save and stay` when
  the setting keeps the session open, `Save and exit` when it leaves. The other
  button keeps its name and loses the key, so `Ctrl+S` never appears twice.
- The delete key is printed as the native name of `Delete`; the tooltip of the
  tile names `Backspace` too, which does the same thing.
- A name that follows the state (`Whole page` / `Current cut`, `Preview` /
  `Back to page`, `Disable this cut` / `Use this cut again`) is set on the name
  label, not on the button: the button carries no text of its own any more.

## Alternatives rejected

- Appending the key to the button text (`Redo  Ctrl+Shift+Z`): a long chord
  widens the button and the window, and the key would read as part of the
  action's name instead of as the key that runs it.
- Keying only the remappable tools: the history keys are the ones a reader
  presses most while cutting, and the delete key is invisible otherwise.
- Reading the shortcuts in `WebtoonTools`: its test target does not link the
  shortcuts reader, and the panel would then hold a second copy of the key that
  can drift from the action.
- Registering undo and redo in the shortcut editor: the editor refuses a
  duplicate, and cut mode's own undo already owns the default chord.
- A rich-text button label: `QPushButton` does not render rich text.

## Consequences

`W123` holds the behaviour; `theToolsNameTheKeysThatRunThem`,
`theManualCutSwitchIsTheSameEverywhere`, `theSaveKeySavesAndStaysOrLeaves` and
`webtoonUndoAndRedoTheUserLayer` hold it. The tiles are taller than the old
buttons, so the panel's stored size is dropped once by the content revision.
No key is added to the shortcut editor by this change.

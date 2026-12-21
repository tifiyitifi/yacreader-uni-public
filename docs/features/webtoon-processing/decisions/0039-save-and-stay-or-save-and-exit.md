# 0039 - Save and stay, or save and exit

Date: 2026-11-21
Status: accepted

## Context

The manual cut had one save button, `Save and exit`, and one way to write the
layer without leaving: `Ctrl+S`. The reader asked for two buttons that name
their outcome, and for the key's outcome to be a setting: save and stay, or save
and exit.

The save key is shared by every mode of the reader (`SAVE_ACTION_Y`), so the
manual cut cannot have a key of its own. What it can have is a setting that says
what the key does there, and a panel button for each outcome.

## Decision

- The drawing page has `Save and stay` and `Save and exit`. Both write the
  layer with the cut data; only the second leaves. `Save and stay` is disabled
  while the session is clean, because there is nothing to write; leaving is still
  possible.
- `WEBTOON_CUT_SAVE_AND_EXIT` (false by default) decides what `Ctrl+S` does in
  the manual cut. The default stays `Save and stay`, which is the behaviour the
  key had.
- `MainWindowViewer::updateSaveActionState` enables the key when the session is
  dirty **or** the setting says save and exit: a clean session still has a cut to
  leave, and the key must be able to leave it.
- The key is dispatched in `saveCurrentContext`, the same one place every mode
  dispatches its save. The tooltip names the current outcome.
- The options dialog offers the two outcomes as radio buttons; changing one
  writes the setting and refreshes the action.
- An explicit `Save and exit` never asks about unsaved work: the reader named
  the outcome. The prompt of `0040` is for the implicit exits.

## Alternatives rejected

- Give the manual cut its own key: the shortcut editor refuses a duplicate and
  the reader already knows `Ctrl+S` as the save key.
- Always save and exit: a reader editing a long page wants to write a draft and
  keep working.
- Make the button the setting too: the setting is about the key; the buttons are
  the two outcomes, always available.

## Consequences

- The two buttons and the key all reach `Viewer::saveWebtoonUserMarks` or
  `Viewer::finishWebtoonLineCut(true)`, so the stores and the browsing history
  see one save, not three.
- A clean session with save and exit set leaves with no writing and no history
  step, because the snapshot is the one already stored.

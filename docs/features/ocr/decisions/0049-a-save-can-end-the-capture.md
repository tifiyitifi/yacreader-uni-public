# 0049 - A save can end the capture

Date: 2026-12-05
Status: accepted

## Context

Capture is usually a run: draw a rectangle, read it, save it, turn the page,
draw the next one. The save card (`0048`) names the file and puts `Exit OCR
capture` on its default button, so leaving after every file costs one Enter.
A reader who always leaves that way pressed the same key after every save, while
the card told them nothing they did not already know.

The other reader, the one who saves several captures from the same page or moves
on to another page without leaving, still needs the card and its `Open file` /
`Show in folder` actions.

## Decision

- The workspace carries a switch, *Leave capture mode after saving*, stored as
  `ocr/exitAfterSave` with the folder, the template and the other capture
  settings. It is off on a fresh profile, so the card and Enter stay the
  documented way out.
- A **written** capture with the switch on skips the card and takes the same
  `closed` route the card's exit button takes: the card is hidden, the workspace
  is hidden and the window leaves the capture mode.
- A **refused** save ignores the switch: the mode stays, the card stays, and the
  reason it names can be read and fixed where the rectangle is.
- The file still has to be named, because the card that would have named it is
  gone. `MainWindowViewer` connects `Ocr::Controller::saved` and shows the file
  name in a notice when the workspace has already left.
- The switch is read and written by `Ocr::Panel`, the owner of the other capture
  settings; the controller and the window do not keep a second copy.

## Alternatives rejected

- Making `Exit OCR capture` the default without a card. The card is also the
  report of a rename and the way to the file; removing it for every reader is a
  larger change than the one the switch asks for.
- Leaving through a timer on the card. A card that disappears while it is being
  read is worse than one extra click, and the timer would still have to be
  guessed.
- Ending the capture in `writeCrop()`. The controller would then own a widget
  decision, and the panel could not be tested without a working recognizer.
- A settings-dialog checkbox. The point is a switch that is at hand while the
  reader is capturing; the panel is where the Save button is.

## Consequences

- `N30` names the rule; `aSaveThatLeavesCaptureModeEndsTheWorkspace` and
  `aFailedSaveKeepsTheCaptureAndTheCard` hold it.
- The save card keeps its own rules (`N25`, `N26`) unchanged for the switch-off
  path, which is still the default.
- A written capture with the switch on is reported by a notice rather than the
  card, so the file name is still visible; the folder is in the panel settings
  and the notice names the file alone.

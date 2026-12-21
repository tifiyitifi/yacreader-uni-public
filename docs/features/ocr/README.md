# OCR

The reader's recognition surfaces: the capture workspace, where the reader draws
a rectangle and reads it, and the dialogue note, which reads a page the reader
turned and writes what it says above the drawing.

Build, packaging and release notes live in `INSTALL.md`, `AGENTS.md` and
`CHANGELOG.md`, not here.

## What is here

| Path | Holds | How it is maintained |
| --- | --- | --- |
| `design.md` | The current truth: the one recognizer, the upright unit, the note's trigger and its place | Rewritten in place; only one version exists |
| `rules.md` | The case register: one row per rule the feature must hold, with the fixture that holds it | Edited in place; a rule that stops being true is superseded, not deleted |
| `recurrences.md` | The complaints that return (R) and the couplings (C) that make one fix break another | Edited in place; a row is added when a defect comes back a second time |
| `decisions/` | One record per decision that changed *what counts as correct* | Append-only; a superseded record keeps its text and gains a pointer |
| `testing.md` | The gates: fixtures, the reader, the eye; how to run each | Edited in place |

## What the reader sees

- **Turn a page and the note reads it.** A page manga, a spread, a whole webtoon
  page or a slice, turned by the View menu or the processing window, gets a note
  above the drawing with the dialogue the recognizer found. The note sits in the
  gap above the page, or just below the top edge when the gap is too short; it
  never moves the artwork.
- **The card appears before the answer.** It is a small card with a header that
  names the page or slice and the turn, the recognised lines at a readable size,
  and a progress row that says how many tiles are done and how long is left. It
  does not cover the processing window or the page label.
- **"Nothing" is an answer.** A page the recognizer finds no words on keeps its
  card and says so; it is not read off for the session, so turning back asks
  again.
- **The note follows the unit.** Turning back to an upright page hides it.
  Turning the same page back shows the same text again without reading it twice.
- **The words are the reader's.** The card's text can be selected, corrected and
  copied (the selection, or all of it); *Recognize again* drops the answer kept
  for the unit and reads it once more. An edit lives only in the card: leaving
  the page or reading it again starts from the recognizer's answer.
- **The reader's place is kept.** A dragged card keeps its place as a fraction
  of the window, so a larger or smaller reader puts it in the same relative
  spot; a double click sends it back to the gap, and Esc puts it away for the
  page on screen.
- **The note reads the page as drawn.** The recognizer is given an upright image
  — the stored bands of a slice, or the page the render composes without the
  reader's turn. A sideways screen image is never sent.
- **The note has no place in an editor.** The manual cut and its preview, the
  whole-page strip, the source view, a comparison, continuous scroll and the
  capture workspace hide it and cancel the request; the mark mode owns the
  pointer too.
- **The switch is the reader's.** *Note on a turned page* in the View menu
  (Ctrl+Alt+N by default) turns the automatic recognition off and on; it is on
  for a fresh profile.
- **Capture over the tools.** In the processing mode, capture draws its
  rectangle over the page without closing the tool window or leaving the mode.
  A rectangle on a turned page is saved upright: the screen turn is undone before
  the PNG is written, so the text reads the way it was drawn. The capture refuses
  to open while the manual cut or the mark mode owns the pointer, and the
  orientation is locked while it is open.
- **The workspace is a floating panel.** It is dragged by its title, resized by
  its corner, kept inside the reader and remembered as a share of it, so a larger
  or smaller window keeps the same relative place; a rectangle stored by an older
  build is adopted once. While the reader draws, the workspace dims itself to let
  the page through — that is not the shared fade, and the workspace never fades.
- **A save reports itself where the file is.** The card after a capture names the
  PNG and its folder and offers Open file and Show in folder; after a rename it
  also says which name was taken. Enter runs the focused button, which is Exit
  OCR capture by default, so the capture ends without leaving the page first.
  Arrows move the focus, Esc closes the card alone, and a click elsewhere or any
  other key dismisses it; a failure keeps the reader in the capture mode and
  focuses Close. A switch under the buttons, *Leave capture mode after saving*,
  ends the capture after every written file instead: the workspace closes and a
  notice names the file, while a failure still shows the card.

## What is not here yet

- The Options dialog has no OCR section for the note switch; the View menu entry
  is the one control for now.
- A crop that spans both halves of a spread is still one page; the capture keeps
  the single-page rule it has in continuous scroll.

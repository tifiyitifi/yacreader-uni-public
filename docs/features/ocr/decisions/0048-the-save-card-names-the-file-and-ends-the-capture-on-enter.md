# 0048 - The save card names the file and ends the capture on Enter

Date: 2026-12-02
Status: accepted

## Context

A written capture was confirmed by a label floating over the reader: one
sentence, the path, and no action. It appeared after every save, including the
failures, and the only ways out were Escape, a click elsewhere or the window
losing activation. The file it announced could not be opened or found from it,
so the reader had to leave the capture, remember the folder and navigate there
by hand.

The label also could not take the keyboard. Capture is a run of saves, and the
gesture that ends a run is Enter, but Enter belonged to the reader and the label
was not part of that decision.

## Decision

- The confirmation is a card, not a label: a `SaveResultPopup` over the reader
  with the file name, the folder and the actions that follow a save.
- A written file offers `Open file` and `Show in folder`; both leave the capture
  mode on, because the reader is still working.
- The default focus is `Exit OCR capture` after a save. Enter is therefore the
  one-key way out of Shift+S, and the card says so through its focus.
- A failure offers `Close` instead and focuses it: the reason is usually fixed
  in the capture mode, so Enter keeps the reader there.
- The arrows move the focus between the visible buttons. Esc closes the card
  alone. Any other key, a press elsewhere, or the window losing activation
  closes it; a press on a button still runs it and a press on the card does not
  reach the page.
- A modifier pressed on its own is not a decision and leaves the card alone. A
  key typed in another window is not consumed.
- The card has no timer. The file name is the result, and a result that
  disappears while it is being read is worse than one extra click.

## Alternatives rejected

- Keep the label and add a hyperlink: a link is not a default button, and Enter
  still could not end the capture.
- A modal `QDialog`: it owns an event loop and blocks the reader, while the
  point of the card is that the page behind it stays usable.
- A toast with a timer: it would hide the rename note and the folder before a
  slower reader had read them.
- Let every key reach the reader after dismissing: a key delivered to a focused
  button can press it on the way out (Space does exactly that), so the dismissal
  consumes the key instead.

## Consequences

- `writeCrop()` passes the written path; the card no longer parses it out of a
  sentence, and the rename note names the file that was already there.
- N25 and N26 name the rules; `aSavedCaptureCardOffersItsFileAndTheWayOut`,
  `aSaveCardDismissesOnAnyOtherKeyOrPress` and
  `aSaveCardLeavesCaptureModeOnEnter` hold them.
- The page behind the card is still live, so the next click is one decision:
  dismiss the card and do what the click was aimed at.

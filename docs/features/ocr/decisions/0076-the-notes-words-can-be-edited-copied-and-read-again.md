# 0076 - The note's words can be edited, copied and read again

Date: 2026-12-18
Status: accepted

## Context

The note painted its answer with a `QTextDocument`. Ctrl+C copied all of it, and
only when the card itself had the focus; there was no way to select one line,
fix a misread character, or ask the unit to be read again. A wrong answer meant
turning away and back, and an answer with no words could only be retried the
same way. The capture workspace already edits and saves text, but the note is
the surface over the page, where the reader is looking.

## Decision

- The words are a real text field laid over the painted card; the card's ground,
  header and progress stay painted. The header and the empty space remain the
  surface that drags the card.
- Copy copies the selection, or all the words when nothing is selected.
- *Recognize again* drops the provider's answer for the unit on screen and
  requests that unit once more. It is disabled while a recognition runs, and
  while no unit is named.
- Edits are local to the card. Leaving the unit, or reading it again, replaces
  them with the recognizer's answer; nothing is saved.
- Esc in the field dismisses the card, as Esc on the card does.

## Alternatives rejected

- Keep the painting and add a context menu: no selection, no correction, and a
  copied line would still be the whole answer.
- Make the whole card a text editor: dragging and the card's own Esc would be
  lost to the field.
- Save the edits: the card is not a document, and the capture workspace is the
  surface that writes text to a file.
- Re-recognise by leaving the unit and returning: it loses the reader's place
  and hides what the button is for.

## Consequences

- N34 and N35 name the rules; `theNoteTextCanBeEditedAndCopied`,
  `theNoteCanBeReadAgain` and `aReadAgainDropsTheAnswerKeptForTheUnit` hold them.
- `Webtoon::DialogueProvider` grows an `invalidate()` seam the viewer calls; the
  cache stays keyed by unit, never by rotation.

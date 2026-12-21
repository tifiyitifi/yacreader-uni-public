# 0047 - The dialogue is read upright and shown in the page gap

Date: 2026-11-23
Status: accepted
Moved from `webtoon-processing/decisions/` when the note was widened from a
turned slice to any turned displayed unit.

## Context

Turning a very long slice sideways is how a webtoon fits a screen, but the
dialogue is sideways with it. The stored page is still upright, and the
recognizer reads upright text best. The reader also has a surface that is
already there: the space between the top of the page and the top of the view,
left by the page being centred.

The reader had a `RotatedTextPanel` and a `DialogueProvider` seam, but no
provider, so the panel never appeared. A second OCR path for this one surface
would have duplicated the worker, the model choice, the tile progress and the
stale-answer rules the capture panel already owns.

## Decision

- One recognizer for both entries: `Ocr::Service` owns the worker and the models,
  and the capture panel and the note provider both call
  `Ocr::Recognizer::request`.
- The note is not limited to a slice. A page manga, a spread and a whole webtoon
  page are read from an upright image the render composes with no page transform
  and no view rotation; a slice keeps its stored bands. The turned picture on
  screen is never sent to the recognizer.
- Requests are debounced, so a fast page turn starts one recognition, not one per
  step. The answer is cached by the unit (the pages or the bands, never the
  rotation) and shown again without the worker.
- A late answer is dropped by the token: the panel and the page have to describe
  the same unit.
- The note is centred in the gap above the page. When the gap is shorter than the
  note, it is pinned to the top and may cover the page's upper edge; the artwork
  is not moved or scaled to make room.
- The default place is the gap, not a fixed corner. A reader who drags the note
  takes over the place; a double click returns it to the gap.
- The note is hidden where there is no single displayed unit or where another
  mode owns the pointer: the source view, the whole-page strip, the manual cut
  and its preview, the comparison, continuous scroll, capture mode and the mark
  mode.
- The automatic recognition is a setting, `OCR_NOTE_ON_ROTATE`, on by default and
  reachable from the View menu.

## Alternatives rejected

- Read the image on screen: it is the sideways one, and the recognizer would have
  to undo a transform whose exact composition is the reader's state.
- Show the text over the artwork: the panel exists so the drawing stays visible;
  only a gap too short for it is allowed to overlap.
- Put the text in the floating control panel: that panel is the mode's controls,
  and the reader would have to look away from the page.
- Recognise every page, turned or not: the note is for a page whose screen
  direction and whose text direction disagree.
- A separate worker for this surface: two processes, two model caches and two
  progress rules for the same work.

## Consequences

- The capture panel and a turned unit show the same tile progress and share the
  same cached worker.
- The default place follows the page; a manual place is stored like the other
  floating panels.
- N1-N8 name the rules; `aTurnedPageShowsTheDialogueNote`,
  `aTurnedSliceShowsItsDialogueOverThePageGap`,
  `theDialoguePanelSitsInTheGapAboveThePage`, `theWorkerReportsEachTile` and
  `anUprightImageIsRecognisedAndKeptByItsUnit` hold them.

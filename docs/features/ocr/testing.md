# OCR - testing

| Gate | Question | Cost |
| --- | --- | --- |
| Fixtures (`ctest`) | does each named rule still hold, and does the suite pass | seconds |
| Reader | does the note appear on a page the reader turned, and only there | one session |
| Eye | is the note in the gap, readable on the page, and not over the drawing | one session |

## 1. Fixtures

```
ctest --test-dir build-debug -R "ocr_capture_settings_test|ocr_note_test|ocr_window_test|main_window_viewer_test" --output-on-failure
```

- `ocr_capture_settings_test` holds the shared settings and folder resolution:
  `theReaderSettingsPathIsTheReadersIniFromEveryApplication`,
  `theDefaultCaptureFolderFollowsTheLibraryOwnership`,
  `aChosenFolderOverridesTheLibraryDefault`,
  `theCaptureSettingsRoundTripAndKeepTheirDefaults`,
  `theLibraryWritesTheFileTheReaderReads`,
  `savingOnlyTheChangedSettingLeavesAnExternalWriteAlone` and
  `theNoteSwitchDefaultsOnAndRoundTrips`.

- `ocr_note_test` holds the provider and the card: the bands of a slice, the
  upright image of a page unit, the cache by unit, the late answer, progress and
  the note's place. `anUprightImageIsRecognisedAndKeptByItsUnit` is the page
  route; `aTurnedSliceIsRecognisedFromItsStoredBands` is the slice route;
  `anEmptyAnswerIsAskedAgain` holds the "no answer is not a fact" rule.
  `aHugeUnitIsRecognisedFromABoundedImage` holds the size bound: the recognizer
  is handed a scaled image, not the whole strip.
- `ocr_note_layout_test` holds the placement rule alone: the page gap, the
  top inset and the tool window the card keeps clear of
  (`theDialoguePanelStaysClearOfTheToolWindow`).
- `ocr_note_test` also holds the card itself: `theNoteIsAtLeastAReadableSize`
  (the 280 x 96 floor and the 15 px body), `aNoteWithNoDialogueStaysOnScreen`,
  `escapeDismissesTheNote`, `escapeInTheTextDismissesTheNote`,
  `aNoteKeepsItsPlaceInAnotherWindowSize` (the fraction, not the pixels),
  `theNoteTextCanBeEditedAndCopied` (the words are a field: an edit is what Copy
  puts on the clipboard), `theNoteCanBeReadAgain` (the card asks once, and not
  while a recognition runs) and `aReadAgainDropsTheAnswerKeptForTheUnit` (the
  provider asks the recognizer instead of answering from its cache).
- `ocr_result_layout_test` holds the reading order:
  `stackedLinesKeepTheirOrderBesideBigSoundEffects` gives three centred lines
  and larger sound effects between them, and checks the lines still read top to
  bottom.
- `ocr_models_test` holds the model store: `aFailedManifestWriteKeepsTheReplacedModel`
  makes the manifest path unwritable and checks that the model it named is still
  there, the failed import left nothing behind, and a later successful save still
  writes the replaced entry the manifest names.
- `ocr_window_test` also holds the panel staying in step with the library:
  `theCapturePanelReloadsSettingsChangedOutsideIt` changes the reader's settings
  externally, shows the panel again and checks the folder, template, conflict
  policy and exit switch were read again;
  `theCapturePanelSavesOnlyTheSettingChangedInIt` changes the conflict policy
  externally while the panel is visible, edits the path limit in the panel, and
  checks the external conflict policy survives and the limit was written.
- `library_window_test` holds the library's OCR page:
  `theLibraryOptionsOfferTheReadersOcrSettings` reads the default folder label,
  edits every OCR setting and the note switch, opens the model manager, saves and
  checks the reader's `YACReader.ini`; `theLibraryOcrPagePicksUpSettingsChangedByTheReader`
  changes the file while the dialog is closed and checks the fields reload on the
  next open.
- `ocr_window_test` also holds the end of a save:
  `aSaveThatLeavesCaptureModeEndsTheWorkspace` turns the switch on, saves and
  checks the workspace is gone, then turns it off and checks the card is back;
  `aFailedSaveKeepsTheCaptureAndTheCard` checks that a refusal keeps both.
- `main_window_viewer_test` also holds the About dialog:
  `knownIssuesListTheSynchronousOcrStop` checks that the Known issues page is
  visible and names the OCR stop limitation under its fixed number.
- `ocr_window_test` holds the capture workspace, which shares the recognizer:
  `aTurnedPageIsCapturedUpright` turns a page, captures a rectangle and checks
  that the crop comes back upright and that the orientation is locked;
  `theCaptureWorkspaceKeepsItsPlaceAcrossReaderSizes` holds that its place is a
  share of the reader, and `theCaptureWorkspaceAdoptsTheOldGeometryOnce` that a
  rectangle written by the old build is read once.
- `ocr_block_geometry_test` holds the outline and the kept answer alone:
  `aCropMapsBackOntoTheDisplayedPage` maps a point through every quarter turn
  and the mirror and checks it against `QImage::transformed` itself;
  `theOutlineFollowsTheZoom` maps a block into a resized viewport;
  `theTextInsideASmallerSelectionIsKeptWithoutRecognition`,
  `aLineCutByTheNewEdgeIsRecognizedAgain` and
  `aSelectionOutsideTheRecognizedAreaIsNotReused` decide when the worker can be
  skipped.
- `ocr_window_test` also holds the wiring of the reuse:
  `aShrunkSelectionKeepsTheAnswerWithoutTheWorker` shrinks an answered rectangle
  and checks the panel is not busy and says the answer was kept, and
  `theOverlayDropsItsTextBoxesWithTheSelection` keeps the outline state with the
  selection.
- `ocr_window_test` also holds the late answer: `aLateRecognitionForThePreviousPageIsDropped`
  turns the page while a recognition runs, checks the answer leaves the new page
  unrecognized, and checks a pending save for the old page neither asks nor
  writes a file.
- `ocr_filename_template_test` holds the name fitting:
  `longComicNameKeepsTheRecognizedText` and
  `theComicNameIsShortenedInTheMiddle` check the text survives and both ends of
  the comic name do; `aFittingNameIsNotShortenedByBalancing` checks nothing is
  touched under the limit; `capturesWithDifferentTextShareOneComicDirectory`
  checks the directory is the same for two captures of one comic;
  `theSwitchOffReportsAPathThatWasTooLong` checks the old left cut and refusal
  return with the switch off and the limit field still applies.
- `ocr_window_test` also holds the controls and the save:
  `theCaptureFolderPlaceholderNamesTheRealDefaults` checks the reader panel's
  empty folder field names the hidden capture folder and the Pictures folder
  outside a library, not a fixed `.yacreaderunilibrary/img`;
  `theLongNameSettingsAreRemembered` checks the default (on, 240), the stored
  values and the preview refresh signal; `aLongNameKeepsTheRecognizedTextWhenSaved`
  saves a capture from a template that repeats `{comic}` past the limit and
  checks the warning names the limit, the path fits and the written file still
  ends with the recognized text.
- `main_window_viewer_test` holds the window: `aTurnedPageShowsTheDialogueNote`
  opens a page manga, turns it, finds the note and the image request, turns it
  back and checks the switch; `aTurnedSliceShowsItsDialogueOverThePageGap` keeps
  the slice route and the manual cut hiding the note;
  `aTurnedPageShowsTheNoteWhileItWaits` holds the card before the answer,
  `aTurnedPageWithNoDialogueKeepsTheNote` the empty answer, and
  `theNoteStaysClearOfTheToolWindow` the side-by-side layout with the tools.

## 2. The reader

- turn a page manga with the View menu: the note appears in the gap and the
  drawing does not move;
- turn it back: the note goes;
- turn a slice sideways in the processing mode: the note reads the stored rows,
  and the manual cut hides it;
- turn a slice of a strip thousands of rows tall: the card appears at once and
  the window stays responsive while the worker prepares the image;
- a spread: turn it, the note reads both pages as they were drawn;
- the note switch off: a turn starts nothing;
- capture in the processing mode: the tool window stays on screen, and leaving
  the capture leaves the mode as it was;
- capture a rectangle on a turned page: the saved PNG is upright;
- open the library's Options dialog and its OCR page: the current library's
  default capture folder is named; *Open folder* opens it, or the chosen folder
  when one is entered; *Use default* clears the folder; save a change and check
  the next Shift+S capture starts with it;
- capture a rectangle over text: each recognized line is outlined with a dashed
  rectangle inside the selection, the outlines stay on their lines when the page
  is zoomed or the window resized, and they go when the rectangle is dragged;
- shrink the rectangle to keep only part of the outlined lines: the text keeps
  the lines still fully inside and the status says it was kept, without the
  progress bar; cut a line with the edge and it is recognized again;
- save a capture: the card names the file and its folder, Open file opens it and
  Show in folder selects it in the file manager, and Enter on the default Exit
  OCR capture leaves the capture mode;
- use a long comic name with *Fit long file names automatically* on: the warning
  line says the name was shortened to fit 240 characters, the preview keeps the
  recognized text and both ends of the comic name, and the save writes that name;
  switch the fit off: the old refusal comes back over the limit and the left cut
  returns under it, and changing the path limit refreshes the preview;
- switch *Leave capture mode after saving* on and save: the workspace closes by
  itself, a notice names the file, and the next Shift+S opens on an empty
  capture; a refused save still shows the card with the mode on;
- save again: Esc closes the card and stays in capture mode, an arrow moves the
  focus, and any other key or a click elsewhere closes it;
- the save card with the mouse: Open file opens the PNG, Show in folder selects
  it in the file manager, Exit OCR capture leaves the capture mode, and a click
  on the card's own ground leaves the card up;
- a turn with the recognizer still working: the card is already there, with the
  page or slice named in the header and a progress row;
- a page with no words: the card stays and says so, and turning back asks again;
- a drag, then the window resized: the card stays in the same relative place;
- correct a misread line in the card, press Copy and paste it elsewhere;
  Recognize again reads the unit once more and replaces the edit;
- Esc: the card goes, and the next turned page brings it back.

## 3. The eye

- the note is centred in the gap, not over the drawing, when the page leaves
  room;
- a short gap pins it just below the top edge and the first line is still
  readable;
- the card is a card: a rounded dark surface, a 15 px body, a header that is not
  elided, and a progress row with the time left;
- it is laid out beside a visible tool window and beside the page label, never
  under them;
- on a light and a dark page the card's ground and text keep their contrast.

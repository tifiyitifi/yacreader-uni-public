# OCR - design

One recognizer, two surfaces: the capture workspace and the note over a turned
page. `rules.md` is the contract; this file is how the code meets it.

## The pieces

```
Ocr::Service               one worker, the models, one queue
Ocr::NoteProvider          the note: bands or an upright image, debounce, cache
Ocr::NotePanel             the note's surface, a card over the page
Webtoon::DialogueProvider  the seam the view talks to
```

The note kept the names of the slice it first read (`WebtoonOcrProvider`,
`RotatedTextPanel`) until `2026-11-24`; it now answers a page manga's turned
page as well, so the vocabulary follows the behaviour.

## What the note reads

`Viewer::updateNote()` asks the render for the displayed unit:

- **A slice in the processing mode**: `Render::sliceBandsOf()` gives the bands
  in stored coordinates, and `Webtoon::composeUprightSlice()` stacks them. The
  rows are the drawing's, so a re-cut keeps them valid. The render never
  composes a slice itself: `Render::uprightDisplayedUnit()` only ever returns
  pages.
- **Anything else**: `Render::uprightDisplayedUnit()` returns the file page, or
  the pair of a spread, decoded from the source and composed with no page
  transform and no view rotation. It is the image `PageRender` would produce with
  the reader's turns removed.

`Render::displayedUnitKey()` names the unit for the cache: the band signature, or
`pages:<first>[,<second>]`. The rotation is deliberately not part of the key: the
same page turned another way is the same text, and the answer is still valid.

The image is prepared off the UI thread. The bands, or the upright image the
render composed for a spread, are taken on the UI thread because the decoded page
cache belongs to it; the crop, the stack and the scale run on a worker through
`QtConcurrent`. Nothing is composed until the slice's picture is on screen
(`Render::currentPageHoldsCurrentSlice()`), and `Render::currentPageReady` asks
again: a turn during a load waits instead of decoding the strip on the way in.

The result is bounded by `Webtoon::kMaxRecognisedPixels` (four megapixels; see
`composeUprightSlice()` and `boundedForRecognition()`). An 800 x 9633 strip
becomes about 576 x 6942, which keeps its text readable and stops the note from
handing the worker a strip it would only shrink again. The bound is an area and
not a long side because a strip scaled to 2000 rows is a thumbnail.

## Reading order

The words are ordered before they are shown, by `Ocr::sortBlocks()`. A result
whose boxes are mostly tall reads as vertical text: columns right to left, blocks
inside a column top to bottom. Anything else reads as rows, top to bottom, and
blocks inside a row left to right. A mixed page keeps the dominant group's order
and appends the other group. The choice defaults to vertical when the counts tie,
because vertical Japanese is the primary case.

How close two boxes must be to share a row (or a column) is decided by the
smaller of the two, not by a page-wide average: a large sound effect beside small
dialogue is as close as the dialogue allows. With an average, a few big boxes made
the row band tall enough to chain several stacked lines into one row, and the row
was then read from its left edge - centred lines came out longest first, bottom
to top (N33).

## When the note is on screen

The note needs one displayed unit and the pointer for itself:

- a comic is loaded;
- the source view, the whole-page strip, a comparison, continuous scroll and the
  capture workspace are off;
- the manual cut and the mark mode are off;
- `OCR_NOTE_ON_ROTATE` is on;
- the displayed unit is turned: `imageRotation` (the reader's view rotation) or
  the page-level transform, or a slice mark.

Otherwise the panel is cleared and the request cancelled. A late answer is
dropped by the token.

## Where the settings live

The capture settings remain under their existing keys in the reader's
`YACReader.ini`: `ocr/outputDirectory`, `ocr/fileNameTemplate`,
`ocr/conflictPolicy`, `ocr/autoConversion`, `ocr/textFontSize`,
`ocr/exitAfterSave`, `ocr/balanceFileName`, `ocr/pathLengthLimit`, and the
note's `OCR_NOTE_ON_ROTATE`. `YACReader::OcrCapture` in `common/ocr/` owns their
defaults, normalization and reading/writing. The reader's Shift+S panel has
every control it had; the library Options OCR page edits the same values without
taking the panel away or moving the keys.

The library is a separate process, so it resolves the reader's settings file
from its own application data location instead of using its own
`YACReaderLibrary.ini`. Its Save writes only fields that differ from what it
loaded, so another process's edit is not overwritten. The Shift+S panel reloads
the capture settings when it is shown again and keeps that loaded copy as its
own baseline, so it writes only the fields the reader changed in the panel; an
edit made in the library reaches the next capture in an already running reader,
and one made while the panel stayed visible is not overwritten by a later panel
edit to another field.

The capture folder is one global override: non-empty applies to every capture,
empty follows the comic's library through `defaultOutputDirectory()` —
`.yacreaderunilibrary/img` for a library Uni owns, `.yacreader-ocr` for an
official-only library, `Pictures/YACReader OCR` for a file outside a library.
The library page names the current library's default, resolves the chosen or
default folder for *Open folder*, creates it when absent, and clears the
override to return to the default. The empty folder field's placeholder in
both the library page and the reader panel names those defaults instead of one
fixed folder.

The OCR model catalog and manager (`Ocr::ModelStore`, `Ocr::ModelManagerDialog`)
live in shared common code. Both applications open the same manager; its user
models and active-model keys are resolved from the reader's settings location
so the library and reader see the same catalog.

## Capture over the page

The capture is a workspace over the page, not a reading mode: entering it does
not leave the processing mode and the tool window stays where it is. It is
refused while the manual cut or the mark mode owns the pointer, and while it is
open the orientation is locked so the rectangle does not move under the cursor.

`Viewer::ocrSelectionImage()` crops the picture on screen first, then inverts
`Render::displayedUnitTransform()` — the view rotation over the page or slice
transform — so the PNG is the upright region the reader selected. A rectangle
inside a spread is still a single page, the same rule continuous scroll uses.

The workspace itself is a `Panels::FloatingPanel` (`N20`): the title is a
`PanelDragHandle`, the corner grip resizes it, and the place is a share of the
reader under the layout id `ocr.panel`. `setFadeEnabled(false)` keeps the base
class from adding its fade, because the workspace already has an opacity effect
of its own: the one that dims it while the rectangle is being drawn. The old
`ocr/panelGeometry` rectangle is read once and turned into a fraction plus a
size; the splitter remains content state under `ocr/panelSplitter`.

### The outline and a kept answer

The answer already carries one quadrilateral per text line (`Ocr::Block.box`),
and the pipeline offsets every tile back into the crop's coordinates. The
capture draws them as dashed rectangles inside the selection
(`SelectionOverlay::setTextBoxes`), beside it rather than instead of it: the
solid rectangle keeps its eight handles, the dashed ones only say which lines
were read.

The crop is the upright region, while the page may be turned, so the outlines
are drawn through the mapping that produced the crop: `Ocr::CropMapping` holds
the displayed rectangle the crop came from, the upright crop's size and the turn
between the two. `ocr_block_geometry` maps a block through it and scales it into
the viewport, so a zoom, a scroll or a window resize moves the outlines with the
page. The turn is a quarter rotation or a mirror, so the mapping is exact; the
shift `QImage::transformed()` adds when it moves the picture to the origin is
part of it, and the suite checks the mapping against the transformed image
itself rather than against a second formula.

The same mapping decides whether a new selection can keep the answer (`N32`):
it can when the selection lies inside the rectangle the answer was read from
and no block crosses the new edge, because a block cut in half would keep half
its text. The controller filters the blocks, shows the text and says the answer
was kept, without a request. An answer read from a crop whose long side passed
`maxSide` is never kept: the engine had shrunk it, and a smaller selection could
read text the larger one lost. A page turn, a new rectangle, a different turn or
*Recognize again* drops the kept answer.

### Fitting a long name

The workspace offers *Fit long file names automatically* (`N36`), on for a
fresh profile, with a path limit beside it (240 characters; 120–1000, remembered
as `ocr/balanceFileName` and `ocr/pathLengthLimit`). The template still decides
the layout: a flat `{comic}_p{page}_{text}.png` or a directory such as
`{comic}/p{page}_{text}.png` are both just patterns.

With the switch on, `YACReader::FileNameTemplate::Options::balanceLength` fits a
path over the limit by shortening tag values rather than refusing the save. The
values in `balanceTags` (`comic`, `title` and the metadata the controller fills)
are shortened together to the largest uniform length that fits, so the longest
values give way first and a value in the middle is kept from both ends
(`shortenMiddle`). `{text}` is in `balanceFallbackTags`: it keeps its whole 50
code points while the comic and metadata can still give, and is shortened only
when nothing else is left. Short tags, page numbers, dates, separators and the
extension are never touched. A name that already fits is returned unchanged, and
a path that cannot fit even after shortening (the output folder alone is over
the limit, or a literal in the template is) falls back to the old refusal with
`overPathLimit` set; `shortened` tells the controller to show the warning under
the preview while still offering the save.

A directory component is fitted first, against its own values and a fixed leaf
reserve of 100 characters, so the directory length does not depend on the
current text or page (`N37`): every capture of one comic lands in one folder, and
only an extreme leaf that outgrows the reserve shortens the file name. Every
component is also kept at or below 255 UTF-16 units, the NTFS component ceiling,
even when the limit is raised.

With the switch off (`N38`) the old path runs unchanged: a component is cut from
its left at `maxComponentLength` (120), a path over the limit is refused, and
the limit field is the threshold for both that refusal and a hand-typed name.
The preview shows the same warning line the template errors use, and the manual
override is still refused over the limit instead of shortened because the reader
typed that exact name.

### The save card

`writeCrop()` ends with a `SaveResultPopup` (`N25`), a child of the reader
window rather than of the panel: the page stays visible and the reader stays
live behind it, and the card is raised above the floating workspace. It is built
from the written path, not from the status line: the file name is bold, the
folder is a second line, and a rename names the file that was already there. The
buttons are `Open file` (`QDesktopServices`), `Show in folder`
(`revealInFileManager`) and `Exit OCR capture`, which has the default focus after
a save; a failure swaps the first two for `Close` and focuses it.

The card has no timer and no event loop. The panel's application event filter
(`N26`) gives it the keyboard: arrows move the focus, Enter runs the focused
button, Esc hides the card, and any other key hides it and is consumed. A press
on the card is swallowed, a press on a button still runs it, a press elsewhere
hides the card and is delivered as usual, and deactivation hides it. The filter
sees a mouse event twice: first with the `QWidgetWindow` as the receiver, before
Qt hands the event to the widget under the pointer, then with that widget. Only
the second dispatch names a place, so the press-outside rule ignores a receiver
that is not a widget; otherwise the card closed before its own buttons saw the
click (`R6`). The widget
that had the focus before the card gets it back when the card is dismissed by
the keyboard, unless the exit button ended the capture, so the next save starts
where the previous one did.

`Exit OCR capture` hides the card and the workspace and emits `closed`, the same
route the title-bar close button takes; `MainWindowViewer` then calls
`Viewer::setOcrMode(false)`. `Open file` and `Show in folder` close the card but
leave the capture mode on, because the reader is still working.

The workspace also offers *Leave capture mode after saving* (`N30`), remembered
as `ocr/exitAfterSave` beside the folder and the template. A written capture
then skips the card and takes the same `closed` route at once; the window names
the file in a notice, because the card is gone. The branch lives in
`Panel::showSaveResult()` and only a `success` save takes it: a failure still
keeps the workspace and the card, where its reason can be read and fixed.

## The card

The note is a card of the unit, not a notification of the answer. It is built
from a header, the words, and a progress row:

```
Page 130 · slice 1 · turned 90° left            Recognising 3/8
好不容易
到了入口……
                                             ▓▓▓▓▓▓▓░░░   ~3 s
```

- **Header**, 12 px, 70% opacity: `Viewer::noteTitle()` names the
  page or slice and the turn (page transform and view rotation, separately).
  The state on the right is `Recognising done/total`.
- **Words**, 15 px, line height 155%, one paragraph per recognised block. They
  are a real text field laid over the painted card, not a painting of the
  answer: the reader selects, corrects and copies them, and the card grows with
  an edit. A card with no words, or with a message, keeps the field read-only.
  The card is sized to its words, but never below 280 px wide or 96 px tall: a
  12 px line in a 520 px empty box is what the card replaced.
- **Actions row**, under the words: *Copy* (the selection, or all of it when
  nothing is selected) and *Recognize again*, which drops the answer kept for
  the unit and asks the provider once more. Both are disabled while a
  recognition runs; *Recognize again* is also disabled while no unit is named.
  An edit lives only in the card: leaving the unit or reading it again replaces
  it with the recognizer's answer.
- **Progress row**, 3 px: determinate when several tiles are reported, with
  `~N s` from the elapsed time; one tile keeps the travelling segment. The
  estimate is time-based, so it is the one thing the suites do not assert.
- **Surface**: a dark rounded card (12 px radius, 16 px padding, 235/255 alpha,
  a 1 px light border and a few shadow rings) drawn in `paintEvent`, because the
  page must stay visible through it.
- **Empty answer**: the card stays and says there is no dialogue. An empty
  answer is not cached, so a later visit asks again.

The numbers are the readable floor of the card design: WCAG AA contrast for the
body (`#F2F2F7` on `#1C1C1B` is about 13:1), a 15 px CJK body, and a 44 px-ish
dismiss/close target if one is added. They are exposed as
`Ocr::NotePanel::bodyFontPixelSize()`, `minimumWidth()` and `minimumHeight()`
so a test holds them.

## The place

`Ocr::NotePanel::placeAbove()` centres the card in the gap between the page top
and the view top, `Ocr::noteRect()` keeps 16 px from the page and 12 px
from the top edge of the view, and a gap shorter than the card pins it below that
edge, over the page's upper edge. `Viewer::noteAvoidRect()` hands it the visible
tool windows and page labels, so the card is laid out in the page area beside
them; a narrower area re-flows the words instead of clipping them.

A drag is stored as a fraction of the view (`WEBTOON_TEXT_PANEL_POS_FRACTION`),
because the card is sized by its own text and an absolute point would land
elsewhere after a resize. A double click returns the card to the gap; Esc
dismisses it for the unit on screen.

## Invariants

1. The recognizer never sees the screen rotation.
2. A unit's answer is keyed by its pages or bands, never by the turn.
3. One turn starts at most one recognition.
4. A late answer never lands on another unit.
5. A surface without a single displayed unit has no note.
6. The card is on screen before the answer exists; an answer with no words is
   shown, not swallowed.
7. The card never covers a tool window or a page label the reader can see.
8. One request is in flight: a second waits behind it, and a cancelled wait
   answers nobody.
9. A provider the reader replaces is disconnected both ways: it hears neither
   the answers nor the next book opened.

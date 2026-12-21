# OCR - recurrences

| ID | Symptom | Held by |
| --- | --- | --- |
| R1 | "The note only appears on a webtoon slice; a page manga I turned has none" | N1 |
| R2 | "The note reads the sideways image and the text comes back wrong" | N2 |
| R3 | "Turning back to a page reads it again, and the worker has to finish twice" | N5 |
| R4 | "The note stays over the manual cut" | N6 |
| R5 | "Turning a page of a long strip stalls the window before the note appears" | N19 |
| R6 | "Clicking any button of the save card only closes it, and the three buttons do nothing" | N26 |

## R1 - the slice-only trigger

`updateNote()` used to require `isWebtoonActive()` and a band list.
The page-level orientation has no bands, so the note never arrived. The trigger
is `displayedUnitIsRotated()` and the provider takes an upright image; the slice
path is the special case, not the only one.

## R2 - the rotated bitmap

Sending the composed screen image would make the recognizer undo a transform it
does not own (the view rotation, the page transform and the slice transform all
compose). The render composes the upright unit instead: the stored bands for a
slice, the source pages with no turn for everything else.

## R3 - the key with the rotation in it

A cache keyed by the screen image would miss on every turn of the same page. The
key is the pages or the bands; the rotation is not in it.

## R4 - the note in an editor

The cut and mark modes take the pointer, and the note is not about the page
being edited. The visibility test lists every surface and cancels the request on
the way out; the manual cut case is the fixture.

## R5 - the strip composed on the UI thread

The note decoded the page and stacked the bands in `updateNote()`,
on the UI thread, once per signal the load emitted, and without a size bound.
On an 800 x 9633 book that is a decode and a composite of tens of megabytes
before the card could even say it was waiting. The picture is now taken from
the decoded cache only when `currentPageHoldsCurrentSlice()` says it is on
screen, and the crop, the stack and the scale run on a worker inside
`kMaxRecognisedPixels`.

## R6 - the card closed on its own buttons

`Panel::eventFilter()` is an application filter, so it sees a mouse press twice:
once with the `QWidgetWindow` as the receiver (the window-system dispatch) and
once with the widget under the pointer. The press-outside rule read the first
dispatch, whose receiver is not a `QWidget`, as a press outside the card and hid
it before the button saw the press. Every click on the card therefore only
dismissed it: `Open file` and `Show in folder` did nothing and `Exit OCR capture`
left the capture mode on. The rule now needs a widget receiver; the widget
dispatch then decides between the card's ground (swallowed) and a button (run).
`QTest::mouseClick(QWidget *)` calls `qApp->notify(widget, ...)` and never makes
the window-level dispatch, which is why the card's tests stayed green while the
reader was broken; `aWindowLevelPressIsNotAPressOutsideTheCard` sends the click
to the `QWindow` and holds both halves.

## Couplings

| ID | Coupling |
| --- | --- |
| C1 | **Closed `2026-11-24`.** The provider was called `WebtoonOcrProvider` and the note `RotatedTextPanel`, both named for the slice they first read, while the note had come to read a page manga's turned page too. The two classes and their layout now live in `ocr/` as `Ocr::NoteProvider`, `Ocr::NotePanel` and `Ocr::noteRect`. The rule ids name the behaviour, not the file, so nothing in `rules.md` moved with them. |
| C2 | `Render::uprightDisplayedUnit()` decodes the source page, which was previously only done for a webtoon. A page manga now shares the decode cache; the cache is bounded, but a large page pair is held while the note is on screen. |
| C3 | The capture workspace and the note share `Ocr::Service`; a request from one runs beside the other in the same queue. A long capture can delay the note, which is why a late answer is dropped by token rather than waited on. |

# Design of the webtoon processing mode

The slicing itself is documented in
[`../webtoon-slicing/design.md`](../webtoon-slicing/design.md): the measurement,
the cutting rules, the determinism and the frozen page (`I7`, `I11`). This
document is the layer above it: what the reader sees, how an edit is applied,
and which part owns which state.

## The layers

```
measurement ──sliceRun──▶ automatic table ──applyUserLayer──▶ pages on screen
     │                         │                    ▲
     │                         │              UserMarks (the reader's layer)
     └─────────────────────────┴── never sees it ─┘
```

- **The automatic table** is a function of the measurement and the seams. It is
  what `kSlicingVersion` names and what the offline gate compares byte for byte.
- **`UserMarks`** (`YACReader/webtoon/webtoon_user_layer.h`) is the reader's own
  layer: lines (`UserCut`) and dropped ranges (`UserDiscard`) in the stored
  pixels of a file page. It has its own version, `kUserCutVersion`, so a cutting
  rule change keeps it.
- **A line is found within a quiet band.** The editor reports the edge of the
  band it drew on, which a margin, a dropped range or a frozen picture can put a
  few rows away from the row the line is stored at. `Webtoon::nearestUserCut()`
  finds it within `kQuietBandRows`, `Render::webtoonCutKeyForLine()` finds the
  machine boundary the same way, and `normalizeUserMarks()` folds two lines of
  one page that close into one (`decisions/0049-a-line-is-found-within-a-quiet-band.md`).
  Without it, a drag whose reported row differed by one appended a second line
  and left the first in place.
- `Render::cutWebtoonRun` takes one page from the slicer and puts the layer on
  it: a line splits the band at the drawn row, a range removes its rows and
  separates the pieces around it, a piece with no row is not a page. A line that
  falls in a blank the page rule compressed away (between two bands of one file
  page, or on the first row of the band below it) starts the page at that band:
  the rows are not shown, so there is no band row to split
  (`decisions/0060-the-line-in-a-dropped-blank-is-a-boundary.md`). The automatic
  cut still advances by its own bottom, never by the last kept piece, so dropping
  the end of a page cannot leave the loop in place.
- The manual joins are applied to the resulting pieces, not to the automatic
  page: a join names the drawing, and the pieces of a page still carry the
  drawing's rows.
- The machine's table is kept beside the reader's table so an edit costs a pass
  over the pages of the run, not a pass of the slicer over the book
  (`decisions/0023-a-line-does-not-recut-the-book.md`). A join, a seam, a
  rotation or a new measurement is the exception: those change the machine's cut
  and cut the run again.

Consequences:

- A book without marks keeps the table it had, byte for byte; the gate never
  loads the layer and never sees it.
- A line is applied at the same place whether it came from the sliced view or
  the original-page strip, because both name `(page, row)`.
- An edit invalidates the run of the edited page from the slice being edited,
  rebuilds it, and anchors the view at the slice the edit leaves in view.
  `Render::editWebtoonUserMarks` is the only transaction: mark dirty, rewind the
  frozen row to the row the edit asks for (a slice's top for a bottom trim, the
  new boundary itself for a top edge), rebuild, anchor, emit. It does not write.
- `Render::restoreWebtoonLayer` is the history's transaction for the surfaces
  that have to lay the layer out: replace all four layers, rebuild what the
  automatic cut allows and anchor. The result is deterministic because the
  snapshot names the same measurement. The manual cut's frozen sliced canvas
  uses `Render::applyWebtoonLayerOnly` instead: it replaces `webtoonUserMarks`,
  rebuilds the runs the changed marks touch and renumbers, but does not
  re-anchor the picture or render it, because the picture and its rows are
  already the canvas (W117, W119, `0062`, `0064`).

## The views

- `WebtoonCutOverlay` paints one file page: boundaries, the reader's lines, the
  dropped ranges and the line being dragged. Its geometry is the page grown by
  the overhang on each side. It is used over the label of the sliced page, and
  once per visible page over the continuous strip of the manual cut's whole page.
- `WebtoonSourceMap` paints a stack of source pages with the current band boxed
  and the same marks. It is the strip beside the page, and the browsing `Original
  page` view. Both feed the same three transactions of the viewer, so a line
  means the same thing in either. Its full-view mode is the browsing look only;
  the manual cut no longer uses it.
- The strip is the whole book. `setSourcePages` gives it the file page count and
  the stored size of each; it lays every page out by that size, paints only the
  pages the viewport shows, and the window decodes only those, after the reader
  stops scrolling, and again when a page's bytes arrive
  (`Viewer::webtoonPageBytesReady`): a page read after the view moved is still
  shown by the strip. The decoded pages outside the viewport are let go
  (`retainPageImages`), the band's own pages excepted. A page the measurement
  has not named yet is a portrait placeholder. A very long book is capped at
  twelve million pixels of canvas.
- The spotlight is what keeps the strip from competing with the page: a black
  path fills the viewport except the band rectangles (60 % outside, a little
  inside), then the band is drawn again, then the marks and every line on top,
  so a line never disappears under the veil. A mark is its minus badge only
  (grey for a compressed band, red for a dropped range): the strip exists to
  show what the cut hid, so it never washes the drawing it marks. The manual
  cut's whole page is an editor and keeps a light wash with a dashed outline.
- The strip width is the page's height in the room the reader has, capped at the
  width the reader chose (`WEBTOON_SOURCE_MAP_FIT`, 96 pixels at the narrowest).
  Dragging the edge is a manual width and turns the fit off; a double click on
  the edge turns it on again. The edge is eight pixels of this widget beside the
  scroll area, so it owns its own pointer feedback: over it the cursor is the
  left-right resize cursor and the grip lights up, elsewhere the cursor is
  unset (never an arrow) so a child that inherits it cannot keep the resize
  cursor over the pages, and a tooltip names the drag and the double click.
- Each file page has a number slot on the right of the strip, between the page
  and the drag handle (`numberGutter`, at least 24 pixels and wider when the
  book's widest number needs it, measured in the 10px font it is painted in).
  The number is right aligned in
  the slot, a separator is drawn at every page boundary, and the page on screen
  is brighter. `pageWidth` is the page without the slot or the vertical scroll
  bar (`scrollbarGutter`), so the page keeps its own geometry, a click in the
  slot is not a row of a page, and the bar never covers a digit. The fit width
  counts both, so a fitted strip still shows the whole page.
- The reading position of the original-page strip is its viewport middle. Coming back
  asks `Render::goToSourceRow`, which finds the slice that shows that row of
  that page.
- The strip's box edits the same layer as the page does: `bandMoved` and
  `bandBoxMoved` name the same cuts, and `discardToggled` /
  `compressedToggled` toggle the same ranges. While the edge or the box is under
  the pointer the strip paints it and asks for nothing; the middle keeps the page
  the session opened on. Releasing commits one transaction.
- The three edges commit differently. A bottom edge keeps the slice's own top as
  the resume row and anchors one row above the new cut, so trimming the end of a
  page keeps the page above the line and the rows that leave it are compressed;
  the machine cut it replaced is turned off. A top edge is the boundary with the
  slice above: `Webtoon::moveTopSliceBoundary` removes every representation of the
  old boundary (the reader's line, the machine cut, the dropped range of an
  earlier trim), writes one line at the new row and either drops the rows the
  move takes off (down) or gives them back to this slice (up). The run is rebuilt
  from the row the edit asked for, which may be above the top of the slice it
  trims, so `rebuildWebtoonRun` starts there instead of at the slice top. A box
  drag follows the top rule and the bottom rule and cannot pass the slice above.
  The reader stays on the slice they leave in view.
- A disabled cut is a boundary the reader turned off. `applyUserLayer` joins the
  two pieces across it, but the run is applied one automatic page at a time, so
  `joinDisabledWebtoonCuts` does the cross-page part after the table is built:
  the two pages above and below a turned-off cut become one, which is what lets
  the rows a top edge takes back stay on the slice below.
- The strip follows the page when the band moves. Ending a session forces that
  follow (`followCurrentBand`, `webtoonStripFollowRequested`), because discarding
  or saving can return to the band the strip was already told about while the
  reader had scrolled it somewhere else.
- A join can be taken back from the page it holds. `Render::unjoinCurrentPage()`
  drops the marks whose row is one of the page's band boundaries, and the seam
  that runs through the page when its bands come from either side of a file; the
  page is cut again from its first band. A cut line the reader drew elsewhere is
  not touched. `Viewer::unjoinCurrentPage()` records one step, `Cancel the join`,
  so the history can put it back.
- One entry takes apart a join whoever made it. `Render::currentWebtoonUnjoinAction()`
  still answers with the kind of answer that holds the page on screen: `Manual`
  when a mark of the reader's holds it (the page's band tops, the page below's
  top, or a forced seam), `Automatic` when a seam between two of its bands is
  still the machine's answer (`-1`), and `Fold` when the page rule kept two
  drawings of one file page in one slice. A page that merely starts at row 0 of a
  file page sits below a seam and is not merged with the page above it.
  `Render::unjoinCurrentPage()` drops the reader's marks for `Manual`, writes `0`
  into `seamOverrides` for `Automatic`, and appends a `UserUnfold` for every gap of
  a `Fold`. The machine's table, its seam answer and the measurement are never
  rewritten. The kind is internal: the panel, the View menu and the context menu
  all show the same `Cancel the join`, and a page that is not joined shows no
  entry at all (`decisions/0053-one-boundary-one-answer.md`). Putting the join
  back is an ordinary `Join above` / `Join below`, so there is no restore state
  and no second vocabulary for the reader.
- A fold is not a page the machine left whole: the page rule dropped a measured
  blank between two drawings of the same file page. Taking it apart restores that
  boundary at the blank's first row, one page per drawing, and the machine's
  folded slice stays in `webtoonRunAutomatic`; joining either drawing back clears
  the unfold instead of cutting the run again. The mark is `UserMarks::unfolds`,
  not a `UserCut`, so the data keeps the difference between a fold the reader
  rejected and a line they drew. A page with no measured gap has no
  `UnjoinAction`: a reader who disagrees with that cut draws the line in the
  manual cut (`W105`, `W107`, `decisions/0050-no-second-machine-guess.md`,
  `decisions/0051-a-fold-is-a-join.md`, `decisions/0053-one-boundary-one-answer.md`).
- A join is a page boundary on the table the machine already cut, never a reason
  to cut the run again. `Render::joinCurrentPageWithPrevious/Next()` calls
  `joinWebtoonBoundary()`: it first clears whichever reader mark holds the
  boundary apart — a line from the manual cut, or an unfold left by taking a fold
  apart — and then writes one join answer, so a boundary never keeps two opposing
  reader marks. `Webtoon::clearBoundaryMarks()` is the pure part, and
  `appendWebtoonAutomaticSlice()` matches that answer on every piece of the
  automatic slice, not only on the first one: a seam, a fold and a hand-cut line
  all join with the same two buttons (`W107`, `W109`). Bands carry rows of their
  own file page, so the overlap test between the two pages is only made inside
  one page; across a file seam the boundary is the lower page's first row, and
  that row is the only range a join clears. A line drawn anywhere else on either
  page is the reader's and stays (`W121`). The within-run edit calls
  `applyManualWebtoonJoinEdit()`, which rebuilds the run from
  `webtoonRunAutomatic`; only a seam the *measurement* moved may re-cut, and the
  pages the reader already saw stay in their tables. The joined page is exactly
  the bands of the two pages on screen: no band from the page above, no row of a
  compressed blank, no band of a third page (`W108`).
- A manual join names one boundary by the lower band's top, so a later edit that
  shows rows between the joined bands must drop it first or it would reattach to
  the newly shown band. `Render::editWebtoonUserMarks()` compares the previous
  and new discards; for each manual join whose lower band is still in the table,
  it takes the band immediately before it (within its slice or the previous
  slice) and drops the join when a newly shown range intersects the open global
  row interval between that band's bottom and the joined band's top. A join
  whose point is dormant is dropped when its row lies inside a newly shown range.
  The cancellation happens in the same edit and rebuild, so one history step
  holds the shown rows and the separated pages; undo, redo and a manual-cut
  discard restore the whole snapshot. Joins outside the shown rows and seam
  overrides stay (`W136`, `decisions/0077-showing-rows-cancels-the-join-across-them.md`).
- A join across a file seam makes the two runs one, but the seam the reader set
  is not a new measurement: `webtoonCutSeams` keeps the machine's answer for the
  slicer, and `cutWebtoonRun` cuts the merged run in segments split at those
  joins, so the file page above the seam is cut exactly as it was before. The
  lower table then moves onto the upper run and `joinReaderSeamPage()` makes the
  two pages on screen one, on the table and on the automatic table. A fresh cut —
  reopening the book — repeats the same segments and the same merge, so the page
  above keeps the fold the reader saw. Only a seam the measurement itself moved
  reaches `changedPairs` and may re-cut the run. With `WEBTOON_RECUT_ON_SEAM` off
  the join is recorded and no page changes, on the session and on the reopen
  (`decisions/0052-seam-join-is-a-page-boundary.md`).

## Every view keeps its own display

`Original page` / `Sliced page` chooses which pages the reader sees: the whole
file page or the page that was cut from it. It never changes the reading mode
(continuous scroll stays continuous scroll), and the two page sets do not share a
fit or a zoom: each remembers its own.

The page-set axis and the manual-cut axis are orthogonal. Browsing the sliced
and original pages outside the cut are `ReadSliced` and `ReadWhole`; the manual
cut's two looks are `CutSliced` and `CutWhole`. Entering the manual cut keeps
the page set (`ReadSliced -> CutSliced`, `ReadWhole -> CutWhole`); switching
`Original / Sliced` inside the cut changes only the axis between `CutWhole` and
`CutSliced`; leaving the cut returns to the current page set (`CutSliced ->
ReadSliced`, `CutWhole -> ReadWhole`). There is no stored "view before the cut":
the axis the reader is on at the end is the one they return to.

There are five displays, and each one stores its fit and its zoom (a percent).
They are settings, not session values, and none of them writes another's:

| Display | When | Stores |
| --- | --- | --- |
| The reader's own | a page manga, or a webtoon with slicing off | `FITMODE` and the window's zoom |
| Browsing the sliced pages | the panel's `Sliced page` | `WEBTOON_READ_SLICE_FIT` / `_ZOOM` |
| Browsing the original pages | the panel's `Original page` | `WEBTOON_READ_WHOLE_FIT` / `_ZOOM` |
| The manual cut's sliced page | the frozen page of the session | `WEBTOON_CUT_SLICE_FIT` / `_ZOOM` |
| The manual cut's whole page | the cut's original pages | `WEBTOON_CUT_WHOLE_FIT` / `_ZOOM` |

`Viewer::WebtoonDisplayState` names the five, `updateWebtoonDisplayState()` picks
the one the flags describe and, on a change, stores the old display and loads the
new one. The window's own zoom is saved when the first webtoon display opens
(`readerZoom`) and put back when the last one closes. A fit key or a zoom key
writes the display on screen only: `MainWindowViewer` asks `Viewer` first
(`applyWebtoonDisplayFit`, `resetWebtoonDisplayZoom`) and falls back to the
reader's own setting when no webtoon display owns the key. The toolbar's check
marks follow the display on screen.

Both original-page displays share the reader's continuous strip of the file
pages (`ContinuousPageWidget`, `ContinuousViewModel`, `ContinuousPageProvider`)
with one `WebtoonCutOverlay` per visible file page under the strip. In
`ReadWhole` the overlays are read-only; in `CutWhole` they edit the layer and
are the editing surface. The strip owns the middle in both states: the page
label and messages stay underneath it, and `Viewer::webtoonOriginalStripShown()`
is the gate the page, overlay and panel paths ask.

`ContinuousViewModel` has a fit mode (`Width`, `Height`, `Page`, `FullSize`)
applied to each page from its natural size before the zoom. `Width` is the
default and keeps ordinary continuous reading unchanged; `ReadWhole` sets its
fit from `WEBTOON_READ_WHOLE_FIT`. The manual cut uses its own reference-page
scale through `fixedScale`: `applyWebtoonCutWholePageScale()` computes the fit
of `WEBTOON_CUT_WHOLE_FIT` on the slice's reference page, clamps a joined slice
to its farther side and multiplies by `WEBTOON_CUT_WHOLE_ZOOM`. Neither writes
the reading fit or zoom. `W`, `V`, `A`, `+`, `-`, Ctrl+0, Ctrl+wheel and the
zoom slider route to the display on screen (`getZoomFactor()` returns the
display's own zoom for `CutWhole`).

The cut's sliced page keeps its own fit and zoom too: a fit, zoom or reset key
scales the frozen picture (`layoutFrozenWebtoonCutPage`) instead of asking
Render for the slice the draft now leaves current, so a display key never lays
the draft out (W112, `0058`).

## The machine's grey bands and the reader's marks

The automatic cut compresses blank bands: the rows it hides are the rows its
automatic table does not show, above the first piece of a page, between two
pieces and below the last one. The table is the machine's data and is never
deleted or rewritten. `Webtoon::compressedRangesOfPage()` turns it into those
ranges and `Render::webtoonCompressedRangesForPage()` answers per page; a page
below the cut's progress answers nothing rather than pretending the whole page
is hidden.

The strip shows every file page, so it is fed the machine's lines and ranges of
every page in view (`MainWindowViewer::feedWebtoonSourceMarks`), not only of the
page of the current slice. Each page keeps its own rows in the strip; a new book
drops them. A band is painted with the same badge the reader's dropped range
carries, in the neutral grey (`disabledColor`): the shape says "hidden", the
colour says who hid it. The wash is lighter than the reader's red band, and the
cut's whole page paints it too, so a right click on one of them has a target.

The reader's layer is the only thing that decides a band. A keep shows it again;
a drop hides it and is painted with the red minus. When a keep or a discard
overlaps a machine range, `Viewer::webtoonCompressedRangesForPage()` leaves that
range out of what the surfaces paint and offer: the reader's mark replaces the
machine's reminder instead of sitting on top of it. The automatic table is not
touched, so the machine's range comes back when the reader's mark goes away.
Discarding a manual-cut session restores the layer the session opened with, and
the grey band is there again; only a saved keep or drop keeps it out of the way.
`Webtoon::remainingCompressedRanges()` holds this rule and is the one place the
surfaces ask (`decisions/0033-the-machine-reminder-yields-to-the-readers-mark.md`).

A disabled cut names the boundary it turned off, not a row to remember: the
points above and below it are one page again even when a later cut puts the
machine's boundary a few pixels away, because the row is matched within
`kQuietBandRows`, the same edge distance the joins and the click hit test use
(`Webtoon::isDisabledBoundary`, `decisions/0037`). The mark keeps the row the
reader chose and is never rewritten on open.

A keep also gives the rows back: inside one automatic page it fills the gap
between two pieces, at a real page edge (row 0 above, the page height below) it
grows the first or last piece, and across two automatic pages of the same file
page `Render::appendWebtoonAutomaticSlice` puts the two pieces together again.
It never stretches two automatic pages into the same rows: a keep in the blank
between them belongs to the table, which joins them, and `cutTableFitsPages`
refuses a table whose bands of one file page overlap. A keep that only hid the
reminder would be a lie, and a keep that made two pages overlap would make the
next join impossible.

## The strip is a way through the book

Browsing the sliced pages, the left strip is not only a picture of the book: a
click on a page is a jump. The row under the pointer names a slice
(`goToWebtoonStripPosition`), and the middle goes there through
`goToVirtualPage()`. A row the cut compressed or the reader dropped has no slice
of its own: the click shows that band for a moment instead
(`peekWebtoonBand`). The strip stays up and boxes the band. The peek is not a
page of the book: the next turn leaves it and lands on the slice after it, the
previous turn on the slice before it, whatever slice the reader opened it from.
It is not in the history, not stored and does not touch the layer. The middle
shows only those rows, composed with the page's orientation and the reader's
filters.

The right click is the edit entry. In browsing it has one action, whose label
follows the band: `Show this band and edit` for a machine-compressed band,
`Mark as compressed and edit` for a visible region, `Mark as shown and edit` for
one the reader dropped. The action moves to the page/row, opens the manual cut
(`startWebtoonLineCut()`), applies the toggle (`toggleWebtoonKeep()` or
`toggleWebtoonRegion()`) and refreshes the frozen page, so the session is already
on the choice and the reader can keep adjusting or save. The cut's own strip is
still an editing surface: its left button drags the edge or the box, never jumps.

## The original pages are the browsing strip

The manual cut opens on the page set the reader is on: from the sliced browse
it opens `CutSliced`; from the original-page browse it opens `CutWhole`. Inside
the cut `Original / Sliced` switches `CutWhole` and `CutSliced`, and leaving
the cut keeps the page set currently shown (`decisions/0075`).

Both original-page looks use the reader's own continuous strip of every file
page with the cut layer on top. `ReadWhole` opens on the current cut with its
own fit and zoom and shows the overlays read-only; `CutWhole` opens on the
current cut with the cut's own fit and zoom and lets the overlays edit the
layer. `applyWebtoonCutWholePagePosition()` and
`positionWebtoonReadWholeOnCurrentBand()` land on the cut: they centre a joined
slice on its join or scroll the current band into view, and ask again on the
next event-loop turn because the mode switch lays the strip out once more.
Leaving `ReadWhole` records the `(page, row)` at the viewport centre and calls
`Render::goToSourceRow()` so the sliced page shows that row. `Restore hidden
bands` is a separate action, not a second switch.

The original pages are a strip because of joined slices and because the reader
needs the file-page browsing of the unsliced reader. A slice that joins two
files spans the bottom of one file page and the top of the next; only a strip
across the two pages shows the join line and both sides of it in one surface.
Everything but the cut layer is the reader's normal continuous reading: the
pages touch, the ground is the reader's background, the pages are decoded and
scaled by the same model and provider, and the same keys scroll them. The cut
layer is one `WebtoonCutOverlay` per visible file page, a child of the strip so
it scrolls with it; `(page, row)` maps straight onto that page's rectangle, and
the drawing, dragging, region toggling and hit tolerance are the code the sliced
page uses.

The strip is a look, not a reading preference: it opens without writing the
continuous-scroll setting, and the reader's mode and rotation are put back
when it closes. Both original-page displays store their fit and zoom with their
own keys (`WEBTOON_READ_WHOLE_FIT` / `_ZOOM` and `WEBTOON_CUT_WHOLE_FIT` /
`_ZOOM`). Render keeps its paged mode while it is open, because the cut tables
of a webtoon only exist while Render is sliced; the strip reads the file pages
and their raw data, which the paged pipeline loads. The pages are always upright
— a cut line is a row of the page as it was drawn — and the strip's rotation is
taken away when it opens and put back when it closes.

The opening position is the session's slice. Every page is laid out from the
stored natural sizes before anything is decoded (`setPageNaturalSizes`), so a
page arriving later never resizes the book under the pointer. `CutWhole`'s fit
is measured on its reference page, clamped for a joined pair to the farther of
its two cut sides and multiplied by its own zoom; `ReadWhole` uses the model's
per-page fit (`Width`, `Height`, `Page`, `FullSize`) multiplied by its own zoom.
A single-band slice opens on the top of its page when it fits, or on the slice
when zoomed in; a joined slice opens centred on the join.

Up/Down/PageUp/PageDown and the wheel scroll the strip continuously; Left/Right
and Home/End move by original file page without changing the slice. The left
strip stays up for the manual cut's original page and is hidden while browsing
the original pages. `ensureWebtoonStripPagesInView()` asks `Render` for the
visible page bytes on demand (`prepareWebtoonPage`), and `Render::getRawPage`
includes the on-demand cache, so a long archive can be scrolled ahead of the
sequential loader.

The slice is the one the session is on, moved by `setWebtoonCurrentRegion` (a
region of a joined pair keeps the pair) or by an explicit jump, never by the
scroll position; the panel, the strip and the sliced page follow it.

Adjusting a cut there — a line added, moved or deleted, a band compressed or
restored, an undo — refreshes the cut layer and the strip and leaves the view
where the reader put it. A re-cut that leaves no band to name for a moment does
not hide anything or drop the reader back on the sliced page. The strip below the
cut layer is always the reader's: the overlays are added and removed as the
viewport moves, and they never outlive the strip look.

The fit is measured on the reference page, never on the bands currently on
screen, and the review of a strip is a view of it, not a new layout: the model's
`setFixedScale` takes the exact pixels per stored row the cut is measured with.
The integer zoom percent of the continuous model is too coarse for a strip of
very tall pages, where one step is a tenth of the page.

Why the whole page is a strip, and what it replaced:
`decisions/0030-the-whole-page-is-the-browsing-strip.md`.

## The page flow

The reader's page flow is a file-page pager, and it stays one in this mode: one
card per file page, with the real page as the thumbnail. A webtoon file page is
a strip several screens tall, so the card keeps the top of the page in a
portrait shape (the 3D flow lays a card out by the aspect of its image, and a
1:9 card is not a card); normal pages are unaffected. The flow is on the page
the current slice starts on, which is the earlier page when the drawing joins
two files, and the bar names the file page with the sliced page beside it.

## The mode

`Viewer::setWebtoonProcessing` owns the transition: pages instead of continuous
scroll, slicing on for the book, the strip and the panel, and the reverse on the
way out. The flag is a view state, not a preference; only the automatic entry is
stored, in `WEBTOON_PROCESSING_AUTO_ENTER`. The entry runs one event-loop turn
after the detection signal, when the table has settled.

Mutual exclusion is explicit in both directions: comparison, OCR and the page
editor leave the mode when they start, and the mode leaves them when it starts.
A webtoon that is not detected cannot enter the mode.

## The tool window

The tools of the mode are one flat surface in the pane's tool window (`panels/`),
not the pages of a panel of its own and not a stack of blocks. `WebtoonTools`
builds the rows into the window's content (`ToolPanel::setContent`) and keeps the
signals the viewer already connected:

| Row | Holds |
| --- | --- |
| Page | `-` / `+`, the step field and `Go to…` |
| Orientation | rotate left / right / 180°, flip horizontal / vertical, as short buttons |
| Join | `Join above` / `Join below` when the boundary is apart, `Cancel the join` when the page is joined; the same entry also appears in the View and right-click menus, and none of them says who made the join |
| Cut | `Manual cut`, `Whole page`, `Preview`, `Restore` (shown only when the page hides rows) |
| Selected line | Its row and its one action (`Disable this cut` / `Use this cut again` / `Delete this line`) |
| View and history | `Original` / `Sliced`, and the active history's `Undo` / `Redo` when it has a step to walk; the step list only when it has more than the page the session opened on |
| Settings | The measurement, the storage, the fade and the help, behind the gear, as the window's only section |

Each tool is a tile: its name, and under it the key that runs it (`W123`). The
panel owns no key - `MainWindowViewer::pushWebtoonKeys()` builds the map from the
actions and `WebtoonTools::setKeyHints()` writes it - so a rebind is shown
before it is written back, and the save key sits on the button it will run. A
tool without a key keeps an empty second line of the same height.

No row folds (`panels/decisions/0002`). The window is as tall as those rows; a
size stored by the old block layout is dropped once
(`ToolPanel::applyContentRevision`). A manual-cut session replaces the browsing
rows with `Save and stay`, `Save and exit` and `Discard changes and exit`: the
frozen page has nothing to step, join or turn, and saving is the only exit it
offers. The information bar is the window's status widget, pinned under the title
bar and outside the scrolled content, so a short window keeps the measurement,
the dirty line and the notice on screen. The help is a selectable label inside a
limited-height scroll area in the Settings section: the reader can copy the line
they are reporting, and the fold cannot grow the window past the reader.

The place and the size belong to the window, not to the mode: `FloatingPanel`
stores a fraction of the reader, follows a resize, clamps the size to half the
width and 85 % of the height, and gives the place back on a double click of the
title. `webtoon/` keeps the old keys only for the adoption: when the window first
opens, `Viewer::adoptLegacyWebtoonPanelPosition` copies a stored fraction (or an
older absolute point, once the reader is large enough) and the size the reader
had set, if `WEBTOON_PANEL_SIZE_SET` says it was theirs. `Reset panel position
and size` clears both stores and returns to the natural size.

The window paints its own dark glass (`ToolPanel::panelStyleSheet`), so the
sections' controls do not take the interface palette: text, secondary text,
buttons, fields, the history list, the progress bar and the scroll bars are all
coloured for the glass, and a test checks both text colours against a white page
and a black one.

The window and its buttons take the focus. While a button has it, the arrows,
Page Up, Page Down, Home and End are handed to the reader, so the page still
turns; a field keeps its own keys. The window's title bar is its drag handle, and
a section title reorders that section. The fade is driven by the pointer and by
focus, and the window never fades while the manual cut is on.

## The page menu

The page menu belongs to the mode the reader is in. `pageMenuState()` takes one
snapshot of the predicates the window and the pane already publish,
`pageMenuMode()` picks the mode, and `buildPaneContextMenu()` builds the menu in
one place for both panes and for the overlay.

Normal reading keeps the pane's whole action list, at the pointer, in the order
the pane registers it. `menuGroupOf()` classifies an action and
`readingMenuShows()` hides the commands of a mode the reader is not in. Every
other mode has a short first level and at most two flat submenus, `File` and
`More`; nothing else is nested.

| Mode | First level | `File` | `More` |
| --- | --- | --- | --- |
| Reading | the pane's whole list: file, page, fit, zoom, the cut switches, the webtoon switches, OCR, bookmarks, tools and help | none | none |
| Cut mode | `Cut mode`, `Set in point`, `Set out point`, `Mark this page for removal`, the segment walk, `Undo/Redo cut edit`, `Previous/Next/Go To` | the book | the generic block |
| Strip browsing | `Manual cut`, the joins, `Undo/Redo the cut`, `Webtoon processing`, the original-page strip, `Previous/Next`, `Go to virtual page`, `Fit Width/Height`, `Convert webtoons to pages` | the book | `Empty band colours…`, `Measure this comic again`, the remaining fit/zoom commands, `Rotate this page`, `Saved copies`, then the generic block |
| Manual cut | the line, region or band under the pointer; then `Save and exit`, `Save and stay`, `Discard`, then undo/redo | the book | the generic block |
| Comparison | `Comparison tools`, `Link pages`, `Swap sides`, the open/close and switch/exit entries, `Give the keyboard to this pane` | none | the generic block, the book commands included |
| OCR capture | `Leave OCR capture`, `Note on a turned page`, `Previous/Next/Go To` | none | the generic block, the book commands included |

`pageMenuMode()` reads the snapshot: the manual cut first, then cut mode, the
comparison, OCR, the strip and finally reading. A mode that owns the pointer
owns the menu; OCR may sit over a strip and then wins, because capture is what
the left button does.

`addRareSubmenus()` builds the two doors. `File` is the pane actions grouped as
`MenuGroup::File` — open, open folder, open containing folder, save image,
extract pages, left/right, the two new-window neighbours, random, delete and
permanently delete. `More` is the mode's own `extra` first, in the order the
mode gives it, then the generic block (bookmarks, dictionary, page flow,
information, OCR, history, fullscreen, toolbars, shortcuts, options, about and
close). A mode that refuses capture (cut mode, manual cut, comparison, OCR)
leaves the OCR actions out rather than offering a click that would be refused.
A mode with no `File` door (comparison, OCR) folds the book commands into
`More`, where the only submenu used to hold them. The `More` submenu of the
strip lists its own rare commands before the generic block; the other modes
have no extras there. Each submenu preserves the pane's separators inside its
own group, and neither nests.

An entry that exists but cannot run now keeps its place and goes grey:
`QAction::isEnabled()` and `isChecked()` are still maintained by
`setActionsEnabled()`, `syncCutModeKeys()`, `updateRotatePageAction()` and
`updateWebtoonUndoActions()`, so the menu, the toolbar and the keys cannot
disagree. An entry the state hides is not in the list at all.

Cut mode carries the plan's history and the segment walk (`cutUndoAction`,
`cutRedoAction`, `cutPrevSegmentAction`, …) because those actions have no pane
of their own and the list is their only pointer surface. It shows one `Set in
point` / `Set out point` pair: the arrow spellings are keys, not a second pair of
entries. `Preview cut` and the row split stay out: the rail's Preview leaves the
mode first, and the segment panel already owns Split.

The strip puts `Manual cut` first, before the joins: a right click on a sliced
page usually starts one. The rest keeps the order the strip had — joins, the
layer's undo/redo, the processing surface and the original-page strip, the page, the two
fits and the switch that turns slicing off.

While `isWebtoonLineCutActive()` the first level is the action of the line,
compressed band or region under the pointer, then a separator, `Save and exit`,
`Save and stay` and `Discard`, then undo/redo when the session's history has a
step. The region toggle is the most used command while drawing, so it comes
before the save block; a pointer on a line gets the line's own action first
instead. The page, the plan and the joins are absent, exactly as
`WebtoonTools::setDrawingActive()` hides those rows. `Save and stay` follows
`webtoonUserMarksDirty()`; `Save and exit` is always enabled.

`Join above` and `Join below` have no `QAction` on the pane (the tool window
builds its buttons); the builder adds them flat where `Cancel the join` sits,
with the same `canJoinPreviousPage()` / `canJoinNextPage()` answers the panel
uses. The old `Join this page with the next one` and its `unsplit` chain are
gone: joining has two verbs and one way back.

The overlay does not build the menu. `WebtoonCutOverlay::contextMenuEvent()`
fills `Webtoon::MenuContext` from the row under the pointer — the line row and
kind (`0` automatic, `1` disabled, `2` user), a compressed band, a dropped
region, whether the region can be named — selects the line a right click lands
on, and emits `contextMenuRequested(context, globalPos)`. `Viewer` forwards it,
and `MainWindowViewer::setupPane()` shows the page menu at that point. A page
that cannot be edited (`setDrawingEnabled(false)`, a turned slice) still emits,
with `drawable = false`: the session's own commands must stay reachable.

## The manual cut

The middle keeps the sliced page the manual cut was opened on: `Viewer` freezes
that page's rows, its geometry and the page label's pixmap, and
`WebtoonCutOverlay` paints the frozen page and the marks over it. A line added inside the page therefore changes only the regions; the
page underneath is not reloaded smaller. The whole page and the original page are
drafts too: an edit changes the layer and the marks, and the surface the reader is
on keeps its scroll. Leaving the mode cuts the book again and lands on the current
cut region (`webtoonFrozenBands`): the slice the session opened on, the one named
with `Set as the current cut region`, or the piece an edge kept in view (W87,
W88, `0041`, `0042`).

The page the draft sits on is long, and positioning it must not take it away
(W118, `0063`). Two settings hold the gestures that used to turn it at the edge:
`WEBTOON_CUT_WHEEL_SCROLLS_ONLY` suppresses the wheel's `turnPageOrSlice()` in
both wheel paths, and `WEBTOON_CUT_ARROWS_SCROLLS_ONLY` answers the
`ShortcutOverride` for bare Up/Down so a page-turn shortcut on those keys never
fires. The key press continues to the scroll area, so the keys still scroll.
`ToolPanel` forwards that override from a focused button; a field keeps its own
Up/Down. Neither setting touches Left/Right, and both are read as on when the key
is absent.

Every edit anchors on the page of the current cut, not on the page of the band
the pointer landed on, and asks `Webtoon::sliceForRow` for the slice at the
anchor row. One lookup serves a jump and an edit: the band that holds the row,
the next band below it, or, for a row at or past the page's end, the last band
above. A top trim drops the rows the anchor row was on, so the band below is the
continuation of the drawing; the band above it is what the reader just hid. A
discard that reaches the bottom of the page therefore leaves the reader on the
piece above it, never on the page's first cut (W82, `0038`, `0044`).

The third view is the preview (`Viewer::setWebtoonCutPreview`, W90, `0045`). It
releases the frozen page and hides the overlays, so the middle is the live slice
the layer makes; the pointer draws nothing and the strip is read-only. It shares
the cut sliced page's display state and is exclusive with the whole page. Going
back is a view switch: `webtoonFreezeRefresh` asks `updatePage` for the slice and
`captureWebtoonCutFreeze` freezes it, so the previewed cut becomes the editing
canvas. A panel edit while previewing (undo, a restored band) asks `updatePage`
for the new slice; nothing is written and no history step is added.

The selected line is drawn with a casing sampled from the frozen page under it: a
light or dark band beneath the accent core, plus a handle at each end in the
overhang outside the page. The pointer becomes a vertical resize cursor within
the hit distance of a line. The casing is the same device the page seam uses, so
the selection reads on white paper and on dark ink (W91, `0046`).

A file page can be split into several bands (a gap page, a fold), and the viewer
routes a selection to every overlay of that page. Each overlay keeps only the
rows its window holds: a row outside it is not selected there and is never
clamped to the widget edge, so one line is marked once instead of once per band
(W91).

Entering takes a session snapshot (`UserLayerSnapshot` plus the dirty flag).
`cancelWebtoonLineCut` puts that snapshot back through
`Render::restoreWebtoonLayer(..., dirtyAfterRestore)`, resets the in-memory
history to it, re-cuts and anchors the view on the frozen row, and writes
nothing. That is what `Discard changes and exit` calls, with no confirmation.
`finishWebtoonLineCut(true)` is the saving exit, for `Save and exit` and for the
key when it is set to leave; `saveWebtoonUserMarks` is `Save and stay`. The
implicit exits do not choose for the reader: `requestLeaveWebtoonLineCut` leaves
a clean session at once and asks Save / Discard / Cancel for a dirty one (W86,
`0040`). Both ends ask the strip to follow the slice on screen, even when it is
the band the strip already has.

A discard is one step even when the session ended in the whole page or the
preview. `Viewer::cancelWebtoonLineCut()` sets `webtoonSessionEnding` around
`finishWebtoonLineCut(false)` and `restoreWebtoonLayer(...)`: every `updatePage()`
asked for on the way is held back, and a scope guard lays the page out once after
the restored layer is anchored. `Render::restoreWebtoonLayer(...)` compares the
two layers page by page and rebuilds only the runs whose pages' marks or joins
differ, once for a run when two changed pages share it (W131). The window's strip
refresh is coalesced in the same way: the signals of one step mark
`webtoonSourceMapUpdatePending` and `scheduleWebtoonSourceMapUpdate()` rebuilds
the strip once on the next event-loop turn, carrying a pending
`followCurrentBand()` with it (W131).

The overlay paints the lines of the page, and the first and last row of the slice
land on the widget edges. A two-pixel pen there loses half its width, and the
bottom edge loses all of it, so the painted row is kept inside the widget; a line
on the slice boundary is exactly the one the reader is likely to have selected.
The frame of the page is painted while the overlay accepts the pointer; each
edge can be left out, so a joined page keeps one frame around the whole frozen
image instead of one frame per band meeting at the junction. The junction itself
is a mark of its own: the upper band draws a long dash just inside its bottom
edge, in the theme's foreground colour with a casing in the opposite colour, and
a small `above│below` label names the two file pages. It exists only while the
manual cut is open and only where two different files meet. `Viewer` writes
`webtoonLineCutNotice` into the panel when the sliced page cannot be edited (a
slice that joins two files, a turned page), so a pointer that does nothing says
why. The whole page has no such refusal: it shows every page upright, which is
the page a row belongs to.

The first press after the window comes back to the front is a focus press: it
brings the window forward and adds no line. `Viewer` arms the guard when its
window loses the activation, the overlays and the original-page strip consume it once and
raise `focusGuardUsed`, and the viewer clears it everywhere. A line made by the
click that only reached for the window is noise in the reader's layer and in the
data collected from it.

The strip's edits take the other road. While the edge or the box is dragged, the
strip paints the edge under the pointer and emits nothing: the middle stays the
page the session opened on, and no mark exists yet. Releasing emits the real
`bandMoved` / `bandBoxMoved` (or the range toggle), the edit goes through the same
`editWebtoonUserMarks` transaction and history entry, and the wrapper calls
`updateWebtoonCutAfterEdit`: the layer and the marks change on the frozen page, and
the picture and its rows stay. The new cut is laid out when the whole page is
switched on and off, or when the session is saved or left. The overlay's own line
edits follow the same rule.

A top edge is one boundary, so its transaction is not "add a line at the new
row". `Webtoon::moveTopSliceBoundary` drops the reader's line, the machine cut and
the dropped range an earlier trim left at the old edge, writes the one line at the
new row, and either appends the dropped range of the rows the move takes off (down)
or trims the ranges the move takes back (up). The machine cuts the returned rows
cross are turned off, so the piece above and this slice become one page: the
automatic run is given the whole table once it is built, which is the only place a
cut can join two automatic pages. A box drag uses the same function for its top
and the bottom rule for its bottom, and it cannot pass the slice above: its top
would otherwise swallow a page the reader did not ask to lose.

The original page is the other drawing surface. A click there runs the same line
transaction as a click in the middle; the right click is where a region is kept
or dropped and where a compressed band is asked for: a hidden band adds a
`UserKeep`, a visible region toggles a `UserDiscard`. A joined page is one
region: its toggle writes a drop for every band of the virtual page.

A click in either surface adds one line and selects it; a press on a line selects
it and a drag moves it. Moving a machine line writes a `DisabledCut` for the cut
key plus a `UserCut` at the new row; moving a user line moves its `UserCut`. The
discards whose edge sat on the old row follow the line. The automatic table is
never rewritten. A click and the release of a drag share the same guard, so a
row the page is already cut at (or a page edge) is a selection, never a second
line.

A page that joins two file pages is one image made of two bands, and the middle
draws on it band by band: each band owns one overlay, laid out over the part of
the frozen image it was made from, with its own file page and its own rows. The
pointer names the band it lands on, so a line is always stored on the page of
that band, never between two files. The whole page of the manual cut draws the same
page on the two whole file pages it comes from, which is why it is a strip: the
joined drawing is contiguous there, and a turned slice is edited on it too.

The manual cut owns the pointer for as long as it is open. The overlay takes the
mouse buttons and the moves even when the page cannot be drawn on, so the page
below the frozen image does not turn or scroll; the viewer ignores pointers on
the background around the page. The bottom page flow is not opened either, by the
pointer or by its action, because it would rise over the frozen page and take
the clicks meant for the lines. Leaving the mode gives both back.

The page is frozen as one thing, not only the marks: while the session is open
the label keeps the image and the size it had when the session opened, so a cut
inside it cannot resize or repaint the drawing under the marks. The overlay is
laid out from the label's current rectangle, never from a stored one, which is
why the two cannot drift apart. A display key is the one resize the reader asks
for: it lays the same frozen picture out at the new fit or width and keeps its
rows (`layoutFrozenWebtoonCutPage`, W112, `0058`). The frozen picture is kept at
Render's own resolution, so zooming in does not compound a screen-sized copy's
blur. A strip edit is the one gesture that asks for a new page: the page that
arrives is taken as the frozen page again, and the middle is not drawn on until
it has arrived. A draft edit does not ask for a new page, and neither does a
display key. Nor does the background measurement: while the frozen canvas is
valid, a "Loading…" or "Page not available!" message must not take the label out
of the scroll area, because removing it resets the scrollbar and a zoomed page
would jump to its top. The line a draft draws anchors on the frozen session's
page and top row, not on the slice Render names after the re-cut (W116, `0061`).

That rule is one gate, not a condition copied into each caller.
`Viewer::webtoonCanvasOwnedByDraft()` is true while the manual cut is on its
sliced page and a frozen picture is valid, including while a new picture is
pending (`webtoonFreezeRefresh`); the old picture is still the canvas then.
`Viewer::ensureFrozenCanvasActive()` is the only sanctioned attach: it saves the
scroll value, puts `content` back if another widget took the middle, restores the
value and repaints the marks. `updatePage()` asks the gate before attaching,
instead of attaching first; the two message methods call the helper instead of
returning with a message in the middle. Undo, redo and a history jump on this
canvas go through `Render::applyWebtoonLayerOnly()`, so a step that only changes
the marks never re-anchors the slice the next update would show and never waits
for the page renders; the runs that step touches are rebuilt and renumbered, so
the derived table cannot stay at the cut the layer no longer holds (W117, W119,
`0062`, `0064`).

Turning a slice asks for the same kind of new page, and the picture that is
frozen has to be the band Render names, never the one it is leaving. A turn
changes the slice and starts its render off the GUI thread; the buffer still
holds the previous band (or nothing) until that render is done. `updatePage()`
therefore does nothing to the manual cut's page while
`Render::currentPageHoldsCurrentSlice()` is false: the previous frozen picture
stays on the label and the refresh flag stays pending. When the band arrives,
the new picture is frozen with its own rows and the flag is cleared. A band that
finishes after the reader has already moved to another slice is not announced as
the page: `Render::prepareAvailablePage()` builds the slice Render is on again
instead (`currentPageHoldsCurrentSlice`, `0031-the-frozen-page-is-only-replaced-by-its-slice.md`).

## The dialogue of a turned slice

The recognizer is not owned by this mode. `Ocr::Service` owns the worker, the
model catalogue and the one request in flight; `Ocr::Recognizer` is the seam the
capture panel and this mode share. A newer request supersedes the previous one,
and the answer of the old id is dropped.

`Ocr::NoteProvider` implements `Webtoon::DialogueProvider`:

1. `Viewer::updateNote()` increments a token and calls `request()`
   with the bands of the slice on screen, in stored coordinates. It only does so
   while the sliced page is the middle view, the page is turned, and no other
   mode owns the reader.
2. The provider debounces the request, so a run of page turns costs one
   recognition. The band list is the cache key: a hit is returned on the next
   event-loop turn without touching the worker.
3. `Webtoon::composeUprightSlice()` crops each band out of
   `Render::webtoonPageImage()` and stacks the crops. It applies no page
   transform and no reader filter: the recognizer sees the pages as they were
   drawn.
4. The provider sends one request to `Ocr::Recognizer`; the worker tiles the
   image and reports each finished tile. The provider echoes the progress for the
   current token and drops it for any other.
5. The result becomes one line per non-empty block, in reading order. The lines
   are cached by the band key and emitted with the token. A failure (no model,
   page not decoded, worker error) is emitted as `dialogueFailed` and shown in
   the note.

`Ocr::NotePanel` is a child of the viewport, so the page rect from
`ocrContentRectInViewport()` and its own geometry are in one coordinate system.
`Ocr::noteRect()` centres the note on the page and puts it
`margin` pixels above the page top. If that would place it above the view, the
note is pinned to `y = 0` and is allowed to cover the page; the page itself is
never moved or scaled. A manual place is kept as pixels and clamped; the default
place is recomputed on resize, scroll, zoom and page change. The note is hidden
and the request cancelled whenever `Viewer::updateNote()` finds the
sliced page is not the surface on screen.

## The history

There are two histories of the reader's layer, both `WebtoonEditHistory` (a list
of `UserLayerSnapshot`: marks, manual joins, seam overrides, rotations), both in
memory and never written. An edit after an undo truncates the tail, an identical
state is not recorded, the oldest step falls off at 100.

The browsing history is the book's. Its first step is the state the book was
opened with; each gesture records after it succeeded. Browsing writes every
gesture as it is made, so walking its history is a gesture too: the step is
restored and written, and the reader stays on the page they were looking at.

The manual cut has its own history, starting at the layer the session opened on,
and an undo inside it reaches no browsing step and no step of a previous
session. Saving appends exactly one `Manual cut` step to the browsing history, so
one browsing undo takes the whole session away and one redo brings it back.
Discarding records nothing: the browsing history keeps its place and its redo
tail, and the session's steps go away with it.

Undo and redo replace the layer with a snapshot and let
`Render::restoreWebtoonLayer` cut the book again. Render anchors on the slice the
reader was on (its first band's row), not on row 0 of the file page. The view
stays on the cut, and in the manual cut the frozen page is not touched: a step
moves lines and marks on the page the session opened on, it never re-cuts or
re-freezes it. A direct edit that changes which rows a page shows (a keep, a drop,
an edge, a box, `Restore hidden bands`) is a draft in the same way: it changes the
layer and the marks, and its new cut is laid out when the view is switched or the
session ends. The overlay
rebuilds from the frozen bands and the new marks, the original-page strip and the strip
refresh, the strip follows the box, and a line selection is dropped because the
step may have removed or moved it and a selected row is painted even when no mark
names it.

The dirty flag in a session is the snapshot against the session's first step, so
undoing back to it leaves the book as clean as it was opened. The panel's undo and
redo buttons follow the active history (the drawing page and the browsing page
have one pair each), and the page plan's pair is disabled in this mode
(`decisions/0035-two-histories.md`).

## Jumping

`G` opens the go-to window of the mode (or of the reader) on a page field, not
on the step field. The webtoon window remembers the unit the reader last
navigated in (`WEBTOON_GOTO_UNIT`: 0 is the page of the file, 1 the sliced
page) and opens on that field; a profile that never answered opens on the
sliced page when its numbers exist and on the file page when they do not.
Opening the window writes nothing.

A typed number makes the field a destination, and the relative keys jump in the
unit of the field they are in, even when the middle shows the other one. The step
is `WEBTOON_JUMP_STEP` / `READER_JUMP_STEP`, a change in the window is written
back, and a jump clamps at both ends. `Render::goTo` lands on the slice that shows
the top of the file page asked for; in the manual cut's whole page the jump
scrolls the strip, and the slice follows an explicit move on arrival.


## Waiting for a page

The wait is explained from what was detected, never from the file suffix:
`CompressedArchive::isSolid` asks the 7z backend for `kpidSolid` and keeps
`Solid`, `NotSolid` and `Unknown` apart; the libarchive and unarr backends say
`Unknown`. `FileComic` emits `archiveSolidKnown` once the archive is open, so
`Render` can say a comic is solid only after that answer and never opens the
archive on the GUI thread. `Render::webtoonMeasurementOrigin` records whether
the state came from the database, the cache or the measurement log (resumed) or
was measured fresh. `Webtoon::waitReasons` is the pure decision: a fresh
measurement names the first measurement, a resumed one names the resumed
measurement, a solid archive is named only when it is `Solid` and the book is
measuring or the page on screen is waiting for its bytes
(`Render::isCurrentPageWaitingForBytes`); a finished book with nothing waiting
returns nothing. Both surfaces format those reasons through `Viewer`: the
panel's explanation line (`WebtoonTools::setWaitExplanation`) when the panel is
shown, and `Viewer::loadingMessageText` in the middle when it is hidden
(`webtoonToolsShown` false, including the classifying phase and a page manga
with slicing off). A changed wait only updates the explanation line; the panel's
height still follows its content (X36).

A page read on its own (`Render::requestWebtoonPageBytes`) and a page the
sequential loader produced are the same thing to the renderer: both write
`pagesReady` (`Render::onWebtoonPageBytesLoaded`, `Render::pageRawDataReady`).
`Comic::imagesLoaded` marks the end of the loader; after it, a page with no bytes
and no pending read emits `currentPageReady` rather than `processingPage`, so the
middle settles on `Page not available!` instead of a spinner. A slice whose
render finished with an empty buffer is remembered in `webtoonFailedSlices` and
is not retried on every update (W89, `0043`).

The loader asks the archive for one section of pages at a time
(`FileComic::getSections`). A split at the reader's page can leave a section
with no pages, and an empty index list means **nothing to extract**, never "the
whole archive": the 7z backend read it as the latter and re-extracted a
1825-page book once per empty half, so the loader never reached `imagesLoaded`
and the sweep never started (H38, `0021`).


## Saving

An edit is a draft:

- `Render::editWebtoonUserMarks` sets `webtoonMarksDirty` and emits it.
- `saveWebtoonUserMarks` writes the cache and lets the window store the state
  with the library and next to the comic (`Viewer::webtoonStateChanged`). It is
  `Save and stay`, and the save key when the setting says stay.
- `finishWebtoonLineCut(true)` is `Save and exit` and the key when the setting
  says exit; the whole session becomes one browsing step.
- `WEBTOON_CUT_SAVE_AND_EXIT` chooses what the key does; the two buttons are
  always both available. A clean session can still be left by the key when it is
  set to exit, so `updateSaveActionState` enables it for the dirty flag or for
  the setting (`0039`).
- Closing the book writes it; entering another book saves the outgoing one
  first. Closing the reader window is an implicit exit of the cut and asks first
  (`requestLeaveWebtoonLineCut`).
- `Discard changes and exit` is the opposite of saving, and it is the only path
  that clears a draft instead of writing it: restore the session snapshot, set
  the dirty flag back to its value on entry, reset the history, write nothing.
- The prompt's "Do not ask again" writes `WEBTOON_CUT_ASK_UNSAVED` false and
  `WEBTOON_CUT_UNSAVED_ANSWER` to the chosen answer; the options dialog sets the
  first back to true. A Cancel stores neither (`0040`).
- Outside the manual cut, a split or a join is written at once.

### Where the layer lives

The layer sits beside the automatic table, never in it: its rows are the stored
pixels of a file page, so a change of the cutting rules does not move them, and
it carries its own `kUserCutVersion` for that reason. Three stores hold it and
one version governs all three: `webtoon_state.user_cuts` in the library
database, the `userMarks` member of the sidecar next to the comic, and cache
format 17. Version 1 held the lines and the dropped ranges; version 2 adds the
disabled machine cuts and the kept bands and still reads version 1. A
`forcedSplits` list of an older build is migrated once, when the state is
adopted.

The version is the only thing that drops the layer. Re-measuring keeps it,
because the rows name the drawing and the drawing did not move; opening another
book still clears it. See
[`../webtoon-slicing/decisions/0015-user-marks-outlive-the-cutting-rule.md`](../webtoon-slicing/decisions/0015-user-marks-outlive-the-cutting-rule.md).

A re-measure is the one path that used to drop the measurement and the layer at
the same time. It now writes a reduced state before the analysis restarts
(`stateForRescan`): `analysisVersion` 0 is the switch that makes the next open
drop the stored content and sample the seams again, `complete` false keeps a
sidecar without a cut table readable, and the page sizes, the layer, the
rotations, the manual joins, the seam answers and the kept colours stay. The
measurement arrays stay in the copy handed to the database because its content
blob is also where it keeps the manual joins and seam answers; `adoptWebtoonState`
drops them on the next open and the sweep overwrites them. The cache is cleared,
because it holds the old measurement under the same key. See
[`decisions/0036-a-rescan-forgets-the-measurement-not-the-layer.md`](decisions/0036-a-rescan-forgets-the-measurement-not-the-layer.md).

### When the stores are written

The sidecar and the library record are a snapshot of the open book, not a verdict
on it (`../webtoon-slicing/decisions/0019-the-file-is-a-snapshot-not-a-verdict.md`).
The page sizes, the machine's seam answers, the layer, the background, the
rotations and the forced splits are final as they are measured, so they are
written while the sweep runs. The cut table and the measurement blob are the two
whole-book parts: the table because a virtual page number is book-global and a
published page is frozen (`0013`), the blob because it is 26 MB. Both wait for
the last page, and `kind.complete` says whether this file carries them.

A burst of measurements is one write (1.5 s after it settles); an explicit save
writes at once; a comic and the revision of the last store are remembered, so a
page turn does not rewrite the table of a finished book. A background write never
carries an unsaved manual-cut draft: the lines reach the store when the reader
saves them, so `Discard` can still take them back. A file without cuts is
valid: `stateFrom` takes the sizes, the seams, the content flags and the layer,
and `startWebtoonAnalysis` resumes the sweep from there. That is what makes the
first save of a long session worth something even if the reader closes it before
the last page.

The page measurement itself is also appended, one record per page and per seam,
to a log beside the cache (`../webtoon-slicing/rules.md` I26,
`../webtoon-slicing/decisions/0020-the-measurement-is-appended-not-rewritten.md`).
The cache keeps 64 books and rewrites its whole file when it saves; the log
outlives that window, costs one small append per burst, and ignores a record cut
short by a crash. The cache writes the page blob only when the log could not take
it, so a read-only cache directory degrades to the old big file instead of losing
the measurement.

The per-page data the cutting rule is tuned against (`W113`) leaves the reader
through **Export the corrections and the measurement…**: one JSON object with one
entry per file page (its empty bands and whether its content was measured), the
cut file as it stands, the layer and the counts the sweep reached. It is written
beside the comic as `<comic>.ywc.dataset.json` and does not wait for the book.

A sweep that stops is no longer silent (`../webtoon-slicing/rules.md` H36). The
end of the sequential load starts the content and seam sweeps. Each sweep has its
own 45 s clock, moved only by its own answers: a page measured around the reader
used to reset the clock, so a seam pair that never answered was never replaced
while the reader browsed. A stalled sweep drops its in-flight jobs and asks again;
a pair that stalls three times is settled without an answer, as is one whose page
or shape never arrived. A settled pair stays out of `machineSeams` and stops
holding the table off the disk: one unreadable page is not a book that can never
be stored.

The same counters feed the panel (H37). `Render` exposes whether the loader is
done, how many pages it has delivered, the work left, the rate and the idle
time; the stage says `Reading the file` or `Measuring the cuts`, and `Ready`
only appears when every seam and every page is measured. While the file is still
being read, the second line says how many pages have reached the reader and the
bar follows that read, so a loader doing its work and a stuck one do not look the
same. The sweep itself starts on the pages the loader has already delivered
(H39): only the pairs and pages whose bytes are here are asked for, one sweep
page in flight while the file is read and a few after it. `WEBTOON_SWEEP_PAUSED`
is the reader's own switch: it stops the walk over the rest of the book and lets
the page on screen and its neighbours keep their foreground measurement. The
manual cut suspends the walk through `setWebtoonSweepSuspended` without touching
the stored switch, and both resume the walk where it stopped.

## Settings

| Key | Default | Meaning |
| --- | --- | --- |
| `WEBTOON_PROCESSING_AUTO_ENTER` | true | open a webtoon in the mode |
| `WEBTOON_SOURCE_MAP_VISIBLE` | true | show the source strip |
| `WEBTOON_SOURCE_MAP_WIDTH` | 300 | its width, 96-900 px |
| `WEBTOON_SOURCE_MAP_FIT` | true | the strip follows the page aspect, up to the width above |
| `WEBTOON_CUT_LINE_OVERHANG` | 24 | how far a line runs past the drawing, 0-200 px |
| `WEBTOON_VIEW_SOURCE` | false | the middle shows the source pages (a look, not a mode) |
| `WEBTOON_READ_SLICE_FIT` / `_ZOOM` | `FullPage` / 100 | browsing the sliced pages: its fit and width |
| `WEBTOON_READ_WHOLE_FIT` / `_ZOOM` | `Page` / 100 | browsing the original pages: its per-page fit (`ContinuousViewModel::FitMode`) and zoom |
| `WEBTOON_CUT_SLICE_FIT` / `_ZOOM` | `FullPage` / 100 | the manual cut's sliced page: its fit and zoom |
| `WEBTOON_CUT_WHOLE_FIT` / `_ZOOM` | `Page` / 100 | the manual cut's original page: its reference-page fit and zoom (100 = one original page is whole by fit) |
| `WEBTOON_CUT_WHEEL_SCROLLS_ONLY` | true | the wheel scrolls the frozen page and never turns it while the manual cut is open |
| `WEBTOON_CUT_ARROWS_SCROLL_ONLY` | true | bare Up/Down scroll the frozen page, even when they are also bound to the page turn |
| `WEBTOON_PANEL_SIZE` | unset | the size the reader dragged the panel to |
| `WEBTOON_PANEL_SIZE_SET` | false | whether that size is the reader's own; an old auto-stored size is ignored |
| `WEBTOON_SWEEP_PAUSED` | false | the reader stopped the walk over the rest of the book; the manual cut suspends it too, without changing this |
| `WEBTOON_JUMP_STEP` | 10 | default relative jump after slicing |
| `READER_JUMP_STEP` | 5 | default relative jump in the normal reader |
| `WEBTOON_GOTO_UNIT` | unset | the field `G` opens on: 0 file page, 1 sliced page; unset opens on the sliced page when it exists |

The panel keeps no numeric cutting rule: page aspect, smallest drawing, band
drift, width tolerance and the gap rules live in `Options > Webtoon` only.

`common/reader_settings.*` is also the shared reader of those Options keys.
`loadWebtoonProcessingSettings()` reads the thirteen editable keys with the
defaults above and clamps the numeric ranges; an unknown gap or margin mode is
the default, and the remembered `WEBTOON_CUT_UNSAVED_ANSWER` is exposed only as
a read-only boolean for the hint. `saveWebtoonProcessingSettings()` normalizes
both sides and writes only keys changed from the baseline.
`withRecommendedWebtoonCuttingSettings()` resets the seven cutting fields the
reader's Restore button writes and leaves the percent margin, overhang, save
key and jump fields alone.

The library Options Reader page duplicates the reader's Webtoon processing
group with the same labels and tooltips, loads the snapshot when shown and
saves changed keys only. Restore updates the controls and waits for Save;
Cancel writes nothing. The reader's own Options page keeps its immediate
writes and its cleanup of retired keys. `common/webtoon_cache_storage.*`
owns the reader's cache directory and file removal (`*.bin`, `*.cuts.txt`,
`*.measure`). It resolves the reader's cache folder from either application:
the reader's own `CacheLocation` is used as it is, and the library replaces the
application component of its `CacheLocation` with the reader's application name
instead of clearing its own empty cache folder. `Webtoon::Cache::clear()` and
the library's Clear slice cache button both call it; it writes no setting.


## The reading position of a sliced webtoon

`comic_info.currentPage` remains the file-page progress the library uses.
While the reader is on sliced pages, `Viewer::webtoonReadingPosition` also
returns the exact slice: `Render::currentWebtoonSliceSourcePage` is the source
page of the slice's first band, `currentSliceIndex()` is the slice in its run,
and `currentVirtualPage()` is its global number, together with the analysis
and slicing versions. `MainWindowViewer::storeWebtoonPosition` writes that row
to `webtoon_position` (0-based numbers, `DB_VERSION 10.10.8`) on close and on a
one-second debounced turn; the row is independent of the measurement storage
setting, and clearing it is the fallback whenever the view is not on sliced
pages. `MainWindowViewer` remembers whether the open book actually loaded a
row (`webtoonPositionStored`, from `storedWebtoonPosition`): a page manga that
had none skips the database entirely on its turns, while a book that had one
still clears it once when it stops being a sliced webtoon.

`Render::setStoredWebtoonPosition` receives the row before the comic opens.
`startWebtoonAnalysis` records whether the open adopted storage and points
`currentIndex` at the saved source page before the first cut so the run that
holds the slice is cut first (H35). `Render::applyPendingWebtoonPosition` runs
after the initial `renderAt`, after re-enabling slicing, and after a scheduled
rebuild: it waits while the run has no table yet, accepts the slice when
`readingPositionFits` says the versions match and, once the table is final, the
virtual page still maps there, and clears the pending row on any user
navigation or version mismatch. `Viewer::updateComic` writes the slice's first
band source page as `comic_info.currentPage` when browsing sliced pages, so a
reopen without a usable position lands on the right file page rather than the
run start and the last file page still completes the comic.

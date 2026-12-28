# Testing the processing mode

## Suites

| Suite | What it holds |
| --- | --- |
| `webtoon_user_layer_test` | the layer's encoding (v1 and v2), normalization (including two lines of one page within a quiet band folded into one), the nearest line to an edge a few rows off (`aLineReportedAFewRowsOffIsStillTheSameLine`), disabled cuts, a disabled cut that survives a moved boundary, kept bands, application to a page, a top-edge move, a line in a blank the page rule dropped and a line on the first row of the drawing below it (`aLineInABlankBetweenBandsStartsANewPage`, `aLineAtTheFirstRowOfABandStartsANewPage`), the machine's compressed bands yielding to the reader's marks, the page edges as compressed rows with a keep that gives them back, and a join clearing the one line or unfold that held a boundary apart (`aJoinClearsTheLineThatCutTheBoundary`) |
| `webtoon_region_model_test` | regions between cuts, hit testing, keeping one region of a wider range |
| `webtoon_cut_overlay_test` | the marks over one page: click to add, select, drag, move, the right click's report of the row, line, band or region under it (`Webtoon::MenuContext`), the selected line's casing and handles only on the band that holds it (`aSelectedLineIsShownOnlyInTheBandThatHoldsIt`), overhang, dimming, the grey compressed band with the reader's badge, a line on the slice edge, the page frame and its per-edge flags, the junction seam and its label, and the focus click guard |
| `webtoon_source_map_test` | the whole-book layout, the band box, the spotlight, the dropped tint, the compressed band and its grey badge, the scroll, the fit width, the file-page number slot that grows with the page count, a click on the slot, a click that jumps or peeks, the browsing right-click menu, the focus click guard, the top and bottom edge drags, a click on the source page, and the forced follow |
| `webtoon_edit_history_test` | the snapshots: undo, redo, truncation, identical state, limit, a new book |
| `webtoon_measurement_log_test` | the append log: a page and a seam coming back, the newest record of a page winning, a record cut short leaving the whole ones readable, another analysis version or page count not read, a removed log, and a book without pages not logged |
| `webtoon_sections_test` | the flat surface of the page's tools: the rows and their order, each row's actions side by side, the actions that hide when the page cannot take them, the one `Cancel the join` label for every kind of join (`theUnjoinButtonHasOneName`), the session row replacing the browsing rows, the whole-page and preview labels, the one undo pair and the step list, the gear and the help, the two cut-navigation switches and their stored choice, the status line above the surface, the wait explanation's detected reasons and its status-block line (`theWaitExplanationNamesOnlyWhatWasDetected`, `theWaitExplanationFillsTheStatusBlockOnlyWhileItApplies`), the window as tall as its content, the reset, and the page keys from a button |
| `webtoon_position_test` | the reading position: the cut-version and virtual-page rule, the SQLite position store round trip, upsert, clear, and an old library without the position table |
| `main_window_viewer_test` | the mode end to end: entry, borrowed slicing, strip and fit, the original-page strip, the manual cut surface, a draft edit that keeps the frozen page, the current cut region, line move/disable, a line that is reported a few rows off the row it is stored at (`aMovedLineLeavesOneLine`, `aMovedBoxDoesNotStackCuts`), a joined page split again from its own button (`aJoinCanBeSplitAgain`), a folded page taken apart and put back (`aFoldedPageOffersAWayBack`), a join that leaves the page above alone (`aJoinDoesNotDragThePageAbove`), a join across a file seam that keeps the reader's line below (`aJoinAcrossAFileBoundaryKeepsTheLinesBelow`), a seam join that leaves the page above alone and makes no cut pass (`aSeamJoinKeepsThePageAbove`), a dismantled fold joined again from either half (`aDismantledFoldIsJoinedAgain`), a line drawn in the fold's blank or on the strip's first row starting a page of its own (`aLineInAFoldedBlankStartsANewPage`), a dismantled seam joined again with the ordinary button (`aDismantledSeamIsJoinedAgainByTheButton`), the undo that needs no scroll (`theUndoButtonNeedsNoScroll`), compressed bands, the cut anchor, a saved top trim, the top edge and the box, page flow, save and stay, the save key's setting, escape, the unsaved prompt, closing the reader, discard, the frozen drag, the two histories, the peek, the whole page opening on the cut, the preview of the draft, a display key that rescales the frozen page instead of re-cutting it (`theDisplayKeysNeverRecutTheManualCut`), a background message that cannot take the frozen canvas (`aBackgroundMessageCannotReparentTheFrozenCutCanvas`), an undo that keeps it while the page count comes back (`undoingADraftLineKeepsTheFrozenCanvas`), the wheel and a rebound Up/Down that scroll instead of turning the cut (`theWheelScrollsTheSlicedCutWithoutTurningIt`, `theArrowKeyScrollsTheCutEvenWhenItIsThePageTurnKey`), the preview that the wheel still turns (`theWheelTurnsThePreview`), the page menu of each mode (`normalBrowsingKeepsTheWholePageMenu`, `cutModeOnlyOffersThePlanCommands`, `webtoonBrowsingKeepsTheStripCommandsFirst`, `aRightClickInTheManualCutOffersTheSessionCommands`, `aRightClickOnALineOffersThatLinesActions`, `ocrModeOnlyOffersTheCaptureCommands`, `comparisonMenusOfferTheTools`, `thePageMenuNeverOffersAnActionTwice`, `theJoinVerbsSitFlatBesideCancelTheJoin`, `theOldUndoSplitActionIsGone`), the layer's undo while browsing without the processing mode (`undoIsAvailableWhileBrowsingASlicedComic`), the paused sweep saying why and finishing (`thePausedSweepSaysWhyAndFinishes`), `thePanelExplainsTheFirstMeasurement`, the saved virtual page restored on reopen and the slice's file page saved as progress (`theReaderReturnsToTheSavedVirtualPage`), jump and its keyboard, the on-demand and undecodable page, and the re-measure keeping the layer |
| `webtoon_slicer_test` | the row-to-slice lookup: the band that holds a row, the next band below a dropped range (a jump and the continuation of a trimmed top), and the last band above a row at or past the page's end |
| `reader_preferences_test` | the shared reader settings helper: the Webtoon processing keys, defaults, clamping and unchanged answer flag, the changed-only save that preserves an external write, and the shared cache clear that removes only its own files and resolves the reader's cache folder from either application |
| `ocr_note_test` | the turned-unit provider: the stored bands are composed upright, one request per slice, the cache, a late answer dropped, progress and failure, and the note's drag and double-click |
| `ocr_note_layout_test` | the note's place: the gap above the page, the page centre, the pinned top when the gap is short, and the viewport clamp |
| `ocr_worker_client_test` | the worker's tile progress, shared with the capture panel |
| `ocr_window_test` | the capture panel's thin progress bar, and the capture itself after the shared recognizer moved behind `Ocr::Service` |

## Running them

```bat
cmake --build build --target all
ctest --test-dir build --output-on-failure
ctest --test-dir build -R "webtoon_|main_window_viewer_test" --output-on-failure
```

The cases the mode claims are listed in `rules.md`, one `F:<slot>` per row;
this file does not repeat them. To list the window suite's cases without
running them:

```bat
build\bin\main_window_viewer_test.exe -functions
ctest --test-dir build -R main_window_viewer_test --output-on-failure
```

`main_window_viewer_test` builds the real window and runs offscreen
(`QT_QPA_PLATFORM=offscreen`, `QT_QUICK_BACKEND=software`). It has a known
timing flake in a few spread and comparison cases; when the full suite fails,
run the window suite alone before suspecting the mode.

The suite turns `WEBTOON_PROCESSING_AUTO_ENTER` off in its setup, because most
of its webtoon cases open a strip for another reason. The cases about the mode
turn it on themselves.

## The library Options page

`library_window_test` holds the library Options Reader page: it shows the
Webtoon processing defaults, writes the same `YACReader.ini` keys the reader
reads while keeping unrelated keys, reloads values changed while the dialog was
closed (including out-of-range values), and checks that Restore waits for Save
and Clear slice cache removes only cache files.

```
ctest --test-dir <build> -R library_window_test --output-on-failure
```

Use the release library launcher for this machine (the local build knowledge
names it), open a library and go to **Options > Reader**. Under **Webtoon
processing**:

1. Change the switches, Ctrl+S choice, overhang and cutting fields, click Save,
   then open the reader's Options and the webtoon panel: the reader must show
   the same values and keep its own controls and behaviour.
2. Change a value in the reader, close and reopen the library Options: the page
   must show the new value. Cancel after editing and confirm the file is
   unchanged.
3. Click **Restore the recommended values**: the cutting fields reset in the
   dialog; Cancel must leave the file alone, while Save writes the recommended
   values without changing the cut-save, overhang, jump or margin-share fields.
4. Click **Clear slice cache**: cached `.bin`, `.cuts.txt` and `.measure` files
   of webtoons disappear; unrelated files and all settings stay.

## The manual check

Open a webtoon from a real library with the mode on and check, in order:

1. the mode opens by itself, paged, with the source strip on the left; while a
   book is first measured the panel names the first measurement, and a solid
   archive the backend reports adds the solid sentence; a finished book hides
   it, and a non-solid or unknown archive never gets the solid sentence;
2. the window shows every tool the page offers in rows: a step and `Go to…`, the
   orientation buttons, the join row only if the page has a page above or below
   (or an open join), with `Join above` / `Join below` when the boundary is apart and the same `Cancel the join` when it is joined, `Manual cut` / `Whole page` / `Preview`, the
   `Original` / `Sliced` switch, and `Undo` / `Redo` and the step list only when
   there is a step to walk. Take a joined page apart and join it again with the
   same buttons, also after taking a fold apart or drawing a line: the entry never
   says `Dismantle` or `Restore`, and no click leaves the pages unchanged. Nothing
   folds and nothing scrolls. `Manual cut`
   replaces the browsing rows with `Save and stay`, `Save and exit` and
   `Discard changes and exit` and the middle keeps the page it was on. Press
   `Shift+X` twice: the first press enters the session, the second leaves it,
   and the button's tooltip and the help name the same key. Rebind it in the
   shortcut editor and check that the tooltip follows without reopening the
   panel. The same key is printed under the button's name, as `Ctrl+Z` and
   `Ctrl+Shift+Z` are under `Undo` / `Redo`, `Ctrl+S` under the save button the
   setting names (and only there), and `Delete` under a selected line's delete.
   The first
   and last row of the slice are
   drawn just inside the page frame, so a cut on the slice boundary is visible.
   A click on the page adds a line at that row and selects it; a click on a line
   selects it, and dragging it moves it. A right click opens the page menu at the
   pointer: the action of the line under the pointer (`Delete this line`,
   `Disable this cut`), of the region (`Mark as compressed`, `Mark as shown`) or
   of a compressed band (`Show this band`) comes first, then `Save and exit`,
   `Save and stay` and `Discard`. A right click on a line selects it first, like a
   click. The book's file commands are under `File`, the rest under `More`.
   The menu does not offer joining, turning or the preview in the session, and
   `Save and stay` is grey while the session is clean; `Save and exit` leaves
   and the browsing page comes back. The page is frozen as one drawing: adding
   lines never resizes or repaints it under
   the marks. Press `+` and then `W` / `V` / `A` after a line: the page keeps the
   same rows and only its size changes; a display key never lays the draft out.
   Behind the gear, `The wheel only scrolls` and `Up and Down only scroll` are
   ticked: scroll the frozen page to its edge and turn the wheel, then press
   `Up`/`Down`: the page stays the one being edited. Untick one and repeat: that
   gesture turns again. `Left`/`Right` always turn. The selected line gets a
   light or dark casing and a handle at each
   end in the margins, and the pointer turns into a vertical resize cursor near a
   line, so the selection is visible on paper and on ink. A right-click "do not
   show" is a draft too: the picture, its rows
   and the file page stay where they are, and only the marks change; switch to the
   preview (or the whole page and back) to see the new cut. The same holds on the whole page
   (an edit never scrolls it) and on `Original page` (an edit never scrolls it). A
   page that joins two files is cut band by band, each line on the
   file page of the band it lands on; the whole joined page keeps one frame, and
   the junction is one dashed line naming the page above and below (`10│11`).
   Switch to another window and click back on the page: the first click only
   brings the reader forward and adds no line, the second one adds a line.
   Adding a line is instant, whatever the
   length of the book. The bottom page flow does not open while the manual cut is
   open;
3. a machine line selected in the original page turns grey with `Disable this
   cut`, a second step re-enables it; `Delete` removes a selected user line and
   drops the region under the pointer when no line is selected;
4. `Ctrl+S` clears "Unsaved changes"; the browsing page comes back only after
   saving or discarding, and closing and reopening the book keeps the layer;
5. `Discard changes and exit` leaves at once, without a question: the middle shows
   the slice the session opened on, the layer lost the session's lines and strip
   edits, the panel no longer says "Unsaved changes", and `Ctrl+Z` does not bring
   a discarded step back;
6. the panel's `Original page` shows every file page on the reader's continuous
   strip with the cut layer read-only over it; it opens on the current cut, not
   on the top of the file page, even when the page is taller than the window and
   the band did not move. Turning to another page while it is open keeps the
   strip: the sliced page (or a loading message) is never drawn over it, and no
   switch to `Sliced` and back is needed to clear it. That control only chooses
   the page set: it does not change the reader's mode, fit or zoom, and going
   back lands on the row in the middle. W, V, A, `+` / `-`, Ctrl+0 and Ctrl+wheel
   change the original-page display's own fit and zoom, not the reading fit or
   any other view. Left and Right turn original file pages, Home and End jump to
   the first and last, and scrolling never moves the slice. A right click on a
   compressed band shows it. In the manual cut the page set is kept: starting the
   cut while the original pages are up opens the editable strip directly;
   `Original` / `Sliced` switches the cut's original and sliced pages, and
   leaving the cut returns to the page set now shown. The whole-page control
   (labelled `Whole page`, then `Only the current cut region`) shows the same
   strip with the cut lines, compressed bands and dropped regions editable on it
   and takes you back to the sliced page. The left strip and the panel stay up in
   the manual cut. It is on the reader's own background, the pages touch, and it
   opens fitted so that one original page is whole, on the page of the slice; a
   joined slice opens centred on the join. Up, Down, PageUp, PageDown and the
   wheel scroll the pages continuously. `+` / `-` zoom the strip and Ctrl+0
   resets it; W, V and A change the cut's own fit and never write the reading
   fit or zoom. A right-click on a region offers `Set as the current cut region`,
   and the panel and the strip box follow it. Add a line above the slice, move
   it, compress a band and undo: the strip stays open, where it is, and the panel
   follows the new slice. A page turned while reading is shown upright here.
   Leaving the cut on the sliced page lands the sliced view on the current cut
   region: the slice the session opened on, the one just named, or the piece the
   last edge kept in view (a top edge keeps the lower piece, a bottom edge the
   upper one). Edits made on the original page do not scroll it.
   `Restore hidden bands` brings every hidden band back into the layer; the marks
   change on the frozen page, and switching to the preview or the whole page and
   back shows the new cut. `Preview the current cut` is the clean look at the
   draft: the sliced page with the marks off and the pointer read-only, on the
   current cut region; it turns slices, writes nothing and adds no history step,
   its label turns into `Back to editing`, and going back freezes the slice that
   was previewed. It and the whole page are exclusive. The instructions are in the
   bottom fold and can be
   selected and copied. Turning the slice with Left/Right or the wheel paints
   that slice and only that one: the previous picture is held for the moment its
   successor takes to render (the page never goes blank), no slice is repeated,
   and none is skipped, quickly or slowly, forwards or backwards;
7. the left strip scrolls to another file page, the band is the only lit part,
   each file page carries its number in the strip's right-hand slot with a line
   between pages, and a click on that slot draws nothing,
   a tall page makes the strip narrower, the pointer over its right edge is the
   left-right resize cursor with a tooltip naming the drag, and a double click on
   that edge fits it again. In the manual cut, drag the box edge: the middle does not move while the
   edge is under the pointer, and on release the marks change on the same frozen
   page; switch to the preview or the whole page and back to see the slice the cut
   made. The
   step is in the history and `Ctrl+Z` takes it back. Drag the bottom edge up: the
   page stays the page above, with less blank under it and the old cut grey; drag
   it back down: the same page grows and does not jump. Drag the top edge down
   twice: the lines above the page are compressed, the page above does not grow,
   and only one blue line exists. Drag it up across the blank above twice: the
   page above is cut at the new row, its tail joins this slice, and again only one
   line exists. Do both on a joined page, then drag the whole box: the top follows
   the top rule, the bottom the bottom rule, and the box stays on screen.
   Right-click a region to compress or show it;
8. scroll the strip away from the page during a session, edit the page, and press
   `Discard changes and exit`: the middle and the strip come back to the same
   slice, with the band boxed and in view. `Save and exit` does the same;
9. the bottom flow shows the file pages with their real thumbnails; its bar
   names the file page and the sliced page, and a card of a two-file drawing is
   the first of them. It does not open while the manual cut is on, and it comes
   back when the session ends;
10. `Ctrl+Z` and `Ctrl+Y` walk the steps, and the step list shows them;
11. `G` opens the window on the page field of the unit used last: `-` with no
    number jumps back by the step in that unit, `12` then `Enter` goes to that
    page, `12` then `+` is the box's own step, and reopening `G` puts the cursor
    on the same field; the two buttons read `Lower page number` / `Higher page
    number`, and the panel's step buttons agree;
12. switching to the light interface theme leaves the window's headings, buttons
    and history readable; the window opens at the height of its rows, and the size
    after dragging the grip survives a restart;
13. drag the window to the lower left, close the book and reopen it, then resize
    the window: the window returns to the same relative corner, not the top-left;
    `Reset panel position and size` in the settings brings back the top-right
    place and the natural size, and that reset survives the next book;
14. each view keeps its own fit and zoom. Set the browsing sliced page to fit
    width, the browsing original page (`Original page`) to fit page and zoom it,
    the cut's sliced page to fit height, the cut's whole page to a fit and zoom of
    its own; then switch among the four in both directions and exit the cut: every
    view is where it was left, the manual cut keeps the page set it came from and
    returns to the current one, and the ordinary page-manga fit and zoom (open a
    page comic and press W / V / A, + / -) were never changed by any of it.
    Close the book and reopen it, then restart the application: all five still
    open on those values. While the cut's whole page is up, W / V / A change only
    its fit and `+` / `-` only its zoom; the browsing original page responds to
    W / V / A, `+` / `-`, Ctrl+0 and the wheel the same way;
15. browsing, the strip carries the machine's cut lines and grey bands on every
    page in view, the pages above and below the current one included, and the
    rows the cut hid at a page edge carry one too. Click another page in the left
    strip: the middle jumps to its slice. Click a hidden band (grey, or red for
    one you dropped): the middle shows those rows only, the strip boxes them, and
    the panel names the page and the rows; the next turn lands on the slice below
    the band and the previous turn on the slice above it, and the band never
    becomes a page of the book. Right-click a band: one action hides or shows it
    and opens the manual cut on it. Drop a band and save: its grey machine
    reminder is gone and the red minus is what the page shows. Change another
    band and choose `Discard changes and exit`: the grey reminder is back, because
    the machine's table was never edited. In the manual cut, draw a line, undo it
    with the panel's button (`Ctrl+Z` also works): the line goes, the view stays
    on the same slice at the same scroll position, the page keeps its picture and
    its size (the undo does not re-cut it or wait for a page render), and the
    panel's redo brings it back at the same row. On a long book the undo returns
    at once, because it restores only the lines. Move a
    line and undo: the line returns to its old row and the view stays on that
    cut. Undo everything back to the session's first step: the book is as clean as
    it was opened. Save and exit: the browsing history has one new step, and one
    `Ctrl+Z` takes the whole session away (`Ctrl+Y` brings it back). Do a join or
    a rotation in browsing, then enter the cut and discard it: the browsing step is
    still there and still undoable;
16. leaving the mode restores the reader's view and, when the slicing switch was
    off, leaves it off;
17. add a line or a join in browsing, then `Measure this comic again` from the
    page menu: the book is measured again and the mark is still there. Close the
    reader while the sweep is still running and reopen the book: the mark is
    still there too, and the book is measured from its first page again. The
    sidecar the rescan writes holds the marks and no cut table: `cuts` is empty,
    `measurement` is null and `kind.complete` is false;
18. enter the manual cut on the last drawing of a page, draw a line inside it and
    right-click the piece below the line, `Mark as compressed`: the view stays on
    the piece above it, not on the page's first drawing. The same on a compressed
    band at the bottom of a page: `Show this band` lands on the nearest cut above
    it, not on the page's top;
19. change something in the cut and press Escape: the reader asks `Save` /
    `Discard` / `Cancel`; Cancel keeps the cut, Save writes and leaves, Discard
    puts the session back. Tick `Do not ask again` and choose Save: the next
    Escape writes and leaves without a question; check `Ask before leaving the
    manual cut with unsaved changes` in the options and the question is back. The
    menu's `Manual cut` switch and closing the window ask the same; a Cancel
    leaves the switch checked and the window open;
20. set `Ctrl+S in the manual cut` to `Save and stay`: the key writes the layer
    and the cut stays, the panel's `Save and stay` does the same, and `Save and
    exit` leaves. Set it to `Save and exit`: the key writes and leaves, even when
    the session is already clean;
21. open a long webtoon at a page the loader has not reached: the page is shown,
    not `Loading...please wait!`. A page whose bytes cannot be decoded settles on
    `Page not available!` and does not return to the spinner;
22. turn a slice sideways: the note appears in the gap between the top of the
    page and the top of the reader, never over the drawing while the gap fits.
    Make the gap shorter (zoom, a smaller window) until the note does not fit: it
    sits at the very top and covers the page's upper edge, and the page is not
    moved or scaled. A thin bar moves while the slice is read; turning back to a
    slice already read shows its text again without a second run. Drag the note
    and turn a page: the chosen place is kept; double-click it: it returns to the
    gap. The manual cut, the original page, capture mode and a comparison all
    take the note away. Move the OCR models out of `<build>\bin\ocr\models`: the
    note says why instead of waiting;
23. right-click the page in each state:
    - normal reading: the whole page list, in the window's order, and no
      submenu;
    - cut mode: `Cut mode`, the two points, `Mark this page`, the segment walk,
      `Undo/Redo cut edit` and the page turn on the first level; one `Set in
      point` pair, not the arrow spelling too; `File` holds the book and `More`
      the generic block;
    - a sliced strip: `Manual cut` first, then the joins, `Undo/Redo the cut`,
      `Webtoon processing`, the source map, the page and `Fit Width/Height`;
      `File` holds the book commands, `More` starts with `Empty band colours…`,
      `Measure this comic again` and the remaining fit/zoom commands;
    - the manual cut: the line, region or band action under the pointer first,
      a separator, `Save and exit`, `Save and stay`, `Discard`, then undo/redo;
      no page turn, no join, no plan on the first level; `File` and `More` at the
      end;
    - the comparison: its own verbs and the keyboard hand-over first, only
      `More`;
    - OCR capture: `Leave OCR capture`, `Note on a turned page` and the page
      turn first, only `More`.
    A book mode has `File` then `More`; comparison and capture have `More`
    alone. Neither submenu nests, and no command appears twice between the
    levels.
24. open the gear of the floating panel on a window shorter than its settings:
    the window grows to the block, the block is unfolded and its first row is at
    the top of the scroll area, not below the fold;
25. open a long book and correct a few pages before the analysis ends: the file
    next to the comic appears while the book is still being measured, with
    `"complete": false` and no `cuts`; wait for the last page and the same file
    gains the table. `Save cut data now` names the full path, and closing the
    reader mid-sweep keeps the corrections on the next open;
26. in the same book press `Export the corrections and the measurement…` behind
    the gear: `<comic>.ywc.dataset.json` appears beside the comic with one entry
    per file page, its empty bands and the lines drawn on it, without waiting for
    the book to finish.
27. find a page rule that folded two drawings of one file page into one page
    (the panel says `2 drawings on this page`): in the manual cut, draw a line in
    the blank between the drawings, or on the first visible row of the lower one.
    The lower drawing becomes a page of its own. Close the book and reopen it: the
    line is still there and still splits. A line already drawn by an older build on
    that row has the same effect on this open, without redrawing it. If the page
    is made of several bands of the one file page (the blank between them was
    dropped), click a line in one band: only that line gets the casing and the two
    handles, and the other bands show no handles at their edges.
28. open a long book whose measurement has not finished. The stage line says the
    file is being read, the line under it counts the pages that have come in and
    the bar follows that read; the seam count can already move before the file is
    fully read. Then the stage says the cuts are being measured; the line under it
    gives the seams left, how fast they are being measured and about how long is
    left, and says when the sweep has stopped moving. Tick `Pause while I work`
    behind the gear: the line says the measurement is paused and gives the work
    left, the page on screen still turns and still cuts, and the file keeps the
    progress it had. Untick it: the count moves again. Open the manual cut and
    close it: the pause switch is unchanged and the sweep is back.
29. measure a long book to the end, close the reader, and open more than 64 books
    so the per-user cache drops that one. Open it again with `Pause while I work`
    ticked: the measured pages and seams are back at once, the cut table is
    complete without a sweep, and `Measure this comic again` really measures it
    from the first page. The same holds for a comic in a read-only folder, where
    the sidecar cannot be written: the log lives in the reader's own cache and is
    the only store.
30. open a measured sliced webtoon, turn to a slice inside a joined run and not
    the first slice of its file page, close the reader, and open the same book
    again (with either storage choice): the reader lands on that virtual page,
    and the library row still shows the file page the slice opens on. Turn to
    the original page strip or leave the mode, close and reopen: the saved
    slice is dropped and the file page opens the book. Change the slice
    settings or measure the book again: the old virtual page is not trusted
    after the table changes.
31. in the manual cut, mark a band as compressed and save; join the pages above
    and below it; show the band again from the strip (or with `Restore hidden
    bands`) and save: the join that spanned the band is gone, the three pieces
    are separate again, and they can be joined in a new order. Undo that step or
    discard the manual-cut session and the hidden band and the old join come
    back together. Showing a band in another run leaves existing joins alone.
32. show a compressed blank between two automatic pages of one file page and join
    them: the page reads as one continuous band and `Join above` / `Join below`
    keep answering afterwards. The saved table has no two bands of one file page
    claiming the same rows, and reopening the book shows the same page.
33. open a book whose file holds both the measurement and the cut table: the
    panel says `Ready` while the table is rebuilt in the background, never
    `Measuring the cuts` with `0 still to measure`, and the book is readable
    meanwhile.

The real books, pages and paths for this check live under `.ai_tmp/` and are
never named in a tracked file.

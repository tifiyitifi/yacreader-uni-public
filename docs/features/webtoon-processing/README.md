# Webtoon processing mode

The reader turns a comic recognised as a webtoon into pages: one drawing per
page, cut at the empty bands of a long strip. That cutting is automatic and
deterministic. This mode is where the reader sees what the rule did and
corrects it: lines of their own, ranges they drop, joins between two drawings,
the orientation of a page, and a history to walk it all back.

## Entering and leaving

- `View > Webtoon processing` opens the mode for the comic on screen.
- `Options > Webtoon processing > Open webtoons in processing mode` (on by default) opens
  every webtoon in it. A page manga is left alone.
- The library's **Options > Reader** page carries the same **Webtoon processing**
  controls before a comic is opened. Both dialogs edit the reader's
  `YACReader.ini`; the library saves only the values that changed, reads them
  again whenever it opens and waits for Save after Restore the recommended
  values. **Clear slice cache** removes the cached measurements and cut tables
  from the reader's cache folder without touching settings; the library
  resolves that same reader folder from its own process.
- The mode reads pages: entering from continuous scroll turns it off for the
  visit and puts it back on the way out.
- Slicing is turned on for this book even when its stored switch is off. The
  stored switch is not written; leaving the mode puts the slice back as it was.
- Comparison and OCR own the reader when they are on. Starting one of them
  leaves the mode, and entering the mode leaves them.
- Cut mode can be entered from the sliced pages. It leaves the processing mode
  (its tool window and manual cut own the pointer) but keeps slicing on, and it
  edits the virtual pages the reader is browsing. The copy is composed from
  those slices and saved as PNG pages; it is a new comic and is not compared
  page by page with the original.
- Leaving by hand is remembered for the open book: the measurement goes on, the
  mode does not come back on its own.

## The surfaces

- **Source strip**, on the left over the page: the whole comic as it was drawn,
  one file page under the other, scrolled to the part on screen. Everything
  outside the band is dimmed by 60 %, the band itself is dimmed a little, and a
  dropped range carries its minus badge over the drawing it hides, so the
  drawing stays readable; a drawing made of two files lights both of its pages.
  Only the pages the viewport shows are decoded, and the others are let go. Its
  right edge is the handle: the grip lights up, the pointer says the edge
  resizes, and a tooltip names the drag and the double click; dragging changes
  the width, a double click fits the strip to the page again, and the View menu
  hides it. The strip floats over the reader area, so the page stays
  centred in the whole window.
- **The middle**, switched with the panel's `Original page` / `Sliced page`
  control. That control chooses the page set only; the normal and the manual-cut
  axis are separate. Browsing the original pages shows every file page as the
  reader's own continuous strip, upright, with the cut layer read-only on top;
  it opens on the current cut and keeps its own fit and zoom, with `W` / `V` /
  `A`, `+` / `-`, Ctrl+0 and Ctrl+wheel acting on it like the reader's other
  views. Left and Right turn original file pages, and going back to the sliced
  page lands on the slice that shows the row in the middle. The manual cut's
  `Whole page` is the same strip with editable overlays, its own fit and zoom,
  and its own page-set choice: entering the cut keeps the page set the reader
  was on (`ReadSliced -> CutSliced`, `ReadWhole -> CutWhole`), switching
  `Original / Sliced` inside the cut changes only that axis, and leaving the cut
  returns to the page set now shown.
- **The tool window**, in the reader area, holding every tool the page offers as
  groups of two columns: `Join` (`Join above` / `Join below` / `Cancel the join`,
  whichever made the join),
  `Cut` (`Manual cut` / `Whole page` / `Preview`, and `Restore` when the page
  hides rows), `View` (`Original` / `Sliced`), `Turn` (both rotations, `180°`,
  `Reset`, and the two mirrors), `Page` (`Go to…`, the step and its two buttons),
  `History` (`Undo` / `Redo` with the steps under them), and `Help and notes` at
  the bottom. One group holds one kind of action, two per row, so a label keeps
  its word. A tool that has a key prints it under its name, on the same tile:
  the manual cut, undo and redo, the save key on the button it will run, and the
  delete key of a selected line; a keyless tool keeps an empty line instead of
  saying "unbound", and a rebind shows at once. A heading folds its group, but
  every group starts open and only the
  help starts closed; an action the page cannot take is not shown at all, and a
  group left with nothing is hidden whole. The window is as tall as the open
  groups need and grows when one appears. `Reset` puts the page upright, clearing
  its rotation and mirroring. While the manual cut is open the browsing groups
  give way to `Save and stay`, `Save and exit` and `Discard changes and exit`,
  and the page menu puts the action under the pointer first, then `Save and exit`,
`Save and stay` and `Discard`.
  The measurement, the storage, the cut navigation switches, the fade and the
  diagnostics sit behind the gear, and the state of the book is printed above the
  groups so a short window keeps it. While the file itself is still being read,
  that line says how many pages have come in and the bar under it follows that
  read; once the file is read it goes back to the cut, with the seams left, the
  rate and the pause. The gear
  opens the settings block whole, unfolding it and growing the window
  to it, so a short window never leaves the block below the fold. The window moves
  by its title, resizes from its corner, and takes the
  keyboard: while a button has the focus the page keys still turn the page. The
  fade never runs while the manual cut is on. Its colours are its own, because
  its glass is dark in every theme. Its place is kept as a fraction of the
  reader, so closing and reopening a book, or resizing the window, puts it back in
  the same relative corner; a size stored by an older shape of the tools is
  dropped once, and `Reset panel position and size` brings back the default
  top-right place and the natural size.
- **The page menu**, on a right click over the page: normal reading keeps the
  whole list of the page's own commands, in the order the reader window
  registers them, and the state hides the commands of a mode the reader is not
  in. A mode is a short list of its own commands: cut mode offers the plan, its
  history and the segment walk; a strip starts with `Manual cut`, then the
  joins, the layer's undo/redo, the processing surface and the page; the
  comparison offers its verbs; capture offers the way out, the note and the page
  turn. The book's file commands sit one level down under `File`; the tools,
  window and help block and the mode's rarely used commands sit under `More`.
  These are the only two submenus, and neither nests. An entry that exists but
  cannot run is greyed. `Join above` / `Join below` sit beside `Cancel the join`
  on the first level. While the manual cut is open the top of the list is the
  action of the line, region or compressed band under the pointer (`Delete this
  line`, `Disable this cut`, `Mark as compressed`, `Show this band`), then
  `Save and exit`, `Save and stay` and `Discard`, then undo/redo; joining,
  turning, the plan and the file block are not in it because the frozen page
  cannot do them. The menu closes after one click; the tool window stays where
  the reader put it.
- **The page flow** at the bottom of the reader keeps the file pages of the
  comic, one card each, with the real page as its thumbnail. In this mode its
  bar reads "File page" and shows the sliced page beside it; the card of a
  drawing made of two files is the first of them.

## Keeping the place

A sliced webtoon reopens on the exact virtual page it was closed on, not on the
first slice of the file page that held it. The file page is still saved with the
comic, so the library list, an unsliced view and a re-cut book fall back to it
if the saved slice no longer fits the cut table. Closing on the original page
strip, in continuous scroll or with slicing off clears the saved slice; a
re-measure does too. The position is stored with the library even when the
measurement lives next to the comic.

## Manual cut

The manual cut is a mode of its own inside the processing mode: the **Cut** block
shows the browsing cut controls while the reader looks at the cut pages, and the
session controls while the layer is being changed. The block button and the View
menu action are both called `Manual cut`, and the switch has a key of its own
(`Shift+X` by default) that enters and leaves the session like the button; it is
rebindable in the shortcut editor, and the page menu, the F1 guide, the button's
tooltip and the panel help all show the current one. The browsing side has no save
button; the session side is where a line is added, moved or turned off, and
leaving it either saves or discards the session.

- The editing page keeps the sliced page it was opened on. The page is frozen:
  the label keeps that image and that size, so a line added inside it shows the
  regions on the same image, and the drawing cannot be resized or repainted under
  the marks. A strip edge dragged over the page does not change it either. The
  session is a draft: when the edge is let go, the layer and the marks change on
  the same frozen image, and the new cut is laid out when the preview or the whole
  page is switched, or when the session is saved or left. A fit or zoom key is
  the one resize the reader asks for: it lays that same frozen picture out at the
  new width and keeps its rows, so a key never lays the draft out. A background
  measurement or a page announcement does not replace it either: the frozen page
  stays on screen with its scroll position until the session is switched or left.
  Undo and redo on that page only change the lines: the picture and the position
  stay, however large the book is.
- `Preview the current cut` is the third view of the session: the sliced page with
  the draft's cuts laid out, read-only, so the reader can see the result without
  saving. The marks and the frozen picture come off, the pointer does not draw,
  and the left strip stays read-only. It opens on the current cut region and turns
  slices like the sliced page; its label turns into `Back to editing`, and going
  back freezes the slice that was previewed, so the new cut becomes the page the
  reader edits next. It writes nothing, adds no history step and shares the cut
  sliced page's fit and width.
- The frozen page has a thin frame while the manual cut is on, so the edge of the
  drawing is visible even on a dark page. A line on the first or the last row of
  the slice is drawn just inside the frame instead of on the edge: a cut on the
  slice boundary is the one the reader is most likely to have selected, and a
  two-pixel line on the widget edge used to be clipped to nothing.
- A page made of two file pages keeps one frame around the whole drawing, not one
  per band. The junction between the two files is marked on purpose: a long dash
  in the theme's colour with the opposite colour as a casing, so it is visible on
  white paper and on a dark drawing, labelled with the page above and below
  (`10│11`). It appears only while the manual cut is open.
- The first click after the reader comes back to the window only brings it
  forward; it does not leave a line where the pointer happened to be. The next
  click draws as usual.
- The strip has a number slot on its right: every file page writes its number
  there, with a separator between pages and the page on screen brighter. The slot
  widens with the page count, so a four-digit number keeps all its digits. It is
  outside the page, so a click on it is not a line.
- A click on the page adds one horizontal line at that row and selects it; a
  click on a line selects it, and dragging a line moves it. A drag on the page
  still adds a line at the row it is let go on. `Delete` or `Backspace` removes
  the selected line, or drops the region under the pointer when no line is
  selected. A right click on a region marks it compressed or shown.
- The selected line is told apart by its shape, not only by its colour: a casing
  in the opposite of the drawing's tone under the accent core, and a handle at
  each end in the margins outside the page. On a page made of several bands (a
  dropped blank or a fold), only the band whose rows hold the line carries the
  handles; the other bands never pin them to their edges. The pointer becomes a
  vertical resize cursor when it is close enough to a line to move it.
- White lines are the machine's cuts. Grey lines are machine cuts the reader
  turned off: the automatic table keeps them, they just do not cut this time.
  Light blue lines are the reader's own. A moved machine line leaves its old row
  grey and becomes a light blue line at the new row. A line dragged a few rows
  away from the row it is stored at is still the same line: the move replaces it
  instead of stacking a second one, and two lines of one page that close together
  are folded into one when the layer is read.
- The state of the regions next to a moved line follows the line: a dropped
  range on that side keeps its edge on the new row.
- The lines stick out of the drawing on each side by `Cut line overhang`
  (0-200 px, 24 by default).
- The original page shows the whole file page, the machine's lines and the
  blank bands the cut compressed, on the reader's own continuous strip of the
  file pages. It opens on the cut, not on the top of the file page, and its own
  fit and zoom are stored for it alone: `W` fits the width, `V` the height, `A`
  toggles those two, `+` / `-` zoom it and Ctrl+0 resets its zoom. Left and Right
  move by original file page, and Home and End to the first and the last one;
  scrolling never moves the slice. In the manual cut, `Whole page` (or choosing
  `Original` while the cut is open) is the editable form of the same strip: the
  cut lines, compressed bands and dropped regions are drawn on every visible
  file page, the pointer edits them there, and the cut's whole page keeps its own
  fit and zoom (`WEBTOON_CUT_WHOLE_FIT` / `_ZOOM`) apart from the browsing
  original page and every other view. Its label turns into `Only the current cut
  region` and takes you back to the sliced page. Leaving either original-page
  look restores the reader's mode and rotation; leaving the cut on original
  pages returns to browsing the original pages, and leaving it on the sliced page
  returns to the sliced page. In the manual cut the sliced view lands on the
  current cut region: the slice the session opened on, the one a right click
  names with `Set as the current cut region`, or the piece the last edge kept in
  view (a top edge keeps the lower piece, a bottom edge the upper one).
  `Restore hidden bands` clears the page's dropped ranges and keeps every
  compressed band in one step; the marks change on the frozen page, and the new
  cut is laid out when the view is switched or the session ends.
- A blank band the automatic cut compressed is the machine's: it carries a grey
  minus, the same badge a band you drop carries, in the strip and in the cut's
  whole page, and the drawing under it is not covered; a right click can ask for
  it back. The badge is on every page of the
  strip, the pages beside the one on screen included, and it covers the rows the
  cut hid at the top and the bottom of a file page too. A band the reader drops is
  marked with a red minus. Once the
  reader decides about a band, its grey reminder is not painted under or beside
  the red mark; the automatic table itself is never changed, so discarding the
  session brings the grey band back. Only a saved keep or drop keeps it away, and
  a keep really gives the rows back, at a page edge as well.
- Browsing the sliced pages, the left strip is also a way through the book: a
  click on another page jumps to its slice. A click on a hidden band (grey, or red
  for one you dropped) shows those rows for a moment: the middle shows only the
  band and the strip boxes it, the panel names the page and the rows, and the next
  turn lands on the slice below it and the previous turn on the slice above it. It
  never becomes a page of the book, a mark or a step of the history. A right
  click has one action: it hides or shows the band under the pointer and opens
  the manual cut on it with the toggle already applied, ready to adjust and save.
- Undo and redo (`Ctrl+Z`, `Ctrl+Shift+Z` or `Ctrl+Y`) walk the history of the page
  you are on. Browsing and the manual cut have one each: browsing undoes the book's
  gestures (a join, a rotation, a saved cut) and saves the restored layer at once;
  the manual cut undoes only the steps of this session, and the session's own list
  is what the panel shows. Undo inside the cut moves lines and marks on the page the
  session opened on and never re-cuts or re-lays it out; a direct edit (a keep, a
  drop, an edge move, a box or `Restore hidden bands`) is a draft too, and its new
  cut is laid out when the view is switched or the session ends. One undo back to
  the session's first step
  leaves the book as clean as it was opened. Saving the session adds it to the
  browsing history as a single step, so a browsing `Ctrl+Z` takes the whole cut
  away at once; discarding it adds nothing and leaves the browsing history exactly
  where it was.
- A page that is joined can be taken apart with `Cancel the join`, in the webtoon
  window's Join group and in the View and right-click menus. It makes no
  difference whether the reader joined the two pages, the machine's seam rules
  joined them across a file, or the machine's page rule folded two drawings of
  one file page into one. The machine's own answer is only marked, never deleted,
  and a cut line the reader drew is left alone. The entry only appears on a page
  that is joined now, and each step is in the browsing history with the join that
  comes before it.
- Taking a join apart does not leave a special "restore" state: `Join above` and
  `Join below` put the page back together, whether the boundary is a seam, a fold
  taken apart, or a line the reader drew. A join across a file seam leaves the
  page above untouched — it is a page boundary on the cut, never a reason to cut
  the run again. A hand-drawn line that held the boundary apart is replaced by the
  join; the machine's table and measurement are never rewritten.
- Showing rows that had been marked not to show cancels any join that spanned
  those rows: the pages above and below the newly shown band separate again, and
  the reader can join them in the new order. Other joins stay, and the show and
  the cancellation are one step, so undo or Discard puts the hidden rows and the
  old join back together. Merely peeking at a hidden band from the strip changes
  no join.
- A page that was not joined offers no way back, and no action lets the machine
  split a page it left whole: that is corrected by opening `Manual cut` and
  drawing the line. A fold is different from a page the machine left whole: the
  machine itself dropped the blank between the two drawings, so taking that fold
  apart only restores a boundary that was already measured. The line under the
  page count says which bands the page is made of, so a page of one file page is
  "2 drawings on this page", never a file join.
- Every view keeps its own fit and zoom, and none writes another's: ordinary
  page reading, the sliced pages of a webtoon, its original pages, the cut's
  sliced page and the cut's whole page each remember theirs across books and
  restarts. Changing one with W / V / A, `+` / `-`, Ctrl+0 or Ctrl+wheel changes
  only the one on screen, and the fit and zoom of ordinary page reading are
  never touched by a webtoon view. In the manual cut such a key never re-cuts the
  draft: on the sliced page it rescales the frozen picture and keeps its rows;
  on the original page it changes that strip's fit or zoom and leaves the cut
  layer on the same rows.
- The whole page is a strip because a joined slice spans two files: only a strip
  across the pages shows the join and both sides of it in one editable surface.
  It opens fitted so that one original page is whole, on the page of the slice,
  or centred on the join of a joined pair. Every page is shown upright — a line is
  a row of the page as it was drawn — and the pages are laid out from the stored
  sizes before they are decoded, so nothing resizes under the pointer. Up, Down,
  PageUp, PageDown and the wheel scroll the pages continuously; Left and Right
  move by original page, and Home and End to the first and the last one. `+` / `-`
  zoom its own strip width and Ctrl+0 puts it back to 100%; W, V and A set its
  own fit and never write the reading fit or zoom. Scrolling never
  moves the slice the session is on;
  right-click a region and choose `Set as the current cut region` to move it, and
  the panel, the left strip and the sliced page follow. In the sliced view Left
  and Right turn the slice and the middle follows, while Up, Down and the wheel
  scroll the frozen page. Two settings behind the gear, `The wheel only scrolls`
  and `Up and Down only scroll`, are on by default: they keep those gestures
  scrolling at the page edge instead of moving to another cut, and a rebound
  Up/Down still scrolls. Left and Right remain the deliberate page turn; turning
  either switch off gives that gesture its old turn back. The drawing page keeps
  no operation text of its own: the instructions live in the collapsible fold at
  the bottom, in a selectable label.
- A joined page is one region. Dropping or showing a region of A+B acts on both
  of its file pages, and the top and bottom lines are the lower and upper limits
  of the pages above and below it. In the sliced view a page that shows two files
  is cut band by band: each band has its own overlay, the pointer names the file
  page of the band it lands on, and a line is stored on that page. A turned
  slice is still read-only in the middle; its lines are moved on the original
  page, which shows both file pages upright, and the panel says why the middle
  cannot be drawn on instead of letting a pointer do nothing.
- The manual cut owns the pointer while it is open: the bottom page flow does
  not open over the frozen page, and a click beside the page does not turn it.
- The left strip is read-only while browsing. In the manual cut it moves the
  two cuts of the page on screen: drag the top or bottom edge of its box to move
  one, drag the box to move both. A right click on a region marks it compressed
  or shown. While an edge is dragged the strip draws it under the pointer, but
  the page in the middle does not change; when the pointer is let go the cut is
  committed as one history step and the frozen page is taken again from the slice
  the cut made, so the result stays on screen. An edge dragged again moves the
  same line; it never adds a second one.
- A top edge is the boundary between the page above and the slice on screen.
  Dragging it up cuts the page above at the new row and gives the rows under it
  to this slice, which then shows their drawing; dragging it down removes the
  rows above the line, compresses them and keeps them off the page above, which
  does not grow.
- Trimming the bottom edge keeps the page above the line, even when the line
  moves up and back down: the old cut is turned off and the rows that leave the
  page are compressed, never shown as a page of their own. A box drag follows
  the top rule and the bottom rule and stays on the box. A strip edit is undone
  and discarded like a drawn line, and discarding or saving the session brings
  the strip back to the slice on screen.
- The layer is a draft. `Save and stay` writes it and keeps the manual cut open;
  `Save and exit` writes it and leaves; the save key does what the settings say,
  save and stay by default. Leaving the book writes it too. `Discard changes and
  exit` is the other way out: it puts back the layer the session started from,
  strip edits included, writes nothing, and drops the session's history, so an
  undo cannot bring a discarded step back. It does not ask first. The panel says
  "Unsaved changes" until the layer is written, and the browsing page does not
  return before one of the exits.
- Escape in the manual cut leaves the cut instead of closing the reader. With
  unsaved changes it asks `Save` / `Discard` / `Cancel`; a Cancel keeps the cut,
  and "Do not ask again" remembers the answer (the options dialog brings the
  question back). The menu's `Manual cut` switch and closing the reader ask the
  same question; the explicit save and discard buttons do not.
- A mark never throws the reader to another cut: an edit that removes the slice
  they are on leaves them on the nearest surviving cut above it, not on the
  page's first cut.
- `Measure this comic again` forgets the measurement, not the layer: the marks
  are written to the stores before the book is measured again, so closing the
  reader while it is still sweeping loses nothing. The next open measures the
  book again and cuts it with the stored marks on top.
- The cut file beside the comic follows the work, not the last page: the pages,
  the seams and the corrections are written while the book is still being
  measured, and the file says whether it already carries the whole table. Closing
  the reader in the middle of a long sweep keeps the session; the next open
  resumes from where it stopped.
- `Export the corrections and the measurement…`, behind the gear, writes one JSON
  beside the comic (`<comic>.ywc.dataset.json`): one entry per file page with the
  machine's empty bands, the corrections drawn on it, and the counts the sweep
  reached. It does not wait for the whole book, so the data a cutting rule is
  tuned against exists while the reader is still working.
- The measurement is written as it is made, one page and one seam at a time, in a
  log that outlives the per-user cache. A book that leaves the cache — it keeps
  the last 64 — keeps its measured pages, so opening it again resumes instead of
  measuring it again; a session killed while a record was being written keeps
  every page before it. `Measure this comic again` clears it like the rest of the
  measurement.
- The strip above the tools says what is still running: the file being read, or
  the cuts being measured, with the seams left, the rate and an estimate. It never
  says `Ready` before every seam and every page is measured; a book whose file
  already holds the whole measurement says `Ready` while its table is rebuilt from
  it, because nothing is left to measure. It also explains a wait
  from what was detected: the first measurement (every page is decoded once to find
  its cuts, and the result is saved) or a resumed one (only the missing pages are
  measured); and when the archive backend reports the comic as a solid archive, it
  says that reading or jumping to a later page unpacks the pages before it first.
  An unknown solid state is never called solid, and a finished book with nothing
  waiting hides the explanation; a page still waiting after `Ready` on a solid
  archive keeps the solid sentence. While the panel is hidden, the loading message
  in the middle carries the same detected reason instead of the bare sentence.
  `Pause while I work`,
  behind the gear, stops the walk over the rest of the book; the page on screen
  and its neighbours are still measured, and the switch is remembered. The manual
  cut pauses the walk by itself and gives it back when the session ends.
- A line drawn in the blank a compressed band dropped, or on the first row of the
  drawing below it, starts a page at that drawing. The blank already separates
  them, so the line only names the boundary; a line above the first drawing or
  below the last one has nothing to start and changes no page.

## Dialogue of a turned page

A slice turned sideways fits the screen, but its dialogue is sideways too. The
reader recognizes the slice from the pixels as they were stored, not from the
turned picture, and writes the text in a note above the page.

- The note is centred in the gap between the top of the page and the top of the
  reader. When the gap is shorter than the note, the note sits at the very top and
  may cover the page's upper edge; the drawing is never moved or scaled to make
  room.
- A thin bar reports how many tiles of the slice have been read. One tile reports
  only at the end, so its bar is indeterminate.
- The note is cached for its slice: turning back shows the same text without
  starting the recognizer again. A late answer for a slice the reader has left is
  dropped.
- The default place is the gap. The reader can drag the note and the chosen place
  is kept; a double click puts it back in the gap.
- The note exists on the sliced page only: the original pages, the whole page, the
  manual cut and its preview, the comparison, capture mode and continuous scroll
  all leave it out. Without a usable OCR model the note says so instead of waiting.
- The text is read with the OCR language the capture panel uses (`Auto` by
  default); the recognition shares the capture panel's worker and models.

## History

One step per gesture: a line, a removed line, a kept or dropped region, a split,
an undo of a split, a join, a rotation, a flip, and a cut moved in the strip.
`Ctrl+Z` walks back, `Ctrl+Shift+Z` or `Ctrl+Y` walks forward, and the panel's
`History` fold lists the steps; clicking one jumps there. The history is in
memory, for the open book, last 100 steps, and is not stored with the comic.
Browsing and the manual cut keep one each: a browsing undo saves the layer it
restores at once, and a saved manual cut is a single browsing step. Discarding a
session leaves the browsing history, and the step it was on, exactly where they
were; the session's own steps go with it.

## Jumping

`G` opens the window for the number of the file page and of the sliced page, on
the field the reader used last: the sliced page when its numbers exist, the file
page otherwise, and it remembers that unit. With no number typed, `+` and `-`
jump by the step in that field's unit and `Enter` jumps forward; a typed number
makes the field a destination, so `Enter` goes there and `+` / `-` are the
number box's own step. The step is the default, ten after slicing and five in
the normal reader, and changing it in the window keeps it. The two relative
buttons read `Lower page number` / `Higher page number` and move in the unit of the
view being read. The panel's step field and its two buttons move by the same
number, and a jump clamps at both ends of the book. A jump to a page the sweep has
not reached yet waits while the page is read and cut: the reader is not told the
page is missing, and the picture replaces the wait when it is ready.

## Documents

- [design.md](design.md): where the layers meet and how an edit is applied.
- [rules.md](rules.md): the behaviour register of the mode.
- [testing.md](testing.md): the suites and the manual check.
- [recurrences.md](recurrences.md): the defects that came back.
- [decisions/](decisions/): why the shape is what it is.

[`../README.md`](../README.md) names the id spaces, says which document owns
which sentence, and gives the order a change is made in.

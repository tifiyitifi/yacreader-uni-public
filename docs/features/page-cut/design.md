# Page cut - design

## 1. Terms

- **Original**: the comic that is opened and cut. It is only read, never
  rewritten.
- **Copy**: the new archive the writer produces. It holds the pages a rule
  keeps, in their original order and under their original entry names.
- **Plan**: the in/out ranges, the pages marked for removal and the last rule
  of one book. It follows the book, not the file: a replaced file keeps its
  plan.
- **Pair**: one step of the side-by-side walk. A pair names the page of each
  file, or nothing on the side that lacks it.

## 2. The plan

The plan belongs to a `comic_info` row, never to a path or a hash alone:

| Where | What |
| --- | --- |
| Library copy | `cut_plan` (`comic_info_id` primary key, `ranges`, `removed`, `last_rule`, `updated`) and `cut_copy` (`comic_info_id`, `path`, `rule`, `kept_pages`, `source_pages`, `saved_at`) |
| Outside a library | A JSON file next to the comic; adopted into a library database the next time the book is opened from one |

- `PlanKey` is `{comicPath, libraryRoot, comicInfoId}`; a key with a library id
  resolves through the library database, a key without one through JSON.
- Both tables cascade from `comic_info`. A plan with neither a `comic` row nor a
  `trash_comic` row is an orphan and is removed; a plan of a trashed comic is
  kept, because the comic can come back.
- A second copy saved from the same book is a second `cut_copy` row; the list
  in the save panel is the history of what came out, newest first.

## 3. Marks and rules

- `Marks` stores the pages marked for removal per absolute file path and clamps
  them to the page count when the book is opened.
- `Segments` stores the in/out ranges of a file. A range is a closed pair; an
  open range is ignored by every rule.
- The three rules are:

  1. `KeepRanges`: pages inside a closed range only.
  2. `KeepRangesMinusRemoved`: pages inside a closed range, minus the pages
     marked for removal.
  3. `RemoveOnly`: every page except the pages marked for removal.

- A rule that selects nothing is a no-op: the save button stays off and the
  panel says why.
- The removal marks are the only thing that can be dragged over the page. The red
  minus badge is a small widget of the reader, not of the page: its place is one
  fraction of the viewport, shared by every book and every page, so it can be
  moved onto the margin and cover no drawing. Its size is a share of the current
  page's shorter side. Both values are stored in the reader's settings.

### The cut segment list

The page rail draws the plan on the pages; the panel on the right of the page
reads it as a table. One row is one mark:

- A badge numbers each row among its own kind, in reading order, as LosslessCut
  numbers its cuts. The ranges to keep are light blue and count 1..N; the runs to
  remove are red and count 1..M. The two sequences are independent, so the third
  row is "the second range to keep" or "the first run to remove" depending on
  what it is. Removing or inserting a row renumbers the rest of its kind.
- An in/out range is a row with its first and last page and its length. An open
  range is one row too, dashed and waiting for its out point.
- A run of consecutive pages marked for removal is one row. Pages 7, 8 and 9 are
  one row `7–9`, not three; a gap starts the next run.
- Both kinds share one list, sorted by their first page. A page that is inside a
  range and marked for removal is two rows, the range first: the two marks are
  separate decisions.
- Clicking a row jumps to its first page and makes it the current row. The row of
  the page on screen is highlighted and kept visible. A plain click chooses that
  row alone; `Ctrl` toggles one row and `Shift` takes the run from the last click,
  as in a Windows list, and neither of them moves the page. The list keeps no
  focus, so the keys stay the page's and Select all lives in the row menu. The
  choice survives a page turn, so the reader can pick rows, check a page and then
  remove them; any plan edit rebuilds the list and drops it, and so does leaving
  the mode or opening another book.
- The tools are a 2 x 2 grid at the top of the panel, with the name of each tool
  on top and the key that runs it underneath, like the comparison's tiles: the
  in and out points, the split of the current range, and the removal of the
  chosen rows (or of the current row when nothing is chosen, in which case the
  tile names the count it would remove). Between the tiles and the segments sits
  the history, then the segment list takes the rest; the bottom of the panel keeps
  only the totals and the help.
- Under the two row counts, the header names the rule the book is browsed and
  saved with and what that rule makes of the plan: `Ranges minus removed · 6 of 8
  pages`, or "no marks yet" on an empty plan. The value comes from
  `Viewer::selectionForRule(previewCutRule())`, the same function the preview and
  the save use, so the row cannot disagree with them. It is read-only, because the
  rule is chosen where it is used and the preview asks every time; a rule change
  emits `cutRuleChanged` and refreshes that one line, never the list, so a batch
  choice is not lost.
- The panel is a splitter column, not a fixed strip: the handle between it and
  the page drags it between `CutSegmentPanel::MinWidth` (220) and `MaxWidth`
  (520), and `sizeHint()` asks for `DefaultWidth` (252). The page column gives or
  takes the difference, and `showCutFlow()` stores the width in `cutSegmentWidth`
  when the mode ends (and on every handle move) and restores it when the mode
  starts, after the splitter has laid the new column out. Leaving the mode
  reparents the slot, which is why the store checks that the slot is still a
  splitter child.
- The row's minus removes that row: an in/out range goes from `Segments`, a run
  is unmarked page by page. Removing a row never touches the other kind. A group
  removed from the tile or the menu is one edit of the plan, so it is one history
  step and one `Ctrl+Z` brings every row back; the menus name the group by its
  count, not page range by page range.
- Right-clicking a row offers the same actions as a menu, for the row under the
  pointer rather than the row of the page on screen: jump to its first or last
  page, split it at the page on screen, remove it (the group, when the clicked
  row is part of one), and Select all. A split of a closed range is
  allowed when the page on screen is after the range's first page and no later
  than its last one, so the entry is disabled on the first page of a range.
- The split divides the current in/out range at the page on screen, which becomes
  the first page of the second half: a range of two pages splits into two
  single-page ranges. The first page of a range cannot be split, because the head
  before it would be empty; a removal run is rebuilt from the marked pages
  instead of split. The Split tile names the key that runs it, and the key runs
  the same call with the same gate: enabled only in cut mode, and only where the
  tile is enabled.
- The list is a view, not a second store: every refresh rebuilds it from
  `Segments` and `Marks`, and the save reads the plan, never the rows. Nothing is
  reordered and no page is duplicated, because the writer keeps the source order
  and entry names. The numbers are a property of the view, not of the plan.
- `PageUp` / `PageDown` walk the rows' first pages; `Shift+Left` / `Shift+Right`
  go to the first and last page of the current row. The four keys are enabled
  only in cut mode and only with a plan, so outside the mode the bare keys scroll
  the page as they always did.
- The list is hidden outside cut mode. The panel's buttons and tiles do not take
  the focus, so the page keeps the keys.

### History

- Every edit that changes the plan records the whole plan after it, not an
  inverse operation: the ranges, the removed pages, the kind of edit and the page
  or range it named. The states live in `PlanHistory` beside the viewer; they are
  never written to the plan store, so reopening a book starts again from the plan
  it was opened with.
- A state is recorded only when it differs from the current one: an edit that
  changed nothing makes no step. The opened plan is state 0, and the history
  holds at most 100 states, the opened one included; the oldest is dropped when a
  new one would exceed the limit.
- `Ctrl+Z` / `Ctrl+Shift+Z` walk one state back or forward. The two tiles above
  the segment list and the same two entries in the rail's gear menu call the same
  two functions. All four are enabled only in cut mode, and only where there is a
  state to walk to.
- Editing after walking back truncates the states that were ahead, as a history
  panel does: the future of a plan that has changed is not that plan's future any
  more.
- The History list between the tool tiles and the segment list shows one row per
  state, oldest first, with the current state selected; a click jumps to that
  state, which may be behind or ahead of the current one. It starts folded, and
  its open state is remembered as `cutHistoryOpen`. The window names the rows;
  the model and the panel carry no text, so the list is translatable like the
  rest of the window.
- A state is applied by replacing the ranges and the marked pages. The viewer
  then saves the plan again, so whichever state is current is what the book
  reopens to.
- The history does not cover the preview rule, the save, or the mark badge's
  place and size: they are not marks of the plan.

## 4. Modes

- Cut mode is opened by `Shift+N`; the preview by `Shift+V`. The two are not the
  same: cut mode edits the plan, the preview only browses the pages the plan
  keeps.
- Cut mode, the comparison, the OCR capture and the webtoon slicer are mutually
  exclusive. Entering one refuses the others and says so; opening the webtoon
  slicer leaves cut mode.
- The marks are drawn only while cut mode is on, so a comic being read shows its
  pages as they are.
- Cut mode is a single-page mode. A mark names one page, so entering the mode
  takes the paged view down to one page and stops the render from joining the
  two halves of a spread; the double-page and joined-spread actions are off for
  as long as it lasts. Leaving the mode puts back what was there before. The
  stored preference is never written: a reader who reads in double page finds
  it again after the cut, and a restart shows the setting they chose.
- The page rail is the bottom page flow turned vertical. In cut mode it adds the
  in/out ranges, the removal signs and the settings; in the comparison it is
  a plain browser that asks for the thumbnails it needs. A page in an in/out
  range is washed with the in/out colour, carries its band and border in that
  colour, and its `IN` / `OUT` badge is inked from it; the removal border and
  circle use the removal colour. A thumbnail is decoded on the panel's own
  worker, one cell at a time from the page on screen outwards, and only the icon
  reaches the UI thread; the reader's bytes are pushed in by the loader, the
  comparison's are fetched by its pair reader, and the icons of a book stay
  decoded while the mode is closed.
- The page itself draws the same marks: both the paged reader's page and the
  continuous strip frame an in/out page and its `IN` / `OUT` badge in the in/out
  colour, over the page as it is shown. A page marked for removal keeps the
  black wash it always had, so it still reads as "this page will be gone"; only
  its badge and the rail's sign take the removal colour.
- The two colours come from `AppearanceConfiguration` (`CutInOutColor`,
  `CutRemovalColor`), not from the theme JSON: switching themes must not reset a
  colour the reader picked. The segment list, the rail, the two page surfaces
  and the floating mark badge read the same pair and repaint on the
  configuration's signal. The badge's glyph picks near-black or white from the
  colour's luminance, so a pale choice stays readable.
- The save and result dialogs keep their own red warning: it means danger, not
  "marked for removal", so it does not follow the removal colour.
- The rail's Preview button and the `Shift+V` key leave cut mode and ask which
  rule to browse with: the three rules of the save, one answer per turn-on. The
  answer is asked again every time, defaults to the rule this book was last
  previewed or saved with, and is written back to that book's plan, so each book
  remembers its own. Cancelling leaves the preview off. A book with no marks
  asks nothing: the preview says to mark pages first.
- The preview's floating panel stays open and opaque over the page for as long
  as the mode lasts; the rule can be switched, the copy saved or the preview
  turned off from it. It is dragged by its sheet, and the place is a share of
  the page area in the shared panel store (`cutPreview`), so it comes back where
  it was left in a window of any size and in another book; a `previewCutPanelX/Y`
  pair written by an older build is adopted once. It is a window of its own, not
  a block of the tool window: the cross-page controls and the preview may be on
  screen together.
- The filter changes only the page walk: the paged reader's previous/next and
  the continuous strip skip the pages the rule hides. The bottom page flow keeps
  every page of the book, because it is the map the reader navigates by.
- Opening another comic turns the preview off; the next turn-on asks again and
  defaults to that book's own rule.

## 5. Saving

The save key is one: outside the special modes `Ctrl+S` saves the page on
screen as an image; in OCR it saves the capture; in cut mode or the preview it
opens the save panel; in a comparison it opens the merge.

The save panel does three things before anything is written:

- It says what the source can become. `SourceKind` tells Zip, other archive
  (readable but not writable), folder, PDF, EPUB, other, missing. A source the
  writer cannot read or write keeps the save button off and says why. A folder,
  a PDF and an EPUB are refused on purpose: the byte-for-byte zip contract
  cannot produce them, and each would need a writer of its own (see
  `decisions/0014-pdf-epub-and-folder-writing-are-out-of-scope.md`).
- It previews the name. The default pattern is `{name}-edit-{index}`; `-edit-N`
  does not stack on an already edited name, the extension follows the source
  (or becomes `.cbz` for a repacked archive), and an existing file is never
  overwritten: the first free number is used.
- It asks for the rule and what happens to the two files: keep both and
  compare, keep both, or move the original to the destination chosen by the
  shared delete policy (the library trash or the computer recycle bin); the
  option's wording follows the same policy, and a file outside every library
  always names the computer recycle bin because that is where it is sent
  (`S13`).

The panel content is a `QScrollArea`. A `WheelGuard` (from
`common/wheel_guard.*`) attached after the controls exist forwards the wheel
from the unfocused saved-copy combo box to the scroll area's viewport and
swallows it when there is nothing to scroll; with the combo box focused the
wheel still changes the choice (`S12`).

The write runs on a worker with a progress bar and a cancel token. It writes a
temporary file, reads the entries back, checks the expected count and only then
renames. A cancelled or failed write removes the temporary file and keeps the
marks.

The book is captured when the save is asked for, not when the write lands: the
path, the `comic_info` id, the comic file id and the library are read once, in
`MainWindowViewer::saveEditedCopy`. A progress dialog only appears after 250 ms
and only blocks the window while it is up, so a short book can be written while
the reader is already on another comic. Everything that follows names the book
that was cut — the `cut_copy` row, the metadata the copy inherits, the comparison
the save offers, and the destructive choice, which moves *that* book to its
delete destination and never the one on screen. The pane the save started from
is the one the state is taken from; a comic the reader turned to keeps its file
and stays open.

On success:

- the `cut_copy` row is written, so the panel can offer the copy later;
- the copy is registered with the library, which rescans its folder and adds the
  file; the scan shows the importing page and disables the action bar, so its end
  restores the library and folder actions in the unified list as the folder page
  does, and reapplies the read-only state when that holds;
- the destructive choice then deletes the original after that scan: the deletion
  takes the library maintenance lock and waits briefly for the scan to finish,
  so it never moves the file while the scan is still reading or writing the
  folder; if another operation keeps the lock beyond the wait, the original is
  left in place and the reader reports it;
- the after-save choice is remembered, except moving the original to the trash:
  that choice is a promise made once, so the next panel falls back to keeping
  both.

## 6. The copy's record

A copy made from a book of a library can take the record of that book:

- the 37 descriptive fields (`DescriptiveComicMetadata::columns()`), which
  include the tags, plus `type` and `rating`;
- optionally, one entry at the end of every reading list of the original.

It never takes identity or history: `hash`, `numPages`, `coverPage`,
`coverSizeRatio`, `originalCoverSize`, `read`, `hasBeenOpened`, `currentPage`,
`bookmark1..3`, `lastTimeOpened`, `added`, `imageFiltersJson`,
`lastTimeMetadataSet`, `lastTimeCoverSet`, `usesExternalCover`. A copy has its
own page count and its own read state.

The inheritance runs inside the scan that adds the copy, on the scan's own
connection, after the row is inserted and before any model reads the folder
again. It is idempotent: a second scan of the same copy adds no second list
entry.

## 7. The pair window

The window is not the reader's two-comic comparison. It shows the original on
the left and the copy on the right and walks them as one:

- `PairAlignment` matches the pages by archive entry name. The writer keeps the
  names, so the copy is a subsequence of the original; a bounded window
  resynchronises after a renamed page instead of losing the rest of the walk.
- A step with only one side shows the placeholder of that side: the count of
  pages missing there and the range of the original they belong to.
- Each pair is compared byte for byte, which is exact because the writer copies
  bytes: "identical to the original" or "same place, different content".
- Below 10% of the original found in the copy, a banner says the two files do
  not look like the same book.
- Pages are read on demand on a worker; the window holds one page per side and
  releases the thumbnails far from the view. Every request and answer carries a
  token, so a page of a replaced comparison never lands on the new one.
- The whole comparison is verified on a second worker: identical pairs,
  different pairs, and pages the copy lacks. The footer shows
  `N identical - M different - K pages missing`, and two buttons jump to the
  first difference and the first missing page. The buttons are off when their
  count is zero.
- Scrolling either page rail moves both sides to the same step. Programmatic
  centring does not emit the scroll signal, so the two rails cannot chase each
  other.
- The two rails are aligned by step, not by file: both have one cell per step, so
  the columns can be read as one walk. A step with no page on one side keeps its
  cell there and draws the classic circle-and-cross placeholder; its tooltip says
  whether the page is missing from the copy or only the copy has it. A missing
  cell is still a step of the walk, so clicking or scrolling to it shows that step
  on both sides.

## 8. Sliced pages

A webtoon browsed as page-sized slices can be cut on those slices:

- The page set is the virtual pages (`Render::virtualPageCount`,
  `viewForVirtualPage`, `sliceBandsOf`). It is locked when cut mode opens; a
  change to slicing leaves the mode rather than renumbering a mark.
- A virtual page is a `SliceUnit`: its bands (`sourcePage`, `top`, `bottom`) and
  the orientation the reader gave it. A page the slicer left whole is one band;
  a page joined across two files is two or more.
- The writer composes each unit (crop, stack in reading order, apply the
  orientation) and writes it as a PNG entry `pNNNN.png`. It is a second path
  beside `writeEditedCopy`; the archive-entry writer is unchanged.
- The sliced plan is kept in memory for this session and under its own key
  (`<path>::sliced`) so it never reads the file-page plan of the same book. It
  is not written to `cut_plan` in v1.
- The copy is a new comic. It cannot be compared page by page with the
  original: the pair window aligns archive entry names and compares bytes, and a
  composed page has neither. The save panel and the report say so and offer no
  comparison.
- The save is gated on `isWebtoonCutTableFinal()`: a page without a table would
  be a whole source page in the place of a slice.

## 9. Invariants

- I1: a copy is written from a temporary file and renamed only after the entry
  count reads back; a partial copy is never left under the final name.
- I2: the plan follows `comic_info`, not the file path or the hash.
- I3: a rule never keeps a page outside the original and never reorders pages.
- I4: an entry of a reading list is either a comic or a placeholder, never both.
- I5: the copy does not take the read state, the progress or the bookmarks of the
  original.
- I6: the pair window only compares two files of the same book; a different book
  pairs almost nothing and says so.
- I7: a page on screen is the page the verdict is about; a late answer for
  another page is discarded.
- I8: the summary counts the walk once; retargeting the window starts a new one
  and discards the old result.
- I9: scrolling a rail changes the pair, not the page query; both sides end on
  the same step.
- I10: the destructive after-save choice is never remembered.
- I11: the two rails of the pair window have one cell per step; a side without a
  page keeps its cell as a placeholder instead of closing the gap.
- I12: the cut segment list is a view of the plan. Every row is rebuilt from
  `Segments` and `Marks`; no row is a second store and no save reads one.
- I13: a save acts on the book it was asked for. The write runs on a worker, so a
  comic opened while it runs is never recorded, compared or deleted in place of
  that book.
- I14: a sliced page is the virtual page the reader sees. The writer composes
  exactly its bands and orientation; it never substitutes the source page.
- I15: a sliced copy is a comic of its own. It is never compared page by page
  with the original, and its plan never shares the file-page plan's key.

## 10. Parameters

| Name | Default | Where |
| --- | --- | --- |
| Cut mode key | `Shift+N` | `MARK_MODE_ACTION_Y` |
| In / out | `I` / `O`, or `Ctrl+Up` / `Ctrl+Down` | `MARK_IN_ACTION_Y`, `MARK_OUT_ACTION_Y`, `MARK_IN_ARROW_ACTION_Y`, `MARK_OUT_ARROW_ACTION_Y` |
| Mark for removal | `Ctrl+Delete` | `MARK_PAGE_ACTION_Y` |
| Save | `Ctrl+S` | `SAVE_ACTION_Y` |
| Preview | `Shift+V` | `PREVIEW_CUT_ACTION_Y` |
| Previous / next cut segment | `PageUp` / `PageDown` | `CUT_PREV_SEGMENT_ACTION_Y`, `CUT_NEXT_SEGMENT_ACTION_Y` |
| Start / end of the current segment | `Shift+Left` / `Shift+Right` | `CUT_SEGMENT_START_ACTION_Y`, `CUT_SEGMENT_END_ACTION_Y` |
| Split the current segment | `Insert` | `CUT_SPLIT_ROW_ACTION_Y` |
| Segment list width | 252 px (220–520) | `cutSegmentWidth` |
| Name pattern | `{name}-edit-{index}` | `pageEditNamePattern` |
| Inherit the record | on | `pageEditInheritMetadata` |
| Inherit reading lists | off | `pageEditInheritLists` |
| After saving | keep both | `pageEditAfterSave` |
| Leave cut mode after a save | off | `pageEditExitAfterSave` |
| Mark badge place / size | right edge, 0.5 of the page | `pageEditMarkWindowX`, `pageEditMarkWindowY`, `pageEditMarkScale` |
| Preview panel place | right edge, vertically centred | `Panels::PanelLayoutStore`, id `cutPreview` |
| Segment list help | open | `cutSegmentHelpOpen` |
| Unrelated-book banner | 10% | `kUnrelatedPercent` |
| Alignment resync window | 32 pages | `pair_alignment.cpp` |

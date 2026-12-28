# Page cut - rule register

One row per case the feature has to get right. A rule that is not listed here is
not a rule: it is a side effect nobody has named yet.

Columns:

- **Evidence** - what has to show the behaviour is allowed.
- **Behaviour** - what the feature must do. Normative; `design.md` has the
  invariants behind it.
- **Why** - the complaint or commit that made this a rule. Numbers are report
  ids; they say *which* complaint, not how to reproduce it on another machine.
- **Coverage** - where the rule is held:
  - `F:<slot>` - a fixture of that name exists in `tests/` and fails if the
    rule is broken.
  - `C` - only a real book corpus can show it; see `testing.md`.
  - `M` - needs a human looking at a real page.
  - `-:<reason>` - deliberately unheld, with the reason.

## P - the plan

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| P1 | A plan written from a library book and read back | The plan belongs to the `comic_info` row, not to a path or a hash | A replaced file kept losing its marks | `F:planStoreRoundTrip`, `F:planStoreUsesTheLibraryDatabase` |
| P2 | A JSON plan next to a book opened from a library | The old JSON is adopted once and removed | The first version stored plans by path | `F:planStoreAdoptsTheOldFile` |
| P3 | Two copies saved from one book | Each save appends a `cut_copy` row; the list is newest first | The report was the only way back to a copy | `F:planStoreListsTheCopiesItSaved` |
| P4 | A plan whose file is gone | JSON plans of missing files are pruned; database plans follow `comic_info` | The list kept copies that no longer existed | `F:planStorePrunesPlansOfMissingFiles` |
| P5 | An upgrade from `10.10.2` | `cut_plan` and `cut_copy` are created, with cascade from `comic_info` | The tables must exist before the first plan is read | `F:cutPlanTablesAreAddedToA10_10_2Library` |
| P6 | A comic in the trash | Its plan survives the move to the trash; an orphan with neither comic nor trash row is removed | The trash is not a deletion | `-:the trash retention is a cascade policy; the missing-file half is held by the plan store fixture` |

## M - marks and modes

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| M1 | Two books marked in one session | Marks are per file path; the page count clamps them | A mark must not jump to another book | `F:marksAreKeptPerBook`, `F:marksAreClampedToThePageCount` |
| M2 | An in point, an out point, and an open range | A closed range keeps its pages; an open range is ignored | An unfinished range is not a decision | `F:segmentsOpenAndClose`, `F:segmentsClampToThePageCount` |
| M3 | The three rules on a plan with ranges and marks | The selected pages are exactly the rule's set; a no-op is reported | The wrong rule silently wrote the wrong copy | `F:rulesSelectThePages` |
| M4 | Cut mode, the comparison, OCR and the slicer | Cut mode refuses the comparison and OCR, and the processing mode and cut mode still refuse each other; a sliced webtoon may be cut on its virtual page set | Marks on a virtual page had no file page | `F:pageEditMarksThePageAndRefusesOtherModes` `F:cutModeMarksTheSlicedPages` `D:0015` |
| M5 | A comic being read, cut mode off | The red marks are not drawn outside cut mode | The page must look like the page when it is read | `F:pageEditMarksThePageAndRefusesOtherModes` |
| M6 | The badge moved and resized | The place is one fraction of the reader's viewport, the size a share of the current page's shorter side; the badge may leave the page and only stays inside the window. A drag keeps the disc under the pointer, and the corner sizes it from the pointer's distance to the disc's centre, both measured in the viewport's coordinates | The badge could only be moved inside the page, so it always covered some of the drawing | `F:markBadgeSitsWhereTheReaderPutIt`, `F:markBadgeStaysInsideTheWindow`, `F:cutModeBadgeFloatsInTheReaderWindow` |
| M7 | The page rail in cut mode | The Preview button leaves cut mode and opens the rule question; it does not need the key | The rail is the way in for the mouse | `F:pageEditMarksThePageAndRefusesOtherModes` |
| M8 | `Shift+V` or the rail's Preview button | Every turn-on asks which of the three rules to browse with; turning it off is a plain toggle and asks nothing | The rule changes which pages the reader sees, so a remembered switch would hide a different book than the one asked for | `F:previewAsksForTheRuleEveryTime` |
| M9 | The same reader, two books | The question's default is the rule this book was last previewed or saved with, and the answer is written back to that book's plan | Two books in a row must not inherit each other's answer | `F:previewRemembersTheRulePerBook` |
| M10 | A rule that hides two pages of eight | The paged reader's previous/next and the continuous strip skip them; the bottom page flow still shows all eight | The page flow is the map of the book, not the page walk | `F:previewKeepsThePageFlowWhole` |
| M11 | The preview's floating panel | It stays open and opaque over the page, can change the rule, save or end the preview, and is dragged by its sheet; it is a window of its own on the shared floating base, its place is stored as a share of the page area under `cutPreview`, and it may be on screen together with the cross-page block | A strip that hides until hovered could not be operated while reading; merging it into the tool window would put one surface behind the other | `F:previewPanelIsOpaqueAndDraggable` `F:theCutPreviewKeepsItsPlaceAcrossBooks` `F:theCutPreviewAndTheCrossPageBlockCanShowTogether` |
| M12 | A book with no mark at all | The key asks nothing and says to mark pages first | Three answers would all show the whole book | `F:previewWithoutMarksDoesNotAsk` |
| M13 | The page rail of a book that was just opened, and the rail scrolled past that window | The cells inside the rail's window are decoded on the panel's own worker, cell by cell from the page on screen outwards, and only the icon lands on the UI thread; a cell the reader scrolls to that has no bytes asks the window for them instead of staying blank; the answer of a book that was replaced on the way does not land at all | Decoding them on the UI thread kept the window from painting until the burst of thumbnails was over, and a fixed prefetch window left the cells beyond it empty | `F:cutRailFillsItsThumbnailsWhileTheModeOpens` |
| M14 | Cut mode entered from a sliced webtoon | The page set is the virtual pages the reader is browsing, not the archive entries. The processing mode is left, slicing stays on, and the set is locked: a change to slicing leaves the mode instead of moving a mark | The marks were made on pages the writer could not name | `F:cutModeMarksTheSlicedPages`, `D:0015` |
| M15 | A book with a file-page plan and a slice plan | The two plans are kept apart; entering the sliced mode shows the slice marks and keeps the file-page marks for when slicing is off | The same page number would mean an archive entry and a slice | `F:cutModeMarksTheSlicedPages` |
| M16 | A sliced webtoon still being measured | The mode is not offered, and the save panel cannot be reached, until the cut table is final | An unmeasured page is the whole source page in the place of a slice | `-:the fixture measures the book before cut mode opens; the partial-measurement window has no deterministic seam` |
| M17 | A sliced webtoon in cut mode and the next comic | Opening another comic leaves cut mode and returns the page set to file pages, so the new book starts out of the mode | `2026-12-03`: the mode belongs to the book that leaves, so no later signal decides it for the next one; the fixture guards the boundary, and the tested load also cleared it through the slicing-change signal | `F:cutModeLeavesBeforeAnotherComicOpens` |

## S - saving

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| S1 | A book with an existing `-edit-1` copy | The first free number is used; an existing file is never overwritten | A save must not destroy another copy | `F:nameIsTheSourceNamePlusTheFirstFreeNumber`, `F:patternWithoutIndexNeverOverwrites` |
| S2 | An already edited copy | The `-edit-N` suffix does not stack | `a-edit-1-edit-1.cbz` | `F:editingAnEditedCopyDoesNotStackTheSuffix` |
| S3 | A pattern with unknown or counting tags | Counts and unknown tags reach the name and are reported | The preview said one thing and the file another | `F:countsAndUnknownTagsReachTheName` |
| S4 | A five-page book with two removals | The kept pages keep their entry names and their order; the entry count reads back | A copy with a missing page passed as complete | `F:writerKeepsTheKeptPagesAndTheirNames` |
| S5 | A folder, a PDF, an EPUB, a non-archive | The writer refuses what it cannot copy and says why | A save that cannot work must not start | `F:writerRefusesWhatItCannotCopy`, `F:sourceKindTellsWhatCanBeWritten` |
| S6 | A `.cbr` that is a readable zip | The copy is written as a `.cbz`; the original is untouched | RAR has no writer here | `F:repackingACbrWritesACbz` |
| S7 | A cancel during the write or the read-back check | The temporary file is removed, the marks stay | A cancelled save left a `.part` behind | `F:writerStopsWhenCancelled` `F:aCancelDuringVerificationLeavesNoPartBehind` |
| S8 | The save panel's "after saving" choice | Compare and keep both come back; moving the original to the trash never does | The destructive choice was one Enter away | `F:cutSaveDialogOffersTheCopiesItSaved` |
| S9 | A copy saved from sliced pages | Each kept virtual page is composed from its bands and written as a PNG entry (`p0001.png`...); the copy is a `.cbz` and the original is only read | A sliced page has no archive entry to copy | `F:page_edit_test:slicedWriterComposesTheBandsItIsGiven` |
| S10 | A copy saved from sliced pages | The save panel says the copy is a new comic and offers no comparison; the result report says the same. A file-page copy keeps its comparison | The pair window matches entry names and bytes, which a composed page has neither of | `-:the sliced writer slot covers the data path; the two dialogs are modal and only inspected by hand` |
| S11 | A write that fails before the copy is complete, including a failed read-back | The temporary `.part` file is removed, on Windows too, and no copy is left under the output name | `2026-12-03`: a failure branch removed the temporary file before the writer was closed, so the `.part` stayed next to the book; `2026-12-04`: the plain writer's read-back still removed it inside the archive scope | `F:aFailedSlicedWriteLeavesNoPartBehind` `F:aFailedSlicedVerificationLeavesNoPartBehind` `F:aFailedPlainVerificationLeavesNoPartBehind` |
| S12 | The wheel over the unfocused saved-copy list of the save panel | The panel's scroll area scrolls and the chosen copy stays; a focused list takes the wheel and changes the choice | The save panel scrolls on a short window and the copy list takes the wheel while unfocused | `F:main_window_viewer_test:theCopyListWheelLeavesTheChoiceAlone` |
| S13 | The after-save option that removes the original, with the shared delete policy set to the library trash or to the computer recycle bin | The option names the destination the file will actually use: a library book follows the policy (library trash or computer recycle bin), while a file outside every library always names the computer recycle bin under either policy | The label always promised the library trash even when the file went to the computer recycle bin, or a standalone file with the library-trash policy said library trash while it was sent to the computer recycle bin | `F:main_window_viewer_test:theDeleteOriginalChoiceNamesTheConfiguredDestination` |

## R - the copy's record

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| R1 | A source with all 37 fields, tags, type and rating | The copy takes all of them; identity, page count, cover, read state, progress, bookmarks and timestamps stay the copy's own | A copy that carried the progress looked read | `F:inheritanceCopiesTheRecordAndNeverTheProgress` |
| R2 | A source in a reading list | With the lists choice on, the copy gets one entry at the end of each list; a second scan adds nothing | A rescan duplicated the entry | `F:inheritanceCopiesTheRecordAndNeverTheProgress` |
| R3 | A copy registered by the reader | The scan writes the record in its own transaction, before a model reads the folder | The model showed the copy before its record landed | `F:folderUpdateInheritsTheRecordOfTheOriginal` |
| R4 | A book outside every library | The panel hides the inheritance choices and says why | There is no record to take | `F:cutSaveDialogOffersTheCopiesItSaved` |
| R5 | A library that is not running | The note says the copy will be added by the next scan and keeps no record yet | A silent failure looked like success | `C` |
| R6 | A copy registered by the reader while the library window is open, on the unified page or in classic single-library mode, including a scan of another library than the one loaded | The folder scan that adds it restores the library and folder actions when it ends; Update library stays available unless the library is read-only | A report: after saving a cut copy and moving the original to the trash, the library context menu stayed grey until the window was reloaded; audit, 2026-12-28: the classic branch returned before restoring the actions when another library was scanned | `F:library_window_test:aCopyFolderUpdateRestoresTheLibraryActions` `F:library_window_test:aCopyFolderUpdateRestoresTheLibraryActionsInClassicMode` |

## C - the pair window

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| C1 | A copy that lacks a page | The step exists; the side without a page shows the placeholder with the missing count and the original range | The walk lost its place after a missing page | `F:pairAlignmentSkipsThePagesTheCopyLacks` |
| C2 | A copy with a page the original lacks | The step exists on the copy side and the left side shows the extra placeholder | A merged copy produced a page the original did not have | `F:pairAlignmentReportsAPageTheCopyOnlyHas` |
| C3 | A renamed page | The alignment resynchronises within its window | One rename lost the rest of the walk | `F:pairAlignmentResynchronisesAfterARenamedPage` |
| C4 | Two unrelated books | Almost nothing pairs and the banner says so | A wrong pair read as a saved copy | `F:pairAlignmentOnUnrelatedBooksPairsNothing` |
| C5 | Three pairs, one different, one page missing | The verifier counts identical and different, records the first different step and stops on a cancel token | The footer had no whole-walk count | `F:pairVerifierCountsTheDifferencesAndTheMissingPages` |
| C6 | A whole walk with one missing page and one changed page | The footer shows the counts; the two buttons jump to the first difference and the first missing page, and are off at zero | The reader had to walk the book to find them | `F:pairCompareWindowWalksBothFilesAsOne` |
| C7 | Either page rail scrolled or clicked, including a cell with no page | Both rails are one cell per step and move together; a missing counterpart is a cell of its own, drawn as the circle-and-cross placeholder, and clicking it shows that step on both sides | The two rails drifted apart, and a missing page had no place in the column | `F:pairCompareWindowWalksBothFilesAsOne` |
| C8 | The window retargeted while a walk is running | The old result is discarded; the new comparison starts a new count | An old count could land on the new pair | `F:pairCompareWindowWalksBothFilesAsOne` |
| C9 | A page read after the reader moved on | The verdict is about the page on screen; a late answer for another page is not shown | The verdict described the previous page | `-:a race; the fixture can only assert the steady state` |
| C10 | A copy that lacks a page, and a copy with a page the original lacks | Both rails have the same number of cells: the missing page keeps its cell on the side that lacks it, and the extra page keeps its cell on the side that has it | A column with fewer cells could not be compared with the other one | `F:pairCompareWindowWalksBothFilesAsOne` |
| C11 | A cell with no page on this side | The tooltip says "Missing from the copy" or "Only in the copy", and the cell is still clickable | The reader could not tell the two one-sided cases apart | `F:pairCompareWindowWalksBothFilesAsOne` |
| C12 | A copy saved from sliced pages | It is a comic of its own: the save panel and the report offer no comparison, and the pair window is never handed it | The pages are composed, not the original entries | `-:the refusal is a modal-dialog choice; the pair window is not reachable offscreen` |

## E - the entries

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| E1 | A normal read, cut mode off | Saved copies in the page menu opens the save panel; no shortcut steals `Ctrl+S` | The panel was only reachable from cut mode | `F:pageEditMarksThePageAndRefusesOtherModes` |
| E2 | Two selected comics in the library | Compare cut copies builds the reader arguments: the positional argument is the library root, the original travels by id and by its own absolute path (`--cutCompareLeftPath`), the copy by absolute path | The pair window was handed the library root as the original, and a folder is not a comic | `F:comparePairArgumentsUseTheLibraryRoot` |
| E3 | One, two and three selected comics | The cut comparison is enabled only with exactly two openable files; it has no shortcut and no main-menu entry | The entry must not appear where it cannot work | `F:compareActionBelongsToTheWindow`; `-:the enabled state is the same boolean as Compare two comics` |
| E4 | A reader opened with `--cutComparePath` | The original opens the usual way and the pair window opens on the requested page, from `--cutCompareLeftPath`; without it the first argument is the fallback | The library entry opened a folder | `F:pairCompareWindowWalksBothFilesAsOne` (window level); `C` (launch) |
| E5 | A sliced copy in the file manager | Its entries are `p0001.png` .. `pNNNN.png`, padded to at least four digits, in reading order | The composed pages are new images, not the source entries | `F:page_edit_test:slicedWriterComposesTheBandsItIsGiven` |

## K - keys and focus

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| K1 | Cut mode and the page menu | `Shift+N`, `I`, `O`, `Ctrl+Up`, `Ctrl+Down`, `Ctrl+Delete`, `Ctrl+S`, `Shift+V`, `Insert`, `PageUp`, `PageDown`, `Shift+Left`, `Shift+Right` fire only where they mean something | The keys borrowed from the reader acted outside the mode | `F:pageEditMarksThePageAndRefusesOtherModes`, `F:cutSegmentListShowsAndEditsThePlan`, `F:cutSplitHasAKey` |
| K2 | The page rail | Its buttons do not take the focus; the arrows keep scrolling | A save after clicking the rail went to another page | `F:pageEditMarksThePageAndRefusesOtherModes` |
| K3 | Double page mode is on when cut mode starts | The mode shows one page for as long as it lasts: the double-page and joined-spread actions are off, the shortcut is refused, and leaving the mode restores the view the reader had, without writing the preference | The mark could not say which half it meant | `F:pageEditMarksThePageAndRefusesOtherModes` |

## L - the cut segment list

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| L1 | Cut mode with a range and a marked page | The panel on the right lists one range row and one removal row in reading order, with the page numbers and the length; the range badge uses the in/out colour, the removal badge the removal colour | The plan was only bands on the rail, never a list | `F:cutSegmentListShowsAndEditsThePlan` |
| L2 | Pages 7, 8 and 9 marked | One removal row `7–9`, not three rows | A row per page buries a long plan | `F:removalMarksAreListedAsRuns` |
| L3 | A page inside a range and marked for removal | Two rows, the range first | The two marks are separate decisions | `F:removalMarksAreListedAsRuns` |
| L4 | A row clicked | The reader jumps to its first page and the row becomes current | The list has to be a way to navigate the plan, not only a report | `F:cutSegmentListShowsAndEditsThePlan` |
| L5 | `PageUp` / `PageDown` | The previous / next row's first page; nothing when there is no row; outside cut mode the keys scroll the page | The keys must not be dead in a long plan | `F:cutSegmentListShowsAndEditsThePlan` |
| L6 | `Shift+Left` / `Shift+Right` | The first / last page of the row the page is on; an open range has only its first page | The end keys must stay inside one mark | `F:cutSegmentListShowsAndEditsThePlan` |
| L7 | The Split tile, its key and the row menu's split | Only a closed in/out range, and only with the page on screen after its first page and no later than its last one: the page becomes the first page of the second half, so a range of two pages can be split, and its first page is refused. The two halves keep the reading order. The key and the tile run the same call and share the same enabled state | A range of two pages could not be split at all; the first page has no head before it | `F:cutSegmentsAreRemovedAndSplit`, `F:cutSegmentListShowsAndEditsThePlan`, `F:cutSegmentSplitsATwoPageRange`, `F:cutSplitHasAKey` |
| L8 | The minus of a row, the Remove tile and the row menu's remove | The minus removes its own row; the Remove tile removes the chosen rows when there is a selection and the current row otherwise; the row menu offers the group when the clicked row is part of one. An in/out range is removed; a removal run is unmarked page by page; the other kind is untouched | The two marks are different data, and removing half of what is highlighted would be a surprise | `F:cutSegmentsAreRemovedAndSplit`, `F:cutSegmentListShowsAndEditsThePlan`, `F:cutSegmentRowMenuOffersTheRowActions`, `F:cutSegmentListRemovesSeveralRowsAtOnce` |
| L9 | Leaving cut mode | The panel hides and the four segment keys are disabled; the plan stays | The reader's PageUp / PageDown come back | `F:cutSegmentListShowsAndEditsThePlan` |
| L10 | Every refresh | The rows are rebuilt from `Segments` and `Marks`; nothing reads a row back into the plan | A second store would drift from the plan the save uses | `F:removalMarksAreListedAsRuns`, `-:the panel holds no plan of its own` |
| L11 | The badges | Each kind is numbered apart, from 1, in reading order: the in/out colour for a range to keep, the removal colour for a run to remove, both from the appearance settings. Removing or splitting a row renumbers the rest of its kind | One sequence over both kinds would make the third row mean two things | `F:cutSegmentListShowsAndEditsThePlan` |
| L12 | Right-clicking a row | A menu for that row, not for the row of the page: jump to its first or last page, split it at the page on screen, remove it. Split is disabled unless the page on screen is after the range's first page and no later than its last one | The actions were only reachable by first putting the page inside the row | `F:cutSegmentRowMenuOffersTheRowActions` |
| L13 | The plan after several edits | The history has the opened plan and one state per edit that changed it; identical states are not recorded; editing after walking back drops the states ahead; at most 100 states are kept; another book starts from its own opened plan | An edit that cannot be taken back is a trap, and the plan is the one thing a save reads | `F:planHistoryStartsAtTheOpenedPlanAndRecordsEdits`, `F:page_edit_test:undoAndRedoWalkTheSteps`, `F:page_edit_test:anEditAfterUndoTruncatesTheTail`, `F:page_edit_test:identicalStateIsNotRecorded`, `F:page_edit_test:theOldestStepIsDroppedAtTheLimit`, `F:page_edit_test:jumpToReachesAnyStep` |
| L14 | `Ctrl+Z` / `Ctrl+Shift+Z`, the two tiles above the list, the rail's gear menu | One state back / forward through the same viewer functions, enabled only in cut mode and only where there is a state; the History list between the tiles and the segment list is folded until asked and a click on any row jumps to that state | Three ways in, one history: the keys for speed, the tiles for the mouse, the menu for the rail | `F:cutUndoAndRedoWalkThePlan`, `F:cutHistoryPanelJumpsToAStep` |
| L15 | Two or more rows chosen with Ctrl and Shift | A plain click jumps to the row's first page and chooses it alone; Ctrl toggles one row and Shift takes the run from the last click, and neither moves the page; the list keeps no focus, so the keys stay the page's. The choice survives a page turn and is dropped when the list is rebuilt by a plan edit, when the mode ends, and when another book opens. A group removed at once is one history step, so one undo brings every row back; the tile names the count it would remove, and Select all sits in the row menu because Ctrl+A cannot reach a list without focus | Several non-adjacent segments took one removal and one undo each | `F:cutSegmentListRemovesSeveralRowsAtOnce`, `F:cutMultiSelectKeepsThePageStill` |
| L16 | The line under the counts, at the top of the panel | It names the rule this book was last previewed or saved with and the pages that rule keeps out of the book, e.g. `Ranges minus removed · 6 of 8 pages`; it follows the plan and the rule and is refreshed on its own, without rebuilding the list, so a choice of rows survives a rule change; with no marks it says there are none instead of showing zero. It is read-only: the preview and the save still ask which rule to use every time | The counts said how many rows there were, never what the rules would make of them | `F:cutSegmentRuleRowNamesTheRuleAndItsCount` |
| L17 | The divider between the page and the segment list | The list is a splitter column between 220 and 520 px wide, preferring 252; dragging the handle resizes it and the page column takes the difference. The width is stored as `cutSegmentWidth` when the handle is let go and when the mode ends, and put back when the mode starts; a value outside the range is clamped. The column never collapses and never takes the page's minimum | The panel was a fixed strip, too narrow for long page labels and never the width the reader wanted | `F:cutSegmentListWidthIsDraggableAndRemembered` |

## V - colours

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| V1 | The cut mode colours in Options, Appearance, and the same editor in the rail's gear menu | Both colours are stored in the shared `[Appearance]` group as `CutInOutColor` and `CutRemovalColor`; a change reaches the rail, the segment list, the paged page, the continuous strip and the badge at once; switching themes does not reset them | The marks belong to the reader, not to a theme, and the library has no cut mode | `F:cutColorsAreStoredWithTheAppearanceAndSurviveAThemeChange`, `F:cutMarkColorsReachThePanelsAndTheBadge`, `F:aTypedHexValueIsStored` |
| V2 | A page inside an in/out range | The rail washes its thumbnail with the in/out colour, draws the left band and the border in it, and inks the `IN` / `OUT` / `IN/OUT` badge from it; the paged reader's page and the continuous strip frame the page and its badge in the same colour | The same page was teal on the rail and blue in the list, and the list's blue is the colour the reader already reads as "kept"; the page surfaces were the last places still hard-coding teal | `F:cutMarkColorsReachThePanelsAndTheBadge` |
| V3 | A pale in/out or removal colour | The glyph on the badge and the minus on the page pick a near-black or white ink from the colour's luminance | A fixed white disappears on a pale choice | `-:the badge is drawn with the removal colour and a picked ink` |
| V4 | The save and result dialogs | Their red warning stays the danger red and never follows the removal colour | The warning is about a file, not a page mark; a reader who picks a green removal colour must not turn a warning green | `-:a comment in the dialog` |
| V5 | A page marked for removal, on the page itself | It keeps the black wash, so the page reads as one that will be gone; its badge and the rail's sign take the removal colour | The wash is about the page disappearing, not about the colour that names the mark | `F:cutMarkColorsReachThePanelsAndTheBadge` |

## T - text
| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| T1 | A new panel string | The three Chinese locales are filled; other locales keep their upstream state | A release with an English panel in Chinese | `M` |
| T2 | The reader's Features tab | The cut section says what the mode does and which key it uses | A feature with no guide row is invisible | `M` |

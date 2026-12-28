# Page cut - what comes back

`rules.md` says what the feature must do. This file says **how the rule set
fails**: the complaints that return, and the couplings that make fixing one of
them break another. A change is not finished until it says which R it is about
and which C it touches.

The `Held by` column names the fixture or the decision record that holds a
symptom; the rule that states the behaviour is in `rules.md`, and its `F:` token
names the same fixture. This register writes fixtures here rather than rule ids
because its recurrence ids (`R1`–`R12`, `C1`–`C6`) already share their letters
with rule groups of the same name.

## R - the complaints that return

| ID | Symptom | Mechanism | Held by | Comes back if |
| --- | --- | --- | --- | --- |
| R1 | A save goes to another page than the one the reader was on | A panel button took the focus, or the page was read from the view instead of the reader's target page | `MARK_IN_ACTION_Y`, the rail's no-focus buttons, `pageEditMarksThePageAndRefusesOtherModes` | A new button in the rail or the save panel takes focus |
| R2 | The comparison never opens after "keep both and compare" | A result report with "Open copy" as its default button sat between the save and the comparison | `0004`, `finishEditedCopy` | Another dialog is added before the comparison |
| R3 | The marks are drawn while reading | The overlay was painted without asking whether cut mode is on | `9dc27923`, `pageEditMarksThePageAndRefusesOtherModes` | The overlay is moved out of the mode check |
| R4 | The plan is lost when the file is replaced | The plan was keyed by path plus size and modification time | `0001`, `planStoreRoundTrip` | A new key is built from the file instead of `comic_info` |
| R5 | The two rails chase each other after a scroll | A programmatic `setCurrentPage` emitted the same signal as a user scroll | `CutFlowPanel::scrollToPage`, `pairCompareWindowWalksBothFilesAsOne` | `setCurrentPage` starts emitting `visiblePageChanged` |
| R6 | The summary counts an old comparison | The verifier's answer was applied without the window token | `PairCompareWindow::startVerification` | A result is applied without comparing its token |
| R7 | A copy shows the progress or the read state of the original | The inheritance copied every column instead of the descriptive ones | `0005`, `inheritanceCopiesTheRecordAndNeverTheProgress` | A column is added to the copy table and to `inheritComicMetadata` together |
| R8 | A reading list gets the copy twice | The list insert ran on every scan without a `NOT EXISTS` guard | `inheritanceCopiesTheRecordAndNeverTheProgress` | The scans start inserting entries outside the helper |
| R9 | The removal badge covers the drawing | The badge was painted by the page label, whose rectangle is the page, so it could not be moved onto the margin | `0008`, `cutModeBadgeFloatsInTheReaderWindow`, `markBadgeStaysInsideTheWindow` | The badge is painted by a page-sized widget again |
| R10 | The split and remove buttons stay off while the page moves inside one segment | `setCurrentPage` only recomputed them when the row changed, and the page can move within a row | `cutSegmentListShowsAndEditsThePlan` | The page and the row are folded into one state again |
| R11 | A row acts on another row than the one the reader pointed at | The tiles read the row of the page on screen, so a reader who wants to remove the row under the pointer has to jump into it first | `createRowMenu`, `cutSegmentRowMenuOffersTheRowActions` | The row menu is wired to `currentRowIndex` instead of the row it was opened on |
| R12 | The removal badge jumps away as soon as it is dragged, and the corner sizes it to the maximum | The drag mixed the disc's centre in the viewport's coordinates with the pointer's screen position, so the badge moved by the viewport's place on screen; in cut mode the rail sits left of the viewport, so the jump was the rail's width | `cutModeBadgeFloatsInTheReaderWindow` (the drag must move the disc by exactly the pointer's delta) | A drag or the corner reads `globalPosition()` and combines it with a point that is not in screen coordinates |
| R13 | Scrolling the save panel changes the saved copy chosen in its list | The scrolling panel content has no wheel guard, so the unfocused combo box takes the wheel | `theCopyListWheelLeavesTheChoiceAlone` | A new scrolling part of the save panel is built without `WheelGuard::watch()` |

## C - the couplings

| ID | Input read by several parts | What breaks when one part changes | Hold it with |
| --- | --- | --- | --- |
| C1 | `Ctrl+S` | Page image, OCR PNG, edited copy and merge all want the key | `updateSaveActionState` and `saveCurrentContext`; one action dispatches by mode |
| C2 | Focus and the arrow keys | The rail, the page, the preview, the segment list and the comparison all use arrows, PageUp and PageDown | The rail and segment buttons are `NoFocus`; the bare arrows keep scrolling; the segment keys are enabled only in cut mode |
| C3 | `comic.id` versus `comic_info.id` | A plan, a copy list and the inheritance name a comic by `comic_info`, while a file row is `comic` | `PlanKey`, `cut_plan` and `cut_copy` use `comic_info_id`; never use `comic.id` as identity |
| C4 | Archive entry names | The alignment, the writer and the page count all depend on the order and names | The writer keeps the names and the order; the alignment matches by name and resynchronises in a window |
| C5 | The page count | The rule selection, the mapping to the copy and the alignment all read it | Clamp marks when the book opens; map the save page through `keepPages`; align by names, not by index |
| C6 | The reader's first positional argument | A library launch passes the library root and opens the comic by id, while the save flow passes a real file path | The pair window takes the original from `--cutCompareLeftPath`, never from the positional argument; `comparePairArgumentsUseTheLibraryRoot` holds both launches |

A change to the plan key, the entry names or the save key is a change to the
whole table above; say which rows it moves.

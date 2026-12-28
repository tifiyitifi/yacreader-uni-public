# Duplicate pages in a comparison - design

The comparison owns the panes; this feature owns a pair of books, a run over
them and a side panel that reads the run. The pages stay the comparison's: the
duplicate detection moves them only to a pair, never to a second set of pages.

## The pieces

```
Dupl::Feature, buildFeature       one page as the comparer sees it
Dupl::compare, compareTolerant    the gates and the metric
Dupl::matchBooks                  every page of A against every page of B
Dupl::analyze, Dupl::Analyzer     the run, its progress and its cancellation
Dupl::Session                     books, pairs, groups, marks, own pages
Dupl::ResultsModel, ResultsView   the table of pairs and what a row jumps to
Dupl::PanelSection                the panel: progress, actions, settings, table
Dupl::measureDifference, Overlay  the red boxes of the pages on screen
Dupl::mergedPageOrder, ZipWriter  the new comic and its page order
Dupl::ExportPreferences           the three saved export settings sets
Dupl::ExportDialog                one or two settings pages and the export choices
Dupl::saveSession, loadSession    the session file
Dupl::Settings                    the detection values and the profiles
```

## What a page is to the comparer

`buildFeature()` turns a page into a `Feature`: grayscale with the integer
weights of the ported comparer, a stretch to 256, repeated 2x2 reduction to the
reduced side, a 4x4 thumbnail, the sums SSIM needs, a hash of the decoded
pixels, the ratio and the image type. The thumbnail is what the run compares;
the source size and the hash are what keeps two different pages from looking
identical just because their thumbnails do.

`compare()` applies the shape gates first — size, type and ratio — then the 4x4
pruning, then the reduced image with the selected metric (squared sum by
default, SSIM under its own threshold). The order is part of the result: a pair
the gates reject is never measured, so turning a gate on changes which pairs
exist, not only their numbers.

`compareTolerant()` is the second look at a small crop: when a pair is only
just over the threshold, it is measured again at a few offsets of the reduced
image, and the best offset decides. It only adds pairs. What the direct
comparison accepts keeps its difference, so a run made before the tolerance
existed still agrees with the new one. `shiftSearch` is part of the detection,
not of the display: a session whose pairs were made with another value is
stale.

## The run

`matchBooks()` has no windows: every page of A is compared with every page of
B, and the accepted pairs are ordered by difference, closest first. The same
list serves both views. In the greedy view a pair is locked when neither of its
pages is already kept by a closer pair; the full view lists every accepted pair.
A page can therefore be the best match of several pages of the other book, but
only one pair is locked.

`Analyzer::start()` replaces any previous run with a new run id and its own
cancellation flag. `analyze()` decodes one book and then the other, builds a
feature per page, skips a page that is null, outside the size bounds or cannot
become a feature, and keeps the raw page numbers of the pages that are left.
Returning false from the progress callback is the cancel point; a cancelled run
returns no pairs at all, because a partial list would read as a result that
found only a few pages. `deliver()` accepts only the current run id, so a run
replaced while it was decoding cannot write into the next pair of books.

`SnapshotPageSource` holds the encoded pages the window took from its own
render. A page is decoded once and dropped: a second read is a skip, not a
copy, which is what keeps a long book out of memory.

## The session

`Session` is keyed by book (`A` and `B`), never by pane. It holds both paths and
page counts, the pairs of the last run with the settings that made them, the
groups derived from them, the pages marked for deletion, the pages marked to
keep, the own page of each book, the browsing flag and the exported files. A
swap changes which pane shows which book; it changes no pair, mark or group.

Groups are a union-find over the pages: two pages are in one group when a chain
of accepted pairs joins them, because a page can be the match of several pages
of the other book. Groups are numbered in reading order — A pages first,
ascending, then B — and a row's number is the group of its pages. Group 0 is
not a group: it is the reader's own page, which the table offers as a button
rather than a row.

A mark is a `PageRef` (book and page), so it survives a new run. A page is
deleted, kept or unmarked: the two sets never share a page and the store drops
a conflicting saved mark when a damaged file carries both. A mistake
verdict is a pair in book order (`A5—B3` is not `B3—A5`). The table keeps the
groups every pair forms; the merge asks for the same groups with the mistake
pairs cut, so a verdict really separates two pages in the output. The current
panel no longer offers a mistake verdict; a stored one from an earlier build is
still loaded and still cuts the merge.

`setRows()` replaces the pairs, records the settings and clears the stale flag;
a mark or an own page survives it. `setStale()` says the pairs no longer
describe the detection on screen; the merge is offered only when the run is
current.

## The table and the panes

`ResultsModel::setSession()` copies the session's rows into the order the panes
show: the columns follow the panes, so a swap turns the two page columns around
without touching the session. One row is one pair; the greedy view keeps only
the locked pairs and numbers them again from 1. Sorting is a key on a copy of
the rows: the difference, the left page, the right page, and the group number.
The number of a pair travels with the pair, so a sorted list shows 2, 3, 1 and
not a new 1, 2, 3. A rebuild keeps the chosen order.

A chosen row calls `CompareController::showPair(leftPage, rightPage)`, which
moves both panes and sets `applying` so a linked comparison does not drag one
pane along. The own pages stay where they were; the back button returns to them
and clears the browsing flag. A manual page turn clears the chosen row.
Up and Down belong to the panel while it is visible and has rows; otherwise
they scroll the page as usual.

`PanelSection` attaches a `WheelGuard` (from `common/wheel_guard.*`) to its
scrolling column after the controls exist. The sensitivity and box count spin
boxes and the view mode combo box forward the wheel to the column's viewport
while unfocused and leave the value alone; a focused control keeps the wheel
(`Q16`).

## The red boxes

`measureDifference()` finds the content box of each page, crops both to it and
stretches them into a common 512 square, so a different scan margin cannot move
the artwork. It compares 16 px cells on a 32 x 32 mask, keeps a cell when at
least 8 percent of its pixels are over the sensitivity threshold, caps the
number of boxes and maps each box back to its own page. `Overlay` is the size of
its page and scales each axis on its own, so a 512-square measurement lands on a
page of any shape. An identical page has no boxes; a redrawn panel has one.

## The export

The side panel's merge preview follows the same order-editing lock as the
dialog: when the accepted export layout is Separate, its reset action, grip and
more menu are disabled, the shared model's flags report no drag or drop, and it
refuses order drops; changing the layout in the export dialog and accepting it
updates the lock in both views (`Q23`, `Q29`). A side whose archive is skipped
contributes no page to the export, so its delete checkbox is disabled and
cleared and the window never deletes that original (`Q32`).

`MergePreviewModel` caches decoded thumbnails per book and page, and clears
that cache when either compared book's path or page count changes, or when the
thumbnail size does; refreshing the same pair keeps the cache (`Q34`).

`ExportPreferences` holds the layout (one merged archive or two separate
archives), the content rule (only kept pages or every page not deleted) and
three independent `ExportDestination` sets: left, right and merged. Each set
has a folder and a file name; empty means the automatic folder of the source
comic and the automatic name, and each accepted dialog writes all three sets to
the reader settings even when only one or two are on screen. `ExportDialog`
puts the left and right sets in two tabs for a separate export and the merged
set in one tab for a merged export, so the number of tabs follows the number of
archives. The settings pages stay children of the tab widget for ownership, but
only the page of the chosen layout is shown: `clear()` removes a page without
deleting it, so the pages that are not added back are hidden explicitly and
cannot paint over the active page or intercept its input.

Each settings page splits its resolved target into four separately selectable
plain-text labels: the `New file:` marker, the folder with its trailing
separator, the file name stem and the extension including its dot. The split
uses the last dot of the resolved target file name, so automatic names, custom
names and the free-name ` (2)` suffix reach the same four lines; an archive with
no selected page shows the skipped-archive message instead. The file name field
is a `QPlainTextEdit` (`FileNameEdit`) with widget-width wrapping, wrap at a word
boundary or anywhere, no horizontal scrollbar and a fixed height of at least
three visible lines; longer names scroll vertically. It edits one logical file
name: Enter is ignored instead of inserting a line break, pasted CR/LF runs
become spaces, the trimmed text is the stored destination name, and `.cbz` is
still appended when missing. The folder field stays a one-line input.

`exportedMergedPageOrder()` filters the explicit preview order (or the default
page-number interleave when the session has no explicit order yet) by the
marks and the content rule; the analysis groups and the stale flag do not enter
the merged export. `selectedBookPages()` gives the original order of one book
for a separate export. The writer stages every archive as a `.part` file, reads it
back, and only renames all of them after every file has passed; a failure removes
the staged files and leaves the originals and any existing target alone. A
missing target name gains ` (2)`, ` (3)` and so on; two archives of one export
reserve their names against each other. The settings page preview walks the
same active slots in the same order with the same reservation set, so a
separate layout whose two tabs name one folder and file shows `name` and
`name (2)` before anything is written (`Q19`).

## The store

`sessionBookKey()` is a 16-hex SHA-1 of the size, the modification time, the
absolute folder and the file name: two files called the same in different
folders are two books. `sessionFilePath()` sorts the two keys, so the name of
the file does not depend on which book was on the left. The file is JSON with a
format version, both books, the detection settings, the analysed and stale
flags, the rows, the mistakes, the own pages, the browsing flag and the selected
row. Groups are not written: they are a function of the rows and recomputing
them on load cannot drift from the pairs. Export marks, the explicit order and
exported files are not written at all; they live in the runtime export plan
described below, so old keys in an existing file are ignored on load.

`loadSession()` reads only a file whose two books are the ones the session
already has, and turns every stored page around when the caller opened the same
pair the other way round. A row outside the current page counts is dropped. A
file whose `analysed` flag is false keeps its own pages but not an empty pair
list.

## The analysis group order

`mergedPageOrder()` walks the two books in the order they are read, the left one
first. A group is placed where its first page is read, as one block, and the
pages inside it are ordered around the pair the greedy pass locked: earlier
pages first, later ones after, the left book first when two pages sit at the
same distance. This is how the analysis groups are read; it is no longer used to
order an export, which follows the explicit preview order or the default
page-number interleave. `selectedBookPages()` gives the original order of one
book for a separate archive.

`mergedFilePath()` names the file after both books and never replaces an
existing one: the first free number is used. `suffixOf()` sniffs the page's
bytes for the extension, because a PDF page is an image with no name. The zip
writer stores the entries; the pages are copied, not re-encoded.

## The settings

`Settings` mirrors the finder's core options: the algorithm and its two
thresholds, the reduced side, the ignored frame, the minimum and maximum size,
the three shape controls and the shift tolerance. The highlight parameters are
display only and are not part of `sameDetection()`. `clamp()` keeps a
hand-edited file inside the ranges the comparer can run with.

The profiles are `AntiDupl`, `Manga` and `Custom`. `Settings()` is the AntiDupl
profile so the struct keeps the finder's defaults; the window's default for a
new install is `Manga`. `matchesPreset()` decides the label from every field a
profile owns, detection and red boxes alike; the view mode and the label itself
are not part of a profile. `kPresetSchema` makes the one-time move of the old
defaults run once. `AutoAnalyseFromLibrary` is a behaviour of the window, not a
detection value, so it is stored outside `Settings` and never travels to a
session file.

## Invariants

1. Everything the detection remembers is keyed by book, never by pane.
2. One row is one pair of pages; a page that pairs with several pages is one
   row with each of them.
3. A mark belongs to a page and survives a new run.
4. An export writes from the session marks and the explicit preview order,
   never needs an analysed run, never reads the analysis groups, and never
   replaces a file.
5. A cancelled or replaced run delivers nothing.
6. A page the decoder cannot read is counted, not guessed, and the pages after
   it keep their own numbers.
7. Two panes showing the same file are not compared.
8. A session is a pair of books, not an order of panes.
9. A change of the detection changes what a pair is, so the pairs on screen are
   stale until a run catches up.


## The merge preview and the runtime export plan

The export plan is separate from the duplicate analysis. `Session::orderedPages` holds one
explicit order of every page of both books; `defaultMergedPageOrder()` interleaves them by
original page number with the current left page first, and `exportedMergedPageOrder()` only
filters that order by the marks and the content rule. Analysis groups and the `stale` flag
never enter the merged export path. `dupl_merge_preview.cpp` exposes one
`MergePreviewModel` over the live session: the side panel tab and the export dialog both bind
to the same model, so a mark, a move or a content change made in either view updates the
other immediately. `MergePreviewView` draws each row from the model with a fixed 28 px handle
on the left and the more button on the right; the content cells use the per-side column order
(default left: ordinal, keep, delete, thumbnail, source page; default right: ordinal, keep,
delete, source page, thumbnail, so both marks follow the merged number and only the final
outer column differs). The order is configurable by dragging tokens in the preview settings
and the thumbnail size is bounded to 32-128 px. `previewColumnsFromStored()` moves every
previous default order to the current default while leaving any custom order, including the
old same-direction preset, untouched.

The delegate keeps text contrast independent from the excluded-row fade: merged ordinals and
source page numbers are painted at the normal text colour in normal, selected and excluded
rows, while only the thumbnail and non-numeric decorations lose opacity. Numeric columns
use `previewOrdinalColumnWidth()` and `previewPageNumberColumnWidth()`, measured from the
view `QFontMetrics` and the largest value they can show, with padding; paint and hit geometry
use those widths, while the delegate's `sizeHint()` asks only for the viewport width and the
row height. A selected row blends a restrained highlight tint into
the normal base instead of washing the row over with a lighter highlight colour. The two
mark cells are distinct toggle icons drawn by `paintMarkToggle()`: a lit keep is a green
filled circle with a white check and a lit delete is a red filled circle with a light cross;
when off both are dim neutral outlines that strengthen on hover. The row fade for an
excluded page does not fade the mark cells, so an active mark stays bright. Hovering a mark
shows a soft halo; its tooltip names the action and the pointer becomes a hand.

The toolbar reset and settings buttons are `PreviewIconButton` instances and the row grip
and more menu are painted by the same vector-icon and ghost-surface helpers, so the preview
never depends on Unicode fallback glyphs for its controls. Each action is a 28 px hit target:
a quiet rounded tile at rest, a highlight-tinted surface on hover, a deeper pressed tint and
a reduced disabled state. The row grip and more button carry explaining tooltips; in
separate export layout the grip, more button and reset action are disabled and no longer
show a hand cursor or hover response because separate archives keep their own book order.

`previewRowGeometry()` pins the 28 px handle and more button to the two edges of the row and
gives the cells the space between them; the row's `sizeHint()` never asks for the natural
content width, and the view keeps its horizontal scrollbar off. The thumbnail column shrinks
first, the numeric padding tightens before any digits are clipped, and the text widths stay
computed from `QFontMetrics` and the widest value (Q27). Paint, hit testing and the drop line
all use this one geometry. In a tight row the thumbnail and numeric padding give way in that
order, so neither row control can leave the viewport.

The list reorders with `QListView::DragDrop` plus our own drag enter/move/leave/drop handling,
not `InternalMove`'s row drop targets: the model's rows are drag-enabled but not drop-enabled
and only the invalid root index accepts a drop, so a drop anywhere over a row resolves to the
gap above or below it and the empty area below the last row is valid too. The view keeps an
insertion index from the row centers, accepts the move action at the top and bottom margins
as well as over the row body, draws its own insertion line including after the last row,
lets the base class update the auto-scroll position, and queues `moveRequested` with a
zero-timeout after the drop so the drag loop has ended before the window touches the model.
A row body press selects immediately and arms the drag; release without a drag emits
`pageChosen`, while the handle, marks and more button remain their own controls. The more
button emits on release, opens a popup `QMenu` anchored under it (`duplPreviewRowMenu`, with
`duplPreviewMoveUp/Down/Top/Bottom` actions) and disables the moves that cannot change the
row; the menu closes and deletes itself on hide.

When `MergePreviewModel::refresh()` sees a pure permutation of the same pages it does not
reset the model: it emits `layoutAboutToBeChanged`, remaps every persistent index to the same
page's new row with `changePersistentIndexList()`, installs the new order and emits
`layoutChanged`. The current row and selection therefore follow the moved page, for every
drag, menu move, reset and undo; the view schedules `scrollTo(currentIndex(), EnsureVisible)`
after the layout change so a move to the top or bottom brings the moved row into view and a
nearby move keeps the scroll position. Only a different set of pages (a new pair or a cleared
session) resets the model and returns the view to the top.

Marks, the explicit order and the exported-file list are runtime data. `dupl_export_plan.cpp`
keeps them in a process-wide map keyed by the pair of books (turning the stored orientation
when the pair is reopened with the books swapped); `saveSession()` no longer writes those
keys and `loadSession()` ignores old copies. `MainWindowViewer::loadDuplSession()` always
applies the runtime plan after loading the analysis, so a reopened pair in the same run keeps
its marks and order while a full restart starts from the default order with no marks.

The writer uses the same effective order as the preview. A merged archive names each entry
with `exportedPageName()`: the width is the number of decimal digits of the exported page
count, never fewer than two, followed by the sniffed extension. A separate archive preserves
the source archive entry names and paths when every page of that book has a unique
original name; if any page has no usable name or names collide (case-insensitively), the
whole archive uses the numbered names instead, so preserved and generated names never mix.

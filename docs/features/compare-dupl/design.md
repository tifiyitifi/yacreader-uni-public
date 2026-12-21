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
Dupl::mergedPageOrder, ZipWriter  the new comic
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
groups derived from them, the pages marked for deletion, the own page of each
book, the browsing flag and the merged file. A swap changes which pane shows
which book; it changes no pair, mark or group.

Groups are a union-find over the pages: two pages are in one group when a chain
of accepted pairs joins them, because a page can be the match of several pages
of the other book. Groups are numbered in reading order — A pages first,
ascending, then B — and a row's number is the group of its pages. Group 0 is
not a group: it is the reader's own page, which the table offers as a button
rather than a row.

A mark is a `PageRef` (book and page), so it survives a new run. A mistake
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

## The red boxes

`measureDifference()` finds the content box of each page, crops both to it and
stretches them into a common 512 square, so a different scan margin cannot move
the artwork. It compares 16 px cells on a 32 x 32 mask, keeps a cell when at
least 8 percent of its pixels are over the sensitivity threshold, caps the
number of boxes and maps each box back to its own page. `Overlay` is the size of
its page and scales each axis on its own, so a 512-square measurement lands on a
page of any shape. An identical page has no boxes; a redrawn panel has one.

## The store

`sessionBookKey()` is a 16-hex SHA-1 of the size, the modification time, the
absolute folder and the file name: two files called the same in different
folders are two books. `sessionFilePath()` sorts the two keys, so the name of
the file does not depend on which book was on the left. The file is JSON with a
format version, both books, the detection settings, the analysed and stale
flags, the rows, the marks, the own pages, the browsing flag, the selected row
and the merged file. Groups are not written: they are a function of the rows and
recomputing them on load cannot drift from the pairs.

`loadSession()` reads only a file whose two books are the ones the session
already has, and turns every stored page around when the caller opened the same
pair the other way round. A row outside the current page counts is dropped. A
file whose `analysed` flag is false keeps its marks and own pages but not an
empty pair list.

## The merge

`mergedPageOrder()` walks the two books in the order they are read, the left one
first. A group is placed where its first page is read, as one block, and the
pages inside it are ordered around the pair the greedy pass locked: earlier
pages first, later ones after, the left book first when two pages sit at the
same distance. A page no group names keeps its place; a page marked for
deletion is left out. With no group the result is A followed by B.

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
4. The merge writes from the session, only from a current analysed run, and
   never replaces a file.
5. A cancelled or replaced run delivers nothing.
6. A page the decoder cannot read is counted, not guessed, and the pages after
   it keep their own numbers.
7. Two panes showing the same file are not compared.
8. A session is a pair of books, not an order of panes.
9. A change of the detection changes what a pair is, so the pairs on screen are
   stale until a run catches up.

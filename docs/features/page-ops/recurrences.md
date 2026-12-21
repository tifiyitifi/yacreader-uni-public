# Page operations - recurrences

The defects that come back, and the couplings that make one fix break another.

| ID | Symptom | Held by |
| --- | --- | --- |
| R1 | "I can only turn a webtoon slice: the button does nothing on a normal page" | O1 |
| R2 | "I turned page 3, reopened the book, and it was upright again" | O5, O6 |
| R3 | "A spread came back with only one half turned" | O1, O3 |

## R1 - the orientation gate

`transformCurrentPage()` used to return at once when the book was not an active
webtoon. The gate belonged to the first version of the feature, when a turn was
only a slice mark; the page-level map has no such limit. The action was disabled
outside `isWebtoonSlicingActive()` for the same reason. Both are now gone, and
`aPageMangaKeepsItsOrientationWithTheBook` is the fixture that fails if the gate
returns.

## R2 - the store that was never written

The first page-level version kept the map in `Render` only. A turn survived
while the book was open and vanished with the window. The window now reads the
map before `open()` and writes it on `pageTransformsChanged`; the store test
covers the file and the row, the window test covers the round trip.

## R3 - the spread half

A spread is one picture made of two file pages, and only the current index was
stored. The second page came back upright while the first was turned. The page
route writes the same transform to every file page of the displayed unit, and
the whole spread is read from the first page's orientation.

## Couplings

| ID | Coupling |
| --- | --- |
| C1 | A slice mark is keyed by the drawing, the page map by the file page. A re-cut keeps the marks but a page turned before the cut reaches the slice through the fallback; changing `sliceTransform()` can break one while fixing the other. |
| C2 | The library row is keyed by `comic_info`, the JSON file by the path. A comic that moves into a library has two identities; the JSON file is moved in on the next load, so neither may be dropped too early. |
| C3 | `Render` is used by the reader and by the page-edit preview. A page transform changes the preview's geometry as well; the preview draws on the upright page, so the lock in O9 must arrive with the capture work, not after it. |

# Page operations - rule register

One row per case the feature has to get right. A rule that is not listed here is
not a rule: it is a side effect nobody has named yet.

Columns:

- **Evidence** - what has to show the behaviour is allowed.
- **Behaviour** - what the feature must do. Normative; `design.md` has the
  invariants behind it.
- **Why** - the complaint or commit that made this a rule.
- **Coverage** - where the rule is held:
  - `F:<slot>` - a fixture of that name exists in `tests/` and fails if the
    rule is broken.
  - `C` - only a real book corpus can show it; see `testing.md`.
  - `M` - needs a human looking at a real page.
  - `-:<reason>` - deliberately unheld, with the reason.

## O - orientation and the display unit

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| O1 | A page manga, a spread, or a webtoon read as whole pages, and the reader turns it | The orientation applies to the displayed unit: the page on screen, or both file pages of a spread | Turning a page used to be limited to a webtoon slice | `F:aPageMangaKeepsItsOrientationWithTheBook` |
| O2 | A slice with no mark of its own | It follows the orientation of the file page it is cut from; a mark of the slice, when there is one, wins | A page turned before the book was sliced must still read turned | `-:the slice path is held by the webtoon suites; a fixture that turns a page then slices it is not written yet` |
| O3 | A page turned, then turned upright again | The stored row is removed; nothing is reapplied on the next opening | A reset left a stale row behind | `F:savingAnEmptyMapForgetsTheComic` |
| O4 | Two books with a page turned | Each keeps its own orientation, keyed by the book | The marks belong to the content, not to the reader | `F:twoComicsKeepTheirOwnOrientation` |

## O - where the orientation is kept

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| O5 | A comic of a library, its page turned | The orientation is a `page_transform` row keyed by `comic_info_id` and the 1-based file page | Replacing the file must keep the marks; a row goes with the comic_info | `F:aLibraryComicKeepsTheOrientationWithItsComicInfo` |
| O6 | A comic opened on its own, its page turned | The orientation is a JSON file under the reader's settings, keyed by the absolute path | A file without a library record has no row | `F:aPageOrientationIsReadBackFromTheFile` |
| O7 | A JSON file written while the database could not take it | The next load moves it into the database and removes the file | Two stores that disagree are worse than one delayed write | `F:aFileIsMovedIntoTheDatabaseWhenItCanTakeIt` |
| O8 | A library upgraded from a build that had no `page_transform` | The table is created by the same migration as every other schema step | An old library must open with the feature | `F:pageTransformsTableIsAddedToA10_10_4Library` |

## O - the modes that own the pointer

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| O9 | The manual cut or the OCR capture on screen, and the reader turns the page | The orientation is locked while the mode owns the pointer; the mode is entered on an upright page | A cut line is a row of the upright page, and a moved selection would lose its place | `F:aTurnedPageIsCapturedUpright`, `-:the manual cut side is not a fixture yet` |

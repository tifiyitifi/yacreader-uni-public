# Page operations - design

The mechanism behind the orientation of a page that is not a webtoon slice.
`rules.md` is the contract; this file is how the code meets it.

## The pieces

```
Render::pageTransformValues   0-based file page -> 0..7 transform
PageTransformStore            one book's map: the library row, or a JSON file
PageTransformKey              path + library root + comic_info id
```

`Render` applies the map to every render that is not a slice with a mark of its
own. `PageTransformStore` only reads and writes; the window owns the routing.

## The transform

The encoding is `webtoon_transform.h`: the low two bits are clockwise quarter
turns, bit 2 is a horizontal mirror. `composeTransform(current, operation)`
composes on the picture the reader sees, so a mirror reverses a quarter turn and
two mirrors cancel.

## The displayed unit

`transformCurrentPage()` asks the render what the reader is looking at:

- **A slice of a webtoon**, when slicing is active and the current unit has
  bands: the mark belongs to the webtoon state, keyed by the drawing (page and
  top row), and is written through `saveWebtoonState()`. A re-cut finds it again.
- **Anything else** — a page manga, a spread, a webtoon read as whole pages:
  the transform is written for every file page of the displayed unit. A spread
  is `currentIndex` and, when the join is active or two pages are shown,
  `currentIndex + 1`. Both get the same transform, so the pair never comes back
  half turned.

`PageRender` receives `sliceTransform(page, slice)`. A mark that covers the band
wins; otherwise the function answers `pageTransformOf(page)`. That one fallback
is what makes a slice without a mark follow the page it is cut from, and what
makes a page manga work without a second render path.

The view rotation (`imageRotation`, the reader's own quarter turn) is applied on
top of the page transform, as it always was.

## The stores

`PageTransformKey` is the same shape the cut plan uses: path, library root and
`comic_info` id.

- **A library comic** (`usesDatabase()`): the rows live in `page_transform`,
  keyed by `(comic_info_id, page)` with 1-based pages. The table is created by
  the schema migration and by a new library. A row goes with its `comic_info`.
- **A comic opened on its own**: a JSON file under
  `AppDataLocation/page_ops/page_transforms/<sha1-of-path>.json`, one entry per
  page, 1-based, so the file reads the way a person counts pages.
- **Both**: a file is the newest write; it wins on load and is moved into the
  database when that is possible, then removed. A save that the database cannot
  take writes the file instead. There is never a second copy in use.

`Render` itself never touches a file. The window reads the map before it opens
the comic (`Viewer::setStoredPageTransforms`) and writes it when
`Viewer::pageTransformsChanged` says a page turned. The left pane and the
comparison's right pane each write their own book; a file or a folder opened on
its own writes with an empty `comic_info` id.

## Invariants

1. A page that is not named in the map is upright.
2. A slice mark wins over the page's own orientation.
3. Turning a spread writes the same transform to every file page in it.
4. Upright is absence, never a stored zero.
5. A library row is keyed by `comic_info`, a JSON file by the absolute path.
6. The render never writes a store; the window does.

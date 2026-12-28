# Reader display basics

The four basic image rules the reader uses for every page: whether small pages
are enlarged to fit, whether covers are shown as a single page, whether the book
fold gets a shadow, and which scaling filter draws a resized page.

Build, packaging and release notes live in `INSTALL.md`, `AGENTS.md` and
`CHANGELOG.md`, not here.

## What is here

| Path | Holds | How it is maintained |
| --- | --- | --- |
| `design.md` | The current truth: the reader's `YACReader.ini`, the four keys and the shared changed-only writes | Rewritten in place; only one version exists |
| `rules.md` | The case register: one row per rule the feature must hold, with the fixture that holds it | Edited in place; a rule that stops being true is superseded, not deleted |
| `recurrences.md` | The complaints that return (R) and the couplings (C) that make one fix break another | Edited in place; a row is added when a defect comes back a second time |
| `testing.md` | The gates: fixtures, the reader, the eye; how to run each | Edited in place |

## What the reader sees

- **Small pages can be enlarged.** *Enlarge images to fit width/height* is on
  by default, so a page smaller than the view is scaled up to fill it.
- **Covers keep their own page.** *Show covers as single page* is on by default,
  so the first page of a book is not paired with the next one in double-page
  mode.
- **The fold has a shadow.** *Show book fold shadow* is off by default and can
  be turned on for double pages to draw the shadow in the gutter.
- **The scaling filter is chosen by name.** *Scaling method* offers Nearest,
  Bilinear, Lanczos (the default) and Bicubic.
- **Two entrances, one store.** The reader's Options > Image adjustment page
  keeps its controls and behaviour; the library's Options > Reader page offers
  the same four settings before a comic is opened. Both edit the reader's
  `YACReader.ini`.
- **No lost edits.** The library dialog writes only the values it changed and
  reads the stored values again whenever it is shown, so a change made by the
  reader while the library dialog was closed is not overwritten.

## What is not here

- Spread joining and Webtoon processing have their own documents
  (`spread-join/` and `webtoon-processing/`). The remaining general
  preferences — display time, history side, magnifying glass, scrolling, mouse
  mode, Escape behaviour and Go-to defaults — are in `reader-preferences/`.
- Brightness, contrast and Gamma need a page on screen and stay in the reader's
  Options. Page Flow settings, reader shortcuts and session state such as
  window geometry, the last page or the current zoom are never moved here.

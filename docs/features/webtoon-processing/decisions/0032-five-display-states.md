# 0032 — Five displays, each with its own fit and width

Date: 2026-11-20
Status: accepted; supersedes the "session only" part of
`0030-the-whole-page-is-the-browsing-strip.md` and the page-set rule of
`0026-the-whole-page-is-a-look-and-the-regions-are-a-walk.md`.

## Context

The reader has four webtoon displays and its own page view, and they shared a fit
and a zoom:

- browsing a webtoon's sliced pages used the reader's `FITMODE` and zoom;
- browsing its original pages pushed the reader's fit and zoom into the source
  view;
- the manual cut's sliced page froze the page at whatever size it had;
- the manual cut's whole page multiplied the reading zoom into its scale and
  forgot its own width when it closed.

A reader who keeps a page manga on fit page, a webtoon's sliced pages on fit
page, its original pages on fit width, and adjusts the cut's whole page to see a
join, had to re-tune each one every time a switch or a session moved them. The
adjustments fought each other.

## Decision

Five displays each store their own fit and width, and none writes another's:

| Display | Stores |
| --- | --- |
| Ordinary page reading (also a webtoon with slicing off) | `FITMODE` and the window's zoom |
| Browsing the sliced pages | `WEBTOON_READ_SLICE_FIT` / `_ZOOM` |
| Browsing the original pages | `WEBTOON_READ_WHOLE_FIT` / `_ZOOM` |
| The manual cut's sliced page | `WEBTOON_CUT_SLICE_FIT` / `_ZOOM` |
| The manual cut's whole page | `WEBTOON_CUT_WHOLE_ZOOM` |

- `Viewer::WebtoonDisplayState` names the five; `updateWebtoonDisplayState()`
  derives the current one from the flags (`webtoonLineCutActive`,
  `webtoonCutWholePage`, `webtoonViewSource`, `Render::isWebtoonActive`) and, on a
  change, stores the old display and loads the new one. The window's own zoom is
  saved as `readerZoom` when the first webtoon display opens and put back when the
  last one closes.
- `Viewer::currentDisplayFit()` is the fit of the display on screen;
  `updateContentSize()` and the toolbar read it. `applyWebtoonDisplayFit()` and
  `resetWebtoonDisplayZoom()` are the keys' entry points: they return false when
  the reader's own display owns the key, so the window falls back to its old path.
- The cut's whole page has a width, not a fit: W / V / A are consumed with no
  effect there, and its scale is the fit of one original page times
  `WEBTOON_CUT_WHOLE_ZOOM`. The reading zoom is no longer multiplied in.
- A fit change on the cut's sliced page lays the frozen picture out again
  (`reapplyCutSliceDisplay`) rather than stretching a preview that the frozen page
  would keep.
- The browsing original pages take their fit and zoom from their own values when
  they open, not from the reader's.

## Alternatives rejected

- Keeping the browsing sliced page on the reader's fit: the user's page-manga
  reading and their webtoon reading are different tasks, and one would keep
  resetting the other.
- One "webtoon fit" shared by all four displays: the cut's whole page needs a
  width that has nothing to do with a page fit, and the cut's sliced page is
  adjusted for drawing, not for reading.
- Session-only values for the cut: the reader adjusts the same join across many
  sessions.

## Consequences

- The four webtoon displays are settings, not drafts; a new window and a new book
  open on them.
- The reader's own fit and zoom are written only while no webtoon display is up.
- The toolbar's check marks describe the display on screen.
- Rules W33 and W62 and the fixtures `webtoonDisplayStatesKeepTheirOwnShape`,
  `webtoonDisplayStatesSurviveANewWindow` and
  `webtoonCutWholeWidthIgnoresTheReadingZoom` hold this.

# 0029 - The whole page is held through an edit, and G opens on the page field

- Date: 2026-11-20
- Status: the G window part stands; the held-view part is superseded by
  `0030-the-whole-page-is-the-browsing-strip.md`, which removes the view it was
  holding. Kept as the record of both reports.

## Context

Two things were reported from a real book.

The manual cut's whole page is the surface the cuts are adjusted on, yet editing
a line dropped the reader back on the sliced page, or scrolled the box to the
slice the edit had just moved. The view was built as a look that any update
could close:

- `Viewer::updateWebtoonSourceView` hid it whenever the render had no band to
  name for a moment, which is what a re-cut looks like from the outside, and
  whenever `isWebtoonActive()` answered false for one update.
- `Render::editWebtoonUserMarks` emits `pageChanged`, so the handler that keeps
  the box on the session's slice replaced the frozen bands with the new ones and
  called `updateWebtoonSourceView()` with follow on. When the edit moved the top
  of the slice — a line added above it, which is the usual case when adjusting
  the cut above the original page — the box scrolled to the new band and the
  reader saw the slice again instead of the page they were fixing.
- `WebtoonSourceMap::invalidateLayout(follow)` ended in
  `scrollToCurrentBand()` for the full view, so any follow, resize or re-layout
  could drag the box back to the slice.

`G` had a keyboard built for the step field: it opened there, `+` / `-` / Enter
jumped by the step, and the two page fields were a `Tab` away. That is the wrong
first field for a reader who wants a page, and `Jump back` / `Jump forward` read
as time rather than as pages.

## Decision

- **The whole page is a held state.** While the session is open, only the switch
  and the end of the session (save, discard, leaving the mode) clear it. A
  re-cut, an empty band list for one update, or the render not naming a page
  leaves the view as it is.
- **It never follows the band.** The full view is positioned by opening it, by
  the page keys, by the reader's own scroll and wheel, and by a jump; a cut edit
  keeps the scroll position, even when the middle becomes another slice. The
  strip still follows the slice, because the strip is what names it.
- **`G` opens on a page field.** The webtoon window remembers the unit the reader
  last navigated in (`WEBTOON_GOTO_UNIT`: 0 file page, 1 sliced page). A profile
  that never answered opens on the sliced page when its numbers exist, because
  that is the unit the mode reads, and on the file page otherwise. Opening the
  window writes nothing.
- **The page field is both a keyboard and a destination.** With no number typed,
  `+` / `=` and Enter jump forward by the step and `-` jumps back, in the unit of
  that field. A typed number makes the field a destination: Enter goes there, and
  `+` / `-` are the number box's own step. The page the window opened with is not
  a typed number, so the first digit starts the number the reader means.
- **The relative buttons say which way they go in pages.** `To smaller pages` /
  `To larger pages`, and they keep jumping in the unit of the middle view.
- **The step is shared and written back.** A change in the window writes
  `WEBTOON_JUMP_STEP`, as the panel's step row does.

## Consequences

- A cut can be adjusted on the whole page, line after line, without the reader
  having to find the page again after every edit.
- Adding a line above the slice still moves the slice — it must, the cut moved —
  but the box stays on the page being fixed while the panel and the strip name
  the new slice.
- `G` puts the cursor where the reader is going to type, and a relative jump no
  longer needs the field to be switched first.
- The unit is a view preference, not part of the cut data: it lives with the
  reader's settings and changes nothing in the library or the sidecar.

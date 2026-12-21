# 0075 - Five displays, one original-page strip

Date: 2026-12-17
Status: accepted; supersedes W62 and W120, and the "the cut's whole page has a
width rather than a fit" part of W33 and `0032-five-display-states.md`.

## Context

The five displays kept separate fit and zoom values, but the two displays that
show the original file pages were not peers. Browsing the original pages used
`WebtoonSourceMap`'s full-view mode: it laid out only the pages of the current
band, never followed a page turn, and its fit page default left a tall webtoon
page a narrow column. The manual cut's whole page used the reader's continuous
strip but had only a width: `W`, `V` and `A` were consumed with no effect.

The two states also shared one boolean flag through `webtoonViewSource`, and
`updateWebtoonDisplayState` tested the manual cut first. Opening the original
page inside a manual cut therefore left the display state at the cut's sliced
page, so the fit and zoom keys edited the hidden frozen page while the visible
original page did not respond. The manual cut also always opened on its sliced
page and restored the page set it had opened with on the way out, which made
"original page" and "manual cut" non-orthogonal even though the reader could
switch either control.

For a long archive, the visible pages of the original view also did not ask for
their bytes on demand: `ContinuousPageProvider` reads `Render::getRawPage`, which
ignored the pages loaded on demand, and only the sequential loader could fill
the strip up to the page under the pointer.

## Decision

- The five states stay isolated: no slicing (`Reader`), slicing on browsing the
  sliced pages (`ReadSliced`), slicing on browsing the original pages
  (`ReadWhole`), the manual cut on the sliced page (`CutSliced`) and the manual
  cut on the original pages (`CutWhole`). Each webtoon state stores its own fit
  and zoom. `CutWhole` gains `WEBTOON_CUT_WHOLE_FIT` (default fit page) beside
  `WEBTOON_CUT_WHOLE_ZOOM`; `ReadWhole` keeps `WEBTOON_READ_WHOLE_FIT` and
  `_ZOOM`; neither writes the reader's `FITMODE` and zoom.
- Both original-page states use one continuous strip of the file pages, the
  reader's own `ContinuousPageWidget` and `ContinuousViewModel`, with one
  `WebtoonCutOverlay` per visible file page under the strip. The overlays are
  read-only in `ReadWhole` and edit the layer in `CutWhole`. `CutWhole` computes
  its scale from its reference page's fit, its own zoom and the joined-slice
  clamp; `ReadWhole` lays each page out with the model's fit mode before its own
  zoom.
- `ContinuousViewModel` gains a fit mode (`Width`, `Height`, `Page`, `FullSize`)
  applied per page before the zoom. The default `Width` preserves ordinary
  continuous reading. A caller's `fixedScale` (the manual cut) still overrides
  the fit mode.
- The page-set axis and the manual-cut axis are orthogonal. Entering the manual
  cut keeps the page set: `ReadSliced -> CutSliced`, `ReadWhole -> CutWhole`.
  Switching `Original / Sliced` inside the cut changes the axis between
  `CutWhole` and `CutSliced`; leaving the cut returns to the current page set
  (`CutSliced -> ReadSliced`, `CutWhole -> ReadWhole`). `CutWhole` opens on the
  current cut; leaving it for the original-page browser keeps the strip where
  it is and makes the overlays read-only.
- `W`, `V`, `A`, `+`, `-`, Ctrl+0, Ctrl+wheel and the zoom slider act on the
  display on screen. In `ReadWhole` the fit keys set its own fit and reset its
  zoom; in `CutWhole` they set the cut's own fit and reset its zoom. The strip
  is shown upright; leaving it restores the reader's continuous mode and
  rotation, including a processing mode nested inside an ordinary continuous
  scroll.
- Navigation on the original pages is the strip's: Up/Down/PageUp/PageDown and
  the wheel scroll it; Left/Right and Home/End move by original file page
  without moving the slice. Leaving `ReadWhole` for the sliced page lands on
  the slice that shows the row in the middle of the view.
- The original-page strip asks `Render` for the pages in view (`prepareWebtoonPage`,
  which wraps `requestWebtoonPageBytes`) and feeds the stored natural sizes
  into the model before decoding. `Render::getRawPage` includes the on-demand
  cache, so jumping far into a long archive can load and show the page before
  the sequential loader reaches it.
- `Viewer` no longer creates or raises the full-view source map; the middle of
  both original-page states is the continuous strip. The source strip beside the
  page stays hidden while browsing the original pages and stays up for the
  manual cut's original page.

## Alternatives rejected

- Keeping two original-page surfaces: the full-view source map has no complete
  page window, no file-page turns and a second fit/zoom implementation that
  drifts from the reader's strip.
- Making `Original` inside the manual cut merely another look of the read-only
  browsing source view: the screenshot report showed the reader in that state
  expecting the normal fit and zoom keys; the orthogonality is what makes the
  combo useful.
- Making the manual cut always open on the sliced page: the common path
  `ReadSliced -> CutSliced` is already unchanged without it, and forcing a
  reader who was viewing original pages back to the sliced page breaks the page
  set axis.
- Giving `CutWhole` only a width: that is the pre-existing W62 behaviour the
  reader reported as "W/V do nothing".

## Consequences

`W133` holds the five isolated displays, the shared strip, fit/zoom keys and
orthogonal transitions; `W134` holds on-demand loading for the original strip.
`webtoon_source_map_test`'s full-view cases stay in the repository for the
history of the old mode but `Viewer` no longer uses it; the window tests now
assert the strip. Rules W62 and W120 are superseded by W133; `theOriginalPageFollowsItsOwnFitAndZoom`,
`theOriginalPageTurnsFilePages`, `theManualCutKeepsThePageSet`,
`webtoonDisplayStatesKeepTheirOwnShape`, `webtoonViewSourceDrawsOnTheSourcePage`,
`webtoonViewSourceToggleKeepsTheReadingRow` and `webtoonSourceViewOpensOnTheCut`
cover them.

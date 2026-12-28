# Joining manga spreads - design

The join has two halves: a pure detector over page images, and a viewer that
feeds it pages in the background, groups the pages it has measured and draws a
group as one picture. The stored pages are what the detector sees; the viewer
rotation is applied later by the renderer and never enters the measurement.

## The pieces

```
SpreadJoin::analyzeHorizontalSeam   one pair, one reading order
SpreadJoin::analyzeSeamCandidates   both orders, with their own geometry
SpreadJoin::DetectorParams          the thresholds and the sensitivity presets
SpreadJoin::buildUnits              pairs of adjacent pages into reading units
SpreadJoin::SpreadScanner           the background worker
SpreadJoin::ScanState               one scan of a book, as it is stored
SpreadJoin::SpreadStateStore        the automatic scan, in the library or the cache
SpreadJoin::SpreadOverrideStore     the reader's verdicts, in the library or the cache
SpreadJoin::composeSpread           the geometry both render pipelines share
SpreadScanPanel                     the cross-page block of the tool window
Render                              the scan, the grouping, the stored verdicts
OverlapSlider                       the slider with the 12 / 20 / 50 ticks, shared by both Options dialogs
```

## Where the settings live

The four automatic-joining settings stay in the reader's `YACReader.ini`, with
the keys and defaults `YACReader/configuration.h` already used:
`SPREAD_JOIN`, `SPREAD_JOIN_CONTINUOUS`, `SPREAD_JOIN_SENSITIVITY` and
`SPREAD_JOIN_MAX_OVERLAP`. `common/reader_settings.*` is the single place that
reads them for the library and normalizes them: a sensitivity outside 0-2,
including the retired Custom value 3, is Balanced, and the overlap limit is
clamped to 0-50.

The library Options Reader page loads that snapshot when it is shown and keeps
it as the baseline. On Save, `saveSpreadJoinSettings()` writes only the keys
that differ from the baseline, so a change the reader made while the dialog was
open is not overwritten; Cancel does not call it. The page uses the same
`OverlapSlider` and label wording as the reader, including the warning above
20%. It leaves out the cross-page panel's shortcut hint and the reference scan
timing table, because those depend on the reader's shortcuts and are not part
of a library setting.

## What a pair is

`PageShape` is the stored width and height and whether they are known. A page
is a portrait half only when it is known, has a width, and is taller than wide;
`couldBeSpreadHalf()` also rejects a page whose stored aspect is above
`maxSpreadHalfAspect` (a webtoon strip) and a landscape page. An invalid size
means the backend could not answer, so the page is decoded to find out.

`PairState` is `Unknown`, `NotSpread` or `Spread`, and the three are not
interchangeable: an unscanned pair must never be read as "these two pages are
not a spread", or the grouping would change for pages the scan has not reached.

`SpreadAnalysis` is the verdict for one order of the pair: `continuous`, the
trims of A's and B's inner edges, the shared `overlap`, which page holds the
left edge (`seamSide`), whether each inner edge carried artwork, and the
diagnostics the thresholds are tuned on. Both orders are measured into
`SeamCandidates`, because a manual join must get the geometry measured on the
edges the reader chose, not the trims of the other order.

## The two models

`analyzeHorizontalSeam()` tries two explanations of one picture:

1. **Paper between the halves.** The blank inner margin is found on both pages,
   the strip just inside it is compared, and the side with the higher score
   wins. The search is bounded by `maxTrimFraction` (10 percent of the page), so
   a page with a very wide margin is left alone rather than cut into.
2. **A shared strip.** The two files carry the same pixels near the seam: the
   right edge of one matches the left edge of the other after shifting one by
   the overlap. The band has to be at least `minOverlapBandFraction` wide, the
   mean difference has to stay under `maxOverlapMae`, and the band has to carry
   artwork (`minOverlapBandRange`), because paper against paper matches
   perfectly and is not an overlap. `maxOverlapFraction` is the reader's own
   setting and 0 turns the model off.

The overlap search runs at `analysisHeight` (1024), because a real shared strip
is only a few percent of the width and 512 would round it away. The older
paper-margin measurement keeps `legacyAnalysisHeight` (256), where its thresholds
were calibrated.

The gates that keep a look-alike out are: the two pages must have the same
height (and, for the overlap model, the same width within 2 percent); neither
inner edge may repeat itself inside its own page (`minRepeatDistance`,
`repeatSearchDistance`), or squared paper and screentone would match by
accident; the pages may not be the same picture overall
(`duplicateDifference`); an inner edge has to carry artwork on
`minContentRowsPercent` of its rows; and the seam has to pass the gradient
correlation, ratio, seam difference and score gates. `sensitivityFromInt()`
reads an unknown stored value as `Balanced`; `detectorParamsForSensitivity()`
maps the level to the gates and copies the reader's overlap setting untouched.
`Custom` currently returns the balanced thresholds.

Trims and overlap are reported in the pixels of the stored page: when the scan
passes a downscaled image with the stored sizes, the result is scaled back, or
the renderer would cut too little.

## The grouping

`buildUnits()` turns "which adjacent pages form a spread" into the units of the
view. A page steps aside on its own when the pair after it is a spread, which
is how a spread in the middle of a book keeps its two halves together. With no
spread the result is exactly the grouping the reader had before: the cover
alone when `coverAlone`, then pairs of portrait pages. A landscape page stands
alone and resets the pairing; an unknown shape never pairs; a forced pair (the
first page of a pair the reader joined by hand) is made whatever the shapes are
and whether the scan has reached it.

The renderer rebuilds the units from the prefix the scan has measured, never
from the whole book: a unit is final only when the scan is two pages past its
end, because deciding it needs one page of lookahead. The tail is redone on
every result, so the grouping grows with the scan and the pages already read do
not move under the reader.

## The scan

`SpreadScanner` measures pages one after another on a single worker, in the
order they are queued, so the grouping can be rebuilt from a prefix that only
grows. It parses the header first and rejects a page that cannot be a half
without decoding it; the others are decoded at 1024 rows, which JPEG can do
directly. It caches the previous page, so page k is decoded once for the job
that names it and once more only when it becomes the previous page of the next
job — the cache avoids the second decode. A generation counter drops every job
that has not started after `reset()`.

Every queued page is answered, including a page the decoder cannot read: it is
reported with an unknown shape and no pair. The scan is the prefix the grouping
waits for, so one silent page would stop every page after it and the reader
would keep "finding spreads" for the rest of the book.

`Render::startSpreadAnalysis()` is the only entry point: it waits for the
webtoon classification, resets the working tables, and either adopts a stored
scan or asks for one. `Render::requestSpreadScan()` then starts only when the
join is active (or continuous), a comic is loaded, the webtoon classification
is done and the book is not a webtoon, the scan has not been aborted, and the
join is not suspended by a manual double-page offset. It queues a bounded number
of jobs ahead of the result. A strip run that finds no possible half in the
first pages aborts the scan and stops reporting progress, so a book of
landscape pages costs a short run instead of a decode of every page.

The scan yields to the reader: `startSpreadAnalysis()` arms a short single-shot
delay (`scheduleSpreadScan(120)`) and `requestSpreadScan()` defers itself for a
moment whenever a `PageRender` is running, so the page on screen and its
prefetch finish before the scan takes the CPU and the archive. The delay only
changes when a page is queued; the prefix order, verdicts, resume point and
progress are the same. When a result arrives, `onPageScanned()` only redraws the
page on screen if that pair's joined state changed the view (in double page
mode, or when the page is the second half of a newly found pair); the
periodic and final unit rebuilds still run.

## The stored scan

`ScanState` is the whole answer of one measurement: the page count, the last
measured page, the aborted flag, the detector version, the sensitivity and the
overlap limit it was measured with, and the page shapes and pair verdicts. Only
the geometry the renderer draws with is written — the score and the diagnostics
stay in memory.

`SpreadStateStore` writes it to the database of the library, keyed by the
`comic_info` row (`spread_state`), or to a `.scan` file in the reader's cache
for a comic opened on its own. A file left behind is the write the database
could not take: it is read first and moved in on the next load. The row is taken
only when `ScanState::isValidFor()` agrees with the open comic and the current
settings; otherwise the book is measured again and the row replaced. The
columns of `spread_state` mirror those fields so a row can be inspected without
decoding its blob; the blob is what the reader trusts. A partial state is a
prefix: the grouping is rebuilt from it and the scan resumes at the page after
it. The scan writes its prefix in bursts, at its last page, when it aborts and
on close, so closing the reader mid-run does not lose the work. A burst write is
snapshotted on the GUI thread and encoded/committed on one ordered worker
(`Render::spreadStatePool`), so a page turn never waits for a prefix encode or a
file commit. A forced save (`saveSpreadScanState(true)` on close, a comic switch
or an abort) waits for every queued snapshot and only then writes the newest
prefix, so an older queued write can never overwrite the forced one.

The detector version is `kSpreadAnalysisVersion`; the blob layout is
`kSpreadScanFormatVersion`. A change to the thresholds or the verdict bumps the
first, a change to the fields bumps the second, and either makes an older row
unusable.

## The verdicts

`SpreadOverrideStore` keeps the reader's verdicts per comic in the database of
the library, keyed by the `comic_info` row (`spread_override`), or in a `.bin`
file in the reader's cache for a comic opened on its own. The row and the file
hold the same blob: a magic number, the format version and the page-numbered
verdicts — `continuous` says join or never join, and the trims and overlap are
the geometry to use. A save with an empty map removes both and reports whether
they are gone. A corrupt store returns false and clears the caller's map; a
missing one is not an error. The file is keyed by the old identity (absolute
path, size, modification time and, for a folder comic, the number of files), so
a verdict file written before the move is found and moved into the database. A
replaced archive with a different size or date is a different book for the file
fallback; in a library, a replaced file gets a new `comic_info` row instead. The
file fallback keeps the 64 most recent books and drops the rest.

A verdict wins over the scan: `Render::effectiveSpreadPairs()` replaces the pair
state with the verdict, and `effectiveAnalysis()` replaces the geometry. A
forced join extends the prefix to its page, so it works before the scan reaches
it; the pages between the scan and a forced pair are still unknown and stand
alone until the next result. Pressing the same direction again removes the
verdict and lets the scan decide.

## The picture

`composeSpread()` is shared by the page reader and by continuous scroll, so both
draw the same picture for the same two pages. The images are the pages as they
are displayed, already rotated: `rotation` only says which axis the seam uses —
0/180 puts the halves side by side, 90/270 stacks them. `trimA` and `trimB` are
each page's own inner edge, so which page is on the left decides which edge is
cut; `overlap` is dropped once. The two render paths call the same function,
which is why a joined spread cannot look different in the paged view and in
continuous scroll.

## Automatic and manual joins

The two switches gate the automatic layer only: the background scan and the
pairs it marks `continuous`. The manual layer is `spreadOverrides`, and a
manual join or not-spread verdict stays in force while either switch is off.
Without a scan the paged grouping is rebuilt from the stored page sizes the
loader has read and the reader's verdicts, so ordinary double-page pairing is
unchanged and a forced pair is placed anywhere, including landscape pages.
The background scan is requested only while the automatic switch of the
reading mode on screen is on: paged reading follows `SPREAD_JOIN`, continuous
scroll follows `SPREAD_JOIN_CONTINUOUS`, and changing mode can start or adopt
the stored scan, or stop the working scan and hide its progress. The cross-page
block shows both switches whatever mode is on screen, and each writes its own
setting (J27, J28). A manual join without a scan measures its own geometry in
`forcedAnalysisForPair()`. The continuous pipeline receives the scanned
analyses only while the continuous switch is on, and always receives the manual
verdicts. Turning the switch of the mode off resets the working scan data but
never `spreadOverrides`. A hard view constraint (comparison panes, page-mark
mode) suppresses both layers without changing either switch and also stops the
background scan: `spreadAutomaticScanRequested()` requires `spreadJoinAllowed`,
and `setSpreadJoinAllowed()` applies the switch-change path, so leaving the mode
starts or adopts the scan again (`J29`).

## Invariants

1. Detection reads the stored pixels in the stored orientation; the viewer
   rotation never changes the verdict or the geometry.
2. The side that holds the left half is measured from the pixels, not inferred
   from the manga setting or the file order.
3. Trims and overlap are stored page pixels, even when the scan decoded a
   smaller copy.
4. A trim never exceeds `maxTrimFraction`: a missed spread is acceptable, a
   page cut into the artwork is not.
5. A periodic edge, a duplicated page and paper against paper are not a spread.
6. `Unknown` is not `NotSpread`: the grouping only changes for pairs the scan
   has actually measured, or the reader has decided.
7. A manual verdict wins over the scan and is dropped by pressing the same
   direction again.
8. The scan answers every queued page, and the grouping grows from a prefix; a
   unit is final only when the scan is two pages past its end.
9. One picture: the paged view and continuous scroll compose a pair with the
   same `composeSpread()` geometry.
10. A stored scan is read only when its page count, detector version, sensitivity
    and overlap limit match; any other row is a miss, not an approximation.
11. A partial scan is a prefix: the pages after it are `Unknown`, and the scan
    resumes at the page after the last one measured.
12. The scan and the verdicts are storage, not state: clearing one never clears
    the other, and a rescan keeps every manual verdict.
13. The automatic switches gate only the automatic layer; a manual join is drawn
    and editable with them off, with no scan and no stored scan, in paged and
    continuous reading alike.
14. Comparison panes and the page-mark mode suppress every spread join at the
    view level without writing an automatic switch or a manual verdict, and
    stop the background scan until the mode is left.

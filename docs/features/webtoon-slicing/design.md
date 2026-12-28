# Webtoon slicing — design

The current design of the webtoon cutter. Rules live in `rules.md`; the reasons
a previous design was abandoned live in `decisions/`.

The goal is not "one more rule". It is to separate **evidence** from **policy**,
so that cutting through a drawing is not "hard to avoid" but
**structurally impossible**: no row that carries ink may become a page edge,
whatever rule asked for it.

## 1. The pipeline

```
measurement  ->  evidence  ->  policy  ->  geometry  ->  publication
(what is there)  (what is true)  (where to cut)  (what is shown)  (when it may be shown)
```

**Measurement** runs in `webtoon_scanner` and is stored per file page. It only
describes what was seen; it never decides whether a row may be cut.

| Output | Granularity | Used for |
| --- | --- | --- |
| `EmptyBand` (`top/bottom/rgb/drift/neutral/uniform/profile/aboveStructure/belowStructure`) | run of rows | measured blanks: the only fully trusted cut evidence; the signature of the bands touching each blank |
| `quiet` | 16 rows | edge energy: is there a stroke across the row |
| `dominant`, `dominantPair` | 16 rows | colour coverage of a band |
| `neutral`, `paper`, `fill` | 16 rows | is this the page's own tone, or flat colour inside a drawing |
| `tone`, `toneShare` | page, 16 rows | the colour most of the page is made of, and how much of each band is that colour |
| `structure` | 16 rows × bins | texture: does a drawing continue across a row |
| `TextRegion` (`top/bottom/frameTop/frameBottom/frameLeft/frameRight/fill/tailX/tailY/tailDirection`) | block | balloons and captions; the colour and the columns of the fill the letters sit on, and the side the fill comes to a point on |
| `textLines` | line | one box per line of type: the boxes the balloons are merged from |
| `ink` | **1 row** | stroke count per analysis row: the authoritative "is there ink here" |
| `inkBins` | **1 row** | which sixteenths of the row carry a strong step: whether the ink is at the sides or across the middle |
| `frameInk` | **1 row** | stroke count strictly inside a balloon's fill: padding between two blocks, or a line across it |
| `borderRows` | page | the rows a thin, full-width panel border crosses |
| `scale` | per page | stored rows per analysis row; `inkPad = ceil(scale)` |

Row ink is a **count of strong edges** across the row (`|Δgrey| >= ~30`), not a
share of the row. A one-pixel hairline on a 192-pixel-wide page is under 1 % and
invisible to any share threshold, while JPEG ringing reaches 2–6 %: a share
cannot separate them, a count can (see `decisions/0004`).

The page tone is the coarse colour with the most pixels of the page — glyphs and
balloon fills are a minority by construction — stored as `qRgb`; `toneShare` is
the share of each band within `kToneTolerance` of it. It is a measurement, not a
verdict: a white page that is half a night scene is still white, and a band of
that night scene is still the page's own tone. It exists so a rule can ask "is
this the page's paper" without a fixed idea of white; nothing reads it yet.

The lines and the fill are measured for the rules that need the count and the
colour. `balloons` merges the lines of one balloon into the region a cut must
not cross; `textLines` keeps them apart, one box per line, so a rule can ask how
many blocks of type a frame holds. `fill` is the colour of the fill the letters
sit on, sampled in a ring around them rather than inside the glyph box, so a cut
rule can tell a balloon's white from the page's paper. Nothing reads either yet.

Row ink is a count, and a count cannot say *where* the ink is: a row that crosses
a balloon's own outline carries four strong steps, exactly like a row that a
cable crosses. `inkBins` keeps the sixteenth of the width each strong step falls
in, and a frame keeps its columns beside its rows, so a rule can ask whether the
ink on a row is at the sides of the fill or through its white. `frameInk` goes
one step further and counts only the steps strictly inside a frame's columns: the
padding two blocks of one frame share is 0 there, a line drawn across the white
is not. Only the sixteenths that lie wholly inside the frame count, so a balloon
narrower than about four sixteenths of the page reads 0.

Both were built for B7 and B13, and both have now been tried and rejected. The
reason is geometry, not resolution: frames merge when their spans touch or
overlap, so a frame that holds several blocks is a union of overlapping balloon
frames, and every row of it lies inside some balloon's fill. A clean row between
two blocks therefore does not exist, and `frameInk == 0` cannot separate the
shared padding from the balloon's own white, because neither carries a stroke.
The retry and the overlays are recorded in `.ai_tmp/webtoon-data/gate/` and
summarised in `README.md` ("closed for now"). What B7/B13 need next is a row-level
measurement of the fill's column extent plus the relation between neighbouring
frames, not another threshold.

The tail is the side of a balloon's fill that comes to a point. The flood reaches
through the tail (its white is the balloon's), so the measurement reads the shape
of the filled pixels — the spans the flood covered on each row — and picks the
side that narrows to under a third of the body over a quarter of the box at most,
and by twice as much as any other side. A round end narrows equally at both ends
and reads `Unknown`, as does a caption bar and a balloon whose fill was not
measured. `tailX`/`tailY` are the tip in stored rows.

The field was checked on six sampled books before B1/B5 were attempted: 44–69 %
of the tails have their tip inside the balloon's own frame, and a false balloon
(the detector reading a face as type) can grow a plausible tail of its own. A
direction is therefore usable for ownership only when `hasTail()` holds, the tip
lies outside the frame on the named side, and it is no further than one page
width away; everything else must be read as `Unknown`. Nothing reads the field
yet; that condition is the entry point for B1/B5 when the round reopens.

`borderRows` are the stored rows where a strong step runs across nearly the whole
width in a run only a few rows tall: a panel outline, not a drawing. A page built
of horizontal bands answers the test at every band edge, so the field is a hint
rather than a verdict, and nothing reads it yet. A blank also keeps the signature
of the bands that touch it above and below (`aboveStructure`/`belowStructure`):
the blank's own signature is empty by construction, and "do the drawings on the
two sides continue each other" is a question about those two bands.

**Evidence** is the set of per-row questions the rules may ask. They overlap —
a measured blank can hold a balloon, a white band can hold undetected type, and
a balloon can sit on top of a drawing. Evidence is therefore additive, never a
mutually exclusive `rowKind` (see `decisions/0009`).

**Policy** produces candidates. **Geometry** turns one accepted candidate into
the rows that are shown. **Publication** is the gate in front of the screen:
geometry can produce a table for a region nobody has measured yet, and only a
page whose window is complete may be shown (I11). The layer exists because a cut
can be right about *where* and still wrong about *when* — the defect that
produced it was a blade at a file boundary that a later seam turned into a
drawing.

**Classification** decides for every book whether it is a page manga or a
webtoon strip. That decision only changes how the page is drawn when the book
actually becomes a sliced webtoon (`isWebtoonActive()`: detected, slicing on,
paged reader). `decideWebtoon()` and `adoptWebtoonState()` therefore invalidate
the decoded page buffer only in that case; a page manga (or a webtoon with
slicing off) keeps the page on screen and the prefetched pages, and the
classification is just an `update()`.

## 2. What counts as evidence

| Question | Answered by | Notes |
| --- | --- | --- |
| Is this row a measured blank? | `EmptyBand` with `drift <= maxDrift` | the only evidence that needs no further check |
| Is there ink on this row? | `ink`, with `inkPad` rows of clearance | asked **before** every other rule |
| Is there a stroke across the row? | `quiet` below the threshold | covers type the detector missed |
| Is this row type? | `TextRegion` | necessary, not sufficient: frames are guesses |
| Is this the page's own paper? | page tone vs `paper`/`fill`/`neutral` | never "is it close to white" |
| Does a drawing continue across this row? | `structure` continuity | `Same` **and `Unknown`** both mean "do not cut" |
| Is this a file seam? | run geometry | a hard boundary unless the drawings join |

`frameTop`/`frameBottom` are **not geometry**. They are a clustering hint: they
say which text blocks belong to the same balloon. A frame is routinely 64–77 %
taller than its balloon, and one frame can enclose three balloons
(`decisions/0001`). Page edges come from measured blanks, or from
`text ± textPadding`, never from a frame edge.

## 3. Invariants

Violating one of these is a bug. No rule is exempt, including "just this once,
the page is very long".

**I1 — a page edge is a blank, the paper, or a balloon's ring.** The single
exception is the padding edge of an unframed balloon (`frame` missing) when the
page has no other cuttable row; it is tagged `policy/unframed-balloon` in the
diagnostics.

**I1′ — one drawing is never cut.** A row is not a page edge when the structure
continuity is `Same`, and also not when it is `Unknown`. `Unknown` means "the
signature is too smooth on both sides to prove these are two drawings" — skin,
hair and sky live there. Only `Different`, or a measured blank, may be cut.

**I2 — a page edge is never `Text`.** No exceptions, and no "the row above the
letter".

**I2′ — a page edge has no-ink evidence.** An accepted edge is `quiet` across
the page width, or inside a measured blank, and clear of row ink by `inkPad`.
A text box only proves where known type is; it never proves the rest of the row
is clean. Display type is routinely missed, and a detected box can be tighter
than the glyph (`decisions/0003`, `0005`).

**I3 — balloon ownership.** A cut may not separate the text of `owner=i` from
its ring; a cut on the side a tail points to must clear the tail. Text and its
balloon are one object.

**I4 — geometry is complete.** Every row of a run is in exactly one slice's
visible rows, or is a droppable row. There is no "put the dropped rows back".

**I5 — the pages on both sides of a cut are worth a page turn.** The page above
a cut is at least `minPanelAspect × width` tall and carries that much drawing.
The piece below the cut is held to that only when it is tall enough to be a page
of its own; shorter than the smallest drawing it is not a page, and the blank
pass folds it into the picture beside it (see `decisions/0010`). If no candidate
leaves a page above, the page stays whole and the diagnostic says
`reject/min-panel`.

**I6 — page height limit.** `visibleHeight <= maxPageAspect × width`, times
`1 + dialogueOvershoot` only where I3 forces it. The overshoot is not a general
tolerance for "could not cut it".

**I7 — determinism.** The same measurement produces byte-identical cuts. The
only inputs from a previous run are the seams (`joins`): the automatic table is
a function of the measurement and the seams. The reader's own lines and dropped
ranges are a layer applied after that table (`webtoon_user_layer.h`,
`decisions/0015`), so they never take part in this determinism and never change
the table itself.

**I8 — one version per commit.** See README.

**I9 — the diagnostics answer "why".** Every accepted cut names its rule, its
tier and the candidates it beat; every rejected candidate names the invariant
that rejected it. A cut nobody can explain is a cut nobody can fix.

**I10 — compression only ever removes blanks.** Only rows inside a blank are
droppable. A ring, a balloon fill or the page paper inside a page is never
compressed; paper inside a page means the edge above it was wrong.

**I11 — a shown page is final.** A page is published only when its window is
measured: its own content, the content of the page below, both seams, and —
inside a run — the content of the page above. The first page of a run does not
wait for the page above it, because that page was cut with the run that owns it;
a page at the end of a run still waits for its lower seam, because a run that
ends only because nothing has been measured is not a boundary. A jump into
unmeasured territory asks for priority measurement and nothing else: it never
cuts and never anchors a run there. Once shown, a page is not cut again — not
when its neighbours arrive, and not when the run is rebuilt; the frozen row only
advances. The one exception is structural: a *measured* seam that turns from one
*known* answer into the other (`0`/`2` → `1`, or `1` → `0`/`2`) after the run was
published re-cuts that run once from its first row, behind
`WEBTOON_RECUT_ON_SEAM` (default on). A seam the reader set is not a measurement
change: it is a page boundary applied to the table (webtoon-processing W108,
`0052`), so a reader's join never re-cuts the page above it. A seam that was
merely unmeasured is not such a change — nothing above it has been published. The
predicate is `Webtoon::pageWindowReady`; the reader and the fixtures call the same
function, and the panel says "not cut yet" while it is false.
A display-only provisional table (H41, `decisions/0029`) is outside this final
table: it is rooted at the page on screen, never stored, never edited, and is
discarded when the formal table reaches the page; the formal hand-off keeps the
file page and the visible row and lets the cut settle once.

The reader's own edit is not a measurement. It lowers the frozen row on purpose
and re-cuts the run from there; when the edit is a top edge dragged up, the row it
asks for is above the top of the slice it trims, and the rebuild has to start at
that row rather than at the slice top, or the rows coming back stay dropped. The
frozen-row rule above is about measurement: nothing the scan produces moves a
shown page.

The table a reader can open is the table the numbering counts. A run's slice
count is derived from its table (`rebuildWebtoonNumbering`, `sliceCountOf`), not
kept beside it, and a re-cut replaces a run's table instead of emptying it first
(`webtoonRunRecutFromStart`): a run the budgeted loop has not reached yet is
still the table the reader was shown. An empty table is one whole file page, which
is what a run waiting for its first cut shows (H31), so an empty table under a
promised slice is a whole page in the place of a slice, not a blank (H40).

**I12 — a band is a piece of drawing.** A band whose rows are all measured blank
is not a page and is never appended to one. A re-cut that starts inside a
compressed blank can hand the slicer back the page's blank tail as a band, and a
join would stack it between two drawings as a white strip. The rows are still
dropped, like any other blank: `Render::webtoonBandIsBlank()` asks the measured
gaps of the page, and a band the reader asked to keep is left alone
(`rules.md` D13).

**I13 — an open cuts the run on screen, not the book.** The cut table is not
committed with the measurement: it is a function of the measurement and the seams
(I7), and adoption rebuilt all of it before the first paint. A table the book
came with is not rebuilt at all (I14). The page on screen is the only table
that paint reads, so its run is cut on the opening turn and the other runs are
cut after it, one time slice of an event-loop turn at a time, nearest run first
(`Webtoon::cutOrder`, `H35`, `decisions/0018`). A jump moves the focus to the
run it lands in. While a run is still waiting, the published total is the
approximate one; a run cut in a later slice is still the table a one-shot cut
would have produced, because each page is cut from the row above it with its
neighbours as the only context.

A merge is not a cut. When a seam turns two runs into one, the pages of the run
that is absorbed move onto the run that took it over — its table, its frozen row
and its rejected cuts travel with it, mapped by `webtoonRowOfPage` — so the
merge alone re-cuts nothing (`decisions/0011`). With `WEBTOON_RECUT_ON_SEAM`
off, a hand join therefore records the seam and leaves every shown page where it
was; the seam applies to the rows below the frozen row and to the next cut of
that run. A join *inside* a run still re-cuts the page it opens, because that
page is the one the reader marked.

**I14 — a stored table is adopted, not recomputed.** When the book came with a cut
table, the reader installs it instead of cutting the measurement again. The table
is valid on its own terms — `kSlicingVersion`, the cut settings, the page count
and the page sizes, and every band inside its own source page — and **not** on
`kAnalysisVersion`/`kContentVersion`, which say whether the measurement blob can
be decoded, not whether the table is the one the rule would make. The installed
pages are published at once (I11) with the frozen window at the end of each run,
so nothing the sweep later produces moves them, and the sweep does not start
until the reader asks for something the table cannot answer. A table that cannot
be proven equal is refused and the measurement path runs, so a wrong table is
never silently shown. See `decisions/0023`.

### The reader's own layer

A line the reader draws or a range it asks to drop is not a cutting rule. It
lives in `userMarks` (`webtoon_user_layer.h`), with its own version
(`kUserCutVersion`, now 3), and its rows are the stored pixels of a file page, like a
slice row. `Render::cutWebtoonRun` applies it to the page the slicer has just
produced: a line splits a band at the drawn row, a range removes its rows and
separates the pieces around it, and a page left with no row is not a page. The
automatic table and the offline gate never see it, so a book without marks
keeps the table it had, byte for byte (`decisions/0015`).

The forced-split field of an older build is migrated into this layer once, when
the state is adopted; the old field is written empty from then on. A change of
`kSlicingVersion` no longer discards the reader's cuts: only a change of this
layer's own version does, and then the rows are gone for a reason the reader
can be told.

## 4. Cut priority

One table, one order. A rule may not invent a candidate outside it.

| Tier | Row | Extra condition | Meaning |
| --- | --- | --- | --- |
| T0 | measured blank, `uniform` and `quiet` | both sides legal | ideal; colour-blind (black, white and coloured paper alike) |
| T1 | measured blank with edge energy | both sides legal | cuttable, not compressible |
| T2 | balloon ring, `quiet`, inside a blank | both sides legal | keeps the balloon's distance |
| T3 | page paper / flat tone, `quiet`, continuity `Different` | both sides legal | works on white and on black paper |
| T4 | balloon fill | only when the page is ≥ 3× the limit | the user's decision; balloons stay whole otherwise |
| T5 | padding edge of an unframed balloon | only when T0–T3 are empty and the page is over the limit | I1's single exception |
| — | nothing | — | the page stays whole, `reject/no-legal-row` |

Inside a tier: nearest to the target height, preferring the side that does not
pass the limit. A full-width single-line edge is **not** a page edge: it is
usually a panel border, and cutting there cuts the panel.

The table says whether a row *may* be a page edge. Which of two legal rows takes
the blade is the single ranking in §5, not a tier order.

## 5. Selection

What the code does today (`kSlicingVersion 32`, `decisions/0008`): every legal
candidate of the page is ranked once, whatever rule produced it.

1. legal — `accepts()` (I1–I3, I5, clear of ink, a page worth reading on both
   sides of the blade);
2. the widest free run the candidate sits in — a measured blank beats a narrow
   seam even when the seam is nearer;
3. how the page fits the limit — both sides inside it, the page above inside it,
   or neither;
4. a blank the measurement stands behind over one the audit pass only guessed;
5. nearest to the target height.

A candidate whose page above is more than one and a half limits is not a page:
it is used only when no other legal candidate exists. `price` (the row's layer)
no longer ranks; it is diagnostic. The three fallbacks
(`darkBandBetweenBalloons`, `darkFlatRows`, `inkToneRows`) feed the same ranking
and only run when no free run produced a candidate whose page ends within the
limit. Since W6 the rank is computed once (`rankOf`) and the three fallbacks are
one path (`considerFallbacks`), so a source cannot rank its rows differently;
the guards and the order they share are one function each
(`bandIsClearOfText`, `nearestFirst`).

The reason is recorded in `decisions/0008`: "the first legal row wins" is a
local decision, so the blade lands in a narrow seam next to the type while a much
wider blank sits below it, and every rule is satisfied while the page is still
wrong. The total order is also what keeps an unrelated rule change from
reshuffling pages that were fine.

Every "cut through the artwork" regression in this fork's history is a fallback
of exactly that kind: a rule that invents a candidate outside the evidence.

## 6. Parameters

Defaults are the reader's, not the slicer's; these are what the fixtures use. The
cut settings travel in the sidecar beside the table, and `dialogueOvershoot` is
one of them: a table cut with another allowance is refused by I27 instead of
adopted.

| Setting | Default | Effect |
| --- | --- | --- |
| `maxPageAspect` | 1.9 | a page may be 1.9 × its width tall |
| `minPanelAspect` | 0.45 | neither side of a cut may be thinner than this |
| `dialogueOvershoot` | 0.25 | I6's allowance, only for I3 |
| `gapMode` | Compress | Keep shows blanks at full height |
| `gapMargin` | 5 px | what is left of a compressed blank |
| `bandDrift` | 3 | how much a blank may drift and stay a blank |
| `textPadding` | `max(2 × 16, width / 10)` | clearance from type |
| `quietMax` | see the scanner | a row with more edge energy than this is not clear |
| `compressionFloor` | `max(200, 5 % × page height)` | a blank shorter than this is shown, not compressed |

## 7. Geometry

`visibleRanges` is the only output geometry. Page height, rendering and the
diagnostics all read it.

There is no `appendRaw`. If a row ends up in no page, the cut was wrong (I4);
putting the rows back only hides it. That was the mechanism behind a black blank
being compressed and then shown at full height again (`decisions/0002`).

## 8. Anti-patterns

1. Arguing "this row is blank" from a 16-row band statistic.
2. Using `frameTop`/`frameBottom` as a cut, or as a compression guard.
3. A rule appending a boundary without passing admission.
4. Using `!drawingContinues(row)` as evidence that a row may be cut
   (`Unknown` is not `Different`).
5. Deciding "is this row paper" from a whole-page `paperShare`.
6. Restoring compressed rows in the geometry layer.
7. Two rules in one commit.
8. Accepting a change on a screenshot alone, with no full-book number.
9. Relaxing "what counts as evidence" so that one page can be cut.
10. Treating a version bump as permission to break a rule.
11. Trusting a text box to prove "the rest of the row has no ink".
12. An exclusive `rowKind` that cannot express a blank containing a balloon.

## 9. Where the code still differs

The design above is normative; the implementation is not there yet. The
publication layer is the one slice that has landed (I11, with
`WEBTOON_RECUT_ON_SEAM` as its single exception); the three below remain, each
with its own decision record once it lands:

- **one placement path** — the aspect step is there: one ranking (`rankOf`), one
  fallback path (`considerFallbacks`), one guard and one order for the fallback
  bands (W6, `11a04bb3`, `0e80dec7`). The page rule still carries
  `pageEdge`/`placeCut` and its own `darkFlatRows`/`darkBandBetweenLines`/
  `isLegalCutRow`/`separatorRows`; merging those is the rest of it, and it is a
  behaviour-change-sized step of its own, not a rename;
- **one evidence struct** — the per-row fact mask, so no rule can rewrite the
  price of a row (a `raiseRow` bug once made a whole balloon layer inert);
- **measurement fields** — page tone as a colour, balloon tail direction,
  balloon fill colour, per-line text boxes, panel border, two-sided gap
  signatures. Adding them costs one `kAnalysisVersion` bump and a full
  re-measure, which is why they are batched.

A fourth gap is narrower and older, and was the report of 2026-11-29: the cut
table travels in the sidecar only. The database row and the per-user cache still
store the measurement and the marks, never the table, so a reader who keeps only
the database does not get I14. That is deliberate for now — the table is only
portable where the file is — and it is the next place a storage change would go
(`decisions/0023`).

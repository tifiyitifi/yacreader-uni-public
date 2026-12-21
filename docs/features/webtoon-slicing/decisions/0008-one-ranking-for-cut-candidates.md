# 0008 — One ranking for cut candidates

Status: implemented (`kSlicingVersion 32`, 2026-11-17)

## Context

Candidates are currently chosen by "the cheapest row wins": the first tier that
offers a legal row, nearest to the target height. That is a local decision, and
it explains a recurring complaint shape: the blade lands in a narrow seam next to
the type while a much wider blank sits 200 rows below, or it uses a two-band
gutter when a clean ten-band blank exists in the same window. Each case was
"legal" by the rule that produced it, so no rule was wrong and the page was still
wrong.

The same ordering is the reason a change that improves one page moves another:
"nearest to the target" is not a total order over the things the reader cares
about, so a rule tweak reshuffles pages that were fine.

## Decision

Rank the legal candidates of a page by, in order:

1. legal — passes I1–I3 and I5, and is clear of ink;
2. the widest ink-free run the candidate sits in;
3. both sides inside the limit and above `minPanelAspect`;
4. nearest to the target height.

The ordering is total and does not depend on which rule produced the candidate,
so a rule change cannot silently outrank the others.

## Consequences

- Expected: fewer cuts in narrow seams, fewer cuts near type, fewer pages that
  move when an unrelated rule changes.
- The tier table still decides *whether* a row is a candidate; the ranking only
  decides between candidates. A rule that invents a candidate outside the table
  is still a bug.
- This is the first change whose acceptance needs the offline gate on both test
  books, because "wider blank" and "nearer to the limit" genuinely disagree on
  some pages and only the total page count says whether the trade is good.
- Until it lands, `design.md` §5 describes the target, not the code.

## Implementation (2026-11-17, `kSlicingVersion 31 → 32`)

Where it lives: `YACReader/webtoon/webtoon_slicer.cpp`, the aspect step of
`sliceRun`. Every candidate the step can take is passed to one `consider()`
(one for a sane page, one for any page), and a single `better()` compares the
rank tuples. The three fallbacks (`darkBandBetweenBalloons`, `darkFlatRows`,
`inkToneRows`) call the same `consider()`, so a fallback row cannot outrank a
free run by using its own rule.

The order as implemented, with one correction the gate forced:

1. legal — `accepts()` stays the gate;
2. widest free run the candidate sits in (the visible width of the run);
3. fit group — 2 when both sides fit the limit, 1 when the page above fits, 0
   otherwise;
4. above fits;
5. measured evidence (a gap, a gutter or a paper run) over an audit-only run;
6. nearest row;
7. a candidate whose page above exceeds `1.5 × aspectLimit` is only used when
   nothing else is legal ("sane" vs "any").

`price` is no longer read by the ranking; it stays on `Placement` as a
diagnostic.

The corrections come from the first measurements, and each is deliberate:- **Width before fit** as the decision says. The first run of the sampled set
  showed why the fit group still has to exist: a blank 3800 rows past the target
  can be the widest run on a page, and taking it produced a 5353-row page. A
  candidate more than one and a half limits above the page start is therefore a
  last resort, not a page. That number is the reader's own overshoot allowance
  (`dialogueOvershoot` is 25%) rounded up to a place the width ranking still has
  room to matter.
- **Measured before audit**, because audit is the weaker evidence and the
  register already says so (H9). It ranks below the fit group: a measured blank
  far past the limit does not beat an audit band that ends the page inside it,
  or the sample set's `m10` (blank rows left inside pages still over the limit)
  doubles.
- **The nearest-row tiebreak stays last**, and the "page fills up to the limit
  first" rule is kept by key 4, so `aCutBeforeTheLimitBeatsOnePastIt` still
  holds.

**Why there is no per-fixture before/after for the width order.** A synthetic page
small enough to write down is ended by the page rule at its first blank before the
ranking ever sees two candidates; the two orders agree on every shape that fits in
a fixture. The evidence for the order is the sample-set gate below, which is why
H32's coverage names the corpus. `rankingDoesNotOutrankLegality` guards the gate
itself (a wide blank whose page above would be shorter than the smallest drawing
is not a candidate).

Measured on the six-book sample (2026-11-17, v31 → v32, first 200 pages each):

| Metric | v31 | v32 | |
| --- | --- | --- | --- |
| pages | 8524 | 8528 | +4 |
| m1a / m5 / m9 | 44 / 3 / 9 | 44 / 3 / 9 | = |
| m1b | 587 | 586 | −1 |
| m12 | 32 | 32 | = |
| m2b | 3431 | 3432 | +1 row (one page each way) |
| m3 | 1649 | 1646 | −3 |
| m10 | 558 | 475 | −83 |
| m10b | 5385 | 5235 | −150 |
| strip | 16 | 16 | = |

The trade the decision predicted (a page may get longer where the wide blank is
past the target) does happen, but `m3`, `m10` and `m10b` all fell, which is the
signal that it is the reader's trade and not a lost page.

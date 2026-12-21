# 0010 — The piece below a cut has to be a page, the piece above a blade has to

Status: accepted (2026-11-16)

## Context

The aspect step cuts an over-long page only where the page it addresses stays
readable. That check asked for a page on **both** sides of the blade: at least
`minPanelAspect × width` rows, and at least that many picture rows, above and
below. The rows it measured were the ones left *inside the page being cut*, and
that is not the same thing as the page below.

The page that made this a rule is 1938 rows against a reader limit of 1900. Its
only legal blank is a twelve-row band 223 rows before the end; the rows below
that band are a thirty-two-row drawn element and a 167-row band of the drawing
that follows. Cutting there leaves 1889 rows, which is inside the limit. The
step refused it twice — 223 rows is under `minPanelAspect × width`, and the
picture rows below are 32 — and the page stayed 1938 rows tall. The next blade
it found was 61 rows lower, at a step, which leaves the page 1938.

Measured on two books (over 4600 and 460 pages), with the same rule relaxed:
`m1a` 7→6 and 83→78, `m12` 11→10 and 132→127, `m1b` 223→223 and 949→926,
`m3` 982→978 and 2131→2118, `m5` 1→0 and 8→6, pages 1656→1652 and 4647→4649.
Every counter that means "a page edge with no evidence, or on ink" fell; the
page count barely moved.

## Decision

The check is about the page above the blade. That page has to be a page: tall
enough, and carrying picture rows.

The piece below the blade is judged by the question the passes after the aspect
step ask anyway: a piece shorter than the smallest drawing is not a page of its
own — the blank pass folds it into the picture beside it — so it must not veto
the cut. A piece that is tall enough to be a page is still refused when it
carries no picture: a page of nothing is not a page turn either.

The measure is `place.row` (where the next page starts), not `place.next` (where
its first visible row starts): a wide blank that stays on the page above makes
the two differ by the whole blank, and using `place.next` moved a page edge from
3000 to 1005 in the Keep-mode fixtures.

## Consequences

- The blade moves earlier on a page like this one: the page above loses the
  drawn element below the blank, and the element is shown whole at the top of
  the next page.
- It does not fix everything. One page in book-b becomes a 46-row page of blank
  (`strip` 18→19): the piece below that cut is blank and the blank pass could
  not absorb it. The narrower rule that would refuse it — "the piece below must
  carry a picture" — pushes `m1b` back above its baseline on the same book
  (949→964), which the register forbids, so the two are in tension and the
  larger improvement wins for now.
- `m10`, `m10b` and `m11` (places that could still be cut) rise slightly: pages
  end earlier, so more of them still have room. They are watch counters.
- No fixture yet: the shape needs a measured blank, a short drawn piece and a
  step inside one page, and the fixture that reproduces it has to be built on
  the structure profile (`kStructureBins` all high for the step). `golden:G14`
  and the two-book gate hold it until then.

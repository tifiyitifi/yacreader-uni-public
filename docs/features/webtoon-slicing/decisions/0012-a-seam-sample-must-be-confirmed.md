# 0012 — A seam sample must be confirmed

Status: implemented (2026-11-17, no version bump)

## Context

The kind of a book is decided from two kinds of evidence: the shape of the
pages, and the seams between a few consecutive pairs. The seam is the stronger
signal when the aspect is ambiguous — between `kShortAspect` and `kTallAspect`
only a continuous seam makes a book a webtoon — but it is also the one that
needs a sample: `seamState` can only answer for a pair whose two thumbs decoded,
and a page that cannot be read leaves that pair `Unknown`.

`decideWebtoon` asked for up to four pairs, waited for all of them, and then read
`measuredPairs >= 2 && seamContinuity >= 0.6`. A book with a corrupt page among
the four could therefore be called a webtoon from two seams while the other two
were never measured. The verdict is written once (`webtoonDetectionDone`) and the
sampler is reset, so nothing revisits it: the reader gets a cut table built on a
prefix of the evidence (H20).

The same loop also re-asked the first four pairs on every page measured while the
answer stayed ambiguous, because the sample was rebuilt from pair 0 each time.

## Decision

A seam sample decides only when it is confirmed: every pair the decision asked
for has an answer. One `Unknown` pair is enough to keep the verdict unknown. The
book then waits for its shapes to be complete, where the safe answer (a page
manga) stands; it is never decided from the pairs that did happen to answer.

The sample is taken once. An unconfirmed answer is a state, not a reason to ask
the same pairs again.

## Consequences

- A book whose shape is ambiguous and whose sample contains an unreadable page
  stays "unknown" until the whole book is measured, exactly like a book whose
  seams all break. The alternative — deciding "page manga" from a partial sample
  — is the freeze this decision removes.
- A book with a complete sample is decided exactly as before: four pairs, at
  least two continuous seams of four, or the aspect when it is conclusive.
- The change is in the classification, not in the cutting rule: a stored state
  keeps its verdict (the state format did not change and old decisions are not
  re-run), and `kSlicingVersion`, `kAnalysisVersion` and `kContentVersion` stay
  where they are. New books are decided by the confirmed rule.
- `F:aPartialSeamSampleDoesNotDecide` holds the pure detector half: the same two
  continuous seams are a webtoon when the sample is complete and the safe answer
  when they are not. The arrival-order half remains a `C` row: whether a page
  failed to decode is a real-book property.

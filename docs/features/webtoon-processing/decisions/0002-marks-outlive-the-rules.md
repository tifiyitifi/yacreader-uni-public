# 0002 - The reader's marks outlive a cutting-rule change

- Date: 2026-11-18
- Status: accepted

## Context

A hand-made cut used to be stored with `kSlicingVersion`: a change of the rule
that makes cut rows changed what a row meant, so the marks of another version
were dropped, silently. The rows of a reader's line name a drawing, and the
drawing did not move because a rule changed.

## Decision

The layer carries `kUserCutVersion`, separate from `kSlicingVersion`. A change
of the cutting rules keeps it; only a change of this layer's own meaning drops
it, and then the number of dropped marks is reportable. The retired
`forcedSplits` of an older build are migrated once when the state is adopted,
and the old field is written empty.

## Consequences

- The complete rationale and the storage shape are in
  [`../../webtoon-slicing/decisions/0015-user-marks-outlive-the-cutting-rule.md`](../../webtoon-slicing/decisions/0015-user-marks-outlive-the-cutting-rule.md).
- "Measure this comic again" keeps the marks; opening another book clears them.

# 0005 — Balloon white is cuttable only on a page 3× over the limit

Status: accepted (2026-11-15, product decision)

## Context

A balloon's white, the white around it and the page's own paper are the same
tone. On white-paper books the three are almost numerically identical, and the
earlier rule — "if the inside of a balloon is one tone, it may be cut" — cut
through balloons on exactly those books. Closing the flood fill does not work
when the fill and the background are the same colour, so ownership, not colour,
has to decide, and ownership is not measurable yet.

The opposite rule ("never cut a balloon interior") left continuous pages far
over the limit with no legal row at all, which is unreadable in the other
direction.

## Decision

A balloon interior (T4) may be cut **only** when the page is at least 3× the
aspect limit. Below that, the page is kept whole and the rejection is recorded.

This is a product decision, taken by the reader of these books, not an
inference from the measurements.

## Consequences

- On an extremely long continuous strip, a balloon is not a reason to hand back
  a five-screen page.
- On an ordinary overlong page, the balloon wins: the reader would rather scroll
  than read half a line of dialogue.
- The rule is a hard threshold, so it lives in `rules.md` (B1, G5) and in the
  tier table, not in a per-book heuristic. Changing it needs a new decision
  record, not a tuning commit.

# 0003 — Row ink is asked before any other evidence

Status: accepted (2026-11-16)

## Context

Each rule grew its own "may this row be an edge" test, at a different time:
rings, dialogue separators, gap rows, the audit pass, and the step between two
pictures. Every one of them was satisfied by a row that carried a stroke, and
each was fixed separately — three fallback paths needed the same ink check in
one afternoon.

The failures were not independent. A tall frame over a drawing, type inside a
balloon and an undetected display title all reached the blade the same way: the
rule asked its own question first, and the ink was never part of that question.

## Decision

`clearAcrossInk(row)` runs **before** the four rules that decide what kind of
evidence a row is, with `inkPad = ceil(scale)` analysis rows of clearance. A
row with ink is not an edge, whatever else it is.

The single exemption is a measured `EmptyBand`: a blank is its own no-ink
evidence, and the measurement already saw the pixels. An audit or soft gap is
not exempt — it is a guess about a gap, and a stroke inside it disproves it.

`isStep` is not exempt either, even though a step is a real picture boundary: the
stroke sits on the border, so the cut moves off it by `pad` rather than being
allowed on top of it.

## Consequences

- The order of the evidence layer becomes part of the contract, not an
  implementation detail. Reading a rule in isolation no longer means anything:
  you have to know that ink was asked first.
- A blank that is genuinely blank has nothing to lose.
- Any new "kind of evidence" is born with the ink check, because it cannot be
  reached without passing it.

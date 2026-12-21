# 0013 — A page the reader has turned is not re-cut

Status: decided (2026-11-17), no code change

## Context

A virtual page is cut while the book is being measured, and the rows of a run are
frozen as the reader turns (`aPublishedPageIsFrozen`, H22). Every
`pageMeasured` can rebuild the slice table, and a later measurement may find a
better blade above a row that has already been shown — for example after the
analysis version changes and the page is measured again, or when a rule change
makes an earlier cut look wrong (H23).

Moving a page under the reader's eyes is worse than an imperfect cut: the page
they were reading is no longer the page they saw, and the frozen row is what
makes the incremental table match the one-shot cut (H19). The current code
therefore cuts only below the frozen row.

## Decision

A page the reader has turned is frozen for as long as its run exists. A rebuild
cuts only below the frozen row, and no measurement or rule change re-cuts a
shown page silently.

Re-cutting shown pages is a separate round, not a side effect of a rebuild. If it
is ever done — for a whole-run rule change or an analysis migration (H21) — it
is explicit: the reader is told what happens, the pages do not move until the new
table is complete, and the replacement is one step rather than a page-by-page
drift.

The structural exception stays as it is: a merge that absorbs a run (H27) moves
that run's table and frozen row onto the run that took it over
(`decisions/0011`), because the run above then cuts only below them.

## Consequences

- An imperfect cut made while the book was still being measured stays until the
  reader reopens the book or a merge changes the run. That is the price of a
  stable page, and it is the reading the reports asked for.
- A full re-cut of a shown book cannot be added as an optimisation of
  `rebuildWebtoonSlices`: it needs its own decision, progress and replacement
  step, and it is out of scope for the automatic slicing round.
- The rule is already held by `aPublishedPageIsFrozen` and the run-freeze tests;
  the row remains `M` because the visible half is a page a person has already
  turned.

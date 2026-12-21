# 0014 — An analysis bump re-measures; it does not mix versions

Status: decided (2026-11-17), no code change

## Context

`kAnalysisVersion` names the meaning of the measurement: the bands, the ink rows
and the profiles are only evidence for the rule that read them. When the version
changes, `Cache::keyFor` produces another cache and `Render` drops the content
measured by the older one (`startWebtoonAnalysis`, the `analysisVersion` branch).
The shapes, the kind of the book, the seams and the reader's marks survive; the
measurement is read again, page by page, in the background. Until a page is
measured its table uses the uniform grid, and the panel shows the progress
(H21).

The alternative is to keep the old cuts visible while the new measurement
replaces them page by page, and re-cut once at the end. It is what the v21 → v22
pass did not do: both books were scanned again with no "keep using the old one"
phase.

## Decision

An analysis version mismatch is a new measurement, not a migration. The old
bands are not served under the new meaning, not even for the pages that have not
been re-measured yet.

The reason is the one `kAnalysisVersion` exists for: a band is evidence for a
rule, and when the rule that reads the measurement changes, the old band's
meaning changes with it. Serving it under the new version is hidden state — the
reader sees a page cut from evidence the current rule never produced. A visible
re-measure with a progress bar is honest; a mixed table is not.

A "keep using the old one" phase is not rejected forever, but it is a state
format change, not a scheduling tweak: every page needs its own measurement
version, the save path may not write the current version while any page is old,
and the final re-cut has to be one step rather than the page-by-page drift the
frozen-row rule allows. That is its own round.

## Consequences

- A book measured by another analysis version is slower to open after an update,
  and its pages are cut on the grid until the sweep reaches them. The progress
  bar and the panel are the contract; they already report pages and content
  separately.
- No table can mix two meanings of a band. A stale cache cannot make a page look
  measured under the new rule.
- The visible half is a real book after an update, so the row remains `M`. The
  pure half is already held by the `analysisVersion` checks in
  `startWebtoonAnalysis` and `adoptWebtoonState`; a future migration decision
  replaces this one with a record of its own.

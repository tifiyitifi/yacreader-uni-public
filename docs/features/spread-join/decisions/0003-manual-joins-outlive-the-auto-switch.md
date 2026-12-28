# 0003 — Manual joins outlive the automatic switch

Status: accepted (2026-12-26)

## Context

The automatic joining switch controlled one "active" state shared by the scan,
the grouping, the page composition and the cross-page block's correction
buttons. Turning it off therefore also turned the manual joins off: a manually
joined pair was split, the correction buttons were disabled, the active scan
was discarded and the panel said joining was off. The reader wants to correct a
pair by hand without asking the detector to guess the rest of the book.

## Decision

The automatic switch gates only the automatic layer:

- The scan runs and its pairs apply only while the matching automatic switch is
  on. Turning both switches off stops and resets the working scan.
- `spreadOverrides` — a manual join or not-spread verdict — always applies on a
  page manga, with either switch off and with no stored scan. The correction
  buttons stay enabled and show "automatic joining is off" when there is no
  manual verdict yet.
- Without a scan the paged grouping is rebuilt from the page sizes the loader
  has read and the reader's portrait pairing, with the manual verdicts laid
  over it. A forced pair keeps its measured geometry; the first click measures
  it on demand.
- Continuous scroll lays out manual verdicts whether or not its automatic
  switch is on, and includes scanned analyses only when the switch is on.
- The comparison panes and the page-mark mode suppress both layers through a
  separate view constraint, without writing either the automatic switches or
  the manual verdicts.

## Consequences

- A reader can open the cross-page block with K or the View menu and join a pair
  by hand on a book whose automatic joining is off; no background decode is
  started for it.
- Turning the automatic switch off drops its automatic pairs but never a pair
  joined by hand; turning it on scans again and the manual verdicts still win.
- The manual grouping does not depend on a stored or completed scan, so the
  page sizes the loader already reads are the only automatic input it needs.

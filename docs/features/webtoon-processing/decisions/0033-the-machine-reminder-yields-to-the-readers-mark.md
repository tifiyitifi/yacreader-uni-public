# 0033 — The machine's reminder yields to the reader's mark

Date: 2026-11-20
Status: accepted

## Context

The automatic cut compresses blank bands. The surfaces painted them differently:
the left strip drew a grey/blue band with a plus, and the manual cut's whole page
did not paint them at all, although its right-click menu already knew about them.
Once the reader dropped or restored a band, the machine's reminder stayed under
the reader's red minus or over a restored band, so the same row carried two
answers. Discarding a manual-cut session also had to leave the machine's data
untouched.

The strip was read-only while browsing: a click did nothing, and the only way to
reach a compressed row again after a page turn was to enter the manual cut.

## Decision

- The automatic table stays the machine's data. A reader keep or discard is the
  only thing that decides a band; it is never written into the automatic table.
- `Webtoon::remainingCompressedRanges()` returns the automatic ranges of a page
  that no user keep or discard overlaps. The left strip, the browsing source
  view, the sliced cut overlays and the whole-page cut overlays all paint and
  offer this filtered list; `showWholeWebtoonPage()` still reads the raw list
  because it turns every machine range into a `UserKeep` in one step.
- The machine's ranges are painted with the neutral grey (`disabledColor`), as
  a band plus a plus sign; the reader's dropped ranges keep the red minus. The
  cut's whole page now paints the machine's bands too, so the right click that
  already restored them has something to point at.
- Discarding the manual cut restores the layer of the session, which has no mark
  for the band: the machine's range is in the filtered list again. Only a saved
  keep or discard keeps it out of the way.
- Browsing the strip, a click jumps: the row names a slice, and a compressed or
  dropped row names the nearest slice of the same page. The strip stays up, so
  the reader can click again to come back; a page turn still skips the row.
- The browsing right click has one action: it opens the manual cut on the page
  and row and applies the visibility toggle, so the session starts on the choice
  and the reader can keep adjusting or save.

## Alternatives rejected

- Erasing or rewriting the machine's compressed ranges when the reader decides:
  the machine's data is what the cutter is tuned with, and a discarded session
  would lose it.
- Keeping both marks: a red minus on a grey plus says two opposite things about
  the same band.
- Opening the original page view for a compressed click: it hides the strip and
  loses the page context; the nearest slice keeps the reader on the book.
- A right-click menu with a separate "edit here" item: the reader asked for one
  gesture, and the session can be adjusted further after it opens.

## Consequences

- The grey reminder is a review aid: it disappears for a band as soon as the
  reader marks it, and returns if the session is discarded.
- Rule W65, W66 and W67 and the fixtures `compressedRangesYieldToUserMarks`,
  `aCompressedBandIsPaintedGrey`, `aClickOnTheBrowsingStripAsksForThatRow`,
  `aClickOnACompressedBandAsksForThatRow`, `webtoonStripNavigatesByClick`,
  `theBrowseMenuTogglesAndEdits` and
  `webtoonStripEditTogglesAndDiscardRestoresTheLayer` hold this.

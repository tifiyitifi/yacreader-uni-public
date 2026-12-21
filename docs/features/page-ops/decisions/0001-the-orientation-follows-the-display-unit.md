# 0001 - The orientation follows the display unit, and the store follows the book

## Status

Accepted.

## Context

The reader could turn a webtoon slice, and the mark was kept with the cut data
because a slice is a row of the drawing. A page manga had no way to turn a page
at all, and the menu action was disabled outside the processing mode. The next
feature — the OCR note on any turned page, and the capture from an upright page —
needs the orientation of an ordinary page, of a spread and of a whole webtoon
page.

Two questions had to be answered together: what the turn applies to, and where
it is kept.

## Decision

- **The turn applies to the displayed unit.** A page on its own is one file page;
  a spread is both of its file pages; a webtoon read as whole pages is the file
  page. A slice with a mark of its own still keeps that mark; a slice without one
  follows the file page it is cut from.
- **The store follows the book.** A library comic writes `page_transform` rows
  keyed by `comic_info_id` and the 1-based file page; a comic opened on its own
  writes a JSON file under the reader's settings; a file left behind moves into
  the database on the next load.
- **Upright is absence.** There is no row for an upright page, so a reset removes
  the mark instead of storing a zero that a later build has to interpret.

## Options rejected

- **Keep the map only in `Render`.** Cheap, but a turn vanished with the window,
  and the OCR note would have forgotten the page it belongs to.
- **Put the page map in the webtoon state.** That record is keyed by the
  measurement of a strip; a page manga has no such record, and a re-measure must
  not be able to drop a reader's page turn.
- **One JSON file per library comic too.** The database row survives a file
  replacement and goes with the comic; a file next to the settings would need a
  reconciliation step the library already has for cut plans, with no benefit.
- **A per-slice transform for every display.** The slice mark is already keyed by
  the drawing and survives a re-cut; copying it to the page map would make a
  re-cut show stale marks.

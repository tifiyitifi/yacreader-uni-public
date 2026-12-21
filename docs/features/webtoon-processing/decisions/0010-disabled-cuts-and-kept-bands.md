# 0010 - The user layer also says which machine cuts are off

- Date: 2026-11-18
- Status: accepted

## Context

The line editor could add lines and drop ranges, but it could not turn a
machine cut off. The reader can see that the machine cut a drawing into two
pages, and the only fix was a hand join, which is a different mark with a
different life. The same applies to a blank band the cut compressed: the reader
could not show it again without changing the background colours of the whole
book.

## Decision

The reader's layer grows two lists and moves to version 2:

- `DisabledCut` names a machine cut that is off this time. The key is the first
  row of the page below the cut; `applyUserLayer` merges the two machine pages
  when it finds that key. The automatic table is not rewritten.
- `UserKeep` names a blank range the automatic cut compressed between two bands
  of the same page. `applyUserLayer` fills that gap before it applies the
  reader's lines and dropped ranges.

Version 2 is read by this build; version 1 is still read with the two new lists
empty. The database column is the same opaque blob, so no schema version moves.

## Consequences

- A machine cut can be turned off, moved or turned on again without losing what
  the machine measured, which is the data the automatic cutter is tuned with.
- Showing a compressed band is stored per range, not by changing the colour
  list of the whole book.
- A layer written by this build is not read by an older one; the older build
  says the version is not known instead of dropping the marks silently.

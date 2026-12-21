# 0023 - A line does not re-cut the book

- Date: 2026-11-19
- Status: accepted

## Context

Every gesture of the manual cut went through `Render::editWebtoonUserMarks`,
which lowered the row the run's table was published to and cut the run again
from the edited slice to the end of the run. A long strip is often one run of a
thousand file pages, so adding a line cost a pass of the slicer over the rest of
the book, on the thread that draws the interface. The rows of the run were also
looked up by walking its pages, so the cost grew faster than the run: on a strip
of this length one click could freeze the window for long enough to be felt as
"the reader is stuck".

The work was not needed. The machine's cut never reads the reader's layer: a
line splits an automatic page, a dropped range removes rows from it, a kept band
fills the blank between two of its bands, and a disabled cut joins two automatic
pages. `applyUserLayer` and `joinDisabledWebtoonCuts` already turn the automatic
pages into the pages the reader reads; they only need the automatic pages, which
are still in the run.

## Decision

A reader's edit is applied to the automatic pages the run already has, and the
machine's cut is not run again.

- The automatic pages and their origins are kept beside the reader's table. One
  helper turns an automatic page into the reader's pieces, and the cut and the
  edit both call it, so the two cannot drift apart.
- `editWebtoonUserMarks` rebuilds the edited run from that table and republishes
  the numbering. The run's published row and the pages it has already shown are
  untouched.
- Undo and redo take the same shortcut when the snapshot changed no join, no seam
  and no rotation. A join, a seam, a rotation, a setting change or a new
  measurement does change the machine's cut, and those still cut again.

## Consequences

- Adding, moving or deleting one line costs a pass over the pages of the run, not
  a pass of the slicer over the book. The cost no longer depends on how long the
  book is, which is what makes the editor usable on a strip of a thousand pages.
- A test compares the table an edit produces with the table a full re-cut
  produces, so the shortcut is verified rather than assumed.
- `Render` exposes how many pages it has cut since the book was opened, so a test
  can say that an edit cut none instead of measuring time.

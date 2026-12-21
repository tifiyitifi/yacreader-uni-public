# 0004 - The compare choice skips the report

- Date: 2026-11-16
- Status: accepted

## Context

The save panel offers "keep both and compare". The save finished into a result
report whose default button was "Open copy", so pressing Enter opened the copy
and the comparison never appeared. The reader had asked for the comparison and
got a dialog about the file instead.

## Decision

When the after-save choice is the comparison, the window opens the pair window
at once, on the page the save started from, and only shows a notification with
the new file name. The report is for the other two choices: it names the copy,
its page count, its size and its folder, and offers to open it or show it in the
file manager.

The same rule applies to the comparison opened from the save panel: the panel
closes without writing and the window opens; no report is involved.

## Consequences

- The report no longer has a Compare button; the comparison is either the chosen
  outcome or a button in the panel.
- If the original was moved to the trash, there is nothing to compare with; the
  destructive choice and the comparison choice are mutually exclusive.
- `finishEditedCopy` is the one place that decides, so the keyboard and the mouse
  take the same path.

## Rejected alternatives

- A report with Compare as the default: it still stands between the reader and
  the thing they asked for, and a habitual Enter still opens the copy.
- Opening both the report and the comparison: two windows for one action.

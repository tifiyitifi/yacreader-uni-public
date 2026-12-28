# 0001 - Export from the marks and keep three settings sets

Date: 2026-12-26

The comparison first used marks only for deletion and one merge tile that required an analysed
run. The reader asked for kept pages too, a right-click entry on each pane, and an export that
could write one merged archive or two separate archives. The old merge tile described neither
the new page filter nor the two outputs.

## The decision

- A page has three states: unmarked, marked for deletion, marked to keep. Deletion and keeping
  never share a page; loading a damaged session file keeps the deletion and drops the conflict.
- The mark keys are three rows of three: `1`/`2`/`3` delete the left/right/both current pages,
  `4`/`5`/`6` keep them, and `7`/`8`/`9` keep the whole left/right/both books. Every key is a
  toggle. A pair key clears both marks only when both targets already have that mark; otherwise
  it sets both, converting the opposite mark. A whole-book key on a fully kept book clears its
  keeps; otherwise it fills in keeps and clears that book's deletions. One press is one undo
  step, including a whole-book press.
- The right-click menu of a pane marks the pane that was clicked, not the pane with the
  keyboard: its current page to keep or delete, and its whole book to keep. Whole-book deletion
  stays the existing delete-comic command and is not a mark.
- Marks are written to the session file even before the first analysis. A comparison that is
  never analysed still remembers what the reader marked; a page order that depends on pairs is
  only used while a current analysis exists.
- The export dialog chooses merged (one archive) or separate (two archives) and kept-only or
  every page not deleted. The number of output archives decides how many settings pages appear:
  two tabs for separate, one tab for merged. All three pages share the same two fields, output
  folder and file name, but hold three independent values saved in the reader settings.
- Exports write from the marks alone and no longer wait for an analysed run. A merged export
  uses the groups of a current analysis when there is one and otherwise writes the left book
  then the right book. Separate exports keep each book's own page order.
- Every archive is staged and read back before any file takes its final name. A failure removes
  the staged files and leaves existing files and originals alone; originals are deleted only
  after every archive of the export succeeds.

## Rejected

- One settings page shared by both separate archives. The left and right outputs often belong
  in different folders and need different names; a shared folder would overwrite one with the
  other's next free name.
- Keeping the merge tile gated on an analysed run. Marks are useful before any detection, and
  the content of an export is decided by the marks, not by the pairs.
- Storing one merged file path only. Two separate archives have two paths, often in two folders;
  the panel and the export-location choice have to know both.

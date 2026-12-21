# 0002 - Deleting can end the comparison

Date: 2026-12-05

A comparison is a pair, and a deletion is the one command made on a pane that
does not leave the other pane alone. The rule so far (`B14`) removes the comic
from both lists and moves the pane that showed it to the next comic of its list,
in place; the comparison stays open. That is the right answer when the reader is
tidying a list and wants to keep comparing, and the wrong one when the reader
deleted the duplicate and is done with it: the window is left with an empty pane
(the end of a list) or with a pair the reader no longer asked for.

## The decision

- The side panel carries a switch, *Leave after a delete*, stored as
  `compareLeaveOnDelete`. It is off on a fresh profile, so `B14` stays the
  default and the switch is the reader's choice.
- On, a comic deleted from either pane ends the comparison through the same
  `leaveComparison(true)` the exit key uses. The window keeps the comic of the
  other pane, and that pane becomes the controlled one before the panes close,
  because leaving keeps the comic of the pane that has the keyboard.
- When the other pane has no comic left (both panes showed the deleted file and
  the list ended), the pane the deletion came from is kept instead. Two empty
  panes close the reader, exactly as leaving an empty comparison does.
- The switch only covers a deletion the reader asked for. The originals a merge
  removes are removed by `deleteMergedOriginals()`, which runs two cleanup
  deletions inside `duplDeleteWithoutConfirmation`; the switch is ignored there,
  or the first cleanup deletion would close the comparison and the second would
  never run.

## Why the side panel

The comparison's own keys are the four tiles at the top of the side panel, and
the panel already owns the duplicate-page settings. A switch under the tiles is
one click away while reading, which is how `B17` is meant to be used; a settings
dialog would hide a choice about what the delete key does.

## What it is measured against

The two cases the fixtures hold are the two directions: deleting the right comic
leaves the left one on screen, deleting the left one loads the right one into
the main pane. The switch is asserted as the window's stored preference: the
panel mirrors it, never keeps a copy, and a later comparison opens with the last
choice.

## Rejected

- Always leaving on a deletion. Tidying a duplicate list is a run of deletions,
  and closing the comparison after each one would make it impossible.
- Leaving only when the deleted pane becomes empty. That reads the list, not the
  reader's intent: the second comic of the pair is what the reader wants next,
  whether or not the list had another entry.
- Asking a question after every deletion. The switch is the question, asked
  once, and the key should stay a single decision.

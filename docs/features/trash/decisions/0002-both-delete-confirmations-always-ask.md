# 0002 - Both delete confirmations always ask

Date: 2026-12-02
Status: accepted

## Context

The two deletion confirmations, the normal one in `confirmComicDeletion()` and
the permanent one in `confirmPermanentComicDeletion()`, shared a "Do not show
this again" checkbox. Ticking it stored `WARN_DELETE_EXPLANATION` or
`WARN_PERMANENT_DELETE`, and the matching function returned true without a
dialog from then on; the delete options offered the same two switches.

That made the explanation disappear for good after one tick, and the two
settings were a second way to reach the same silence. The reader who reported
this asked for the opposite: the confirmation should always be shown, but it
must not cost a trip to the mouse. Delete is the key that opens it, so pressing
Delete again should answer it; the arrow keys must still be able to move the
focus to the other answer.

## Decision

Neither confirmation can be turned off. The checkbox, both preferences and the
two delete options are removed; a value left in an old settings file is no
longer read.

Both dialogs answer Delete with Yes, and a held key does not count: an
auto-repeated press is ignored so that keeping Delete down does not confirm the
question the first press opened. Everything else stays Qt's own behaviour: the
confirmation opens with its default button focused, arrow keys move the focus
between the buttons, and the focused button becomes the dialog's default, so
Enter presses the answer the focus is on. The normal confirmation opens on Yes;
the permanent one, which erases a file for good, opens on No.

## Consequences

- Every deletion asks once. A reader who had unticked the box starts seeing the
  question again.
- Delete deletes, Enter presses the focused answer, and the arrow keys reach
  either answer without the mouse.
- The options page only chooses the policy: the Trash, or the system recycle
  bin.

## Alternatives rejected

- Keep the checkbox in the dialog and only remove the options switch: the box in
  the dialog is the one that was ticked by accident, and it is where the silence
  starts.
- Let Delete cancel instead of confirm: the key that opened the question would
  then always undo the deletion, and a second press could no longer finish what
  the first started.
- Answer a held Delete as well: the auto-repeat of the key that opened the
  dialog would confirm it within a few dozen milliseconds.
- Give the permanent confirmation the same default as the normal one: the
  irreversible deletion keeps its focus on No, and Delete is the deliberate way
  to answer Yes.

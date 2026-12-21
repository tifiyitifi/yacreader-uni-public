# 0040 - The manual cut asks before an implicit exit

Date: 2026-11-21
Status: accepted

## Context

The manual cut is a mode, but Escape was still the reader's quit key: with the
default `EscapeQuits`, pressing it during an edit closed the reader. The menu's
`Manual cut` switch and closing the window were implicit exits too: the first
saved silently, the second did not write the draft at all. The explicit
`Discard changes and exit` had always promised not to ask first, and that stays.

The reader asked for Escape to leave the cut, and for an implicit exit with
unsaved work to ask, with a "Do not ask again" that can be undone in the
settings.

## Decision

- Escape in the manual cut is handled before the Escape option: it calls
  `Viewer::requestLeaveWebtoonLineCut` and never closes the reader. The option
  applies again once the cut is gone; the reader chose to keep its meaning
  outside the cut.
- `requestLeaveWebtoonLineCut` is the one implicit exit:
  - a clean session leaves at once (the save is a no-op and records no step);
  - a dirty session asks Save / Discard / Cancel, default Save;
  - the prompt's checkbox stores the chosen answer and turns the question off.
- `WEBTOON_CUT_ASK_UNSAVED` (true by default) is the question switch;
  `WEBTOON_CUT_UNSAVED_ANSWER` is the remembered answer, `Save` by default. A
  Cancel never stores anything: the reader still wants to be asked.
- The three implicit exits use it: Escape, the `Manual cut` switch (menu and
  panel) and closing the reader window. A Cancel puts the switch back to checked
  and ignores the close event.
- The options dialog has `Ask before leaving the manual cut with unsaved
  changes`; checking it brings the question back. When it is off, a line under
  it says whether unsaved work will be saved or discarded.
- The explicit `Save and exit` and `Discard changes and exit` buttons do not ask:
  their labels are the choice.

## Alternatives rejected

- Make Escape never quit the reader everywhere: the reader chose the narrower
  rule; the option keeps the older meaning outside the cut.
- Always save on an implicit exit: a reader who is experimenting wants to drop
  the draft too, and the prompt offers it.
- Always discard on Escape: the reported loss would remain.
- A non-modal banner instead of a dialog: the exit has to wait for the answer.

## Consequences

- Closing the reader with a dirty cut now asks instead of losing the draft; a
  Cancel keeps the window open.
- The menu switch can be cancelled; it must not claim the cut is off, so its
  handler restores the check when the request returns false.
- The panel's Escape filter only consumes the key in a spin box; on a button it
  is handed to the window, so the second Escape leaves the cut instead of being
  swallowed.

# 0006 - Cut mode is a single-page mode

- Date: 2026-11-17
- Status: accepted

## Context

Cut mode marks the page on screen. With double page mode on, or with the two
halves of a spread joined into one picture, "the page" could be either of two
source pages. The mode used to accept that and refuse the mark, then ask the
reader to read single pages first. That turned a property of the mode into a
surprise in the middle of a cut: the key did nothing and the reason was a line
in a notification.

## Decision

- Entering cut mode takes the paged view down to one page: double page is
  switched off, and the render stops joining spreads. Neither switch is stored;
  the reader's preference is untouched.
- The double-page and joined-spread actions are disabled while the mode is on,
  and their shortcut path returns without doing anything.
- Leaving the mode puts back what was there when it started. Entering from
  single page leaves single page, entering from double page restores double
  page.
- Continuous scroll is not touched: it already shows one page, and the mark
  target comes from the strip.
- `currentViewShowsTwoPages()` stays as a guard. The mode now makes it false on
  its own, but a view that somehow shows two pages still refuses the mark
  instead of guessing which half was meant.

## Consequences

- The viewer keeps two booleans for the restored view (`doublePage`, the
  render's joined-spread switch) and emits `doublePageChanged` so the menu and
  toolbar follow the view rather than the stored preference.
- The reader's setting is written only by the reader's own action. A cut leaves
  no mark on the configuration, so the next book and the next launch look the
  way they did before.
- `pageEditMarksThePageAndRefusesOtherModes` covers entering from double page,
  the disabled actions, the refused shortcut, and the restore on exit.

## Rejected alternatives

- Permanently switching the preference off: a temporary edit mode must not
  rewrite what the reader chose for reading.
- Leaving double page on and keeping the refusal: the mode exists to mark pages,
  and refusing its own key is not a design, it is a corner.
- Forcing single page only in the preview: the preview does not mark; cut mode
  does.

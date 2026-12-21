# 0063 - The cut holds the wheel and the arrows

Date: 2026-12-02
Status: accepted; it adds W118.

## Context

A long webtoon is read and corrected on a page that is often taller than the
window. Scrolling it is part of the edit: the reader moves up and down to reach
the next line, then draws. Two gestures used to take the page away at the edge:

- the wheel, whose `turnPageOnScroll` path calls `Viewer::turnPageOrSlice()` and
  therefore `stepWebtoonSlice()` once the frozen page cannot scroll further;
- Up/Down when the reader has bound the page-turn actions to them. The default
  shortcuts leave Up/Down to `moveView()`, but the shortcut manager lets a
  reader choose the arrows for "previous/next page", and then the same key both
  scrolls and turns.

The page-turn actions themselves are not the problem: Left/Right are the
deliberate way through the cut pages, and the panel, `Go to…`, the page flow and
a click on the strip are the explicit moves. Only the two gestures a reader
makes while positioning the page had to stop changing it.

## Decision

- Two settings, `WEBTOON_CUT_WHEEL_SCROLLS_ONLY` and
  `WEBTOON_CUT_ARROWS_SCROLL_ONLY`, are on by default while the manual cut is
  open. They are global preferences, like the other cut settings, and apply to
  the next session without a migration: an absent key reads as on.
- The wheel guard is in both scroll paths (`wheelEventMouse()` and
  `wheelEventTrackpad()`): while the cut is open and the setting is on,
  `turnPageOnScroll` is false for this pane. The wheel still reaches the
  scrollbar; only the page turn at its edge is skipped.
- The arrow guard is a `ShortcutOverride` answer for bare Up/Down, not a change
  to the page-turn actions. Accepting the override stops whatever shortcut the
  reader has put on the key, and the key press continues to the scroll area.
  Modifier chords are left alone, and the panel forwards the override only from
  a focused button: a field keeps its own Up/Down.
- Left/Right are never touched. Cancelling either setting returns that gesture
  to its old behaviour immediately.

## Alternatives rejected

- **Turn the global "Do not turn page using scroll" option on while cutting.**
  That option governs ordinary reading too; borrowing it would make the reader's
  cut session write a setting they did not choose.
- **Disable the page-turn actions from the first to the last cut page.** That
  would also remove Left/Right, the deliberate way through the pages, and the
  guard would depend on whichever key the actions happen to carry.
- **Turn Up/Down into page turns by default.** They are scroll keys in the
  reader; the reader who rebinds them expects a page turn outside the cut and
  gets a scroll inside it, which is exactly what the switch promises.
- **A second pair of keys for scrolling.** The page already scrolls with the
  wheel, Up/Down, PageUp/PageDown and the scrollbar; a new chord would have to be
  learned for a gesture that already exists.

## Consequences

- W118 carries the behaviour. `theWheelScrollsTheSlicedCutWithoutTurningIt`,
  `theArrowKeyScrollsTheCutEvenWhenItIsThePageTurnKey` and
  `theCutNavigationSwitchesStartTickedAndAreKept` hold it.
- The two settings are behind the window gear, next to the other cut options, so
  the flat surface keeps its groups of two columns.
- An existing reader gets the safer behaviour on upgrade: the wheel and Up/Down
  no longer leave the page they are editing until they ask for it.

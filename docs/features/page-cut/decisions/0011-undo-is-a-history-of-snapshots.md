# 0011 - Undo is a history of snapshots

- Date: 2026-11-17
- Status: accepted

## Context

Every cut-plan edit went straight to `Segments` and `Marks` and was saved at
once. A wrong split, a removed range or a "Clear all cut marks" could only be
rebuilt by hand: the marks are exact pages, and a long plan is easy to lose in
one click. LosslessCut keeps the whole cut-segment list in
`useStateWithHistory(cutSegments, 100)` and its undo/redo are `history.back()` /
`history.forward()`; the reader's comparison panel already keeps a command
history of its marks, but the page plan needed the same safety.

The plan is tiny: a handful of in/out ranges and a set of marked pages. It has
no identity of its own, so a set of inverse operations would have to know every
edit exactly, and one missed case would restore a plan that never existed.

## Decision

- The history stores snapshots of the whole plan: the ranges to keep and the
  pages marked for removal, after each successful edit. Nothing stores "what was
  undone"; restoring a state means replacing both models with the snapshot.
- The states belong to the open book and are not persisted. Opening a book
  starts at the plan it was loaded with (state 0), because a history from
  another book would name pages this book does not have, and a stored history
  would be a second plan that can drift from the saved one.
- An edit that leaves the plan identical is not a state. The kind, the page and
  the range of the edit are stored beside the state, so the history list can
  name the step without the model holding text.
- The limit is 100 states, the opened plan included, as LosslessCut keeps 100.
  The oldest state is dropped when a new one would exceed it.
- Editing after walking back truncates the states that were ahead. The reader
  expects a changed plan to have no future that contradicts it.
- Undo and redo are only available in cut mode, and only where a state exists.
  They are reached three ways - `Ctrl+Z` / `Ctrl+Shift+Z`, the two tiles above
  the segment list, and the rail's gear menu - and all three call the viewer, so
  they cannot disagree.
- The History list at the bottom of the segment panel is a view of this model:
  it starts folded, the current state is selected, and a click on any row jumps
  there, forward or back. The window builds the row text, because that is the
  layer that translates.
- Applying a state saves the plan again. The state that is current must be the
  state the book reopens to; otherwise a crash after an undo would restore the
  plan the reader had just undone.
- The preview rule, the save and the mark badge's position and size are outside
  the history: they are not marks of the plan, and undoing a save would claim a
  file no longer exists.

## Consequences

- `PlanHistory` is part of `yacreader_page_edit`, pure code that
  `page_edit_test` exercises without a window.
- `Viewer` gains the snapshot helpers and the three functions; the seven edits
  that already existed record a state each, at the point where they have
  succeeded.
- `CUT_UNDO_ACTION_Y` and `CUT_REDO_ACTION_Y` are new shortcut ids, and the
  Reading group of the shortcut editor now also lists the cut keys that were
  missing from it (the in/out keys and their Ctrl+arrow variants).
- `CutSegmentPanel` gains two tiles and the History section; `CutFlowPanel`
  gains the two gear entries. Both receive only "can undo / can redo" and the
  list's labels, never the plan.
- The plan store keeps its role: it stores the plan, not the way to it. Reopening
  a book shows the last state, not the history that produced it.
- `rules.md` L13 and L14 and the design's History section state the rule; this
  record explains why it is a snapshot stack.

## Rejected alternatives

- **Inverse commands** (`undo split` rejoins two ranges, `undo clear` restores
  every mark): every edit needs its own exact inverse, and a missed edge case
  restores a plan that never existed. A snapshot has no such edge case.
- **Store the history in the plan store**: the history would travel between
  sessions and between books, and its page numbers would outlive the file they
  describe. The saved plan is what the reader decided; the steps are how they
  got there.
- **A command-based history like the comparison panel's**: it works there
  because its marks are a small, closed set of toggles with a natural inverse.
  The plan's clears and splits are not symmetric.
- **No limit, or a small one**: 100 is the reference implementation's choice and
  enough for a real plan; an unbounded history keeps every state of a long
  session in memory for no benefit.
- **Keeping the states that were ahead after an edit**: the panel would offer to
  redo a plan that the current plan no longer leads to.

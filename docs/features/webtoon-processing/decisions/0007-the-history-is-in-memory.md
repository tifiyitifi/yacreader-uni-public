# 0007 - The history is an in-memory snapshot per gesture

- Date: 2026-11-18
- Status: accepted

## Context

The mode edits five things at once: the reader's marks, the hand joins, the seam
overrides and the rotations. A command-based undo would need one inverse per
gesture, and a gesture may touch more than one of the five. The state is small
for one book, and a reader expects undo to end with the book, not with the
program.

## Decision

`WebtoonEditHistory` stores a `UserLayerSnapshot` per gesture: marks, joins,
seam overrides, rotations. The first step is the state the book was opened with.
An edit after an undo truncates the tail; an identical state is not recorded;
the oldest step falls off at 100. It is per book, in memory, and never written.
Undo and redo hand a snapshot to `Render::restoreWebtoonLayer`, which cuts the
book again deterministically.

## Consequences

- No schema, no file and no migration for the history.
- A new book, a re-measure and a reopen start a fresh history; the first step is
  the state of that moment.
- The whole run table is rebuilt on a history step, not only the edited run, so
  the result does not depend on which pages were frozen.

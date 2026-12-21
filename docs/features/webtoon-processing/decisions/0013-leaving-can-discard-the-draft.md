# 0013 - Leaving the manual cut can discard the draft

- Date: 2026-11-18
- Status: accepted

## Context

The editing page had one way out: save and leave. A reader who tried a few lines
and did not want them had no choice but to leave the mode, reopen the book and
undo every step, or close the book without saving, which also lost edits that
were already there before the session. The reader asked for "discard the changes
and leave", without a question.

## Decision

Entering the manual cut takes a session snapshot: the whole `UserLayerSnapshot`
(marks, manual joins, seam overrides, rotations) and the dirty flag of that
moment. `Viewer::cancelWebtoonLineCut` restores that snapshot through
`Render::restoreWebtoonLayer`, which now takes the dirty state to restore, resets
the in-memory history to the restored state, re-cuts the book, anchors the view
on the row the session opened on, and writes nothing to disk. The editing page
carries `Discard changes and exit` beside `Save and exit`; it does not ask for
confirmation. The strip's edits go through the same layer, so they are discarded
too.

## Consequences

- A clean book stays clean after a discarded session; a session that started on a
  draft stays a draft.
- `Ctrl+Z` cannot resurrect a discarded step, because the history is reset to the
  restored state.
- A save made inside the session is still on disk; discard only takes back what
  the session changed in memory. The two buttons sit together, so this is
  visible.
- Undo, redo and history jumps keep using the default `markDirty = true`; only
  the cancel path passes the session's starting state.

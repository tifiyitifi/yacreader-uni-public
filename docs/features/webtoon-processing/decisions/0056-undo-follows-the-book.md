# 0056 - Undo follows the book, not the mode

Date: 2026-11-26
Status: accepted.

## Context

A sliced webtoon can be read with the processing mode on or off. The reader's
layer (a drawn line, a dropped region, a join) is the same layer in both views,
and the pane records one browsing history for it.

`MainWindowViewer::updateWebtoonUndoActions()` gated both keys on
`isWebtoonProcessing()`. With "Open webtoons in processing mode" turned off,
a join made while browsing therefore left `Undo the cut` greyed: the panel and
the history could walk the step, but the keys and the page menu could not.

## Decision

- `Undo the cut` and `Redo the cut` are enabled whenever a sliced webtoon is on
  screen, whether the processing mode is on or not, and follow the history the
  panel shows.
- The switch that turns slicing off refreshes the pair: the layer's steps go
  with the strip, so the keys must not stay live on an unsliced page.
- The menu offers the pair as ordinary entries of the flat list. It does not
  invent a separate visibility rule for the session; the session's own block
  adds the same two entries while the frozen page is open.

## Alternatives rejected

- **Keep the processing gate.** The mode is a view of the book, not the owner
  of its edits; a reader who turned auto-enter off still makes joins that must
  be undoable from the page.
- **Show the keys but let them no-op.** A live-looking entry that does nothing
  is worse than a greyed one; the history knows whether there is a step.

## Consequences

- W111 carries the behaviour; the fixture slot is
  `undoIsAvailableWhileBrowsingASlicedComic`.
- The panel, the page menu and the two keys read the same `canUndoWebtoonLayer`
  / `canRedoWebtoonLayer` answers.

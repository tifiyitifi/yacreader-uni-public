# 0005 - An edit is a draft until it is saved

- Date: 2026-11-18
- Status: accepted

## Context

The older split action wrote the state at once, on every mark. Drawing many
lines would then write the cache, the database and the JSON file for each line,
and an undo would have to write again. A reader also cannot tell a written cut
from a draft if both look the same.

## Decision

`Render::editWebtoonUserMarks` never writes. It changes the layer, marks it
dirty, rebuilds the run and anchors the view. `Ctrl+S`, `Save, exit drawing`,
leaving the editor and leaving the book call `saveWebtoonUserMarks`, which
writes the cache and lets the window store the state with the library and next
to the comic. The panel shows "Unsaved changes" in between. Outside the line
editor a split or a join is still written at once, as it always was.

## Consequences

- A crash loses the unsaved lines; closing a book does not.
- An undo/redo only changes memory; the next save writes the state that is on
  screen.
- The window's existing state path (`Viewer::webtoonStateChanged`) is the only
  place that stores; the mode does not get a second one.

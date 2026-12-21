# 0001 - The library asks before it forgets a missing file

Date: 2026-12-04

## Context

The database is a cache of what the disk held at the last scan. A row can point
at a path that is absent for many reasons: the file was deleted, moved or
renamed; an external drive is unplugged; a network location is down; a
permission changed. The library cannot tell those apart by looking once at the
path.

Updating a folder or the library removes every row the scan cannot see. Doing
that automatically on a missing path would turn a disconnected drive into a
deleted library. Doing it in the reader would put a second writer on the
database and duplicate the update coordinator.

The old behaviour launched the reader anyway. `FactoryComic::newComic()` returned
nothing, the viewer showed "Comic not found" and stayed open with no content,
and the library had already marked the row as opened. The reader had to close a
window it never wanted and the history moved for a book nobody read.

## Decision

The library checks the path once, lazily, at the moment a row is opened, and only
asks. The default answer is **Leave it**. A manual **Update this folder** is
offered only when the containing folder exists. A manual **Update library** is
offered only when the library root is a directory. An unavailable root offers no
scan at all.

The check writes nothing and refreshes nothing, so the row survives a temporary
absence and the same click opens it when the path returns. A manual scan keeps
the refresh behaviour it already had.

## Alternatives rejected

- **Rescan automatically on a missing path.** Removes rows for a drive that is
  only away, and makes opening a comic a write.
- **Mark the row missing in the database.** A temporary absence becomes a stored
  fact that has to be undone, and every reader of the row needs to understand it.
- **Put the repair buttons in the viewer.** The viewer does not own the database
  or the scan coordinator, and a second writer would race the library.
- **Close the empty reader after the error.** Better than leaving it open, but
  still spends a process launch and a modal dialog to report something the
  library could decide before launching.

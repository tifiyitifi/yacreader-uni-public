# 0005 - The copy inherits the record, not the history

- Date: 2026-11-16
- Status: accepted

## Context

A saved copy was a new book with no record: no title, no writer, no tags, no
type, no rating. The reader had cut a book, not written a different one, so the
copy looked like an untagged file in the library. Copying everything was not the
answer either: the read state, the progress, the bookmarks and the timestamps
describe the reader's history with the original file, not the new one.

## Decision

A copy made from a book of a library can take, by default:

- the 37 descriptive fields, which include the tags;
- the type and the rating;
- optionally, one entry at the end of every reading list of the original.

It never takes:

- `hash`, `numPages`, `coverPage`, `coverSizeRatio`, `originalCoverSize`;
- `read`, `hasBeenOpened`, `currentPage`, `bookmark1..3`, `lastTimeOpened`;
- `added`, `imageFiltersJson`, `lastTimeMetadataSet`, `lastTimeCoverSet`,
  `usesExternalCover`;
- label entries and the reading progress.

The record is written by the scan that adds the copy, on the scan's connection,
inside its transaction, and the helper is idempotent. The lists option is a
separate choice and is off by default; it only applies when the record is on.

## Consequences

- A copy has its own page count, cover and read state, which is what the library
  needs to show it as the file it is.
- `edited` is set on the copy, so a later XML scan does not overwrite the
  inherited fields.
- A copy saved outside every library has no record to take; the panel says so
  instead of offering the choices.
- The reader sends the source `comic_info` id and the two choices with the
  registration; the library names the copy by its relative path, because the
  folder id alone does not tell one file from another.

## Rejected alternatives

- Copy every column: the copy would claim the original's progress and page
  count, and a 100-page original cut to 80 would look like a 100-page book with
  missing pages.
- Copy nothing: the copy is a file the reader made, and retyping the record is
  not part of cutting.
- Copy the lists always: a reading list is an order the reader made, and adding
  to it is a choice.

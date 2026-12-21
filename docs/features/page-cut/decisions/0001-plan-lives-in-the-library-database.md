# 0001 - The cut plan lives in the library database

- Date: 2026-11-15
- Status: accepted

## Context

The first version stored a plan next to the comic as JSON, keyed by the file
path, its size and its modification time. Replacing a file, renaming a folder or
moving the book lost every mark, and a library book and a file outside a library
behaved differently for no reason the reader could see.

## Decision

A plan belongs to a `comic_info` row. Inside a library it is `cut_plan` and
`cut_copy`; outside one it is the JSON file, which is adopted into a library
database the next time the book is opened from one. `PlanKey` carries the comic
path, the library root and the comic info id; the id decides, the path is the
fallback for a book the database does not know yet.

## Consequences

- A file replaced by a rescan keeps its `comic_info`, and therefore its plan.
- The plan follows the book into the trash and is removed only when the
  `comic_info` is removed.
- The JSON fallback and its one-time adoption are extra code that has to keep
  working; a plan with no library still has to survive a restart.
- The database needs two tables and the `10.10.3` upgrade.

## Rejected alternatives

- Path plus size and modification time: loses the plan on the first legitimate
  file change.
- A sidecar file only: a library knows the book by `comic_info`, and the sidecar
  cannot be listed with the copies the panel offers.

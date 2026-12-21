# 0007 — Cut data lives beside the book, and is written once

Status: accepted (2026-11-16)

## Context

The measurement and the cut table lived in the library database. That made them
invisible to anything that opens a comic without the library (a file manager, a
portable build, another machine), and a 463-page book took 78 s to cut and
several MB to store per save. Re-measuring on a second machine was the normal
outcome, not the exception.

## Decision

The cut data is stored beside the comic as `<name>.ywc.json`, with:

- the comic's identity (the same hash the library uses: SHA-1 of the first
  512 KB plus size), so a replaced file is detectable;
- the cut table, always;
- the measurement, only when asked (`WEBTOON_DATA_MEASUREMENT`, default off),
  base64 inside the same file;
- no absolute paths, ever.

The database row stays as a fallback, and the user chooses which target is
written and which is read first.

Publication is once: an existing sidecar is never rewritten on open, and the
table written is the frozen one, not a re-computation from row 0 (78 s against
2.7 s).

## Consequences

- Moving a book to another machine can move its cuts with it, if the blob was
  asked for.
- Two copies now exist and can disagree; the read order is the user's setting,
  and the stale case renames rather than deletes.
- Anything that changes the comic (a page added, a file truncated) invalidates
  by identity, not by timestamp.
- The sidecar is invisible to the scanner because of its extension, which is a
  load-bearing detail of the format, not an accident.

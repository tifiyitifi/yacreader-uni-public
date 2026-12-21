# 0002 — The manual verdicts live with the library

Status: accepted (2026-12-05)

## Context

A manual verdict — "join this pair", "never join it" — was kept in the reader's
cache, keyed by the absolute path, size and modification time of the file. That
worked for the machine that made it and for a comic opened on its own, but the
verdict did not travel with the library: rebuilding the cache, or opening the
same library on another machine, lost every correction.

The reading type of a library, the cut plan, the page orientation and the webtoon
measurement are already stored with the `comic_info` row; the spread verdicts
were the exception.

## Decision

The verdicts are stored per comic, in the database of its library, as the same
blob the file already held:

- `spread_override` holds one row per `comic_info`, with the sparse map of pair
  verdicts and their geometry.
- A comic opened on its own, or a database that cannot take the write, keeps the
  file in the reader's cache.
- The file is read first when it exists: it is the write that the database could
  not take. The next load that can reach a database moves it in and removes it.
- The row goes with its `comic_info`.
- A verdict still wins over the automatic scan; the rescan action clears only
  the scan.

## Consequences

- The corrections travel with the library and survive a rebuilt user cache.
- A comic opened on its own still has a place for them, so the feature does not
  depend on a library.
- The old file format is unchanged, which is what makes the move-in safe: an
  older reader can still read a file left behind.
- A replaced archive gets a new `comic_info` row, so its verdicts are not
  applied to the new pages; the identity rule that protected the standalone
  file is now the row rule.

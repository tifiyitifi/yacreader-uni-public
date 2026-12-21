# 0002 - Recent-update boost and random-pick history

## Context

After the reading-state weights landed, the reader asked for two more signals:
recently updated comics should be more likely to be picked, and comics just
picked by the random jump should not keep repeating. They referenced Aves's
Muzei wallpaper ordering (`newThenRandom`: walk entries added after a marker
first, then fall back to random), but asked for weighted probabilities rather
than a hard "new first" phase.

## Decision

- **Recent update** uses the existing `comic_info.added` timestamp (the file
  update time written by the scanner, indexed in the database), with a rolling
  window of 3 days by default. A comic inside the window gets a configurable
  multiplier (default 4.0) on its reading-state weight; older comics keep 1.0.
  The switch, days and multiplier are configurable and default on.
- **Random history** remembers successful random picks newest first, one slot
  per comic (picking a comic again moves it to the front). The cap defaults to
  1000 and is configurable; 0 disables the history. The newest pick gets the
  configurable minimum multiplier (default 0.10) and rank k of M records gets
  `min + (1 - min) * k / max(1, M - 1)`; a record outside the history keeps
  1.0. Records fewer than the cap still span the full min..1 range, as the
  reader asked for record-order weighting when there are fewer than 1000.
- **Combination** is multiplicative: reading-state weight × update multiplier
  × history multiplier. Uniform mode ignores all three.
- **History storage** is a JSON file in the shared settings folder written by
  the reader after a successful random jump and read by both the reader (local
  lists) and the library process (unified order). It uses `QLockFile` and
  `QSaveFile`, is best-effort (a timeout or write error keeps the old file and
  never fails the jump), and is keyed by stable `(library legacy id, comic id)`
  or the cleaned absolute path for a plain file.
- Both the update time and the history are read at pick time, not baked into
  the built unified order, so a new page/read change or a fresh random pick is
  reflected on the next jump without rebuilding the order.

## Rejected options

- **Aves's hard new-first ordering**: the reader asked for weighting, not a
  phase that empties before random resumes; multiplying a recent boost also
  keeps the reading-state preference in charge.
- **A fixed flat penalty for the last 1000 records**: a short history would
  penalise every record equally, and a library smaller than the cap would
  cancel the penalty out; rank-ordered decay keeps the newest pick lowest and
  the oldest near normal even when fewer than 1000 records exist.
- **Adding a `lastAdded` column**: `comic_info.added` already carries the file
  update time and needs no schema migration; a separate library-added time
  can be added later if the meaning changes.
- **A process-local history**: the unified pick runs in the library process
  while local picks run in the reader, and several reader windows can coexist;
  a shared locked file is the only one all of them see.

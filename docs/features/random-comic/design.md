# Random comic - design

## Where the pick happens

The reader asks for a random comic through `YACReaderLocalClient::requestRandomComic`.
The library answers every source it holds:

```
reader                         library window              server connection worker
  | -- RequestRandomComic ------> |                              |
  |                               | makeUnifiedRandomCandidate   |
  |                               | (rows + libraries + exclude) |
  |                               | ---- snapshot --------------> |
  |                               |        readStatesFor         |
  |                               |        loadRandomHistory     |
  |                               |        pickRandomComic       |
  | <---- library id, comic id --- |  <---- chosen row ---------- |
```

- The unified order and the search results live only in the window thread.
  The window hands a short-lived `RandomCandidate` (rows, libraries, the
  excluded current row) to the connection worker and never blocks on a
  database read itself.
- `pickRandomComic` draws in the worker thread. In Weighted mode it reads
  `comic.read`, `comic.hasBeenOpened`, `comic.currentPage`, `comic.numPages`
  and `comic.added` from each library database (`trash_comic` for the Trash)
  on that same call, and reads the random history from its shared file; in
  Uniform mode it skips the database and the history entirely and uses the
  historic reservoir draw.
- The read state and update time are deliberately not part of `SortKey` or
  `RowRef`. Reading a page writes the read mark and the unified order is
  accepted as is (`Session::revalidateOrder`); baking them into the order
  would make the weights stale until a full rebuild. Reading them when picking
  keeps the weights current after every page turn.
- The reader's fallback for a local list (folder, reading list, history,
  Trash, or the window's slice when the library did not answer) uses the same
  shared sampler and weights on `ComicInfo` already carried by the siblings.
  A plain file's folder still has no metadata and stays uniform.
- Every successful random pick is recorded by the reader after the target is
  chosen (unified library pick, local list pick, plain file pick and the
  comparison pane pick), so a unified pick and a local pick share the same
  history. The library process only reads the history file.

## Reading state

`YACReader::comicRandomState` maps the stored fields to the three groups:

| Group | Condition |
| --- | --- |
| `Read` | `read = 1`, or `numPages > 0` and `currentPage >= numPages` |
| `Started` | not finished, and `hasBeenOpened = 1` or `currentPage > 0` |
| `Unread` | not finished and never opened |

The last-page check covers libraries whose stored `read` flag lags behind the
saved page. When `numPages` is unknown (0) only the read flag finishes a comic.

## Weights and the draw

`YACReader::RandomComicPreferences` holds the mode, the three reading-state
weights and the recent-update/history settings. The defaults are:

| Setting | Default | Meaning |
| --- | --- | --- |
| mode | Weighted | Weighted or Uniform |
| unread / started / read weight | 1.00 / 0.25 / 0.02 | Reading-state weights |
| recent update enabled / days / multiplier | on / 3 / 4.0 | `comic_info.added` inside the window gets the multiplier |
| random history limit / minimum multiplier | 1000 / 0.10 | Recent random picks get a reduced rank multiplier |

The final weight is the product of three factors:

```
weight(row) = readingStateWeight
            × randomUpdateMultiplier(added, now)
            × randomHistoryMultiplier(rank, count)
```

- `randomUpdateMultiplier` is `recentUpdateMultiplier` when recent updates are
  enabled, `added > 0`, and `now - added <= recentUpdateDays * 86400`; otherwise
  1.0.
- `randomHistoryMultiplier` is 1.0 for a comic outside the history. For rank
  `k` (0 = newest) of a history of `count` records it is
  `min + (1 - min) * k / max(1, count - 1)`, with `min` clamped to 0..1. A
  history shorter than the limit still spreads over the full min..1 range.
- `pickWeightedRandom` counts allowed items first: placeholders and the current
  comic are excluded; in Uniform mode it draws with reservoir sampling over
  the allowed items; in Weighted mode it sums positive finite weights and walks
  the allowed items with `target = generateDouble() * total`, subtracting each
  weight; if the total is zero or unusable it falls back to the uniform draw so
  a pick is always possible.

## Random history store

`common/random_comic_history` keeps a JSON file
`random_comic_history.json` in `YACReader::getCommonSettingsPath()`, with
`{"version": 1, "entries": [key, ...]}` newest first. A record key is the
stable library id plus comic id for a library comic, or the cleaned absolute
path for a plain file. Recording removes an existing occurrence before
prepending the key (one slot per comic) and trims to the configured limit;
`limit <= 0` disables reading and writing. The file is written through
`QSaveFile` and guarded by a `QLockFile`; a lock timeout or write error leaves
the previous history in place, so a failed best-effort write never blocks or
breaks a random jump. Reading also takes the lock and ignores missing or
corrupt files.

## Preferences and Options surface

Preferences are read from `YACReaderCommon.ini` on every pick, so a change made
in the reader's Options applies to the next random jump without a restart.
Missing or invalid stored values fall back per field: unknown modes to
Weighted, negative or non-numeric weights to their default, recent days at
least 1, history limit at least 0, history minimum multiplier clamped to
0..1, and the recent multiplier non-negative finite.

Options > General > Random comic creates the mode combo, the three reading-state
weight spins, the recent-update checkbox/window spin/multiplier spin, the
history size spin and the history minimum spin. In Uniform mode the controls
are disabled; when recent updates are off its window and multiplier are also
disabled. The library's Options > Reader page shows the same controls and
edits the same keys in this shared file, without changing the reader's own
Options page. The reader dialog saves all random keys at once; the library
dialog saves only the keys that differ from the values it loaded, through
`saveRandomComicPreferences(preferences, baseline)`, and reads the file again
every time the dialog is shown. `saveOptions` writes `RANDOM_COMIC_MODE`,
`RANDOM_COMIC_UNREAD_WEIGHT`, `RANDOM_COMIC_STARTED_WEIGHT`,
`RANDOM_COMIC_READ_WEIGHT`, `RANDOM_COMIC_RECENT_ENABLED`,
`RANDOM_COMIC_RECENT_DAYS`, `RANDOM_COMIC_RECENT_MULTIPLIER`,
`RANDOM_COMIC_HISTORY_LIMIT` and `RANDOM_COMIC_HISTORY_MIN_MULTIPLIER`;
`restoreOptions` reads them back, so Cancel shows the stored values again.

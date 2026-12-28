# Random comic

The reader's random jump opens another comic of the list it is following: the
unified order, a unified search, the Trash, a folder, a reading list, the
history or the folder of a plain file. The comic on screen is never picked.

## What the reader sees

- **Weighted by reading state by default.** Unread comics are picked most
  often, comics opened but not finished come next, and finished comics are
  still reachable at a low weight. The defaults are 1.00 / 0.25 / 0.02.
- **Recently updated comics get a boost.** A comic whose stored update time
  is within the configured window (default 3 days) gets a multiplier (default
  4.0) on its reading-state weight; older comics keep 1.0.
- **Recent random picks are reduced.** The randomly picked comics are
  remembered newest first (default last 1000, configurable). The newest pick
  gets the minimum multiplier (default 0.10); older records move linearly back
  to 1.00, and comics outside the history keep 1.00. The list deduplicates by
  comic and the cap is configurable; a history size of 0 turns it off.
- **Finished means the last page.** A comic counts as finished when it is
  marked as read or its stored page reached its last page; a comic that was
  only opened is in the middle group.
- **Uniform is a switch.** *Reader Options > General > Random comic* and the
  library's *Options > Reader* can choose *Uniform (every comic the same
  chance)* instead; reading-state weights, recent updates and random history
  are then all ignored.
- **Everything is editable.** *Reader Options > General > Random comic* and the
  library's *Options > Reader* edit the three reading-state weights, the
  recently-updated switch/window/multiplier, the history size and the history
  minimum multiplier, and *Restore the recommended values* puts the defaults
  back. A weight of 0 excludes that group; all three reading-state weights at 0
  fall back to a uniform pick. The library dialog writes only the values it
  changed and reads them again whenever it is shown, so neither process
  overwrites a change made by the other while the dialog was closed.
- **The weight is a preference of the installation.** It is stored in the
  shared `YACReaderCommon.ini`, and the random history in a sibling
  `random_comic_history.json`, because the library process picks the comic of
  a unified order while the reader picks a comic of a local list.

## What is not here yet

- A plain folder of files opened without a library has no reading state and
  stays uniform; it has no metadata to weigh.
- The recent-opened exclusion is not a separate weight: finished and started
  follow the reading state only.
- "Recently updated" uses the stored `comic_info.added` timestamp (the file's
  update time recorded by the scanner), not a separate library-added time.

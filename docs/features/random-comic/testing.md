# Random comic - testing

## Automated

`random_comic_test` holds the pure half and the shared history store: reading-state
classification, the default weights, weighted versus uniform distribution with
a fixed seed, the zero-total fallback, the recent-update window and boundary,
the history rank decay, history dedup/cap/disable and the common-settings
round trip (isolated with `QStandardPaths::setTestModeEnabled(true)`):

```
ctest --test-dir build-debug -R random_comic_test --output-on-failure
```

`unified_library_test` holds the database half with two temporary libraries:
weighted picking reads `read` / `hasBeenOpened` / `currentPage` / `numPages` /
`added` from the library, favours unread and recently updated comics, reduces
history-ranked picks, keeps finished ones reachable, never picks the current
row or a placeholder, reflects state/update-time changes without a rebuild,
and Uniform ignores reading state, update time and history:

```
ctest --test-dir build-debug -R unified_library_test --output-on-failure
```

`library_window_test` holds the library Options Reader page: the random controls
start on the reader's defaults, *Restore the recommended values* returns them,
Save writes the shared random preferences and reads the cached values back, and
the dialog reloads values another process changed while it was hidden:

```
ctest --test-dir build-debug -R library_window_test --output-on-failure
```

## Manual

Use the release library launcher for this machine (the local build knowledge
names it):

1. Open Options > General > Random comic in the reader, and the library's
   Options > Reader page. The mode is *Reading state (weighted)*, the three
   reading-state weights are 1.00, 0.25 and 0.02, the recent update switch is
   on with 3 days and 4.00, and the history is 1000 with minimum 0.10.
2. Open a unified list, note a few unread comics and some finished ones, and
   press the random-comic key several times. Unread and recently updated
   comics show up most often; a finished comic appears now and then; the comic
   on screen is never the result. Pressing random repeatedly does not keep
   returning the same comic because the remembered picks are reduced.
3. Switch to Uniform, save and repeat. The same list no longer favours unread,
   recently updated or rarely picked comics.
4. Set the unread weight to 0, the started and finished weights to 0.5, save,
   and repeat: only started and finished comics are picked.
5. Set all three reading-state weights to 0 and save: the pick still works and
   is uniform.
6. Turn recent updates off: the window and multiplier controls disable and the
   pick no longer favours recent comics.
7. Set the history size to 0: the same comic can repeat immediately and the
   history penalty is gone.
8. Close the reader and reopen it; the saved mode, weights and new settings
   are still in Options, and the library process uses them too.

# Duplicate pages in a comparison - testing

## Automated

`compare_dupl_test` holds the detection and the session: the metrics and the
gates, the thumbnail prune, the shift tolerance, the run and its cancellation,
the pair order, the groups, the table, the red boxes, the merge order, the
session file and the profiles.

```
ctest --test-dir <build> -R compare_dupl_test --output-on-failure
```

`main_window_viewer_test` holds the window half: the panel, the run started from
the button and from the library, the table and its keys, the marks and their
undo, the merge dialog, the dock that changes side, and the overlay that scales
to its page. It needs the offscreen platform and the QML software backend, which
CMake sets for it, so run it through `ctest`:

```
ctest --test-dir <build> -R main_window_viewer_test --output-on-failure
```

Both suites are deterministic and self-contained: they build synthetic comic
archives in a temporary directory, use fake page sources for the detector and
keep the settings under `qttest`. No real book or library is involved.

## Manual

The detection itself is measured, but the panel and the merge are read by a
person. Start the reader with this machine's launcher (the local build knowledge
names it) on a build tree that contains this change, and:

1. Open two comics side by side and press the analyse button. Watch the
   progress, then read the summary and the table. Press cancel during a second
   run and check that nothing is applied and the panel says it stopped.
2. Click a row: both panes must show that pair. Press the back arrow: each side
   must return to the page it was reading. Turn a page: the row is no longer
   chosen.
3. Sort by the difference title and back, then by each page title. The pair
   numbers must stay with their pairs.
4. Mark a page with 1, take it back with 1, mark both with 3 and undo and redo
   the steps. Close the comparison and open the same two comics again: the marks
   must be there.
5. With a pair that differs only in a redrawn panel, check that the red boxes sit
   on the redrawn place of both pages and not on the margins.
6. Change a detection value: the panel must say the pairs are out of date and
   the merge tile must be off until a new run. Run again and merge.
7. Read the merge dialog: the number of kept and discarded pages, the file name,
   the folder choice, and the option to delete the originals. Check that an
   existing file is never replaced.
8. Open a comparison from the library with the automatic run on and off. On, the
   panes must land on the first pair; off, the panel must stay unanalysed.

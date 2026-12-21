# Joining manga spreads - testing

## Automated

`spread_detector_test` holds the detector and the geometry: the paper-margin
model, the overlap model, the look-alike gates, the stored-pixel trims, the
sensitivity presets, the portrait-half test, the grouping, the forced pairs and
the composition. It uses synthetic images only.

```
ctest --test-dir <build> -R spread_detector_test --output-on-failure
```

`spread_override_store_test` holds the verdict store: the round trip, the empty
map that removes it, the remove that fails and says so, the identity that changes
with the file, the corrupt and missing files, the verdicts kept by the library
row, and the old file moved into the database. It isolates the cache under
`qttest` and builds a temporary library for the database cases.

```
ctest --test-dir <build> -R spread_override_store_test --output-on-failure
```

`spread_state_store_test` holds the automatic scan: a complete row and a prefix
read back, the detector version, the sensitivity, the overlap limit and the page
count that make a state a miss, the standalone file, the file moved into the
database, a corrupt state, and the clear. It builds a temporary library and
isolates the cache the same way.

```
ctest --test-dir <build> -R spread_state_store_test --output-on-failure
```

`main_window_viewer_test` holds the window half: the background scan and its
progress, the aborted strip run, the manual join and its side, the verdict that
survives a double-page offset, the corrections that live only in the panel, the
panel that hides and comes back, the auto-join switch, the joined picture in
both page modes and in continuous scroll, the step that crosses a spread, the
stored scan adopted on a second open, the partial scan resumed after its prefix,
the rescan that keeps the manual verdicts, and the webtoon that leaves no scan. It
needs the offscreen platform and the QML software backend, which CMake sets for
it, so run it through `ctest`:

```
ctest --test-dir <build> -R main_window_viewer_test --output-on-failure
```

## Manual

The detector is measured, but whether a real scan is one picture is an eye
decision. Start the reader with this machine's launcher (the local build
knowledge names it) on a build tree that contains this change, and open a page
manga whose spreads were scanned as two files.

1. Turn on **Join manga spreads**. Let the scan finish and read the cross-page
   block: the progress line, the sensitivity and the pair status.
2. In double page mode, walk the book. A spread must be one picture, the blank
   inner margins must be gone, and a spread whose files were exported right
   half first must still come out in the right order.
3. Switch to single page mode and check that the same spread is still one view,
   that a step crosses it, and that going back lands on the start of the
   previous spread.
4. Turn on continuous scroll: the hidden half must take no room and the joined
   picture must look the same as in the paged view.
5. Pick a pair the scan rejected and join it by hand, once with the page on the
   left and once on the right. Press the same direction again and check that the
   scan decides again. Mark a pair **Not a spread** and take it back.
6. Close the reader and reopen the comic: the manual verdicts must still be
   there, and the scan must not run again: no progress row, and the spread is
   still one picture immediately.
7. Turn the reader 90 degrees while a spread is shown and check that the halves
   stack and that the trims are still on the inner edges.
8. Set Sensitivity to Strict and then Loose on a book with doubtful pairs: the
   number of joined spreads must change.
9. Open a webtoon and a book of landscape pages with the join on: neither may
   show progress or a cross-page block.
10. With a scan stored, press **Measure again** (the block or the View menu):
    the progress row returns and the manual corrections stay. Change
    Sensitivity: the book is measured again and the new rule is what decides.
11. Open a library comic, close the reader, delete the per-user cache folder and
    reopen the same comic from the library: the automatic scan and the manual
    corrections are still there.

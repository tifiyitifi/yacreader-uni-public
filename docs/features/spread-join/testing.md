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

`reader_preferences_test` holds the shared settings helper: the reader's file
path, the four automatic-joining keys, their defaults, normalization of the
retired sensitivity and out-of-range overlap, and the changed-only save that
leaves an external write alone.

```
ctest --test-dir <build> -R reader_preferences_test --output-on-failure
```

`library_window_test` holds the library Options Reader page: it opens the page,
edits the automatic-joining controls, saves them to `YACReader.ini`, keeps the
other reader keys intact, and reads the values again when the reader changed
them while the dialog was closed.

```
ctest --test-dir <build> -R library_window_test --output-on-failure
```

`main_window_viewer_test` holds the window half: the background scan and its
progress, the aborted strip run, the manual join and its side, the manual join
with the automatic switch off and no scan in single page, double page and
continuous scroll, the automatic pair that splits while a manual pair survives
the switch, the verdict that survives a double-page offset, the corrections
that live only in the panel, the panel that hides and comes back, the
auto-join switch, the joined picture in both page modes and in continuous
scroll, the step that crosses a spread, the stored scan adopted on a second
open, the partial scan resumed after its prefix, the rescan that keeps the
manual verdicts, the page-mark mode that stops the continuous scan and resumes
it on leaving, and the webtoon that leaves no scan. It needs the offscreen
platform and the QML software backend, which CMake sets for it, so run it
through `ctest`:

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
   Check that the cross-page block shows both auto-join switches in paged and
   continuous reading. Turn the paged switch off while continuous's stays on:
   paged reading must stop scanning and show no progress row; switch to
   continuous scroll and its switch must start the scan, then switch back and
   the progress row must fold away. With both switches off the automatic spread
   must separate, a pair joined by hand must stay joined, and the three
   correction buttons must stay enabled. On a book opened with the switches
   off, check that no scan runs, open the cross-page block with **K** and join
   two pages by hand in single page, double page and continuous scroll; the
   pair must be one picture without a scan. Turn the switch of the mode back
   on: scanning resumes and the manual join stays. In continuous scroll with
   its automatic switch on, enter the page-mark mode (Shift+N): the scan stops
   and shows no progress while the mode is open, and leaving it resumes the
   scan.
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

### Library Options

Use the release library launcher for this machine (the local build knowledge
names it), open a library and go to **Options > Reader**. Under **Automatic
joining**:

1. Check the four controls show the reader's current values. Change both
   switches, the sensitivity and the overlap limit, then click **Save**.
2. Open the reader's **Options** and its cross-page block: the same four values
   must be there, and the reader's own controls, shortcuts and scan behaviour
   must be unchanged.
3. Change a value in the reader, close and reopen the library's Options: the
   Reader page must show the reader's new value. Cancel the library dialog and
   confirm the file was not changed.
4. Move the overlap limit above 20%: the value label must mark it as not
   recommended. Set it back to 12%.

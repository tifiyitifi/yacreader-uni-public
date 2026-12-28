# Reader display basics - testing

## Automated

`reader_preferences_test` holds the shared helper in isolation
(`QStandardPaths::setTestModeEnabled(true)`): the reader settings path from
both application names, the default/round-trip/out-of-range values and the
changed-only save that leaves an external write untouched:

```
ctest --test-dir build-debug -R reader_preferences_test --output-on-failure
```

`library_window_test` holds the library Options Reader page: its four controls
start on the reader's defaults, Save writes the same `YACReader.ini` keys the
reader reads, and the page reloads values the reader changed while the dialog
was hidden:

```
ctest --test-dir build-debug -R library_window_test --output-on-failure
```

The existing OCR settings tests still cover the moved settings-path wrapper.

## Manual

Use the release library launcher for this machine (the local build knowledge
names it) to open a library without opening a comic:

1. Open Options > Reader. The random controls and the four display controls
   show the current values (by default enlarge on, covers as single page on,
   fold shadow off, scaling method Lanczos).
2. Change the four display settings and Save, close the library and open a
   comic in the reader. The pages use the chosen scaling method, the fold
   shadow and the single-page cover rule, and the reader's Options > Image
   adjustment shows the same values.
3. Change one of them in the reader, close the reader without opening the
   library dialog, then open the library Options > Reader again; the page shows
   the new value.
4. Change the random settings in the library page, Save, open the reader and
   confirm its Options > General > Random comic shows the same values; a
   random jump from the library's unified list also uses them.
5. Cancel in the library dialog after editing does not write either file.

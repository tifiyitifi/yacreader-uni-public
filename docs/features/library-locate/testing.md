# Locate in library - testing

## Suites

```bash
ctest --test-dir build -R main_window_viewer_test --output-on-failure
ctest --test-dir build -R library_window_test --output-on-failure
```

- `main_window_viewer_test::thePageMenuOffersLocateInLibrary`: the entry exists, is
  the next row after Open containing folder, and is disabled with no comic.
- `library_window_test::locateRequestSelectsTheComicInItsFolder`: the fixture comic
  of `01/second.cbz` ends up in folder `/01`, selected, with `locateSourceRow`
  naming its row.
- `library_window_test::locateRequestOpensItsLibrary`: a second library is built
  next to the fixture, the window starts on the fixture, and the request switches
  it to the second library.

The suites build the real windows with the GUI object libraries, under
`QT_QPA_PLATFORM=offscreen` and `QT_QUICK_BACKEND=software`.

## Manual check

Use a real library and the two launchers in `.ai_tmp/run/` for the build tree in
use:

1. Open the library, then open a comic from it in the reader.
2. Right-click the page and choose **Locate in library**.
3. The library comes to the front, shows the comic's folder, selects the comic and
   sweeps the blue frame once over the cover.
4. Repeat from the All libraries page, a search and the history: the window leaves
   the page and shows the folder.
5. Close the library, then choose the entry from the still-open reader: the library
   starts and shows the comic.

The frame is a visual effect: a human has to watch it. The headless-server answer
and the command-line start are checked by hand for the same reason.

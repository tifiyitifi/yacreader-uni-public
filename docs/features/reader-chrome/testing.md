# Reader chrome - testing

A change here is not finished until the fixtures and the eye agree.

| Gate | Question | Cost |
| --- | --- | --- |
| Fixtures (`ctest`) | does each named rule still hold, and does the suite pass | seconds |
| Reader | does the label name the page, and does `G` open where it says | one session |

## 1. Fixtures

```
ctest --test-dir build-debug -R "comic_first_page_test|main_window_viewer_test" --output-on-failure
```

- `comic_first_page_test` holds the loader seam, without a window:
  `namesFolderPagesByTheirFiles` and `namesArchivePagesByTheirEntries`.
- `main_window_viewer_test` holds the window: `goToDialogsJumpByAKeyboardStep`
  (the keyboard of both go-to windows), `theGoToWindowOpensOnItsDefaultField`,
  `aRememberedFieldIsTheOneThatOpens`,
  `aJumpThatKeepsTheWindowOpenIsReadyForTheNext`, `theGoToHelpRemembersItsFold`,
  `thePageHeaderNamesThePageFile` and `aGoToWindowDefaultIsChosenInOptions`.

The window tests set `QT_QPA_PLATFORM=offscreen` through CMake; run them with
`ctest`, not by starting the binary.

## 2. The reader

Use `ylr` (`.ai_tmp/run/run-yacreader-library-release.cmd`) on a release build.

- open a `.cbz` and an image folder, press `I`: the second line is the file name
  of the page, and it changes with the page; a PDF shows one line;
- scroll a continuous comic: the line follows the reading page;
- turn on double page on a wide book: both files are named;
- press `G`: the page field has the cursor; Tab reaches the step; `+` and Enter
  go up, `-` goes down; an empty page field on Enter goes up by the step;
- check both checkboxes, jump twice without reopening: the window stays and the
  field is selected; reopen the reader and press `G`: the field and the help
  fold are as you left them;
- clear *Remember the focused jump*, use the relative field, reopen: the page
  field is back; check it again: the relative field is back;
- Options, *Go To window opens on*: choose the relative jump and reopen `G`;
- open a webtoon in the processing mode: its two buttons read `Lower page
  number` / `Higher page number` and it still closes on a jump.

The eye check is needed for F4 (a long name elided in the middle) and for the
two-line label's placement in the corner.

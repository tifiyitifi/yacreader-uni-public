# Page cut - testing

A cutting change is not finished until three gates agree. They answer different
questions and none replaces another.

| Gate | Question | Cost |
| --- | --- | --- |
| Fixtures (`ctest`) | does each named rule still hold, and does the suite pass | seconds to minutes |
| Real book | does it work on a book whose pages are not synthetic | one library, by hand |
| Eye | does the panel, the badge and the pair window look right | one save, by eye |

## 1. Fixtures

```
ctest --test-dir build-debug -R "page_edit_test|main_window_viewer_test|library_maintenance_test|library_scan_test|database_migration_test" --output-on-failure
```

- `page_edit_test` holds the model and the writer: marks, ranges, rules, the
  plan store, naming, the writer and the verifier.
- `main_window_viewer_test` holds the reader contract: cut mode and its keys,
  the save panel, the saved-copy list that scrolls instead of changing choice
  while unfocused, the copy record choices, the pair window, the summary and the
  two jumps, the rail sync, and the plan's undo history with its list.
- `library_maintenance_test` holds `DBHelper::inheritComicMetadata` directly:
  every field, the lists, the idempotence and the identity that must not move.
- `library_scan_test` holds the scan half: the record is written while the copy
  is inserted, before a model reads the folder.
- `database_migration_test` holds the tables and the `10.10.2` upgrade.

Do not run a bare GUI test executable on a headless machine: the CMake test
properties inject `QT_QPA_PLATFORM=offscreen` and `QT_QUICK_BACKEND=software`.
Use `ctest`.

## 2. A real book

Run by hand, from a temporary library, because the fixtures never carry a real
book:

1. Open a book from the library, `Shift+N`, mark a page, set a range, `Ctrl+S`.
2. Save with the record inheritance on, and with the lists option on.
3. In the library, open the copy: the description, tags, type and rating are
   there; the read state and progress are not; the reading lists hold one new
   entry.
4. Compare the copy with the original from the library context menu: the first
   missing page and the first difference are reachable from the footer buttons,
   and both rails stay on the same step when scrolled.
5. Repeat the save from a book outside a library: the panel hides the record
   choices and says why.

A real-book check is not a fixture. The scripts and screenshots stay under
`.ai_tmp/local_text/page-cut/`.

## 3. The eye

- The mark badge can be dragged onto the margin, outside the page, and never
  leaves the reader's window; it stays under the pointer while it is dragged, and
  its corner resizes it from the pointer's distance. It is hidden while another
  page is on screen.
- The page on screen frames an in/out page in the in/out colour and inks its
  `IN` / `OUT` badge from it, in the paged reader and in the continuous strip
  alike; no teal is left anywhere. A page marked for removal keeps its black
  wash. Changing either colour in Options repaints both page surfaces without a
  reload.
- The cut segment list on the right has one row per mark, numbered by kind: the
  ranges to keep count 1..N on the in/out colour, the runs to remove count 1..M
  on the removal colour. Clicking a row jumps to its first page; PageUp / PageDown walk
  the list and the current row stays highlighted. The 2 x 2 tile grid at the top
  of the panel sets the in and out points and splits or removes the current row;
  the split tile names its key, `Insert`, which splits at the page on screen and
  is off on the first page of a range and outside the mode;
  right-clicking a row offers the same actions for that row. The minus of a row
  also removes it. `Ctrl`-click toggles a row and `Shift`-click takes the run
  from the last click, neither of them turning the page; the Remove tile then
  reads `Remove N` and removes the group as one step, so one `Ctrl+Z` brings all
  of it back. A page turn keeps the choice, leaving the mode drops it.
  Under the row counts the header names the rule this book is browsed and saved
  with and the pages it keeps (`Ranges minus removed · 6 of 8 pages`), follows a
  rule change at once, and says `No marks yet` on an empty plan. The divider
  between the page and the list drags the column between 220 and 520 px, and the
  width survives leaving cut mode and entering it again.
  `Ctrl+Z` walks the plan back and `Ctrl+Shift+Z` forward, from
  the keys, the two Undo/Redo tiles and the rail's gear menu alike; the History
  section between the tiles and the segment list starts folded, and a click on a
  step jumps the marks to that state.
- Entering cut mode after a book was opened fills the rail from the page on
  screen outwards without freezing the window, and leaving the mode and entering
  it again shows the same thumbnails without a second pause.
- The page rail's Preview button and `Shift+V` both open the rule question; every
  turn-on asks, the default is the rule this book was last previewed or saved
  with, and Cancel leaves the preview off. A book with no marks asks nothing.
- With the preview on, the floating panel is opaque and stays put when the mouse
  leaves it; it can be dragged by its sheet, and the place survives closing,
  reopening the preview and opening another book. It may be on screen together
  with the cross-page block. The bottom page flow still shows every page, while
  previous/next (and the continuous strip) skip the pages the rule hides.
- The pair window's footer does not push the pages off screen on a short window.
- The Chinese locales show the panel and the guide in Chinese, not only the
  reader chrome.

## 4. Translations and the guide

```
cmake --build build-debug --target update_translations
cmake --build build-debug --target release_translations
```

Fill new strings in `yacreader_zh_CN.ts`, `zh_TW` and `zh_HK`; do not fill the
other locales. The About dialog's Features tab is part of the feature: a new
visible behaviour without a row there is unfinished.

## 5. Commit discipline

- Change the rule and its fixture first, then the code.
- A change that alters *what counts as correct* adds a record under
  `decisions/`; the old text stays.
- Do not add a second copy of a rule to `design.md` and `rules.md` with
  different wording: the design explains, the register holds.

# Reader preferences - design

`rules.md` is the contract; this file is how the code meets it.

## Where the settings live

The keys already exist in the reader's `YACReader.ini` and stay there under
their existing names and defaults:

| Key | Default | Meaning |
| --- | --- | --- |
| `SHOW_TIME_IN_INFO` | true | show the time in the page information label |
| `HISTORY_PANEL_SIDE` | 0 Left | reading-history panel side (0 left, 1 right) |
| `MAG_GLASS_CIRCULAR` | false | circular loupe |
| `MAG_GLASS_RING` | true | ring around a circular loupe |
| `MAG_GLASS_EDGE_EASE` | true | ease cursor movement toward the edges |
| `DISABLE_SCROLL_ANIMATION` | macOS true, otherwise false | disable scroll animations and smooth scrolling |
| `DO_NOT_TURN_PAGE_ON_SCROLL` | false | do not turn pages using scroll |
| `USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE` | false | one scroll step turns a page |
| `MOUSE_MODE` | 0 Normal | 0 Normal, 1 LeftRightNavigation, 2 HotAreas |
| `ESCAPE_KEY_BEHAVIOR` | 0 EscapeQuits | 0 EscapeQuits, 1 EscapeCancelsMode |
| `READER_JUMP_STEP` | 5 | reader relative jump size, 1-999 |
| `WEBTOON_JUMP_STEP` | 10 | webtoon relative jump size, 1-999 |
| `READER_GOTO_DEFAULT_FIELD` | 0 Page number | default Go To field, 0 page number / 1 relative jump |

`YACReader/configuration.h` remains the reader's own accessor and is not
refactored. `common/reader_settings.*` reads and writes the same file with Qt
Core only. `GeneralReaderSettings` normalizes the values: an unknown history
side, mouse mode or Escape behaviour falls back to its default; jump steps are
clamped to 1-999 and the go-to field to 0-1. The scroll-animation default uses
the same platform rule as the reader.

`loadGeneralReaderSettings()` and
`saveGeneralReaderSettings(current, baseline)` read the keys and write only the
values changed from the baseline after normalizing both sides; if nothing
differs the file is not opened for writing.

## Library Options Reader page

`YACReaderLibrary/options_dialog` extends the Reader page with the same groups
and wording as the reader's General/Go To controls: Display, Reading history,
Magnifying glass, Scroll behavior, Mouse mode, Escape key and Go To. The ring
checkbox is enabled only while the circular checkbox is on, matching the reader.

`loadReaderSettings()` fills the controls and records the normalized snapshot
as the baseline; `restoreOptions()` and `showEvent()` both call it so a dialog
kept alive across openings re-reads changes made by the reader. The page has no
per-change writes: `saveReaderSettings()` calls the changed-only helper and
updates the baseline. Cancel never calls it.

The reader's own Options dialog re-reads the shared display, spread-join,
webtoon-processing, general and random controls every time it is shown, with
their writers blocked, and keeps the same changed-only baselines for Save. It
compares the newly read display, spread-join and webtoon values with the ones
its controls showed and emits the matching change signals, so a library edit is
applied to the open comic when the dialog opens instead of waiting for Save
(`V6`).

The Reader page is tall enough to scroll. Spin boxes, combo boxes and sliders take the
wheel even while unfocused by default, which changed a value under the pointer
while the reader was only scrolling to another group. The same problem reached
the other library Options pages, which have no scroll area of their own.

`common/wheel_guard.*` owns the guard both now use. `WheelGuard::watch()` is
called once after a root's controls exist. It removes `WheelFocus` from each
value control (keeping Tab and click focus) and filters wheel events on the
control and its inner widgets, excluding a combo box's popup list. If keyboard
focus is inside the owning control the event passes through; otherwise it is
forwarded to the nearest `QScrollArea` viewport when there is one, and swallowed
when there is none. The reader's own Options controls stay unchanged, and the
guard writes no setting. The library Options dialog attaches one guard to its
whole `YACReaderSettingsWidget`, so the Reader page scrolls and every other page
leaves its values alone (`V4`, `V5`). The reader's scrolling panels attach the
same guard to their own content (`panels` `X40`, `compare-dupl` `Q16`, `page-cut`
`S12`).

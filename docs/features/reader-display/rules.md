# Reader display basics - rule register

Columns: **ID**, the case; **Behaviour**, the normative sentence; **Failure
shape**, how the reader can tell it broke; **Source**, where the rule came
from; **Coverage**, where it is held (`F:` a test slot, `M:` a human check,
`-:` deliberately unheld with the reason, `D:` a decision record).

| ID | Behaviour | Failure shape | Source | Coverage |
| --- | --- | --- | --- | --- |
| E1 | The basic display preferences are stored in the reader's `YACReader.ini` under the existing keys `ENLARGE_IMAGES` (default true), `COVER_IS_SP` (default true), `DOUBLE_PAGE_SHADOW` (default false) and `SCALING_METHOD` (0 Nearest, 1 Bilinear, 2 Lanczos, 3 Bicubic; default 2); an out-of-range scaling value falls back to Lanczos, and both applications resolve the same reader settings path | A fresh profile shows the wrong default, a hand-edited scaling value breaks page drawing, or the library edits a different file than the reader reads | The reader already owned these four global image rules in its own ini | `F:reader_preferences_test:theDisplaySettingsRoundTripAndKeepTheirDefaults` `F:reader_preferences_test:theReaderSettingsPathIsAvailableFromTheSharedHelper` |
| E2 | Saving the basic display preferences from the library writes only the keys whose values differ from the loaded baseline; a setting changed by another process while the dialog is open is preserved when the library did not edit it | The library Save overwrites a display setting changed in the reader, or rewrites untouched keys on every save | The library dialog is kept alive and the reader writes the same file | `F:reader_preferences_test:savingOnlyTheChangedDisplaySettingLeavesAnExternalWriteAlone` |
| E3 | The library Options Reader page offers the four display controls and saves them through the shared helper; the reader's Options Image adjustment page keeps its controls and behaviour; showing the library page re-reads values changed outside it | The settings are only available after opening a comic, the reader loses or changes its own Options, or the library page keeps stale values after the reader edited them | Display basics do not need a comic on screen to be chosen | `F:library_window_test:theLibraryReaderPageEditsRandomAndDisplaySettings` `F:library_window_test:theLibraryReaderPagePicksUpSettingsChangedByTheReader` |

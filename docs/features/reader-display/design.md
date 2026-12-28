# Reader display basics - design

`rules.md` is the contract; this file is how the code meets it.

## Where the settings live

The four keys already exist in the reader's `YACReader.ini` and stay there
under their existing names and defaults:

| Key | Default | Reader getter |
| --- | --- | --- |
| `ENLARGE_IMAGES` | `true` | `Configuration::getEnlargeImages()` |
| `COVER_IS_SP` | `true` | the reader's Options restore and render path |
| `DOUBLE_PAGE_SHADOW` | `false` | `Configuration::getDoublePageShadow()` |
| `SCALING_METHOD` | `2` (`ScaleMethod::Lanczos`) | `Configuration::getScalingMethod()` |

The reader's `Configuration` class is left in place and is not refactored. The
shared helper reads and writes the same ini file directly, with Qt Core only,
so it can live in `yr_global` and be linked by both applications.

## Shared helper

`common/reader_settings.h` / `.cpp` provides
`YACReader::ReaderSettings::readerSettingsFilePath()`. It returns the reader's
`YACReader.ini`: the reader's own settings folder when the current application
is the reader, otherwise the reader application folder beside the library's
settings folder. `YACReader::OcrCapture::readerSettingsFilePath()` remains a
thin wrapper so existing OCR callers and tests keep their API.

`loadDisplaySettings()` reads the four keys with the defaults above and
normalizes `SCALING_METHOD` to 0..3 (anything else becomes 2).
`saveDisplaySettings(current, baseline)` normalizes both sides, writes only the
keys whose values differ, and calls `sync()`. If nothing differs it does not
open the file for writing.

## Library Options Reader page

`YACReaderLibrary/options_dialog` adds a *Reader* page after *OCR* and before
*Appearance*. `createReaderTab()` duplicates the reader's random-comic controls
and the four basic display controls with the same labels, ranges and object
names, but adds no per-change writes. `loadReaderSettings()` fills the controls
from `YACReader::randomComicPreferences()` and `loadDisplaySettings()`, then
records what the controls show as the baseline. `restoreOptions()` and
`showEvent()` both call it, so the dialog kept alive for the session re-reads
the files every time it opens. `saveReaderSettings()` assembles the current
values, calls the changed-only save helpers and updates the baseline.

The random preferences live in `YACReaderCommon.ini` and use the existing
`YACReader::randomComicPreferences()` /
`saveRandomComicPreferences(preferences, baseline)` API; their rules are in
`docs/features/random-comic/`. The reader's own Options page is untouched: it
still reads and writes the same keys directly, and an already open reader picks
up the library's next save the next time it opens or reloads its settings.

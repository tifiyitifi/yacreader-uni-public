# 0077 - The library Options dialog edits the reader's OCR settings

Date: 2026-12-23
Status: accepted; it adds `N39` and `N40`.

## Context

The reader's Shift+S capture panel was the only place where the OCR capture
folder and the other capture settings could be read or changed. Opening the
folder therefore required opening a comic and entering capture mode, while the
folder, the naming template and the model manager are setup choices a reader
makes before any book is open. The library application is already where the
other setup dialogs live.

The OCR settings belong to the reader: its panel reads and writes them in
`YACReader.ini`, and profiles written by older builds already hold those keys.
Moving them to another file, renaming them or taking the controls out of the
panel would break that history.

## Decision

- The reader's existing `ocr/*` keys and `OCR_NOTE_ON_ROTATE` remain in
  `YACReader.ini`. A shared helper in `common/ocr` owns their keys, defaults
  and reading/writing; the reader's panel keeps every control it had.
- The library Options dialog gains an OCR page with the same capture settings
  and a model-manager button. Its Save writes only the values that differ from
  the values it loaded, so a library Save does not rewrite settings another
  process may have changed.
- Because the library process is not the reader, the shared helper resolves
  the reader's `YACReader.ini` from the application data location instead of
  using the library's own `YACReaderLibrary.ini`.
- The capture folder is a global override whose empty value follows the
  current comic's library, as the reader already did. The library page shows
  that default for the current library and opens the resolved folder after
  creating it; it does not invent a per-library stored value.
- The reader's capture panel reloads the settings when it is shown again, so
  an edit made in the library reaches the next capture in an already running
  reader.
- `Ocr::ModelStore` and `Ocr::ModelManagerDialog` move to shared common code so
  both applications open the same manager. The store uses the reader's settings
  path for its user models and active-model keys, whether the library or the
  reader owns the dialog.

## Alternatives rejected

- Storing the library's values in `YACReaderLibrary.ini` and having the reader
  read a second source: the reader panel and the library page would disagree
  about the same setting, and existing profiles would lose their values.
- Copying the settings into `YACReaderCommon.ini`: it would require migrating
  the existing keys and rewriting every fixture that writes `YACReader.ini`.
  The changed-key write and panel reload are enough for the setup workflow.
- Removing the capture settings from the Shift+S panel: the panel is where a
  reader adjusts them while looking at a page, and the request was for an
  additional library entry, not a replacement.

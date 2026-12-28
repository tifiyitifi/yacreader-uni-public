# Reader preferences - testing

## Automated

`reader_preferences_test` holds the shared helper in isolation
(`QStandardPaths::setTestModeEnabled(true)`): the defaults, round trip and
normalization of every key, and the changed-only save that preserves an
external write.

```
ctest --test-dir build-debug -R reader_preferences_test --output-on-failure
```

`library_window_test` holds the library Options Reader page: the controls in
all seven groups show the defaults, changes save to the same `YACReader.ini`
keys, the magnifier ring is disabled while the loupe is square, unrelated keys
survive, and values changed in the reader while the dialog was closed are read
again on the next show. It also scrolls the page with the wheel over unfocused
spin box, combo box and slider controls and checks their values stay, then
focuses a control and checks the wheel adjusts it. On the OCR page the same test
sends the wheel over the unfocused text size spin box (and its inner edit) and
conflict combo box: their values stay, and a focused spin box still changes with
the wheel.

`main_window_viewer_test` holds the reader's side of the shared store:
`readerOptionsSaveKeepsSharedPreferencesChangedOutsideIt` changes preferences
externally before and while the reader's Options dialog is open, checks the
shown controls were refreshed, then saves an unrelated option and checks every
external edit survived.

```
ctest --test-dir build-debug -R library_window_test --output-on-failure
```

## Manual

Use the release library launcher for this machine (the local build knowledge
names it), open a library and go to **Options > Reader**:

1. Check Display, Reading history, Magnifying glass, Scroll behavior, Mouse
   mode, Escape key and Go To show the reader's current values. Toggle the
   circular magnifier and confirm the ring checkbox enables and disables with
   it.
2. Change a control in each group, click **Save**, open the reader's
   **Options > General** and confirm the same values; open a comic and confirm
   the chosen scroll, mouse, Escape and Go To behaviour.
3. Change a value in the reader (for example the magnifier, mouse mode or Go To
   default), close it, then reopen the library Options > Reader: the new value
   must be shown. Edit something and Cancel: the file must stay unchanged.
4. Reopen the library Options and click Save without editing: no preference
   should be rewritten.
5. Scroll the Reader page with the wheel while the pointer is over a Webtoon or
   Go To field: the page must move and the value must stay. Click into the
   field and turn the wheel again: the value changes.
6. Open the OCR page and turn the wheel over an unfocused font size spin box,
   path length spin box or conflict combo box: the value must stay. Focus the
   field and turn the wheel: the value changes. Check one control on the General
   or Grid view page the same way; those pages do not scroll, so the wheel does
   nothing while unfocused.

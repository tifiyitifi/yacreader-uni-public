# Locate in library - recurrences

Defects that come back, and the couplings that make a fix break something else.

| Symptom | Why it comes back | Held by |
| --- | --- | --- |
| The frame does not appear on the first request after switching to the library | The QML grid builds the delegate after the folder's model reset, so the revision is emitted before the delegate exists | D2 |
| The frame replays when the user scrolls the grid later | The delegate is recycled with `reuseItems: true` and still remembers the old row | D2 |
| The library opens another folder, or the row is looked up in the loaded library | A folder id is only unique inside one library, and the reader can hold a comic of any of them | D3 |
| The reader waits for the library and then times out | The provider blocks the connection thread; the window thread must be the one that navigates | D5 |
| A started library opens on its last page | The command line arrives after the window has already loaded its stored scope | D5 |
| The frame uses the theme accent and is not blue | The theme's link or selection colour is reused for the border | D6 |

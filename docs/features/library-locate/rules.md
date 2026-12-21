# Locate in library - rule register

Columns: **ID**, the case; **Behaviour**, the normative sentence; **Failure
shape**, how the reader can tell it broke; **Source**, where the rule came
from; **Coverage**, where it is held (`F:` a test slot, `M:` a human check,
`-:` deliberately unheld with the reason, `D:` a decision record).

| ID | Behaviour | Failure shape | Source | Coverage |
| --- | --- | --- | --- | --- |
| D1 | The reader's page menu offers Locate in library directly below Open containing folder, and enables it only for a comic opened from a library | The entry is missing, sits elsewhere, or is enabled for a file opened on its own | The request: a locate entry under the folder entry, like Aves' locate-in-album | `F:main_window_viewer_test:thePageMenuOffersLocateInLibrary` `M` |
| D2 | A locate request shows the folder that holds the comic, selects the comic and starts the blue frame on its cover | The window opens another folder, keeps another row selected, or draws no frame | The request, after Aves' locate-in-album | `F:library_window_test:locateRequestSelectsTheComicInItsFolder` `M` `D:0001` |
| D3 | A locate request for a comic of a library that is not loaded switches the window to that library first | The folder is looked up in the loaded library and nothing is shown | The reader can hold a comic of any library | `F:library_window_test:locateRequestOpensItsLibrary` `D:0001` |
| D4 | A locate request leaves the All libraries list, a search, the history, the Trash and a page of folder cards, and shows the real folder | The row is searched in a page that does not hold the folder, or the page stays on screen | "In the library" is the folder the comic belongs to | `F:library_window_test:locateRequestSelectsTheComicInItsFolder` `M` |
| D5 | When YACReader Library is not running, the reader starts it on the comic; a library without a window reports that it cannot show the comic | The reader reports no library, or a started library opens on its last page | The request: the reader can outlive the library it was opened from | `-:starts a second process; checked by hand` `M` `D:0001` |
| D6 | The frame is a fixed blue, sweeps once clockwise around the cover and fades out | The frame follows the theme accent, stays on screen, or does not move | The request: Aves' rotating blue frame | `M` `D:0001` |

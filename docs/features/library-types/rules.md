# Comic types of a library - rule register

Columns: **ID**, the case; **Behaviour**, the normative sentence; **Failure
shape**, how the reader can tell it broke; **Source**, where the rule came
from; **Coverage**, where it is held (`F:` a test slot, `M:` a human check,
`-:` deliberately unheld with the reason, `D:` a decision record).

| ID | Behaviour | Failure shape | Source | Coverage |
| --- | --- | --- | --- | --- |
| Y1 | Setting the type of a library from its sidebar entry writes that type to that library's database, recursively | The type reads Comic again after the app is restarted | A report of a manga library that read right to left for one session and reverted on restart | `F:aTypeWrittenToALibraryIsStillThereAfterItsDatabaseIsReopened` `M` `D:0001` |
| Y2 | The type of the pinned All libraries entry is a view override and is not written to any library | A comic of the page reads in the chosen mode, but every library keeps its own type | `9737ea2e`: the type of the page was made temporary on purpose | `F:showsTheTemporaryTypeOfThePage` `D:0001` |
| Y3 | A type menu checks the type of the entry it was opened from: the library's stored type, or the page's override | The menu checks the wrong type, or nothing at all | The same report: the menu showed a check but the library kept its old type | `M` `D:0001` |
| Y4 | Applying a type to every library is a separate, explicit action with its own confirmation | Changing how one page looks silently rewrites every library | `9737ea2e`: the permanent write stayed behind its own entry | `-:the confirmation is a dialog; no headless fixture drives it` `M` |
| Y5 | A library type that cannot be written is reported to the reader | The menu closes and the type stays unchanged without a word | `34a0e2c3`: a failed folder type write used to be silent | `F:aFailedTypeWriteLeavesTheTreeAlone` `-:the warning needs a failing database; it is checked by hand` |
| Y6 | The pinned All libraries entry is the only place that offers the page override: View this page as... and Apply this type to all libraries... | The page has no override entry, or a library right-click changes how the page is shown instead of the library | The entry the page override belonged to had no menu of its own | `M` `D:0001` |
| Y7 | A folder's type is written to the library that holds it on every page, recursively, and the menu checks that folder's stored type | The folder type is only a view of the page and is gone after a restart | The unified mode used to decide the target for folder rows too | `F:aFolderTypeWrittenToALibraryReachesItsComics` `F:folderTypeAtReadsTheStoredTypeOfTheRow` `M` `D:0001` |
| Y8 | The type menu of the pinned All libraries entry is offered only while the unified list is the page on screen; the other pages of every library offer the type of each library, not a type of the page | The pinned entry shows View this page as... on a page of library cards and choosing a type changes nothing | A type menu that closed without writing on the path-tree and All directories pages of every library | `M` `D:0001` |
| Y9 | A type written to a library or to a folder is shown by the comics already on screen | The list keeps the old type until the page is read again or the app restarts | A library type that only showed up after reopening the page | `F:aTypeWrittenToTheLibraryRefreshesItsComics` `M` |

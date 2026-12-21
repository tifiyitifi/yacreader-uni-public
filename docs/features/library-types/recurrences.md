# Comic types of a library - recurrences

The symptoms that have come back and the couplings that let them back in.

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| Setting a library's type lasts only for the session | The menu is shared by every sidebar entry, so it falls back to asking only whether the window is in unified mode | Y1, Y3, `D:0001` |
| The type menu checks nothing, or the wrong type | The check is set only when the submenu opens, and its source has to be the clicked entry, not the loaded library | Y3, `D:0001` |
| A page-level type silently becomes a write to every library | The permanent write and the view override are two different entries of the same menu | Y2, Y4 |
| The page override has no entry of its own | The override belongs to the pinned All libraries entry, which has to carry the menu rather than borrowing a library's | Y6, `D:0001` |
| A folder only shows the page view | The mode is not the target: a folder writes to the library that holds it on every page | Y7, `D:0001` |
| The setting looks lost because the reader keeps its own manga switch | A library type must not be stored in the reader's `DOUBLE_MANGA_PAGE` setting | Y1, design.md |
| A type menu closes without writing anything | The pinned entry kept one menu for the page and for the pages of every library; the page override only exists on the unified list | Y8, `D:0001` |
| A written type only appears after reopening the page | The models on screen kept the type they were loaded with; only the tree was told, not the comics | Y9, design.md |
| A folder menu writes the folder the content is on instead of the one that was clicked | The panel borrowed the shared current-folder actions instead of building the menu for its own row | Y7, design.md |

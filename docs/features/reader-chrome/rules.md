# Reader chrome - rule register

One row per case the feature has to get right. A rule that is not listed here is
not a rule: it is a side effect nobody has named yet.

Columns:

- **Evidence** - what has to show the behaviour is allowed.
- **Behaviour** - what the feature must do. Normative; `design.md` has the
  invariants behind it.
- **Why** - the complaint or commit that made this a rule.
- **Coverage** - where the rule is held:
  - `F:<slot>` - a fixture of that name exists in `tests/` and fails if the
    rule is broken.
  - `C` - only a real book corpus can show it; see `testing.md`.
  - `M` - needs a human looking at a real page.
  - `-:<reason>` - deliberately unheld, with the reason.

## F - the page information label

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| F1 | A comic opened from an archive or a folder | The second line is the page file's base name only (`page12.png`), with no directory and no archive separator | The first request: the reader wants the file of this page, not its path inside the book | `F:thePageHeaderNamesThePageFile` `D:0001` |
| F2 | A folder comic and an archive comic | Both name their pages: the image file of the folder, the archive entry of the archive; a PDF names nothing and keeps one line | A PDF renders one document, and a second empty line would move the label for nothing | `F:comic_first_page_test:namesFolderPagesByTheirFiles`, `F:comic_first_page_test:namesArchivePagesByTheirEntries` `D:0001` |
| F3 | A page turn, a continuous scroll, a webtoon slice, a joined spread, a double page | The line names the page(s) on screen: the reading page of a continuous scroll, the source page of a slice, both files of a pair | The label is part of the page, so it cannot lag behind the page | `F:thePageHeaderNamesThePageFile` |
| F4 | A very long entry name | The line is elided in the middle and never wraps; the label stays in its corner | The label is one unwrapped line by design, and a long name would cover the artwork | `M` |

## F - the go-to window

| ID | Evidence | Behaviour | Why | Coverage |
| --- | --- | --- | --- | --- |
| F5 | `G` pressed, nothing remembered | The page number field has the focus, not the relative step | The first field was the step; a reader who wants a page had to move first | `F:theGoToWindowOpensOnItsDefaultField` `D:0002` |
| F6 | *Remember the focused jump* checked | The window opens on the field the reader used last; unchecked, the Options default is used, and a stored last field is kept but ignored | Remembering is the reader's choice, and unchecking must not forget the answer | `F:aRememberedFieldIsTheOneThatOpens` `D:0002` |
| F7 | The relative step field | `+` and Enter jump to the higher page number, `-` to the lower one; the two buttons read `Lower page number` / `Higher page number` in both go-to windows | The same idea had two wordings, and Enter had to have one direction | `F:goToDialogsJumpByAKeyboardStep` `D:0002` |
| F8 | The page field empty, Enter pressed | It jumps by the default step to the higher page, exactly like `+` in the step field | The page field opens first; a silent Enter would read as a broken window | `F:goToDialogsJumpByAKeyboardStep` `D:0002` |
| F9 | *Keep this window open after a jump* checked | A page or relative jump leaves the window open with the field that asked selected; unchecked, any jump closes it | The request: several jumps without reopening the window | `F:aJumpThatKeepsTheWindowOpenIsReadyForTheNext` `D:0002` |
| F10 | The help block | It folds and unfolds by its header, starts expanded, and the fold is remembered across openings | The request: read the explanation once, then keep only the controls and the two checkboxes | `F:theGoToHelpRemembersItsFold` `D:0002` |
| F11 | Options, *Go To window opens on* | The combo chooses the default field (page number or relative jump), stored as `READER_GOTO_DEFAULT_FIELD` | The default belongs to the reader, not to one opening | `F:aGoToWindowDefaultIsChosenInOptions` `D:0002` |
| F12 | Tab in the go-to window | It walks page field, step, lower, higher, keep open, remember, help, Go To, Close; no button is a default button | A default button fired a second jump on Enter, and the visible order is the one the hint promises | `F:goToDialogsJumpByAKeyboardStep`, `F:aJumpThatKeepsTheWindowOpenIsReadyForTheNext` `D:0002` |

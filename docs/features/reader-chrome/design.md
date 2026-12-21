# Reader chrome - design

## The page name

The name of a page is known when the book is loaded and never again:

```
Comic::process()            FileComic: the archive entry of each page, in reading order
                            FolderComic: the image file of each page
        |
        v
Comic::_pageFileNames       one QString per page, empty for a PDF
        |
Comic::pageFileName(page)
        |
        v
Render::pageFileName(page)  the open comic, null-safe
        |
        v
Viewer::updateInformation()  base name, both pages of a pair, second line
        |
        v
PageLabelWidget             two QLabels, one style, the second hidden when empty
```

Invariants:

- **The view never lists the source.** The archive directory is read once by the
  loader, which already builds the page list. A `CompressedArchive::getFileNames()`
  in the label would read the directory on every page turn.
- **The loader keeps the archive's name, the display keeps the file.** An archive
  entry can carry a directory (`book/page1.png`); the stored name keeps it (with
  `/` on every platform), and the label shows only the last component.
- **A pair names two files.** The paged reader asks `currentPageIsDoublePage()`,
  which is true for a double page and for a joined spread in single page mode;
  the second name is the next source page. Continuous scroll names the reading
  page only: its joined second half is hidden and not identifiable as a pair.
- **A PDF has no per-page name.** The PDF backend renders one document, so the
  list stays empty and the second label stays hidden.
- **One style.** Both labels are covered by the widget's single
  `theme.infoLabelQSS`; a second stylesheet would have to be added to every
  theme.

## The go-to window

The window has two fields and a set of remembered answers:

| Setting | Default | Meaning |
| --- | --- | --- |
| `READER_GOTO_DEFAULT_FIELD` | 0 | The field to open on: 0 page number, 1 relative jump |
| `READER_GOTO_REMEMBER_FIELD` | false | Open on the last field instead of the default |
| `READER_GOTO_LAST_FIELD` | -1 | The field used last; kept when remembering is off |
| `READER_GOTO_KEEP_OPEN` | false | Leave the window open after a jump |
| `READER_GOTO_HELP_COLLAPSED` | false | The help block is folded |

The opening field is `LAST_FIELD` when remembering is on and an answer exists,
otherwise `DEFAULT_FIELD`. The last field is written when a jump is asked from a
field, or when the window closes, but only while remembering is on. Turning the
checkbox off therefore keeps the stored answer for the next time it is turned on.

`jumpRelative(step, field)` carries the field explicitly instead of reading
`focusWidget()`: the focus event of a programmatic `setFocus()` may be delivered
after the key that follows it. The field is also what the kept-open window
focuses again, with its text selected.

The relative row has no direction state: the two buttons are the directions, and
the step field's `+` / Enter / `-` are their keyboard. An empty page field on
Enter takes the same higher-page jump, because a validated empty line edit does
not emit `returnPressed`.

No button in the window is a default button (`setAutoDefault(false)` on all of
them). With one, Enter in a field fired the first auto-default button (a second,
opposite jump) before the field's own handler. The member named `accept` that
used to shadow `QDialog::accept()` is now `goToButton`.

The help block is a checkable `QToolButton` with an arrow and a wrapped
`QLabel`; the button's state is the setting, so the fold is the same on every
opening.

## Boundaries

- `WebtoonGoToDialog` keeps its own behaviour (one field per unit, remembered
  unit, closes on a jump). Only its two button strings are shared.
- `PageLabelWidget` is used by the reader only; the library has its own labels.

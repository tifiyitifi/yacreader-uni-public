# Reader chrome

The surfaces that frame a page without being the page: the information label in
the corner, and the go-to window `G` opens. Both answer "where am I" or "where do
I want to be", and both are the same in a paged comic, a continuous scroll, a
sliced webtoon and a joined spread.

Build, packaging and release notes live in `INSTALL.md`, `AGENTS.md` and
`CHANGELOG.md`, not here.

## What is here

| Path | Holds | How it is maintained |
| --- | --- | --- |
| `design.md` | The current truth: where a page's name comes from, and the state of the go-to window | Rewritten in place; only one version exists |
| `rules.md` | The case register: one row per rule the feature must hold, with the fixture that holds it | Edited in place; a rule that stops being true is superseded, not deleted |
| `recurrences.md` | The complaints that return (R) and the couplings (C) that make one fix break another | Edited in place; a row is added when a defect comes back a second time |
| `decisions/` | One record per decision that changed *what counts as correct* | Append-only; a superseded record keeps its text and gains a pointer |
| `testing.md` | The gates: fixtures, the reader, the eye; how to run each | Edited in place |

## What the reader sees

- **The information label names the page's file.** Under the page number (and
  the time, when it is on) the label shows the name of the file the page came
  from: `page12.png` for an archive entry or a folder image. A PDF has no such
  name and keeps one line.
- **The name follows the page.** Turning the page, scrolling a continuous
  comic, slicing a webtoon or showing a joined spread updates the line; a
  double page names both files.
- **`G` opens on the page field.** The page number is the first field, and
  Options chooses whether it is the page number or the relative jump; with
  *Remember the focused jump* the window opens on the field used last.
- **Tab walks the window.** From the page field to the step, from the step to
  the two direction buttons, the two checkboxes and the buttons.
- **The relative jump goes both ways.** `+` or Enter goes to the higher page
  number, `-` to the lower one, and an empty page field on Enter does the same
  as `+`.
- **A jump can keep the window open.** *Keep this window open after a jump*
  leaves the field ready for the next one, so a reader can walk a book in one
  window.
- **The help folds.** The short explanation at the bottom folds away and stays
  folded; the controls and the two checkboxes remain.

## What is not here yet

- The webtoon go-to window keeps its own behaviour: it still closes on a jump
  and remembers its unit on its own. Only its button wording is shared with
  this window.
- The information label does not name the source of a PDF page, because a PDF
  has no per-page file name.

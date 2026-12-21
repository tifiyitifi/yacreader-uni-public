# Page operations

The orientation of a page that is not a webtoon slice: a page manga, a spread,
a webtoon read as whole pages. A slice of a webtoon keeps its own mark in the
webtoon state, so this feature owns the fallback and the ordinary page.

Build, packaging and release notes live in `INSTALL.md`, `AGENTS.md` and
`CHANGELOG.md`, not here.

## What is here

| Path | Holds | How it is maintained |
| --- | --- | --- |
| `design.md` | The current truth: the page map, the read order, the slice fallback and the two stores | Rewritten in place; only one version exists |
| `rules.md` | The case register: one row per rule the feature must hold, with the fixture that holds it | Edited in place; a rule that stops being true is superseded, not deleted |
| `recurrences.md` | The complaints that return (R) and the couplings (C) that make one fix break another | Edited in place; a row is added when a defect comes back a second time |
| `decisions/` | One record per decision that changed *what counts as correct* | Append-only; a superseded record keeps its text and gains a pointer |
| `testing.md` | The gates: fixtures, the reader, the eye; how to run each | Edited in place |

## What the reader sees

- **Rotate any page.** The View menu's *Rotate this page* now works on a page
  manga, a spread and a webtoon read as whole pages, not only on a webtoon
  slice. The webtoon window's orientation buttons still work where they appear.
- **The turn belongs to the page.** Turning page 3 and reopening the book shows
  page 3 turned; the other pages are as they were drawn.
- **A spread is one picture.** Turning it turns both file pages, so the pair
  does not come back half turned.
- **A slice keeps its own mark.** A slice turned inside the processing mode
  stays with the cut data, as before. A slice without a mark follows the
  orientation of the file page it is cut from.
- **Reset turns it back.** Putting the page upright again removes the stored
  row; nothing is left to reapply on the next opening.

## What is not here yet

- The single-page operations panel (the tool window's Page block for an
  ordinary book) and the split/join actions of that block. The orientation is
  reachable from the View menu; the block comes with the page-operations tool.
- Locking the orientation while the manual cut or the OCR capture owns the
  pointer. The rules say how it must behave; the lock lands with the capture
  work.

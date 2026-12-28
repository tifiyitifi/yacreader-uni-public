# Floating panels

Feature documentation for the panels the reader floats over the page: the one
tool window that holds the reader's tools as sections, the sections themselves,
and the base every panel — the note, the capture workspace, the scan report —
shares for its place, its size and its fade.

Build, packaging and release notes live in `INSTALL.md`, `AGENTS.md` and
`CHANGELOG.md`, not here.

## What is here

| Path | Holds | How it is maintained |
| --- | --- | --- |
| `design.md` | The current truth: the base panel, the anchors, the drag steps, the sections and the window that hosts them | Rewritten in place; only one version exists |
| `rules.md` | The case register: one row per rule the feature must hold, with the fixture that holds it | Edited in place; a rule that stops being true is superseded, not deleted |
| `recurrences.md` | The complaints that return (R) and the couplings (C) that make one fix break another | Edited in place; a row is added when a defect comes back a second time |
| `decisions/` | One record per decision that changed *what counts as correct* | Append-only; a superseded record keeps its text and gains a pointer |
| `testing.md` | The gates: fixtures, the reader, the eye; how to run each | Edited in place |

The commit history is not reproduced here. A rule that is no longer true is
explained by the decision that replaced it.

## What the reader sees

- **One tool window per reading pane.** The window sits over the page, is dragged
  by its title bar, resized from its corner, and folded to let the page through.
  It holds the reader's tools either as sections (a title bar, a fold arrow and
  the controls the section carries) or as one grouped surface (the webtoon tools,
  `X30`/`X32`). A page manga puts its cross-page tools in the same window as a
  second page of that surface, brought up by the scan itself (`X33`), and plain
  browsing has no window.
- **A section is folded, not closed, by its arrow.** Double-clicking a section
  title folds it too. A folded section shows only its title, and stays folded the
  next time the reader opens a book.
- **A section is dragged by its title.** While it is dragged, a line shows where
  it would land; dropping it there reorders the window. A cancelled drag puts it
  back, and Escape abandons it from anywhere.
- **A section can be pulled out of the window.** Dragged past the window's edge
  and let go, it becomes a window of its own; dropped on another window, it joins
  that window at the line. A window with one section is dragged by its own title
  bar and comes back on the next opening.
- **The window is the one that moves.** Dragging the window's own title bar moves
  the window; dragging a section title reorders the section.
- **View → Panels names every block.** Each section has a ticked entry and a key
  (Ctrl+Alt+1–5), so a block turned off, or a window closed, comes back from the
  menu. Reset panel layout (Ctrl+Alt+0) puts every torn-off section back where it
  started, in the default order, unfolded, and the window back at its default
  place.
- **Where a panel was is where it comes back.** A window of another size keeps a
  panel in the same relative place, and a panel is never left out of the reader's
  reach.
- **The window scrolls its sections, not their fields.** A wheel over an unfocused
  spin box, combo box or slider inside a section scrolls the window and leaves
  the value alone. Click into the field and the wheel changes it as usual.
- **The window follows the reader theme.** A light theme gives it a light sheet
  with dark text, a dark theme the other way round, and the page still shows
  faintly through the glass. The system's own palette does not leak into it.

## What is not here yet

The webtoon tools are the first sections of the window: Page, Cut, View,
History and Settings. The spread scan panel and the cut preview panel are moved
in by the changes that follow. The note and the capture workspace keep a window
of their own by design: one follows the page, the other is a task surface, and
neither is a tool the reader stacks.

## Known limitations

- The section entries belong to the webtoon tool window for now. When the scan
  and plan panels move into the window, their blocks get entries of their own.
- The panels that predate this feature keep their own place keys until they are
  moved; the layout reset covers this feature's namespace only.

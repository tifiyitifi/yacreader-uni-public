# Page cut

Feature documentation for cutting a comic into a new file: the cut mode and its
page rail, the in/out ranges and removal marks, the three rules, the writer, the
copy that takes the record of its original, and the window that walks a copy
against it page by page.

Build, packaging and release notes live in `INSTALL.md`, `AGENTS.md` and
`CHANGELOG.md`, not here.

The save panel scrolls on a short window; the wheel over its unfocused copy list
scrolls the panel and leaves the chosen copy alone.

## What is here

| Path | Holds | How it is maintained |
| --- | --- | --- |
| `design.md` | The current truth: the plan model, the modes, the save flow, alignment, verification and inheritance | Rewritten in place; only one version exists |
| `rules.md` | The case register: one row per rule the feature must hold, with the fixture that holds it | Edited in place; a rule that stops being true is superseded, not deleted |
| `recurrences.md` | The complaints that return (R) and the couplings (C) that make one fix break another | Edited in place; a row is added when a defect comes back a second time |
| `decisions/` | One record per decision that changed *what counts as correct* | Append-only; a superseded record keeps its text and gains a pointer |
| `testing.md` | The gates: fixtures, a real book, the eye; how to run each | Edited in place |

The commit history is not reproduced here. A rule that is no longer true is
explained by the decision that replaced it.

## Known limitations

- The writer cannot produce a PDF, an EPUB or a folder comic. Those sources keep
  the save button off, and the dialog says why; only zip containers are written,
  and a readable non-zip archive is repacked as `.cbz`. This is a scope
  decision, not a missing branch:
  `decisions/0014-pdf-epub-and-folder-writing-are-out-of-scope.md`.
- A saved copy inherits the record of its original, not its reading history: the
  copy starts unread
  (`decisions/0005-the-copy-inherits-the-record-not-the-history.md`).
- The bottom page flow belongs to the reader (upstream), not to the cutter. The
  cutter's own map is the vertical page rail above it.
- Removing a segment has no default key. It is on the Remove tile, the row's
  minus and the row's menu; the split key is `Insert`.
- A sliced webtoon can be cut on the virtual pages the reader is browsing. The
  copy is composed from the bands and written as PNG entries, so it is a new
  comic: it is not offered for the byte-for-byte pair window. Its plan is a
  session plan and is not stored in `cut_plan` in v1; the file-page plan keeps
  its row. See `decisions/0015-cut-mode-edits-the-sliced-page-set.md`.

## Versions

- `DB_VERSION 10.10.3` adds `cut_plan` and `cut_copy`; the tables are created
  for a new library and for every upgrade from `10.10.2`.
- The writer copies page bytes without re-encoding. A `.cbz` or `.zip` source
  keeps its suffix; a `.cbr`, `.rar`, `.cb7`, `.7z`, `.cbt`, `.tar` or `.arj`
  source leaves as a `.cbz`.
- `kSlicingVersion` belongs to the webtoon cutter and is not involved here.

## Local material

Real libraries, copies, screenshots and pairing scripts stay outside the
repository, under `.ai_tmp/local_text/page-cut/`. The register refers to
fixtures by name; a tracked fixture never carries a real title, a real path or a
real page number.

## Reading order

Start with `design.md` for the model, then `rules.md` for what has to hold.
`testing.md` says how to check a change; `recurrences.md` says what tends to
break when a rule is touched.

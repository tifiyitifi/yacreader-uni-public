# Webtoon page slicing

Feature-oriented documentation for the webtoon reader: how a long strip is
measured, where it is allowed to be cut, and how that decision is verified.

This directory documents **the feature**. Build, packaging and release notes
live in `INSTALL.md`, `AGENTS.md` and `CHANGELOG.md`, not here.

## Status: maintenance (2026-11-29)

The cutting rules are at the versions in the table below (cutting 33, analysis
23, content 22). No new rule is planned; the rule register is closed to new
cases and open to defects. The six sampled books were last gated at 32; the 33
change was checked on the slicer suite and on the two books of the local corpus
that carry a stored measurement, where the 40 margin-only pages disappear and no
blocking counter rises (`D14`). The 23 change is the seam of `C11`: on the same
1825-page book it catches 11 of the 51 seams the reader joined by hand, at a cost
of one seam the reader left alone.

Two rounds were added after the rule register was closed, because they were
reader reports about the *storage* rather than the cutting rule, and neither
moves a cut:

- the cut data of a book can be written next to the book (I1–I27), and a table
  written by another run of the program is adopted instead of re-measured
  (I27, `decisions/0023`), which is what makes a `.ywc.json` portable;
- the sweep stopped waiting for a read that never delivered a page (H36–H39,
  `decisions/0020`–`0022`).

Four cases stay open, each with the reason it cannot be finished with the
measurements that exist:

| Case | Why it is open |
| --- | --- |
| B1, B5 (tail direction) | The direction is measured, but a tail's tip falls inside the balloon's own frame for 44–69 % of the balloons that have one, and a false balloon can grow a tail on a face. Ownership may only use a tip that lies outside its frame on the named side, within one page width; nothing reads the field yet. |
| B7 (several blocks in one frame) | Retried on 2026-11-18 with `frameInk` and rejected: a frame that holds several blocks is a merge of frames that touch or overlap, so every row of it lies inside some balloon's fill. `frameInk == 0` cannot tell the shared padding from the balloon's own white, and the overlays showed the blade cutting a bubble. |
| B13 (white balloon on white paper) | The same distinction: the measurement cannot separate a fill from the paper it sits on. It needs the field family B7 needs. |
| R7 (one evidence mask) | A refactor, not a rule; its own criterion is a byte-identical gate table. Nothing depends on it shipping. |

## What the reader sees

A long strip is recognised as one, measured, and cut into pages that are the
width of the file page and at most about twice as tall. The reader turns pages;
each turn is one drawing, not a fixed slice of the strip.

- The cuts are automatic. Nothing has to be switched on, and a book that is not
  a strip is never cut.
- A page is shown only once the page below it and the seams around it have been
  measured (I11). Until then the file page is shown whole and the panel says so;
  while the formal table has not reached the page on screen, a display-only
  provisional cut of that page and a few pages below may be shown instead
  (`H41`, `decisions/0029`); editing waits for the formal cut.
  Once shown, a page does not move when later pages measured.
- A blank band between two drawings is compressed to a margin; a blank the
  reader asks to keep is shown at full height.
- The **webtoon panel** carries the progress, the page settings (page height,
  smallest drawing, margin, blank mode), the orientation of the current page, a
  jump dialog for file pages and virtual pages, and the history of the reader's
  own edits.
- The reader's own layer is separate from the automatic table: a line drawn on a
  page, a range dropped, a machine cut disabled, a band kept, a fold taken apart
  (`docs/features/webtoon-processing/`). It outlives a cutting-rule change, and
  it is applied after the automatic table, so a book without marks keeps the
  table it had byte for byte.
- The **processing mode** shows the whole source page with the cut lines and
  lets the reader edit them; the reading view stays one slice per page.
- The cut data is written next to the book by default (`book-a.cbz.ywc.json`)
  or in the library database, and a file that already carries a finished table
  opens on another machine without measuring the book again.

The follow-up that would reopen B7/B13 is a row-level measurement of the fill's
column extent plus the relation between neighbouring frames, not another
threshold on `frameInk`. Until then, a new cut rule has to find its evidence in
the fields listed above.

Manual cuts, manual joins and rotations are a **separate, deferred phase**. The
data model and the cutter already honour those marks; what is missing is the
panel interaction, not a measurement.

## What is here

| Path | Holds | How it is maintained |
| --- | --- | --- |
| `design.md` | The current truth: evidence layers, invariants, cut priority, parameters | Rewritten in place; only one version exists |
| `rules.md` | The rule register: one row per case the slicer must get right, with the fixture that holds it | Edited in place; a rule that stops being true is superseded, not deleted |
| `recurrences.md` | The complaints that return (R1–R20) and the couplings that make one fix break another (C1–C10) | Edited in place; a row is added when a defect comes back a second time |
| `decisions/` | One record per decision that changed *what counts as evidence* | Append-only; a superseded record keeps its text and gains a pointer |
| `testing.md` | The three gates and how to run them | Edited in place |

The commit history is not reproduced here. A rule that is no longer true is
explained by the decision record that replaced it; the change itself is in
`git log` on `YACReader/webtoon/`.

## Versions this describes

| Version | Where it lives | Bumped when |
| --- | --- | --- |
| `kAnalysisVersion` 24 | `webtoon_detector.h` | the measurement changes; every book is re-measured |
| `kContentVersion` 22 | `webtoon_state.h` | the measurement blob layout changes |
| `kBackgroundVersion` 2 | `webtoon_state.cpp` | the kept-colour layout changes |
| `kSlicingVersion` 36 | `webtoon_state.h` | only a cutting rule changes; every book is re-cut |
| `kUserCutVersion` 3 | `webtoon_user_layer.h` | the reader's own lines, dropped ranges, disabled machine cuts, kept bands or fold dismantles change meaning or layout |
| `DB_VERSION` 10.10.8 | `common/yacreader_global.h` | the library schema changes |

One commit bumps one version. A `kSlicingVersion` bump states what re-cutting
discards (manual cuts, manual joins).

## Real books, pages and paths

Tracked files never carry a real comic title, file name, page number or local
path. The golden set — book code, file page, row range, expected verdict — is
**data**, kept outside the repository:

```
.ai_tmp/webtoon-data/index.json   # id -> { book, file page, rows, expected, why }
.ai_tmp/webtoon-data/books.json   # book code -> local path (the only place a path appears)
.ai_tmp/webtoon-data/shots/       # screenshots taken on this machine
```

`rules.md` and `testing.md` refer to golden entries by id (`G1`…). A reader
without that directory still gets the whole rule; they only lose the ability to
re-open the exact page.

A `Why` cell in `rules.md` and a `Source` cell in `recurrences.md` open with the
report id and the commit a case came from (`101415`, `13405707`), then the
sentence that explains it. The report id is internal to this fork and is not
reproducible outside it; the commit is in `git log`. Neither carries a page
number or a real title — those stay in `.ai_tmp/`.

## Reading order

- Changing a cut rule: `rules.md` for the case, `recurrences.md` for the
  complaint it belongs to and the coupling it will touch, `decisions/` for why
  the last attempt at it was rejected, then `design.md` for the invariants it
  must not break.
- Verifying a change: `testing.md`.
- Seeing what a real book does: `.ai_tmp/webtoon-data/`.

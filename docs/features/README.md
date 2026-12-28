# Feature documents

Eighteen features are documented here, each with the same five-part shape: what the
reader sees, what the code must do, why it was decided that way, how it is
checked, and what has come back. This file is the way in: it names the
boundaries, the id spaces, which document owns which sentence, and the order a
change is made in.

## The eighteen features

| Directory | Feature | Register prefix |
| --- | --- | --- |
| `page-cut/` | The cutting plan of an ordinary page: the plan store, the page rail, ranges and removal marks, the pair window, the writer | `P`, `M`, `S`, `R`, `C`, `E`, `K`, `L`, `V`, `T` |
| `webtoon-slicing/` | The automatic cut of a webtoon strip: evidence, boundaries, compression, the stored cut data | `A`–`E`, `G`, `H`, `I` (no `F`) |
| `webtoon-processing/` | The reader's processing mode: the source strip, the manual cut, the whole page, the page flow, the histories | `W` |
| `panels/` | The floating surfaces: the tool window, its sections, and the base every panel shares for its place, its size and its fade | `X` |
| `page-ops/` | The orientation of a page that is not a webtoon slice, and where it is kept: the library row, the JSON fallback, the spread and the slice fallback | `O` |
| `ocr/` | The reader's recognition surfaces: the capture workspace and the note over a page the reader turned | `N` |
| `library-types/` | The reading type of a library, its menu, the write to its database and the All libraries page override | `Y` |
| `compare/` | The reader's side-by-side view of two comics: the two panes, the link, the swap, the overlay and the tools | `B` |
| `compare-dupl/` | Duplicate-page detection inside a comparison: the run, the pairs, the marks, the table and the merge | `Q` |
| `spread-join/` | Joining the two scanned halves of a manga spread: the detection, the stored scan, the manual verdicts, the grouping and the composed page | `J` |
| `trash/` | The comics a library forgot: the store, the Trash page of every library, its restore-directory tree, and the state of a page that is still being read | `Z` |
| `missing-comics/` | A comic whose file is gone: the four states, the read-only check, and the two manual repair buttons | `U` |
| `library-locate/` | The reader's Locate in library: the request across the two processes, the folder, the selection and the blue frame | `D` |
| `reader-chrome/` | The reader's chrome: the page information label that names the page's file, and the go-to window `G` opens | `F` |
| `random-comic/` | The random jump: the reading-state weights, recent-update boost, random-pick history, the uniform mode and the shared preference | `R` |
| `reader-display/` | The basic display rules stored in the reader's ini: enlarging, single-page covers, book fold shadow and the scaling method, with their library Options page | `E` |
| `reader-preferences/` | The remaining general reader preferences in the same ini: display time, history side, magnifying glass, scrolling, mouse mode, Escape and Go To defaults, with their library Options page | `V` |
| `app-update/` | Checking the public fork release feed from About and Options: the tag decision, the shared daily record and the links to the release page | `A` |

The split matters at the seam: `webtoon-slicing` decides where a strip *may* be
cut and is measured once per book; `webtoon-processing` shows that table, lets
the reader replace it with marks of their own, and never edits the machine's
table. A change to a cutting rule belongs in the first; a change to what the
reader can do with the result belongs in the second.

## Ids

An id is unique **inside one register file**, not across the tree. `R1` is a
rule in `page-cut/` and a recurrence in `webtoon-slicing/`; `C1` is likewise
both a rule group there and a coupling here. A reference therefore always names
its document (`page-cut/rules.md`, `webtoon-processing/decisions/0031`) or its
directory.

Rule ids are never reused and never renumbered in place. A rule that stops being
true is superseded: its row keeps its id and gains a pointer. New rules take the
next free id, appended, so a citation in a commit message or an ADR keeps
meaning what it meant. The one move that has happened is the exception that
proves it: two groups of rows in the processing register shared `W32`–`W37`, and
the later group was moved to `W74`–`W79` when the checker started rejecting a
duplicate id. Nothing has been renumbered since.

The coverage tokens a row may carry, in the register's own words:

| Token | Means | Checked by |
| --- | --- | --- |
| `F:<suite>:<slot>` | that slot exists in `tests/<suite>/` and fails if the rule breaks | the rules script |
| `F:<slot>` | the same, for a slot name registered by exactly one suite; accepted for older rows | the rules script |
| `golden:<id>` | an entry of the local golden set; a real page somebody has looked at | the rules script, when the local set exists |
| `D:<nnnn>` | the decision record that governs the row, in this feature's `decisions/` | the rules script |
| `C` | only a real-book corpus can show it | not machined |
| `M` | a human has to look at a real page | not machined |
| `-:<reason>` | deliberately unheld, with the reason stated | not machined |

A slot name is unique inside its suite, not across `tests/`: `page_edit_test`
and `webtoon_edit_history_test` both have `undoAndRedoWalkTheSteps`. A rule that
means one of them writes `F:page_edit_test:undoAndRedoWalkTheSteps`; a bare
`F:<slot>` still resolves when only one suite registers that name, and the
checker reports it as `AMBIGUOUS` when several do. Prefer the qualified form for
any name two suites carry.

`recurrences.md` has a `Held by` column, and it is not one of these tokens. The
slicing and processing registers write rule ids there, and the checker resolves
every rule-id-shaped token in it against that register. The page-cut register
writes the fixture or the decision record that holds the symptom instead, which
its rules' `F:` tokens reach anyway; the checker ignores those names rather than
pretending to have checked them. A register may choose either form, but it says
which in its own file.

## Which document owns which sentence

One behaviour, one home. A second telling drifts, and then two documents
disagree about the same page.

| Document | Holds | Does not hold |
| --- | --- | --- |
| `README.md` | what the reader sees and can do, in their words | mechanism, ids, thresholds |
| `rules.md` | the normative statement: one row per case, with its failure shape, source and coverage | how it is implemented |
| `design.md` | the mechanism, the invariants, the data flow, the state machines | a second copy of a rule, or the story of a round |
| `testing.md` | the suites, how to run them, the manual check | a list of case names, which the register already carries |
| `recurrences.md` | the symptoms that came back, and the couplings that make a fix break something else | a rule, or a decision |
| `decisions/` | why the shape is what it is, the options that were rejected | a rule statement, which the register carries |

When a sentence moves, it moves: it is not copied. If two documents need it,
one links to the other.

## The order a change is made in

A change is not "implement, then document". It is:

1. **A row in the register.** Id, the behaviour as a sentence, how it can fail,
   where it comes from (a report id, a commit, a decision). If the row cannot be
   written, the behaviour is not yet understood.
2. **A fixture that fails.** The slot is named by the row and written in
   behaviour terms, as the existing suites do (`aLineSplitsThePage`, not
   `testCut`). Run it, watch it fail for the reason the row gives. The slot goes
   in a `slots:` section of a `QTest` class, which is what the rules script
   resolves; name it `F:<suite>:<slot>` when another suite has the same slot.
3. **The implementation**, until the fixture passes.
4. **The rest of the surfaces, in the same commit:** `README.md` if the reader
   sees it, `design.md` if the mechanism moved, the panel help and the reader's
   feature guide (`YACReader/feature_guide.cpp`) if a user-visible feature or
   key was added, and the translations those strings need. `testing.md` only
   changes when a suite appears or the manual check changes.
5. **The checks.** Both scripts below, and the suites that the row names.

A fixture may carry one leading comment saying what it assumes and what it
asserts, in the Given / When / Then shape, when the slot name alone leaves the
setup unclear:

```cpp
// Given a page cut at row 400, When the reader draws a line there,
// Then the automatic cut stays and no second line is stored.
void aLineOnAnExistingCutIsNotAdded() { ... }
```

That is the whole of the BDD here: behaviour-named slots and the register as the
executable example. No Gherkin, no step definitions, no second copy of the
scenarios in a non-code file.

## Checks

```powershell
scripts\check-webtoon-rules.ps1    # the registers, the slots they name, the decisions and recurrences they cite
scripts\check-local-paths.ps1      # no local path, title or page number in a tracked file
```

`scripts/install-git-hooks.ps1` puts the first behind `pre-commit`; the second is
already there. Both are expected green before a commit that touches a feature
document, a register or the suites.

The ordering here is deliberate: a machine checks what is mechanical (an id that
does not exist, a slot nobody wrote, a decision cited by a number that is not a
file, the same id twice in one register), and a person checks what is not (is
this the right rule, does the sentence say what the code does). A review that
has to remember to look for duplicates is a review that will one day forget.

## Reading order

`README.md` first, for what the feature is. Then `rules.md`, which is the
contract. `design.md` explains how the contract is met. `decisions/` explains
why the contract is that, and is only needed when a row surprises you.
`testing.md` is for running and for the manual pass. `recurrences.md` is the
part worth reading before changing a rule, because it says which fix has already
failed.

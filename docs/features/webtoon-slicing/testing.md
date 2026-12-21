# Webtoon slicing — testing

A cutting change is not finished until three gates agree. They answer different
questions and none of them replaces another.

| Gate | Question | Cost |
| --- | --- | --- |
| Fixtures (`ctest`) | does each named rule still hold, and does the whole suite still pass | seconds |
| Corpus (offline) | did the number of illegal cuts, raw blanks or over-limit pages move | minutes |
| Real page | does it look right on a book the rules were not tuned on | one book, by eye |

A change to how a *stored* table is read (I27) adds a fourth question, and it is
answered by fixtures rather than by eye: does the book open on the table it came
with, and is a table that cannot be proven equal refused? The two slots are
`aStoredTableIsAdoptedWithoutTheMeasurement` and `aTableOfAnotherRuleIsNotAdopted`,
both in `webtoon_sidecar_test`; the first must not wait for a measurement and the
second must not install a page.

## 1. Rule coverage

```
scripts\check-webtoon-rules.ps1
```

Parses `rules.md`, resolves every `F:<slot>` token against the test sources and
reports rules that claim a fixture nobody wrote. Exit code 1 means a row claims
coverage it does not have, or carries a bare `F`. Run it before committing a
rule change; it is not part of `ctest` because this fork does not spend CI
minutes on feature branches.

A row with no `F:` token is allowed, but it is unfalsified: nothing turns it
red. Prefer adding the fixture to writing the row.

The same run resolves every `decisions/0NNN` a document links to — a link to a
record nobody wrote fails — and compares the version table in `README.md` with
the constants. The five numbers are `kAnalysisVersion` and `kContentVersion` in
`webtoon_state.h`/`webtoon_detector.h`, `kBackgroundVersion` in
`webtoon_state.cpp`, `kSlicingVersion` in `webtoon_state.h` and `DB_VERSION` in
`common/yacreader_global.h`; the gate reads them, so a bump that forgets the
table is caught instead of being re-read by hand.

## 1b. The leak check

```
scripts\check-local-paths.ps1          # what is staged (or the working diff)
scripts\check-local-paths.ps1 -All     # audit every tracked file
scripts\check-local-paths.ps1 -Message # the message git just wrote
```

The repository is shared and may be published; this machine is not. Four shapes
fail the check: a local path, a measurement snapshot or cut table staged as a
file, a term from `.ai_tmp/local_text/deny-list.txt`, and a non-Latin title
immediately followed by a page number — the shape every leak found in this
feature so far had. A local path means a drive letter with a backslash **or a
forward slash** — the forward-slash form is what a Qt build prints — a UNC
share, or a home directory.

`-All` is the audit mode: a drive letter that is already committed (the CI paths
in `AGENTS.md`) is reported as a warning there, so the mode stays usable. A path
inside `tests/` is not a warning: the stand-in roots the script accepts
(`C:\work\library`, `C:/comics/a.cbz`) are what a fixture may use, and a real
path there fails like anywhere else. Run the default form before committing, and
`-Message` after `git commit` has written the message it is about to record —
the message is tracked text too.

The script is shared with the page-cut branch, so it also reads the staged file
names, the tool roots the build docs quote, and a leading `~/`. The merge of the
two versions, the public roots and the strict `tests/` rule are described in
`AGENTS.md` under "Commit gate".

The script must stay plain ASCII. Windows PowerShell 5.1 reads a `.ps1` without
a byte-order mark in the system code page, so a pattern containing a literal
non-ASCII character silently becomes a different pattern, and the check then
passes on everything. Every run begins with a self-test whose samples are built
at run time; if a pattern stops matching its sample the script exits with code 2
instead of reporting a green tree.

## 2. Fixtures

```
ctest --test-dir <build> -R "webtoon" --output-on-failure
```

`webtoon_slicer_test` is the register's teeth: one slot per named rule, plus the
accounting slots for origins, rejections and windows. `webtoon_corpus_test` runs
the gate counters (`webtoon_gate.h`) over a generated corpus: the same clean book
with white and black paper, a book with no measured blank, and the same book cut
twice. `webtoon_sidecar_test` holds the storage half of `rules.md` (section I).
`main_window_viewer_test` holds the reader-level contract (jump, publication,
joins, export). `aJoinKeepsACompressedBlankCompressed` and
`aJoinAcrossASeamKeepsThePaddingCompressed` hold D12 and D13 at the reader; 
`undoAfterAJoinDoesNotCrash` walks four joins, four undos and four redos under
the window. `aRunWaitingForItsCutIsNotCountedAsSliced` holds H40 on every
event-loop turn of an open: the numbering may not promise a slice the table
cannot show.

Writing a fixture:

- Assert the **invariant and the reported reason**, not a row number. A literal
  row number only proves the fixture's own arithmetic.
- Distinguish `Same`, `Different` and `Unknown` continuity; `Unknown` is "cannot
  prove these are two drawings", not "these are two drawings".
- Every fixture set needs at least two paper tones and one frame far taller than
  its balloon. Fixtures whose frames fit exactly are why the real pages failed.

### Property slots

Four slots drive random but reproducible pages through the real entry point and
assert what must hold for *any* page, not for a chosen one:

| Slot | Asserts |
| --- | --- |
| `propertyCutsNeverTouchInk` | no page edge falls on a row whose analysis cell carries ink |
| `propertySlicesTileThePage` | slices are ordered, non-overlapping, non-empty, and together with the dropped runs they cover the page exactly once |
| `propertyTheSameMeasurementCutsTheSameWay` | the same measurement cut twice is identical (I7) |
| `propertyTheInvertedPaperKeepsTheCuts` | the same page as black paper and as white paper is cut at the same rows |

The seed is a constant and is printed at the start of every run: a failure is
reproducible without being re-randomised into green.

They deliberately do **not** assert the page-height limit. Whether an over-limit
page was allowed to stay whole depends on the *absence* of a legal row, and that
is not a total function yet (see `design.md` §9). Writing that assertion now
would either pass for the wrong reason or fail on pages that are correct; the
named fixtures (`foldNeverLiftsAPageOverTheAspectLimit`,
`rejectionsExplainAPageLeftTall`) hold the limit until the candidate layer is
the single path.

If a property slot fails, the failure is a finding, not a test to relax: add a
row to `rules.md` (or a decision record if a judgement has to change) and fix
the code in its own commit.

## 3. Corpus gate

Needs the measurement of two real books, one per paper extreme — a black-paper
book with long black gaps and a white-paper one with long white gaps. Never run
the gate on one of them alone: a rule that helps one is routinely wrong for the
other.

The gate is driven by a **local harness**, not by a program in this repository.
It replays the cutter over a stored measurement: it reads a serialized state
snapshot (page sizes, band profiles, text boxes, row ink, seams, the cut table)
and calls `sliceRun`, so nothing is decoded and a rule change can be measured in
seconds. Its source, its binary and the snapshots live in `.ai_tmp/` and are
never committed — a snapshot is a whole book's structural measurement and an
output is a page's cut table.

The counters themselves are in the repository (`YACReader/webtoon/webtoon_gate.h`)
and `tests/webtoon_corpus_test` runs them on generated books in `ctest`: the
probe includes the same file, so a real-book run and CI cannot drift into two
implementations (H12). The generated corpus proves the counters are deterministic
and zero on a clean book; it does not replace the real books below. Its 24 fixed
seeds build 3–7 pages each, on white, black or coloured paper, with a narrow or a
wide blank and a line of type inside every drawing; the same seed is counted
twice and the blocking counters must stay zero.

What the document owns is the contract:

| Subcommand | In | Out |
| --- | --- | --- |
| `state` | snapshot, file page | candidates, the cut, the rejections for that page |
| `table` | snapshot | the whole cut table, one line per page |
| `gate` | snapshot | the counts below |
| `ink` | snapshot, file page | the row ink of that page |
| `dump` | snapshot, file page | the per-band profile of that page |
| `measure` | snapshot, page directory | a rebuilt measurement |
| `frames` | snapshot | every merged frame with its block count and the rows inside it that carry no fill ink |
| `overlay` | snapshot, file page, page image, directory | the gate's cuts and the merged frames drawn on that page |
| `tails` | snapshot, file page, page image, directory | each balloon's frame and its tail tip with the direction |
| `tailstats` | snapshot | how many tail tips lie inside their own frame, outside on the named side, or on another side |

`frames`, `overlay`, `tails` and `tailstats` are diagnostics added while B7 was
retried: they read the snapshot and draw on a page image, they never change a
counter, and no gate reads their output. They are kept because the next round on
B1/B5/B7/B13 needs the same view.

`table` and `gate` must agree on the page count of the same snapshot; when they
did not, the difference was the reader stopping early and not a cutting bug.
`scripts/check-local-paths.ps1` keeps a snapshot or a dump out of a commit.

The two snapshots in use describe the two test books, and they carry
`kAnalysisVersion`/`kContentVersion`: a bump to either makes them unreadable and
the numbers of the old runs stop being comparable. Re-export them, then record
the new baseline in `gate/` with the new versions.

The numbers, in the order `gate` prints them:

| Metric | Counts | Judged as |
| --- | --- | --- |
| `pages`, `boundaries` | virtual pages and page edges | shape: a jump means the run structure moved, not that a rule improved |
| `m1a` | edges that split a stroke — the blade row and the row above it fall in the same analysis row, that row carries ink, and the blade is not on a frame edge | **blocking**: 0 |
| `m1b` | edges with ink inside the pad the slicer keeps around them: a shave one analysis row out | must not rise |
| `m12` | edges with ink on a drawn frame or balloon outline, where the line stays whole on one side | must not rise: a page turn at a frame's edge, not a split stroke |
| `m2` | rows in the middle of a measured blank still shown | **blocking**: 0 in Compress |
| `m2b` | the same for a flat run the measurement never called a blank | must not rise; this is where a low `bandDrift` hides a blank |
| `m3` | visible height over the limit | never blocks alone: a rise needs a sentence saying "more conservative page" or "missed cut" |
| `m5` | edges inside a text block ± padding | **blocking**: 0 |
| `m5b` | edges with ink outside every text region | **blocking**: 0 |
| `m9` | edges inside one drawing (`Same`) with no evidence | **blocking**: 0 |
| `m10` | a measured blank a page crossed without cutting at, and that page's height | watch: "could have cut and did not" |
| `m10b` | the same for a band profile that never became a gap | watch: a rise here alone points at the band profile |
| `m11` | the same asked of row ink, in runs of at least three bands | watch: the row-ink counterpart of `m10b` |
| `strip` | slices under 48 rows that are not the first of a run | must not rise |
| `avg` | mean visible height | watch |

`m1a`, `m1b` and `m12` are three separate tests of the blade row, not one number
refined: the harness printed a single `m1` before the row-ink round and prints
these three now. Notes in `.ai_tmp/` that say `M1a` or `M12` mean the counters
above; the names are printed lower-case.

`m10`, `m10b` and `m11` are the only counters where a *lower* number is the goal
of a policy change: they say a place to cut existed and the cutter passed it.
They were added for the narrow-blank round and are not a gate yet.

Judgement: a rise in `m1a`, `m2`, `m5`, `m5b` or `m9` blocks the commit, and so
does a rise in `m1b`, `m12`, `m2b` or `strip` unless the commit explains which
pages moved and why. A rise in `m3` needs the sentence above. In Keep mode
`m2`/`m2b` are printed and not judged.

Record each run as `.ai_tmp/webtoon-data/gate/<date>-<kSlicingVersion>-<mode>-<slug>.md`
and diff it against the previous one. The record states the settings it ran
with: the harness defaults to `aspect 2.00`, while the snapshots were captured
with the reader's `1.90`, and the two disagree on the page count and on `m3`.
The results stay out of git because they name real pages; what the document
keeps is this contract and the judgement above. **A cut change without a
before/after pair of these numbers does not merge.**

## 4. Real page

Only a human can say whether a 5 px margin is enough and whether a blade looks
like it belongs where it is. Use the launcher for the build tree that contains
the change; a version bump re-cuts but does not re-measure, so if the old cuts
are still on screen, re-cut once from the panel.

Record the check as `book code / file page / reader page / expected / actual` in
the commit body. Add the entry to `.ai_tmp/webtoon-data/index.json` under the
next free golden id, never to a tracked file.

## 5. Commit discipline

One commit, one intent, one version bump. The body says: which layer changed
(measurement / evidence / policy / geometry), which invariants it touches, the
gate numbers before and after, and the pages looked at.

A change that relaxes "what counts as evidence" and a change that adds a rule
never share a commit: that combination cannot be bisected.

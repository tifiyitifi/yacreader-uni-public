# Webtoon slicing — what comes back

`rules.md` says what the cutter must do. This file says **how the rule set
fails**: the complaints that return, and the couplings that make fixing one of
them break another. It exists because the same dozen defects were fixed three or
four times each, and a fix that is not checked against this list has a habit of
being the next round's cause.

Two readings, and they are different:

- **R** — a symptom a reader can report. Each one has a mechanism, a rule that
  now holds it, and a condition under which it returns.
- **C** — a coupling: one input read by several subsystems, so a change aimed at
  one of them lands in all of them.

A change is not finished until it says which R it is about and which C it
touches. `decisions/` records the ones that needed a judgement, not a fix.

## R — the complaints that return

| ID | Symptom | Mechanism | Held by | Comes back if | Source |
| --- | --- | --- | --- | --- | --- |
| R1 | A page edge cuts through a drawing | "What counts as evidence" kept moving: a frame edge, a band statistic, or `!drawingContinues(row)` were each accepted as proof at some point | A5, A6, C4, G3, G4, H7, H8; `0001`, `0003` | Any rule produces an edge without passing admission, or a fallback exists for "the placement failed" | `21846d4f` first; `b86e326d`, `4fe9448e`, `7a9a1575`, `23430ddc` followed; 101416, 101417, 101501 |
| R2 | A page is left 2500 rows tall while a blank sits in it | "Must cut" and "must not cut into a drawing" are a pair; the policy swung between them at least four times | A1, A2, G14, C1; `0008` | Someone decides a page "has to" be cut, and the rule that said no is relaxed instead of the candidate list being widened | 101415 (`no-gap`); 101413 is the opposite |
| R3 | A blank is shown at full height after being compressed | Three separate paths bypass compression: the compress guard, the visible-range margin, and a restore of the rows the parent page dropped | D1, D2, D3, G12, H2; `0002` | Anything puts dropped rows back, or a guard that is not "is this blank" blocks compression | 101418 first; 101502 and 101503 are the same place |
| R4 | A cut lands inside a balloon, or shaves a line of type | Three different whites share one test: the page's paper, a balloon's fill, the white around it. On white paper they are numerically identical | B1, B13, G5, G13; `0005` | A rule decides "this is blank" from a whole-page share instead of the page's own tone plus ownership | `98054fe6`, `b86e326d`, `8e049fca`, `13f22223`, `23430ddc` |
| R5 | The balloon stays and the speaker leaves | Ownership needs the tail direction, and the measurement does not carry it; the guard can only protect `text ± padding` | B5, B1 (open: `design.md` §9) | A rule pretends a frame tells where the tail points | `13405707` first; 101414, 101501 |
| R6 | An over-long page is not cut, or a cut produces two slivers | Two forces in opposition, and they were never written down together: "a continuous drawing stays one page" vs "a page over the limit must be cut" | C1, C6, I6, D7; `0008` | The limit and the minimum panel are tuned separately, or either is read from raw rows instead of visible rows | 101413; `076b8bf6`, `3cac62f1`, `b86e326d` |
| R7 | "There is no blank, so it cannot be cut" — on a book that has plenty | `no-gap` is the most common rejection in the exported table. One book averaged 2104 visible rows against a 1600 limit (+31 %); the other sat at 1589/1600 | H1, C1, G14 | A blank has to be a measured `EmptyBand` to count, so a blank the band profile missed is invisible | no report id: a measurement of both books |
| R8 | Everything works on one book and inverts on the other | "Blank" was decided against white; on a black-paper book the paper share is 0 on every band, so no blank is ever blank | A7, A8, G10, H2; `0002` | Any rule asks "is this close to white" instead of "is this the page's tone" | no report id: the same measurement |
| R9 | A cut or a join the reader made is silently gone | A version change discards manual marks; only the manual cut carries a version, and nothing tells the reader | D8, G11, C7 | A rule bump ships without a count of what expired, join and kept colours are left without the same protection, or a merge re-cuts the pages it took over (H27, `decisions/0011`) | `6273c1d8`, `82fa5695`, `8e049fca` |
| R10 | Nobody can say why a page was cut, or not cut | The rejection enum had two values, so "why was this blank not used" (frame guard? padding? minimum panel?) was unanswerable | H3, H12, G15; `design.md` §I9 | A new rejection reason is added to the code without a value in the diagnostics | `82d1eb52` |
| R11 | A blade shaves type the detector never saw | Page edges were validated against detected text boxes only. Display type is routinely missed, and a box can be tighter than the glyph | G1, G2, I2′; `0003` | "No text box here" is accepted as "no ink here" | 101505 |
| R12 | Two drawings that could be joined are cut apart | `drawingContinues` is true only for `Same`, so a smooth drawing (`Unknown`) reads as "this is a boundary" | G3, G4, I1′; `0003` | `Unknown` is used as a synonym for `Different`, or a rule calls `!drawingContinues` | 101416, 101417; 101505 is the same class |
| R13 | A page the reader joined shows a white strip between its drawings, and the page it opens on is nothing but blank | The slicer's band was appended as it came. A re-cut that starts inside a compressed blank hands back the page's blank tail as a band, and a join stacks it between two drawings | D13, I12 | A band is appended without asking whether its rows are all blank, or the filter runs only in the join path | `2026-11-23`; no commit id |
| R14 | Opening a long strip takes minutes, and the page total grows while the reader waits | The sweep read each page from a second archive (on a solid one, from its start), decoded it once for the content and once for the seam, and ran on a single worker; every measured page far from the reader also re-cut the run | H33, `0016` | The sweep asks for its own bytes again, the shared analysis cache is removed, or the sweep tier goes back to one worker | `2026-11-23`; no commit id |
| R15 | A measured book opens with `Loading…` for half a minute and the window stops responding | The stored measurement was decoded value by value, and the pre-scan read pages ahead of the loader from a second archive; the cut is also rebuilt from the measurement on adoption, which is slow in a debug build | H34, `0017` | A profile loop goes back to `operator>>`, the pre-scan reads on demand, or opening speed is judged on the debug build | `2026-11-23`; no commit id |
| R16 | A book that has all its data stored opens slower than a book still being measured | The whole cut table was rebuilt on the GUI thread before the first paint; a partial book stopped at the first unmeasured page, a complete one cut every run | H35, `0018` | An open cuts more than the run on screen in one call, or the table is cut again from the entire book on adoption | `2026-11-23`; no commit id |
| R17 | The measurement sits at the same two counters for minutes, no file is written, and the reader's corrections exist only in the measurement cache | The content and seam sweeps wait for the loader and nothing restarts them at its end; an in-flight sweep job that never answers is never replaced; one page the loader never produced keeps `joinsComplete()` false for the session, and the store refuses every write until the whole book is measured | H36, `0019`; I20 | The sweeps stop being started by `imagesLoaded`, the watchdog interval is removed, or an unreadable pair is allowed to keep the table off the disk again | `2026-11-28`; no commit id |
| R18 | The window stays on "Reading the file" for minutes while the fan runs, and neither counter moves | An empty section is read as the whole archive, so the loader re-extracts the book once per empty half; `imagesLoaded` never arrives and the sweep is never kicked | H38, `0021` | `getAllData` treats an empty index list as "all", or `getSections` starts emitting empty halves that the backend reads again | `2026-11-28`; no commit id |
| R19 | A finished `.ywc.json` put next to the same book on another machine is ignored, and the book is measured again from the first page | The table the file carries was only ever an output: `stateFrom` dropped `Document::cuts`, `State` had no field for a table and `Render` had no entry point to install one, so the only way to the same table was the measurement, which is off by default and gated by another version | I27, I10, `0023` | The table is written but not installed, the adoption is keyed on `kAnalysisVersion`/`kContentVersion` instead of the slicing rule and the settings, or a band is allowed to leave its source page | `2026-11-29`; no commit id |
| R20 | A whole file page appears in the place of a slice, the numbering stays the same, and it heals by itself after a few turns | A run's slice count was kept beside its table. When the measurement completed, every table was emptied and cut again one budget slice per turn; a run the loop had not reached was empty while the numbering still promised its slices, and `PageRender` reads an empty band list as "the whole file page". The page on screen then showed the rows above and below the slice at once, squeezed into the viewport | The count is the table: `rebuildWebtoonNumbering` derives it, `sliceCountOf` reads the table, and a re-cut replaces a run's table instead of emptying it first (`webtoonRunRecutFromStart`) | H40, I11 | The budgeted re-cut drops a table before its replacement is ready, or `webtoonSliceCounts` is written somewhere other than the numbering pass | `2026-11-29`; no commit id |

## C — the couplings

A coupling is not a bug; it is why a bug is expensive. Each row names the shared
input, what reads it, and the shape of change that stops the coupling.

| ID | Shared input | Who reads it | Safe change | Source |
| --- | --- | --- | --- | --- |
| C1 | One "is this band one tone" test | cut eligibility, compressibility, the price of a frame row, the price of a row inside a frame | Split "is it blank" from "may it be dropped"; never let one function answer both | `b86e326d`, `3057252b` pulled the two ends of the chain |
| C2 | A text frame | text ownership, compression guard, row price, cut evidence, page-edge validation | Keep ownership only; the other four read `text ± padding` or a measured blank (`0001`) | `7a9a1575` took the frame out, `23430ddc` put it back |
| C3 | The compressed-run table | visible rows, page height, whether a row counts as a split, the restore path, margin placement | One output — the visible rows — and nothing else reads the table (`0002`) | `7a9a1575` left `appendRaw` alone; 101418 followed |
| C4 | Where a boundary is appended | page rule, dialogue separator, aspect step, seam, manual cut, each checking its own subset | Everything enters one `admit(row)`; a source only supplies `why` | no single report: the five sources were counted |
| C5 | Page height ← compression ← frame guard | A tall frame blocks compression, the page reads as over the limit, and the aspect rule cuts — inside the drawing | The compression guard is type and kept colour only (`0001`) | 101501 is the shape it produces |
| C6 | "The nearest legal row" | three implementations with three definitions of legal | One `placeCut`, with the others as aliases until they are deleted | `7a9a1575` and `23430ddc` each added a definition |
| C7 | A rule version | re-cut discards manual cuts; joins and kept colours have no equivalent protection | Every version bump states what it discards and offers a mapping (`D8`) | `8e049fca` |
| C8 | The cost of a measurement change | a full re-measure of both books, so new needs are guessed from the six existing statistics instead of measured | Batch the missing fields into one bump (`design.md` §9) | no report id: the cost of a re-measure |
| C9 | One row, one kind | an exclusive `rowKind` cannot hold a blank that also contains a balloon or type, so one fact is always lost | A mask of overlapping facts, read-only to the rules (`0009`) | no report id: the exclusive `rowKind` of v1 |
| C10 | What a stored table means | the sidecar writer, the reader that adopts it, the settings that cut it, and the rule that will cut it next time | Give the table its own validity key — the slicing version, the settings it was cut with, and the page sizes — and never borrow the measurement's versions for it; a table that cannot be proven equal is refused, not re-cut from a guess (`0023`) | `2026-11-29`: the table travelled with `kContentVersion`, so a measurement bump made a perfectly good table unreadable |

## The one sentence worth keeping

The module is not ten independent rules. It is **six statistics, one frame and
one table of blanks**, reinterpreted by ten rules in different ways. A commit
that "only changes one rule" is really changing how one of those eight shared
inputs is interpreted.

So: a new rule may add a **candidate**, never an **interpretation**; evidence may
only come from the measurement layer.

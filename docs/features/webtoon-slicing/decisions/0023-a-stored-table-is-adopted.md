# 0023 - A stored table is adopted, not recomputed

- Status: accepted
- Applies to: `Webtoon::State`, `Webtoon::Sidecar::stateFrom`,
  `Render::adoptWebtoonState`, `Render::webtoonSliceDocument`,
  `Viewer::updateWebtoonPanel`

## Context

`*.ywc.json` has carried the cut table since the sidecar round (`40da2bce`,
`0d85b86a`), and `webtoon_sidecar.cpp` reads it into `Document::cuts`. Nothing
consumed it: `stateFrom()` dropped the cuts, `State` had no field for a table,
and `Render` had no way to install one. The table was an **output** of a
measurement, never an **input**.

The measurement blob that could rebuild the same table is off by default (I19)
because it is 6–15 MB per book, and it is gated by `kAnalysisVersion` /
`kContentVersion` (I10). So a second machine that received a finished
`.ywc.json` got the page sizes, the seams and the reader's marks, and then
re-measured every page: on the reference 1825-page book that is about ten
minutes of fans, and the table it finally produced was byte-identical to the one
in the file it had just read.

That is the defect the reader reported on 2026-11-29: "I put the same cut data
next to the book on another machine and it did not read it".

The reason the table was left out was recorded, not forgotten: the sidecar round
listed "no blob → cut from the JSON table directly (a new `Render` entry point;
it conflicts most with the frozen row H25–H27, so it needs its own round)", and
the publish-once round left it as A1.

## Decision

A table written next to the book is installed as the table the reader sees, when
**the cut alone can tell it is still the same table**:

- `versions.slicing` equals `kSlicingVersion`;
- the settings the cut depends on equal the reader's (`maxPageAspect`,
  `minPanelAspect`, `dialogueOvershoot`, `gapMode`, `gapMarginMode`,
  `gapMarginPixels`, `gapMarginPercent`, `widthTolerance`);
- the pages of the file are the pages the file describes (count and sizes);
- every band lies inside its own source page, `0 <= top < bottom <= height`, and
  bands are in reading order;
- the table covers every virtual page of the book the runs build, with no page
  left over.

None of that mentions `kAnalysisVersion` or `kContentVersion`. Those say whether
the *measurement* can be decoded, and a table does not need the measurement: the
table is what the measurement was used for. A book cut by another build with the
same rule and the same settings reads exactly the same way, and re-measuring it
to arrive at the table already in the file is work with no result.

The table is installed into the run that owns it, with the frozen window at the
end of the run, so the cuts are **published on arrival** (I11) and nothing the
sweep later produces moves them. The measurement stays absent, and the sweep does
not start on its own: it starts when the reader asks for something the table
cannot answer — a settings change, a manual cut, or `Measure this comic again`.

A book that carries **both** a table and a measurement is cut from the
measurement. The measurement is the thing an edit can be applied to; the table is
only ever the answer to a question that has already been asked. So the adoption
above is for the book that travelled without its measurement, which is the
default (`WEBTOON_DATA_MEASUREMENT` is off) and the case the report was about.

The table is also an input of the file it came from: `webtoonSliceDocument`
writes it back unchanged, so opening a book does not rewrite it (I22).

## Consequences

- A finished `.ywc.json` opens on another machine in about the time it takes to
  read the file, with the page count and the bands it was written with, and the
  fan does not run. The measurement blob is no longer the price of moving a
  book: it is only the price of re-cutting one.
- `isWebtoonComplete()` keeps its meaning ("the measurement finished"). The new
  question, "is the table final", is `Render::isWebtoonCutTableFinal()`: every
  run has a table and nothing is pending. The panel's Ready line and the sidecar
  writer ask that question, not the measurement one.
- A table of another slicing version, another settings set, another page count or
  a table with a band outside its page is **not** adopted. The reader then falls
  back to the measurement path it uses today, and the panel says which of the two
  disagreed (the run is not silently re-cut from a table it cannot trust).
- A book whose table is adopted and whose measurement is absent cannot be
  re-cut. An edit that needs a new cut (a settings change, a manual line, a
  rotation that changes a boundary) asks for the measurement first and leaves the
  table on screen; it never cuts the book from the grid and calls it the reader's
  table (E6). Once the measurement has completed, the next open cuts from it and
  the table is no longer adopted.
- A database or cache still has no table. The portability the user asked for is
  the sidecar's, which is the default target (I13); a reader who keeps only the
  database keeps today's behaviour.
- A merge of two runs is still a merge (0011): the adopted pages of the absorbed
  run move onto the run that took it over, mapped by `webtoonRowOfPage`, and the
  merge alone re-cuts nothing.

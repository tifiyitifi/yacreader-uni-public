# 0052 - A seam join is a page boundary, not a seam measurement

Date: 2026-11-25
Status: accepted.

## Context

A reader joined the page above a file seam with the first page of the next file.
The join was stored as the reader's seam mark (`webtoonSeamOverrides = 1`), and
`buildWebtoonRuns()` read that mark as a seam that had changed after publication:
`changedPairs` cleared the whole run table and cut the merged run again from row
0. The joined seam changes the cut window of the file page above it, so the cut
regrouped that page's drawings: the thin strip that had been folded into the page
above moved into the joined page, and the page above lost it. Reopening the book
cut the merged run the same way, so the defect came back.

The reader's mark is not a new measurement. It says "these two pages are one
page"; the machine's answer for the seam itself is already stored beside it.
Treating the mark as a measurement makes the page above move, which is the same
defect 0051 removed for a join inside a run.

## Decision

- A seam the reader joined is a page boundary on the table. The slicer keeps
  cutting with the machine's seam answer (`webtoonCutSeams`), and
  `cutWebtoonRun()` cuts the merged run in segments split at the reader's joins,
  so every file page above a join is cut exactly as it was cut when it was a run
  of its own.
- After the cut, the lower table moves onto the upper run as before, and
  `Render::joinReaderSeamPage()` makes the two pages on screen one page: their own
  bands, the upper page's origin, and the same merge in the automatic table so a
  later rebuild from it keeps the join.
- Only a seam the *measurement* moved stays in `changedPairs` and may re-cut the
  run. A seam the reader joined is removed from that list; a seam the reader broke
  (`0`) stays in it, because splitting the joined page is the reader asking for
  that cut.
- A fresh cut repeats the same segments and the same merge. The page above keeps
  its fold after a reopen, and the joined page is still the two pages the reader
  saw.
- The setting keeps its meaning: with `WEBTOON_RECUT_ON_SEAM` off the join is
  recorded and no page changes, in the session and on the reopen.
- The machine's data stays whole: `webtoonSeams`, the measurement and the seam
  marks are not rewritten. The reader's answer stays a seam mark in the sidecar;
  the page join is derived from it, never stored as a second mark.

## Alternatives rejected

- Re-cut the merged run from the top of the seam page (the earlier plan): the cut
  of the page above still depends on the window that includes the next file, and
  the strip can still move. It also cuts pages the reader already saw.
- Keep the whole re-cut but start it at the seam page's first row: the seam page's
  own fold can still change, and the setting's "off" promise is broken.
- Store the cut table in the sidecar and adopt it: it would make the reopen exact,
  but it duplicates the machine's table in a second store and a stale table would
  outlive the measurement that made it. The segments make the fresh cut reproduce
  the session's pages without a second table.
- Store the page join as a `UserCut`: a line splits a page; it cannot join two
  runs, and it would lose the difference between the reader's seam answer and a
  line they drew.

## Consequences

- W108 now covers the seam join, and recurrence R14 records the defect.
- `aSeamJoinKeepsThePageAbove` holds the rule: the page above keeps its bands, the
  joined page is exactly the two pages on screen, and the join makes no cut pass.
- `webtoonJoinsTwoFilesByHand` now reads the page's bands instead of its rule: a
  join is not a cut, so the joined page keeps the rule it had.
- `webtoonJoinKeepsThePagesThatWereShown` still holds: with the re-cut switch off,
  the join records the seam and changes no page.
- The slicing rule H29 and decision 0011 are read with this record: their re-cut
  from row 0 is the *measurement's* seam change, not the reader's mark.

## Update (2026-11-25)

The segmented cut and the seam marks stay as they are. The way back from a seam the reader took apart is now the ordinary Join above / Join below click, not a separate restore entry (0053-one-boundary-one-answer.md).

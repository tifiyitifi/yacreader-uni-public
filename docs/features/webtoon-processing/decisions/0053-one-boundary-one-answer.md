# 0053 - One boundary, one answer: leave the vocabulary to the machine

Date: 2026-11-25
Status: accepted.

## Context

A joined page could be taken apart with three different labels: `Cancel the
join` for the reader's own join, `Dismantle the join` for a seam or a fold the
machine made, and `Restore the automatic join` on the drawings after either
dismantle. The reader had to know who made a join before they could say what
they wanted. Worse, after taking a machine fold apart, `Join above` and `Join
below` stored a mark but changed no page: the two drawings are pieces of one
automatic slice, and the join was only matched at the machine's boundary
(`pieceIndex == 0`, R15). The working way back was the third label, which the
reader had to discover.

The reader's intent is much smaller than the data: "this page is joined, take
it apart", and "this boundary is apart, join it". The machine already stores
what the boundary is — the measured seam, the folded slice, a hand-drawn line,
or two pages it cut — so it can decide which mark to write or remove. The user
should never have to.

## Decision

- A boundary between two shown pages has one state — joined or apart — and the
  reader's latest click is the only answer on it. `向上拼合` / `Join above` and
  `向下拼合` / `Join below` join it; one `取消拼合` / `Cancel the join` entry
  takes it apart. The entry is shown only on a page that is joined now.
- `Render::joinWebtoonBoundary()` reads the boundary before writing anything. If
  a line the reader drew or an unfold from taking a fold apart holds it apart,
  that mark is cleared first (`Webtoon::clearBoundaryMarks`); then one join
  answer is stored. If a join mark was already there and no split was cleared,
  the click changes nothing and is not written to history.
- `Render::appendWebtoonAutomaticSlice()` matches a hand join on every piece of
  the automatic slice, not only on the first one. A join therefore works on a
  machine cut, a machine fold the reader took apart, and a boundary the reader
  cut by hand. Contiguous pieces of one file page are joined by extending the
  upper band, not by adding a second band at the same row.
- The machine's data is never rewritten or deleted: `webtoonSeams`, the
  measurement, `webtoonRunAutomatic` and the automatic answers stay as they
  were. Taking a seam apart writes `0`; joining it writes `1`. Taking a fold
  apart writes an `unfold`; joining it back clears that `unfold`. A join is not
  a second store of the machine's table.
- `RestoreAutomatic` / `RestoreFold` are removed from the unjoin action and from
  the panel, the View menu and the context menu. `Render::restoreWebtoonSeam()`
  and `Render::restoreWebtoonFold()` go with them: putting a fold or a seam back
  is now the ordinary join click. The internal kinds `Manual`, `Automatic` and
  `Fold` remain, because they say which mark `unjoinCurrentPage()` has to
  remove — the reader never sees the difference.
- The browse history records `Join above`, `Join below` or `Cancel the join`,
  whatever caused the boundary. Undo and redo restore the whole layer.

## Alternatives rejected

- Hide the join buttons where they cannot act and keep the restore label: the
  reader still needs to know why one pair of pages refuses to join, and the
  button is an admission that the machine does not understand its own table.
- Keep `Restore the automatic join` as a special case of joining: it adds a
  third verb and a second idea ("the machine's answer") to a decision the
  reader makes with a click.
- Store the reader's join as a cut line: a line splits a page; it cannot say
  that two pages are one, and it loses the difference between the reader's
  answer and the machine's cut.
- Delete the unfold mark when taking a fold apart and re-cut the run: that
  deletes a user mark and can move the page above (R13, R14).

## Consequences

- W103–W105, W107–W109 and R15 carry this rule; the three old labels are
  obsolete strings in the translations.
- `aDismantledFoldIsJoinedAgain`, `aDismantledSeamIsJoinedAgainByTheButton`,
  `aJoinClearsTheLineThatCutTheBoundary` and `theUnjoinButtonHasOneName` hold
  the behaviour; the tests that named the restore states are rewritten to use
  the ordinary join buttons.
- A join click that changes nothing is never recorded: the old failure shape
  (a stored mark and an unchanged page) is no longer possible.
- 0050, 0051 and 0052 keep their mechanism rules; where they name a button
  label or a way back, this record supersedes that wording.

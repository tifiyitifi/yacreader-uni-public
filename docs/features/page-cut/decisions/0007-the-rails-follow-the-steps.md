# 0007 - The pair window's rails follow the steps

- Date: 2026-11-17
- Status: accepted

## Context

Each rail of the pair window was built from one file: the left column had a cell
for every page of the original, the right column a cell for every page of the
copy. A copy that lacked page 3 therefore had a gap in its own list and nothing
in the column said where the gap was relative to the original. The two columns
had different lengths and a different meaning per row, so "the third cell" meant
the third page of one file or of the other depending on the side.

The walk itself was already aligned by step: `PairStep` names the page of each
side, or -1. Only the rails ignored it.

## Decision

- Both rails are built from the walk, one cell per `PairStep`. The same index on
  the two sides is the same step, so the columns read as one table.
- A step with no page on one side keeps its cell on that side and draws the
  classic placeholder: a circle with a cross in it, in the theme's text colour.
  It is not a gap and it cannot be scrolled past by accident.
- The tooltip separates the two one-sided cases: "Missing from the copy" when the
  original has the page, "Only in the copy" when only the copy has it.
- A missing cell still carries its step, so clicking it and wheeling onto it move
  both sides to the same pair, exactly like a cell with a page.
- The wheel, the current-cell highlight and the lazy thumbnail window are indexed
  by cell (step), not by page. The pages a rail will ask for are the pages of the
  cells that have one.

## Consequences

- `CutFlowPanel` has two modes: the page rail of cut mode (unchanged) and the
  step rail of the comparison. `setRailSteps`, `setImageReadyForPage` and
  `setCurrentStep` are the step-mode entry points; `setNumSlides`,
  `setImageReady` and `setCurrentPage` stay the page-mode ones.
- Thumbnails arrive by page and are stored by the step that holds the page, so a
  page that moves to another step still lands in the right cell.
- Programmatic positioning (`setCurrentStep`) stays silent; only a click or the
  wheel announces a step, which is what keeps the two rails from chasing each
  other.
- `pairCompareWindowWalksBothFilesAsOne` checks that both rails have the same cell
  count, that a missing cell reports its page as -1, and that scrolling one side
  moves the other to the same step.

## Rejected alternatives

- Keep the per-file rail and align it by scrolling: the columns would still have
  different lengths, and "the third row" would still mean two things.
- Draw the placeholder only in the full-page view: the rail is where the reader
  finds a missing page, so it is where the missing page has to be visible.
- A blank cell with no mark: it reads as a thumbnail that has not loaded yet, not
  as a page the copy does not have.

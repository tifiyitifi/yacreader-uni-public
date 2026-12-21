# 0006 - Free rotation is deferred

- Date: 2026-11-18
- Status: accepted

## Context

The orientation of a page is stored as `TransformMark`: an eight-state value
(the four quarter turns and their mirrors). A free angle is a different model:
it needs the angle, the crop it leaves, and every hit test and row mapping of
the mode would have to carry it.

## Decision

`Free rotate…` and `Box cut…` are visible in the button grid and answer
"Not implemented yet." The eight-state model stays. A page turned by a quarter
turn already refuses the line editor, because a line drawn on the rotated
drawing has no row of the stored page to name.

## Consequences

- A rotated page is read, not cut; the source view is the way to cut it.
- The placeholder is honest and testable, and can be replaced without moving the
  rest of the mode.

## Later

`Box cut…` has since been removed from the button grid; only `Free rotate…`
remains a placeholder (`rules.md` W27). The rest of this record still holds.

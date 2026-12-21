# 0016 - The feature is called the manual cut

- Date: 2026-11-18
- Status: accepted

## Context

The mode was called "draw lines" (`Draw cut lines`, `Draw lines`, `Save, exit
drawing`). The reader pointed out that this names only the first gesture: the
mode also moves cuts, turns machine cuts off, chooses regions, moves a page's box
in the strip, and now can be left by discarding the session. It is also not the
only way a line is placed, since a cut moved in the strip is the same kind of
edit.

The reader also objected to the phrase "re-cutting the middle" for what the strip
does to the page on screen; it suggested the page was being cut again under the
pointer.

## Decision

The user-facing name is **Manual cut** (`手动修切` in the shipped Chinese
locales): the panel button, the View menu action, the editing page's save and
discard buttons, the help fold, the Feature Guide and the feature documents.
The internal names stay `webtoonLineCut*`, `WebtoonCutOverlay`,
`webtoon_cut_overlay`, so the change stays a wording change and does not move
code or tests. The strip's live behaviour is described as "the middle shows the
window" / "the slice the cut made", never as re-cutting the middle.

The placeholder `Box cut…` button is removed with the rename: the Cut group now
has one full-width `Manual cut` button.

## Consequences

- A reader looking for the feature finds it under the name of the whole job, not
  under one gesture.
- The translations rename the old strings instead of adding a second name.
- No internal identifier changes, so saved data, tests and the history keep
  working.

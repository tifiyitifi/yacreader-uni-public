# 0002 - The tools are rows, not blocks

- Status: accepted
- Applies to: the webtoon processing window

## The decision

The tools of the processing mode are **one flat surface of rows** inside the
pane's tool window. A row holds one kind of action, side by side: step and Go to,
the orientation buttons, the joins, the cut controls, the view switch with undo
and redo. No row folds, and an action the page on screen cannot take is **not
shown** rather than greyed.

The sections remain the window's way of holding something the reader opens on
purpose: the settings behind the gear. They are no longer the shape of the tools.

This supersedes the folded sections of `0001` for the tools themselves; the one
window per pane, its place, its size and its settings block are unchanged.

## Why

The tools were five sections in a 380 x 619 window, and the window opened on
whichever block was last open. Reading a page meant opening Page for a join,
opening Cut for the manual cut, opening History to undo, each time hunting for a
title bar and dragging a scrollbar. The reader's report was direct: a page's
available actions should be visible at a glance.

Folding also made the window as tall as its blocks, not as tall as its content:
the fixed 619 pixels held mostly empty space once the tools were rows, and the
undo sat at the bottom of the scroll, which is the one action taken on almost
every page.

## Options that were rejected

- **Keep the sections and open them all.** Five open blocks are ~600 pixels of
  column with the window's own chrome; the reader still scrolls, and the block
  titles are rows that hold no action.
- **A fixed toolbar of icons only.** The join and cut actions are decisions about
  one page, not modes; an icon without its word is a puzzle, and the reader has
  to hover to know which way "join" points.
- **Grey out what cannot act.** A row of disabled buttons still reads as the
  page's toolbox and makes the reader check each one. Hiding it says the page has
  no page above to join.

## Consequences

- A page with nothing to undo has no undo button and no history list; a page that
  was not joined has no split-join button; a page that hides no rows has no
  restore button.
- The window opens at the height its rows need (`ToolPanel::applyContentRevision`
  drops the size stored by the old layout once).
- The action rows are covered by `X30`, `X31`, `W98`-`W101`.

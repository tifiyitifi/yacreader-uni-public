# 0003 - The tools are groups of two columns

- Status: accepted
- Applies to: the webtoon processing window

## The decision

The tools are **groups**, one kind of action each, in the order the reader reads
them: `Join`, `Cut`, `View`, `Turn`, `Page`, `History`, then `Help and notes` at
the bottom. A group lays its controls out in **two columns**: a label keeps its
word instead of shrinking to a letter, and an odd last action keeps its cell, so
the grid may show an empty corner and stays a grid.

A group heading is a fold by the reader's choice. Every group **starts open**;
only `Help and notes` starts closed. A group whose actions are all impossible on
the page is hidden whole, heading included (`X31`). `Undo` and `Redo` sit in
`History` with the steps under them, and the history group is not shown until
there is a step to walk or a list to jump through.

This supersedes `0002` for the shape of the tools. `0002`'s reason stands: no
action may be behind a fold the reader did not ask for. That is now a rule about
the default, not about folding being absent.

## Why

`0002` put one kind of action per row in a 340-pixel window. It read at a glance
while the rows were two or three items, but the orientation row held five
buttons and the page row held a step, a number and `Go to…`: every label was
truncated to a letter and the surface was "挤成一坨", in the reader's words.
Two columns give each button about 150 pixels, enough for its word, without a
wider window.

The help was behind the settings gear, next to the measurement and the storage
choices. It is reference text the reader opens on purpose, not a setting, so it
belongs at the bottom of the tools. `Reset` next to `180\u00b0` is the missing way
back from a page turned or mirrored: the request already existed in
`WebtoonTools::PageTransformRequest` but no button sent it.

## Consequences

- The window is taller than the single-row surface: about 700 pixels at the
  default size, and `naturalSize()` allows up to 820. A window stored for the
  single-row shape is dropped once (`applyContentRevision(4)`). A group that
  appears grows the window, and a group the reader folds gives its room back
  (`shrinkToContent()`); a window the reader enlarged by hand is not shrunk
  while its groups stay open.
- A group heading is a flat `QPushButton` above a `QGridLayout`: no chrome, left
  aligned, muted 600-weight text, and the chevron as a character in the label so
  it takes the heading's colour. The panel is dark glass in every theme
  (`design.md`), so the heading uses the panel's own colours rather than the
  system palette; a light theme does not paint a pale bar across it. Its fold
  state is kept per panel and per group id in `PanelLayoutStore`, so a reader who
  folds `Turn` finds it folded on the next book. The help's state is kept the
  same way and starts closed.
- The join and cut controls still hide per action; a group with nothing left is
  hidden whole.
- `Reset` sends `PageTransformRequest::ResetTransform`, which clears both the
  rotation and the mirroring of the displayed unit (`page-ops` O3).

# 0004 - The tool window follows the task, not the tool

- Status: accepted
- Applies to: the pane's tool window and the cross-page tools

## The decision

The pane keeps **one tool window**, and the window shows **one task at a time**:

- a converted webtoon shows the webtoon tools (browse, manual cut, preview);
- a page manga shows the **cross-page** block, brought up by the scan itself and
  kept after it, with the same place, title bar and size rules;
- plain browsing — a page manga with nothing to correct — has no window.

The cross-page tools are a block of that window, not a window of their own. They
never show with the webtoon tools: a book is one kind or the other, and the scan
does not even run on a webtoon (`Render::spreadScanActive`). The window's title,
settings gear and content follow the task.

This narrows `0001`, which proposed one window of sections for every floating
panel. The note and the capture workspace still stay windows of their own
(`X22`), and a page's own rotation stays in the View menu and the right-click
menu: upstream-like browsing gets no panel.

## Why

A page manga used to show the cross-page panel as a window of its own, with its
own drag, clamp, pixel position and fade. The webtoon tools had the same
machinery in another window. The two can never be open on the same book, so
merging them into one surface costs the reader nothing and removes a whole set of
panel rules from each feature.

The window also has to be there **without an extra click**: the scan opens it as
soon as it reports, and it stays for the sensitivity and the two manual
corrections. The reader stays in one task, with one place to go back to.

## Consequences

- `SpreadScanPanel` keeps its controls and signals and gains an embedded mode: no
  frame, no title, no close, no drag, no fade of its own. The window owns those.
- The block is hidden for a webtoon book and shown for a page manga; the webtoon
  tools are hidden the other way round.
- The window keeps a single place across tasks; its height follows the block, so
  a page manga is not left with a dark column under the controls.
- The old pixel key `SPREAD_SCAN_PANEL_POS` is no longer written. The window's
  fraction is the place.
- A size stored for the webtoon surface is still used as a starting point; a
  later per-task size is a separate decision if the two tasks disagree.

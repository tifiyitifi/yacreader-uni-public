# Two comics side by side - design

Two panes of the normal reader, one page-number policy and one controller. The
comparison is a mode of the reader, not a second window: the left pane is the
`mainViewer` that was already open, the right pane is `compareRightViewer`, and
both keep the renderer, the fit mode and the magnifier they had.

## The pieces

```
Compare::CompareSession      the page policy, with no widget or image
Compare::CompareController   one session over two Viewer panes
Compare::ComparePaneOverlay  the title and the bulb or rings over a pane
Compare::CompareFrameOverlay the red pair frame or the blue active-page frame
Compare::CompareToolsPanel   the four tools and the two page labels in the panel
MainWindowViewer             the panes, the splitter, the actions, the guard
```

`CompareSession` is a pure state machine, so the page rules are exercised
without a window (`tests/compare_session_test`). `CompareController` listens to
the two viewers instead of intercepting their keys, so a page turned by the
keyboard, the wheel, a bookmark or the go-to dialog is followed the same way.

## The page policy

The session holds the mode (`Off` or `Comparing`), the link, the difference
`leftPage - rightPage` at the moment the link went on, the page and page count
of each side, and the active side.

- `begin(linked)` enters the comparison, starts the control on the right and
  clears the pages. A comparison composed by the reader starts unlinked; one the
  library opens starts linked and aligns both panes to the left page.
- `setLinked()` changes only what the next page turn does. It stores the
  difference the two pages have at that moment and returns an empty `PageSync`:
  linking never moves a page by itself.
- `applyUserPageChange()` stores the turned page, clamps it to that side's
  count, and when linked moves the other pane so the remembered difference
  holds. The other pane clamps to its own count; the difference itself is never
  rewritten, so a pair that ran past the shorter book meets again when the
  reader comes back.
- `alignToAnchor()` lets one side keep its page while the other is moved to the
  remembered difference. It is used when a pane has just been reloaded.
- `swap()` swaps pages and counts, negates the difference, and moves the active
  side with the comic. `leave()` returns everything to `Off`.
- `PageSync` reports only the side that actually has to change, so the
  controller never re-sends a page that is already shown.

## The controller

`CompareController` watches `currentPageChanged`, `zoomUpdated` and
`comicLoaded` on both panes. An `applying` flag marks the moves it causes
itself, so they are not read as page turns; `onPageChanged` also ignores a page
that arrives while the other comic is still loading and lets `refresh()` align
the pair once both counts are known.

The link has a pending anchor: a comparison that opens linked anchors to the
left page, and `refreshAnchoredTo()` anchors to the side that did not change
when the other pane is reloaded (a comic change, a deletion). Turning the link
on by hand clears the anchor: the user's pages are the ones to keep.
`beginReload()` and `endReload()` stop following while the window swaps both
panes by itself.

The controller installs an event filter on each pane, its viewport, the widget
that currently shows the page and the two scrollbars: a press, a wheel or a
scrollbar drag is a way to take the pane. A mouse focus is deliberately ignored
— a real press already names the pane, and taking the control on the focus of
the pane's own icon would replace the rings with a bulb before the release, so
the click would ask for the keyboard instead of toggling the link. A `FocusIn`
that arrives late is accepted only when the pane still holds the focus. The
watched widgets are remembered rather than read back, because the widget under
the pane changes (`aWidgetChangeLeavesTheOldPageWithoutTheControl`).

`setActiveSide()` also gives the viewer the focus, so the next arrow key goes to
the pane the reader chose, whatever chose it — a click, a bulb, the wheel or the
keyboard. `rotateLeft()` and `rotateRight()` apply to both panes. Zoom is
mirrored one way at a time, guarded by `syncingZoom`.

## The panes

`ComparePaneOverlay` is a child of its pane, not a toolbar, so it moves with the
divider when the splitter is dragged. It holds a title row, a single slot and,
for the duplicate comparison, a page mark. The title row keeps its height when
the title is empty, which is what lets a same-comic comparison use one
window-level label over the divider and leave the two pane rows blank.

The slot is one button with two jobs: a lit bulb asks for the keyboard, the two
rings ask for the link to be toggled. Which one it was has to be read when the
mouse goes down, because a press can move the control to this pane and the rings
would already be a bulb by the time the button comes back up. Both drawings sit
on a dark disc so they read on white paper as well as on dark artwork.

`MainWindowViewer::placeCompareSharedTitle()` centres the shared title on the
splitter handle and keeps it inside the splitter, re-laying it on a drag or a
programmatic resize. The pane titles elide in the middle, because the beginning
and the extension both identify the file.

`CompareFrameOverlay` is a window child covering exactly the splitter area. It
cannot live inside a pane because the same-comic frame has to cross the divider,
and it is kept off the side panel by its geometry. `placeCompareFrames()` reads
the two `Viewer::visiblePageRect()` rectangles: the same file gets one red frame
around their union, two different files get a blue frame around the page of the
active pane. Both are padded by a few pixels and clipped to the splitter. A page
turn, a zoom, a scroll, a fit change, a divider drag or a resize re-reads the
rectangles; the overlay itself is paint only and never takes the mouse or the
keys. The frame is raised before the shared title, so the title pill keeps its
background where the line passes under it.

## The window

`PaneState` carries everything a pane needs to be reloaded by itself: the path,
the library record, the list it came from, the root and the page. `loadPane()`
reloads one side; `storePanePage()` writes the page back before a swap or a
change. A swap stores both pages first, then reloads both panes inside
`beginReload()` / `endReload()`.

The window refuses the whole comparison while page edit is open: no right pane,
no `compareMode`, and the same call works once the mode is left. The same file
in both panes is detected by resolved path, not by name, and shares one title.
Deleting a comic removes it from both copies of the list and reloads only the
pane that showed it; the end of a list leaves that pane empty with the
comparison still open. The side panel also offers *Leave after a delete*
(`B17`, stored as `compareLeaveOnDelete`): on, `deletePaneComic()` closes the
comparison through `leaveComparisonAfterDeletion()` and the window keeps the
comic of the other pane, which becomes the controlled side before the panes
close. The originals a merge removes are deleted by the merge's own cleanup
(`deleteMergedOriginals()`), which sets `duplDeleteWithoutConfirmation`: that
flag keeps the switch out of the cleanup, so the merge is never stopped by its
first deletion. Two empty panes close the reader, the same way leaving does.

Spread join and webtoon slicing are forced off on both panes while comparing,
and the background spread scan is stopped; the switches are restored on leave,
including a continuous-scroll mode that belongs to the comic rather than to the
settings. The comparison tools are the first rows of the side panel and mirror
the window's actions, so a rebound key, a menu entry and a tile cannot drift.

The two compare keys have two layouts. In the toggle layout the opening key
closes the comparison and the other key switches the pane; in the original
layout the opening key switches and the other leaves. The window owns both
actions; the panel only names the tiles after the layout in force.

## Invariants

1. A page number belongs to one pane. A link is a rule for the next turn, not a
   reason to overwrite either page.
2. The active side is the comic, not the half of the window: a swap moves it.
3. A page that arrives from a load is never read as a page the reader turned.
4. The keyboard follows whatever moved the control, and a mouse focus on the
   pane's own icon does not move it.
5. The overlay is inside its pane, so it cannot detach from the artwork.
6. A comparison is either wholly open or wholly closed: page edit, an empty
   list and the same comic never leave it half entered.
7. The two panes show one page per pane: spread join and slicing are off while
   the comparison is open and come back when it closes.
8. Leaving keeps the comic of the pane that had the keys.
9. Red frames the same book around both pages, blue frames the active page of two
   different books; the frame follows the page, not the pane.

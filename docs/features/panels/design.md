# Floating panels - design

The mechanism behind the reader's floating surfaces. `rules.md` is the contract;
this file is how the code meets it.

## The pieces

```
PanelLayoutStore      one namespace, panels/v1, for every place and size
FloatingPanel         a child of the reader that is dragged, clamped and remembered
PanelDragHandle       the surface a drag starts on, and what a double click means
ToolSection           one titled block: fold, close, content
ToolPanel             the window: a title bar, a status line, a stack of sections
ToolDragController    a press on a section title, turned into the window's steps
```

They live in `YACReader/panels/` and are compiled into `yacreader_gui`, which is
why the window tests link the same objects the reader does.

## The base panel

`FloatingPanel` is a `QWidget` child of the reading view. It is not a
`QDockWidget`: a dock is a top-level window that goes behind the reader and does
not follow it full screen, and these panels have to lie on the page, fade, and
belong to one pane of a comparison. A child widget gives all three.

**Two anchors.** A place is written either as a *fraction* of the parent or as a
*point*:

- `Anchor::Fraction` is for a panel that belongs to the reader — a tool window,
  the cut preview, the capture workspace. On a resize the same fraction is
  applied again, so the panel keeps its relative place. The default place,
  written as a negative fraction, stays the default rather than freezing the
  corner of the window it was first laid out in: it follows the edge it is
  pinned to.
- `Anchor::Pixels` is for a panel that belongs to the page — the OCR note placed
  in the gap above the drawing. A resize keeps its point and only clamps it.

`positionFraction()` answers `(-1, -1)` while the panel sits at its default
place, and the store keeps no place for it, so a later build does not drag it
back to a corner the reader once chose by accident.

**The drag is four public steps** — `beginDrag`, `moveDrag`, `endDrag`, and the
double click that calls `resetPosition()`. A `PanelDragHandle` takes the press
itself, so Qt's implicit grab keeps sending it the moves and the release, and
calls those steps. No `QDrag` is involved: a synthetic drag can walk the same
steps an offscreen suite walks, and a real drag cannot leave a stale popup behind
when the panel is destroyed mid-gesture.

A press does not move anything until the pointer has travelled
`kDragThreshold` (6 px), so a slightly shaky click on a title is still a click.
Nothing is written until `endDrag()`, which is what keeps a drag from rewriting
the settings once per pixel.

**The clamp** keeps the panel inside its parent in both axes and, when
`setMaximumSizeFraction()` is set, under a share of it. A panel is never left
unreachable, even if the reader shrinks below its size.

**The grip** is a child handle, not `QSizeGrip`: `QSizeGrip` resizes the
top-level window, which for a child panel is the reader itself. The handle
reports the drag and the panel bounds the result.

**The fade** is a `QGraphicsOpacityEffect` animated on the panel. It is off by
default and opaque while the pointer is over the panel or one of its children has
the focus. A panel that already owns an opacity effect — the capture workspace,
which dims itself while a rectangle is being drawn — opts out with
`setFadeEnabled(false)` so the base never puts a second effect on it.

## The layout store

`PanelLayoutStore` is a thin layer over the configuration's `QSettings`, with one
namespace:

```
panels/v1/position/<id>/fraction     QPointF
panels/v1/position/<id>/point        QPoint
panels/v1/size/<id>                  QSize
panels/v1/sections/<id>/collapsed    bool
panels/v1/sections/<id>/home         QString (the window the section started in)
panels/v1/sections/<id>/detached     bool
panels/v1/hosts/<id>/sections        QStringList
panels/v1/hosts/<id>/visible         bool
```

An empty id writes nothing. The store reads the configuration's settings each
time rather than capturing the pointer, because a static store may exist before
the configuration is loaded. `reset()` forgets the whole namespace, which is what
a "reset the layout" command needs; the panels that predate this feature keep
their old keys until they are moved.

## A section

`ToolSection` is a header and a body. The header holds a `PanelDragHandle` (a
grip, the title, an optional status word, and the stretch), a fold arrow and an
optional close button. The body holds the content widget and the section owns it.

The fold hides the body, so the section shrinks to its header height, and the
state is written under the section id. A section restored later — in the same
window or, in a later step, in a window of its own — opens folded, which is why
the state belongs to the section id and not to a window slot.

The title is the drag surface, and the content keeps its own focus and keys: a
field inside a section is not part of a drag.

`setContent()` also gives the content a `WheelGuard` (from
`common/wheel_guard.*`): a spin box, combo box or slider in a scrolling section
forwards the wheel to the window's scroll area while it is unfocused, so
scrolling the section cannot change a value under the pointer; a focused field
keeps the wheel (`X40`). The guard lives with the content, so replacing the
content replaces it.

## The window

`ToolPanel` is a `FloatingPanel` with:

- a **title bar** that is the window's own `PanelDragHandle`, so the window moves
  by its title and a section title cannot move it;
- an optional **flat content** under the title bar and outside the scroll area
  (`setContent()`): a tool's actions as groups of two columns. A group's heading
  folds its body by the reader's choice, every group starts open, and the window
  grows when a group appears (`X30`, `X32`). A window also holds **one block**
  (`setBlockContent()`) for the other task the pane can be in — the cross-page
  tools of a page manga — and shows the content or the block, never both
  (`X33`, `D:0004`). A tool that uses it keeps sections
  for what the reader opens on purpose (the settings behind the gear);
- an optional **status strip** under that title bar and outside the scroll area,
  so the state of the book stays on screen while the sections scroll;
- a **`QScrollArea`** whose widget holds the flat content, then the sections in a
  `QVBoxLayout`, a stretch at the end, and the insertion line.

`applyContentRevision(n)` is the one-time size migration: a window's stored size
belonged to the content it had, so a layout change that makes the content a
different shape drops that size once and opens at `naturalSize()` (`X30`).

The layout order is a list of sections, not the widget tree, so a reorder is a
list operation followed by a rebuild of the layout. `applyOrder()` removes the
layout items (not the widgets), adds the flat content, then the sections in list
order, then the insertion line and the stretch. Visibility is tracked per id
(`wanted`), so a hidden section stays hidden across a reorder and across a
reopen of the window.

Showing a section is a change of size, not only of visibility (`X36`): the gear
opens a block the reader does not start with, and a block below the fold is a
block the reader has to hunt for. `setSectionVisible()` grows the window to
`naturalSize()` and scrolls the block's first row to the top of the scroll area on
the next layout turn; a block the gear opens is unfolded with it, because a
settings header with nothing under it is not the answer to the gear. The window
is never shrunk by this path: the size the reader chose stays.

**Dragging a section** is `beginSectionDrag`, `updateSectionDrag`,
`finishSectionDrag`, `cancelSectionDrag` on the window, driven by
`ToolDragController` from the section's title handle. `updateSectionDrag()`
computes the place among the *other* sections: the one being dragged does not
count, so dropping a section where it already is leaves the order unchanged
rather than moving it by one.

The insertion line is a 2 px frame moved inside the layout to the computed
place, before the stretch. `finishSectionDrag()` rebuilds the order, writes it,
and reports the landing index; `cancelSectionDrag()` only hides the line.

`updateSectionDragAt()` is the same step with the pointer's global place, which
is what the controller uses. When that place is outside the window the line is
hidden and the section is headed for a window of its own or for another one.

**Tearing a section off.** A release outside the window asks
`toolWindowAt()` for a sibling `ToolPanel` under the pointer. If there is one,
`adoptSection()` takes the section from its window and inserts it at that
window's insertion line. If there is none, `tearOffSection()` creates a sibling
`ToolPanel` with `hostId` and `layoutId` `<sectionId>.window`, moves the section
into it, places it under the pointer and shows it. The section id, the fold and
the content are the same objects; only the window changes.

A window made this way is an ordinary `ToolPanel`, which is why it can be
dragged, clamped and resized by the same code as the primary. Its last section
joining another window hides it and reports `windowEmptied()`; the pane deletes
it after the gesture returns. The pane tracks the windows it made
(`sectionTornOff()`) and hides them with the tool window.

`restoreDetachedSections()` rebuilds the windows a previous opening tore off:
the store's `detached` flag says which sections left, and `home` says which
window they belong to. The caller decides whether the rebuilt window is shown,
so a book that is not on screen leaves no window behind.

`resetLayout()` is the way back: it returns every detached section of this
window's home, deletes the empty windows, forgets the namespace and writes the
homes again, unfolds and shows every section, restores the default order, and
gives the window its default place and size.

Escape abandons a gesture from anywhere: while a press is live the controller is
an application event filter, because the keyboard usually belongs to the reader
and not to the window being dragged.

**The menu and the reset.** The pane builds a `Panels` submenu of `View` from the
sections the window holds. Each entry is checkable, carries a shortcut
(`Ctrl+Alt+1..5`), and asks the pane, not the window, so it works whichever
window holds the section. The window relays `sectionVisibilityChanged` from the
windows it made, and a window's own show/hide reports every section it holds, so
the tick follows the block on screen. `Ctrl+Alt+0` resets the layout through the
same `resetLayout()` the window exposes.

`naturalSize()` sums the flat content, the status strip and the visible sections,
bounded to a readable width and a height the reader can still see around. That is
the size a window with no stored size opens at.

## The colours

The window's ground and its two text weights come from the reader theme, not from
the application palette: `theme.goToFlowWidget.flowBackgroundColor` and
`flowTextColor` are the tool surface the cut panels already use. The ground keeps
the glass's alpha, so the page still shows faintly through it; the text, the muted
text and the controls are derived from the theme's text colour, and
`panelStyleSheet()` is rebuilt when `ThemeManager` reports a theme change
(`Themable`). A theme that carries no such colours - a fixture that has not set
one - falls back to the dark glass the window used before (`D:0005`).
`groundColor()`, `textColor()` and `mutedColor()` are per window, so the contrast
fixture measures the colours in use rather than a copy.

The window is a style-sheet subtree, and Qt stops palette propagation at a
`WA_StyleSheet` widget: the application palette can be light while the reader
theme is dark. That is why the window sets its own palette and colours every
control it draws, and why the section host stays transparent.
`QScrollArea::setWidget()` turns the content's `autoFillBackground` back on, and
a host that fills itself paints the application palette over the glass (`X35`,
`R9`). The section, its body and the host stay transparent so one ground is
drawn, not one per block.

## Invariants

1. A panel is inside its parent after any drag, resize or restore.
2. A place is written at the end of a gesture, never during it.
3. A stored place is read before the default is applied; the default is not
   written.
4. A section's fold belongs to its id, not to its place in a window.
5. The window's title moves the window; a section's title moves the section.
6. A hidden section is not shown by a reorder.
7. Only the window paints the glass; sections and their contents stay
   transparent so one ground is drawn, not one per block.
8. A section has one home: a torn-off window holds it, but a reset and the next
   opening still know the window it started in.
9. Escape leaves the order, the windows and the store as they were before the
   press.

## What is deliberately not here

- No `QDockWidget` and no Qt drag-and-drop: both fight the child-widget model,
  full screen and offscreen suites.
- No global "active panel" registry: a panel is owned by the pane that built it,
  and the window tests show that ownership directly.
- No `QDrag` for the tear-off: the section keeps following the pointer through
  the same steps, so a cancelled gesture cannot leave a drag object behind.
- No menu entry per torn-off window: the entries name sections, and the window a
  section lives in is an implementation detail of the layout.

The shape itself — one window with sections, and the two surfaces that stay out
of it — is `decisions/0001-one-tool-window-with-sections.md`.

# 0005 - Reliable row reordering and pinned preview controls

The merge preview already had a handle, a more menu and a shared model, but the reorder was
unusable in the side panel. Four independent mechanisms caused it.

The list used `QListView::InternalMove`, where the view accepts a drop on the top or bottom
margin only when the model's parent index accepts drops, and accepts a drop on the row itself
only when the row does. `MergePreviewModel::flags()` returned no flags for the invalid root
and enabled both drag and drop on each row, so the top and bottom margins and the empty area
below the last row were rejected, while the middle of a row was the only target and showed no
clear insertion line. The drop handler then emitted `moveRequested` synchronously inside the
drop event, and the window refreshed the model with `beginResetModel()/endResetModel()` while
Qt was still finishing the drag loop.

A model reset also threw away the view's scroll position and selection on every order change.
In a long book, dragging or using the menu moved the page and then jumped the list back to the
top, which read as the move having failed or scrambled the list. The model now detects a pure
permutation of the same pages and refreshes it with `layoutAboutToBeChanged()`,
`changePersistentIndexList()` and `layoutChanged()`, so persistent indexes follow each page to
its new row. The view schedules `scrollTo(currentIndex(), EnsureVisible)` after that layout
change: a move to the top or bottom brings the moved row into view, while a nearby move keeps
the scroll position.

The row width was the natural width of all columns plus the two 28 px controls. The side
panel is often narrower than that (especially after a larger thumbnail or font), so the list
showed a horizontal scrollbar and painted the more button beyond the visible right edge;
right-book rows looked worse because their content is right-aligned toward that edge. Rows
now take the viewport width with the horizontal scrollbar off. `previewRowGeometry()` pins the
handle and more button to the row ends, gives the cells the room between them, shrinks the
thumbnail column first, then tightens the numeric padding before a digit can be clipped, and
keeps the text widths driven by `QFontMetrics` and the widest value.

The more button also opened its menu with a blocking `exec()` from the mouse press handler,
leaving the pressed state behind. It now emits on release, opens an anchored popup `QMenu`
with up/down/top/bottom actions (disabled when impossible), selects the row first and closes
on choice. The list uses `QListView::DragDrop` with our own drag enter/move/leave/drop handling:
rows are drag-enabled but not drop-enabled and only the root accepts drops, so every point
over the list resolves to a gap above or below a row; the view accepts the move action at the
top and bottom margins and in the empty area below the last row, paints its own insertion
line there, and queues the move with a zero-timeout so the window reorders only after the drag
loop has finished. Pressing the row body selects immediately and arms the drag while release
without a drag still emits `pageChosen`; mark cells, the handle and the more button remain
their own controls. Separate export disables the drag, drops and more menu as before.

Rejected alternatives: keeping the horizontal scrollbar (it hides the right-edge controls and
breaks the static row layout), keeping `InternalMove` with row drop targets (the view then
treats the row middle as an on-item drop and still rejects the margins without the model root
flag), and preserving scroll manually around a reset (selection and current index would still
need remapping, which persistent indexes already do).

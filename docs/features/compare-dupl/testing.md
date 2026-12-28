# Duplicate pages in a comparison - testing

## Automated

`compare_dupl_test` holds the detection and the session: the metrics and the
gates, the thumbnail prune, the shift tolerance, the run and its cancellation,
the pair order, the groups, the table, the red boxes, the default preview order, the variable-width page
names, the runtime export plan, the session file and the profiles.

```
ctest --test-dir <build> -R compare_dupl_test --output-on-failure
```

`main_window_viewer_test` holds the window half: the panel, the run started from
the button and from the library, the table and its keys, the marks and their
undo, the shared merge preview in the panel and the export dialog, its drag and
row-menu reordering, its narrow-panel row layout and the reorder that keeps
the scroll and selection, the dialog and its tabs, its split target preview and
wrapping file name editor, the reserved names of two separate export targets,
the side preview's order lock in separate layout, the runtime plan across a
reopened pair, the dock that changes side, the wheel that scrolls the
panel instead of changing an unfocused field, and the overlay that scales to
its page. It needs the offscreen platform and the QML software backend, which
CMake sets for it, so run it through `ctest`:

```
ctest --test-dir <build> -R main_window_viewer_test --output-on-failure
```

Both suites are deterministic and self-contained: they build synthetic comic
archives in a temporary directory, use fake page sources for the detector and
keep the settings under `qttest`. No real book or library is involved.

## Manual

The detection itself is measured, but the panel and the export are read by a
person. Start the reader with this machine's launcher (the local build knowledge
names it) on a build tree that contains this change, and:

1. Open two comics side by side and press the analyse button. Watch the
   progress, then read the summary and the table. Press cancel during a second
   run and check that nothing is applied and the panel says it stopped.
2. Click a row: both panes must show that pair. Press the back arrow: each side
   must return to the page it was reading. Turn a page: the row is no longer
   chosen.
3. Sort by the difference title and back, then by each page title. The pair
   numbers must stay with their pairs.
4. Read the three mark rows top to bottom: 7/8/9 whole books, 4/5/6 pages to
   keep, 1/2/3 pages to delete. Press each key twice and check the tile follows
   the mark. Delete a page then keep it with the keep key: the cross must become
   a check, never both. Keep a whole book, delete one page, keep the whole book
   again, and walk the whole step back with undo. Right-click the left and right
   panes and mark the clicked pane's page and book; the other pane must stay as
   it was. Close the comparison before any analysis and open the same two comics
   again: both kinds of mark must be there. Quit and restart the application,
   open the pair again: the marks and any manually arranged order must be gone,
   and the preview starts from the default interleave.
5. With a pair that differs only in a redrawn panel, check that the red boxes sit
   on the redrawn place of both pages and not on the margins.
6. Change a detection value: the panel must say the pairs are out of date while
   the export tile stays usable. Run again and read the changed pairs.
7. Open the Merge preview tab beside Pairs. Check the default order interleaves
   both books by page number with the left page first; drag a left-book or
   right-book row by its handle or body, drop on a row's top edge, bottom edge
   and the empty area below the last row, and use the more menu's up, down, top
   and bottom actions; disabled actions on the first/last row must stay disabled,
   every move must be one undo step, the moved page must stay selected and be
   visible, and a plain row click must show that page. Reset restores the
   default. Shrink the panel, choose a large thumbnail and a larger font: the
   handle and more button must stay visible at the row ends with no horizontal
   scrollbar, the thumbnail must shrink first, and page numbers must remain
   readable. On left rows read merged number, keep, delete, thumbnail, source
   page; right rows read merged number, keep, delete, source page, thumbnail.
   The keep and delete controls must be different icons (green lit check, red
   lit cross; dim neutral outline when off), not checkboxes; hovering shows the
   action tooltip, and an active mark stays bright on an excluded row. Excluded
   and selected rows must keep both merged and source page numbers clearly
   readable, with larger fonts and long page numbers still fitting their cells.
   The reset/settings buttons and row grip/more buttons must be vector icons
   with consistent rounded hover, pressed, disabled and hand-cursor states,
   not unreadable font symbols; row tooltips must name drag, move, and the
   fixed-order reason in separate layout. Toggle a keep/delete icon, undo and
   redo the move and the mark. Open the preview
   settings, switch Default sides to Same direction, drag the column tokens
   freely, change the thumbnail size, and check both views follow and the
   settings survive a restart. An old saved default order must move to the new
   default while a custom order survives. Run or rerun the analysis and make
   sure the order does not change.
8. Open Export marked pages. Switch between merged and separate: one settings
   tab for merged, two tabs (left and right) for separate. Only the active
   settings page may be visible; no labels, fields or Choose buttons from
   another page may overlap it or take its clicks. Edit the folder and file
   name of each tab, switch the layout and back, and check each set keeps its
   own value. Choose kept-only and not-deleted and check the live page counts
   and file previews. A long automatic or custom file name must wrap inside a
   file name box at least three lines tall, Enter must not add a line break, and
   a pasted line break must be cleaned. The new-file preview must show the `New
   file:` marker, the folder with a trailing separator, the name stem and the
   extension on four separate selectable lines; copy the name stem and paste it
   into the file name field and check the target updates. Change a mark or move
   a row in the dialog preview and
   check the panel behind uses the same model when the dialog closes; in
   separate layout the merged order cannot be dragged in the dialog or in the
   side panel (its grip and reset are disabled), and two tabs naming one folder
   and file show `name` and `name (2)` in the preview. An invalid name or
   missing folder must turn Export off. Narrow the panel and check the export
   tile's hint wraps instead of being clipped at the ends.
9. Export once with two separate archives and once merged, in both content
   modes. Check the merged archive follows the preview order and its page names
   use 2, 3 or 4 digits according to the exported count; check each separate
   archive keeps its source page names and paths. Check the archives contain
   exactly the expected pages, that an existing file is never replaced, and that
   the originals can be deleted only after every archive was written and read
   back.
10. Open a comparison from the library with the automatic run on and off. On, the
   panes must land on the first pair; off, the panel must stay unanalysed.

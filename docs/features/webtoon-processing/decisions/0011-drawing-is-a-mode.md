# 0011 - Drawing is a mode, and it keeps the sliced page

- Date: 2026-11-18
- Status: accepted

## Context

The line editor lived in the browsing panel: the save button was always there,
the reading actions were still clickable while drawing, and a line added on the
sliced page made the reader reload a smaller page under the pointer. The reader
could not tell whether a click was a line, a region choice or a page turn.

## Decision

The processing mode has two pages. The browsing page reads the cut book and has
no save button. The drawing page is the only editing state: it freezes the
sliced page it was opened on, paints that page from the captured pixmap, and
shows the regions on it. A drawing session is saved before the browsing page
returns; the view can still switch to the original page, which is the only view
change the drawing page allows.

The panel is two columns with a heading per group, a fixed information bar and a
collapsible help fold. The fade follows the pointer and focus, and never runs
while the drawing page is on.

## Consequences

- A line does not re-cut the page under the pointer; the page is cut again when
  the editor is left.
- The browsing page cannot show an unsaved layer.
- The original page remains the place to see a whole page and the bands the
  machine hid.

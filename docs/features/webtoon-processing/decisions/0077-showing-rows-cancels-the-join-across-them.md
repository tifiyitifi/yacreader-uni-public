# 0077 - Showing rows cancels the join across them

A manual join is one point: the page and top row of the lower band
(`webtoonManualJoins`). That is enough while the table around it does not
change, because the piece that starts there is the one the reader chose. Showing
rows the reader had dropped inserts the hidden band between the two joined
bands again. The old point still matches the lower band, so it silently joins
the lower band to the newly shown band, and the page above can no longer be
joined to the page below because its boundary now holds that point.

The reader's intent is to see those rows and decide the joins again. Cancelling
the join across the shown rows in the same edit gives them the separate pieces
back; the history step holds both the shown range and the cancelled join, so one
undo or Discard restores both.

- A join is cancelled only when a newly visible row lies strictly between the
  two bands it connects, or when its dormant row itself becomes visible. Joins
  elsewhere in the book stay.
- The check lives in `Render::editWebtoonUserMarks`, comparing the old and new
  `UserDiscard` sets and the joined band pairs in the table before the rebuild.
  Every viewer path that shows rows goes through it (region toggle, whole-page
  restore, the strip's show action, top-edge and box drags); undo/redo restores
  the exact join snapshot and does not apply it again.
- The machine's table and seam answers are not touched.

Rejected:

- Keeping the mark and re-anchoring it to a new upper band: the reader never
  chose that combination, and the existing join would still be wrong.
- Only disabling the join button: the stale point would remain in the layer and
  reattach on the next rebuild.

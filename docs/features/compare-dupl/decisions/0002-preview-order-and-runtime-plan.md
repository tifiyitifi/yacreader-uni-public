# 0002 - Export preview order and runtime-only export marks

The export of marked pages is independent of duplicate detection: the user decides which pages
to keep and how to arrange them. The side panel therefore gives the merge preview its own tab
beside the pair table, with a default order that interleaves both books by page number (left
first) and manual drag/more-menu order that no analysis or re-run may overwrite. The panel
and the export dialog share one model, so both always show the same marks, order and counts.

The preview itself can be edited, so the writer consumes the shared effective list exactly as
shown. Numbered entries use the width of the exported page count (at least two digits). A
separate export preserves original archive entry names and paths when all of a book's pages
have unique names; otherwise the whole archive is numbered, avoiding mixed naming and
collisions with metadata or generated entries.

Export marks, explicit order and exported-file records are kept only for the running
application: reopening the same pair in the same run retains them, while a full restart drops
them. Persisting them in the analysis session file had two costs: old marks returned after a
restart and coupled an export-only decision to the detection session. Application settings
(three export destinations, preview columns and thumbnail size) remain persisted.

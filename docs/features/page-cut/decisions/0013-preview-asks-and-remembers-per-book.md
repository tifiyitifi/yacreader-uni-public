# 0013 - The preview asks every time and remembers per book

- Date: 2026-11-17
- Status: accepted

## Context

`Shift+V` was a remembered toggle: QSettings held `previewCutEnabled` and
`pageEditLastRule`, so the reader entered the preview on start-up with whatever
rule had been saved last, on whatever book. The rule was global while the plan
was per book, so a book with ranges could be browsed under a rule chosen for a
different book, and nothing on screen said which pages the rule had hidden. The
page flow was filtered too: the map of the book no longer matched the file.

The preview also had one way to change the rule: a strip at the right edge that
opened on hover and closed as soon as the mouse left. It could not be read, let
alone clicked, while the pointer was on the page, and it could not be moved away
from the drawing it covered.

## Decision

- Turning the preview on asks which of the three rules to browse with. The three
  answers are the cut rules of the save dialog, so the preview and the save speak
  the same language; cancel leaves the preview off, and turning it off is a
  plain toggle that asks nothing.
- The question's default is the rule stored in this book's plan
  (`StoredPlan.lastRule`, written by `setPreviewCutRule`). The answer is written
  back to the same book. The global `previewCutEnabled` and `pageEditLastRule`
  settings are gone: the preview starts off after opening or switching a comic,
  and the key asks again.
- A book with no mark asks nothing: the three rules would all show the whole
  book, so the reader is told to mark pages first.
- The filter changes only the page walk. The paged reader's previous/next and
  the continuous strip skip the pages the rule hides; the bottom page flow keeps
  every page of the book. The flow is the map the reader navigates by, and a map
  with missing pages cannot show where the marks are.
- The floating panel is always open, opaque, and draggable while the preview is
  on. Its place is stored as a fraction of the page area
  (`previewCutPanelX`, `previewCutPanelY`), so it survives a resize; the radio
  buttons and the save button keep their clicks, and the title or empty area
  drags the sheet.

## Consequences

- The reader is asked once per preview session. That is one extra click, and it
  is the point: the rule decides which pages are visible, and the preview must
  say which one it is showing.
- `Viewer::prepareForOpening` turns the preview off with the book, so no filter
  can leak into the next comic. The rule itself comes from the new book's plan,
  which is reset to the default when the book has none.
- The bottom page flow no longer participates in the preview. Its filter API is
  kept but unused; only the reader's own previous/next and the continuous strip
  apply the rule.

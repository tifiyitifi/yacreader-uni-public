# 0025 - The panel keeps a fraction of the reader

- Date: 2026-11-19
- Status: accepted

## Context

The floating webtoon panel stored its place as absolute pixels, and it was put
there when the panel was constructed. On a book opened in a fresh window the
panel is shown before the reader has its final size: `clampToParent` then pins it
against the top-left corner of the small size, and nothing moves it afterwards.
Closing and reopening the book lost the place; switching books in the same
window did not, because by then the reader was already laid out. The panel was
also the only one of the floating panels that did not survive a window of another
size: its pixels were meaningless once the reader grew or shrank.

Storing the place again on hide would not fix it. The panel would be stored in
whatever corner the half-built window clamped it into, which is exactly the
losing value.

## Decision

The panel keeps its place as a fraction of the reader, and the fraction is
re-applied whenever the reader is resized.

- `WebtoonPanel::applyPositionFraction` places the panel at that fraction and
  clamps it to the reader, but keeps the fraction. A window that grows or shrinks
  calls it again with the same value, so the panel stays in the same relative
  corner instead of being clamped into the first size it saw.
- A negative fraction means the default place, not a fraction of zero: against
  the right edge, nine percent of the way down, so it sits above the drawing
  rather than over it. It stays negative while the reader has not moved the
  panel, so a later resize puts the panel against the new right edge.
- Dragging the panel by its title stores the fraction it was let go on. The
  absolute key of older builds is read once, when the reader is large enough to
  make the conversion meaningful, and is replaced by the fraction key.
- `Reset panel position and size`, in the settings page, forgets both: the place
  goes back to the default and the size flag is cleared, so the panel opens at
  the size its browsing page needs.

The size keeps its existing rule: only a drag of the grip marks the stored size
as the reader's own. Storing it on hide would turn the build's own default into a
reader's choice and bring back the bug where an upgrade could not make the panel
taller.

## Consequences

- Closing and reopening a book now keeps the panel where the reader left it,
  whatever size the window has at that moment.
- The same place follows a window that is resized, maximized or restored.
- A reader who reset the panel gets the top-right place back, and the reset is
  remembered instead of being undone by the next book.
- `WEBTOON_PANEL_POS` stays in the settings for one migration; nothing writes it
  any more.

# 0004 - Preview legibility, right column order and quiet vector controls

The right default column order was changed again after review: both sides should keep the two
mark buttons together directly after the merged page number. The current default is left
`ordinal, keep, delete, thumbnail, source page` and right `ordinal, keep, delete, source page,
thumbnail`. This preserves keep-before-delete and leaves only the final outer column different.
Settings carrying either previous right default (the initial mirrored order and the interim
`ordinal, source page, keep, delete, thumbnail` order) migrate to this default; custom orders,
including the old same-direction preset stored on the right, remain untouched.

Excluded rows were fading every cell to 38% opacity, which made merged ordinals and source
page numbers hard to read, especially when a page was marked for deletion or only kept pages
were shown. Selection also painted text over a lightened highlight with a non-selected text
colour. The delegate now leaves ordinals and source page numbers at normal text contrast in
every row and uses a restrained highlight blend for selection; only the thumbnail and
non-numeric decorations fade. Numeric column widths come from the view `QFontMetrics` and the
widest value the column can display, so larger UI fonts and longer page numbers do not clip.
The row `sizeHint()` and hit geometry use the same measurements.

The preview controls were a mix of Unicode glyphs (`↺`, `⚙`, `≡`, `⋯`) and unstyled tool
buttons, so their stroke, baseline and hover feedback depended on the fallback font. All
icon-only actions now use one theme-coloured vector icon set painted by `QPainter`: a reset
arrow, sliders for settings, a 2x3 dot grip, and a three-dot row menu. They share 28 px hit
targets and a quiet rounded ghost-button surface with hover, pressed and disabled states,
plus tooltips; the two mark toggles keep their distinct green check and red cross badges and
gain a hover halo. In separate export layout the drag grip, more menu and reset action are
disabled and lose their hand cursor and hover response. The preview content combo and the
settings dialog buttons use the same restrained rounded border language.

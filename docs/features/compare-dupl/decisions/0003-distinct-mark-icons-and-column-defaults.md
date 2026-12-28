# 0003 - Distinct mark toggle icons and explicit default column orders

The preview's keep and delete marks were two small square boxes with a glyph only when active.
That made the two actions look alike and made the active state read as a checkbox. They are
now two distinct circular toggle icons: a keep is a green filled badge with a white check, a
delete is a red filled badge with a white cross, and an unmarked control is a dim neutral
outline. The icons keep full strength when the rest of an excluded row is faded, show the
current action in a tooltip, and use a pointing-hand cursor. Clicking a lit icon clears it and
the two marks remain mutually exclusive.

Both default column orders now put the keep button before the delete button. The left default
is `merged number, keep, delete, thumbnail, source page`; the right default is `merged number,
source page, keep, delete, thumbnail`. The only difference in default placement is the
thumbnail sitting on the outer side. The settings preset that restores these defaults is
renamed from "Mirror sides" to "Default sides"; "Same direction" still gives both panes the
left order. Loading settings recognizes the previous default orders and moves them to the new
defaults, while a custom order - including the old same-direction preset stored on the right -
is preserved.

Superseded in part by 0004: the right default column order and the preview control styling were revised there.

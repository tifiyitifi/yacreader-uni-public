# 0012 - The mark colours are settings, not a theme

- Date: 2026-11-17
- Status: accepted

## Context

The page rail painted the in/out ranges in teal and the removal marks in red,
while the segment list numbered the same two kinds in light blue and red. The
same page therefore had two colours depending on which view was looked at, and a
reader could change neither. The teal was a leftover from the first rail; the
light blue is the colour the reader already reads as "kept".

A theme carries the palette of the window, and the two mark colours could have
been added to it. But a theme is a look the reader chooses as a whole, and
switching to a dark theme is not a statement about which pages are kept. Mark
colours are also a per-reader preference: they must survive a theme switch and a
theme update, and they mean nothing to the library, which has no cut mode.

## Decision

- The two colours live in `AppearanceConfiguration`, in the shared
  `[Appearance]` group, as `CutInOutColor` and `CutRemovalColor`. Their defaults
  are the colours the page editor used: `#5B9BD5` for the ranges to keep and
  `#C62828` for the runs to remove.
- A setter accepts only a valid `QColor` and stores it as `#RRGGBB`; alpha is
  not part of the setting. A stored value that no longer parses falls back to
  the default. The configuration emits `cutColorsChanged`, separate from
  `selectionChanged`, so a colour does not trigger a theme reload.
- The reader edits them in two places, both through the same
  `CutColorsWidget`: a section of Options, Appearance, and a non-modal window
  opened from the rail's gear menu. The second one exists so the page can be
  watched while the colour changes. The library's options do not show the
  widget.
- The segment list, the rail and the floating mark badge read one `CutColors`
  pair through a small `CutColorable` mixin, the same shape as `Themable`. The
  theme still owns the background and the text; a colour change only repaints
  the marks, and a theme change never touches the colours.
- On the rail, an in/out page is washed with the in/out colour at about 20%
  alpha, its band and border use it, and its `IN` / `OUT` badge is a darker
  version of it. The badge's glyph, the removal circle's minus and the floating
  badge's minus pick near-black or white from the colour's luminance, because a
  pale choice would hide a fixed white.
- The red warnings of the save and result dialogs stay red. They report a
  problem with the copy, not a page marked for removal, and a reader who picks
  a green removal colour must not turn a warning green.

## Consequences

- The same colour pair reaches three surfaces; a test sets two unmistakable
  values and reads them back from the rail, the segment list and the badge.
- `CutColorsWidget` is part of `common_gui`, so both the reader's options and
  the gear window use one implementation of the field, the picker and the reset.
- The appearance test covers the default, the round trip through the ini, the
  rejected invalid value and the fallback of a broken stored value.
- The feature guide stops naming "teal", "light blue" and "red" and points at
  the options instead; the page-cut rules gain the V section.
- No schema changes: the colours are a settings-file value, not a database one.

## Rejected alternatives

- **In the theme JSON**: switching or updating a theme would reset the colours,
  and a theme would have to describe a reader-only feature the library never
  shows.
- **A fixed pair, close to the current light blue and red**: the reader asked to
  choose them, and a reader with a colour-vision deficiency may need a pair the
  defaults do not provide.
- **Alpha in the setting**: the surfaces use their own alpha (the rail's wash,
  the band, the badge), so an alpha in the stored colour would be applied twice
  and differently on each surface.
- **Letting the save warnings follow the removal colour**: danger red is a
  separate message; tying it to a mark colour would make a warning disappear
  into a colour the reader chose for something else.
- **Showing the editor in the library's options too**: the library has no cut
  mode, so the section would be dead there.

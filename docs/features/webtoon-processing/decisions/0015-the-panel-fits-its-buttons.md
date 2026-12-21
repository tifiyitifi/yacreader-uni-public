# 0015 - The panel fits its buttons and does not take the theme's colours

- Date: 2026-11-18
- Status: accepted

## Context

The panel opens over the page with a dark glass ground it paints itself. Two
problems came from that.

An older build wrote its own default size (500x640) on every hide. That is
shorter than the browsing page's grid, so the last buttons were scrolled out of
sight, and every upgrade kept the stored number. The reader asked for the panel
to open at the size that shows every button, unless the screen is too small, and
for a size they set themselves to survive upgrades.

The section headings used `palette(mid)` and everything else the interface
palette. On a light theme the palette is light, so pale text sat on the dark
glass and was hard to read.

## Decision

The natural size is the layout's size hint after activation (header, the taller
of the two action pages, the history header, the information bar and the help
header), at the current font, clamped to the reader window on show. A stored size
is used only when `WEBTOON_PANEL_SIZE_SET` says the reader set it with the grip.
The first time a build with this flag runs, a stored size that is at least the
natural one is taken as the reader's and marked; a smaller one is ignored and the
panel opens natural. Hiding the panel no longer writes a size; only the end of a
grip drag writes it, and it writes the flag too.

The panel keeps its glass in every theme, so its children are coloured for it
with one style sheet, and the three colours (body text, secondary text, glass)
are exposed as `WebtoonPanel::textColor`, `mutedColor` and `glassColor`. A test
checks their contrast over a white page and over a black one.

## Consequences

- An upgrade can ignore one old stored size, once; after that the reader's own
  size is kept because the flag is part of the settings.
- A screen too small for the natural size lets the action grid scroll instead of
  putting buttons outside the panel.
- The panel looks the same in the light and the dark theme, which is what the
  glass requires; the free-rotate message box is coloured with it too.
- A theme that changes the highlight colour does not change the panel's accent;
  the panel's own look is fixed on purpose.

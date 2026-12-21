# 0005 - The tool window's ground follows the reader theme

- Status: accepted
- Applies to: the pane's tool window and every window torn off it
- Supersedes: the fixed dark glass of `X19`

## The decision

The window's ground and its two text weights come from the **reader theme**, not
from a fixed dark glass and not from the application palette. They are taken from
the theme's tool surface, `theme.goToFlowWidget.flowBackgroundColor` and
`flowTextColor`, the same pair the cut flow, the cut segment panel and the cut
preview already use. The ground keeps the glass's alpha, so the page still shows
faintly through it; the text, the muted text and every control the window draws
are derived from the theme's text colour. A theme change rebuilds the sheet and
repaints the window (`Themable`).

A theme that carries no such colours - a fixture that has not set one - falls back
to the dark glass the window used before this decision.

## Why

The fixed glass was a workaround: the window is a style-sheet subtree, and Qt
stops palette propagation at a `WA_StyleSheet` widget. The reader sets its own
palette from the theme's background (`Viewer::updateBackgroundColor`); the window
never received it, so any child that filled itself took the application palette
instead. On a dark desktop that palette was close enough to the glass to hide the
defect; on a light one it painted the scrolled sections `#F0F0F0` under the
window's light text, and the panel became unusable. A fixed dark glass also could
not follow a light reader theme, which is a shape the theme system already ships.

Deriving the ground from the theme fixes both: the window no longer guesses what
the desktop palette does, and a light theme gets a light sheet with dark text.

## Consequences

- `X19` changes meaning: it is no longer "the same glass under every theme" but
  "the theme's ground, readable over a light and a dark page". The register row
  names this record; the old wording is superseded, not deleted.
- `X35` states the other half: no child may paint the application palette over
  that ground. The section host is kept transparent even though
  `QScrollArea::setWidget()` turns its `autoFillBackground` back on.
- `tool_panel_test` measures the ground under a light application palette, and
  measures the contrast of both themes over the two extreme pages.
- `theToolWindowColoursStayReadableOnEveryTheme` now reads the colours of a
  window, not a static pair: the fixture and the panel cannot drift apart.
- The cross-page block and the settings groups inherit the same colours because
  they are children of the window; no second palette is introduced.

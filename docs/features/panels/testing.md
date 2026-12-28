# Floating panels - testing

A panel change is not finished until three gates agree.

| Gate | Question | Cost |
| --- | --- | --- |
| Fixtures (`ctest`) | does each named rule still hold, and does the suite pass | seconds |
| Reader | does the window behave on a real page, with a real pointer | one session |
| Eye | does the window, its glass and its folds look right | one session |

## 1. Fixtures

```
ctest --test-dir build-debug -R "floating_panel_test|tool_panel_test" --output-on-failure
```

- `floating_panel_test` holds the base: the clamp, the two anchors, the default
  place and its double click, the drag that writes once, the stored place, the
  grip and the visibility report.
- `tool_panel_test` holds the window: the fold and its memory, the content above
  the sections, the section drag
  and its insertion line, the cancelled drag and the Escape that cancels it, the
  stored order, the hidden section, the title bar that moves the window and the
  status line in it, the tear-off into a window of its own, the drop that joins
  another window, the window rebuilt on the next opening, the reset that puts
  every section back, the wheel that scrolls a section over an unfocused field
  without changing its value, the ground that follows the reader theme, the
  ground that does not take the system palette when the two disagree, and the
  contrast of both themes.
- `webtoon_sections_test` holds the grouped surface of the processing tools: the
  order of the groups, two columns per group, every group open at the start and
  folding only by the reader's choice, the reset next to the 180 degree turn,
  the window as tall as its groups and growing when one appears, the actions that
  hide when the page cannot take them, the session that replaces the browsing
  groups, the history group with its undo pair and step list, the help as the
  last group and closed, and the pinned status line.

Both build the real widgets against the `yacreader_gui` objects; they do not
need a comic. They write their settings to a temporary ini file, so they never
touch the developer's own configuration.

Do not run a bare GUI test executable on a headless machine: the CMake test
properties inject `QT_QPA_PLATFORM=offscreen`. Use `ctest`, or pass
`-o <file>,txt` when a console-less run prints nothing.

## 2. The reader

The window is built by a reading pane from the step that moves the webtoon
controls into it. Until then, the reader-side checks are the ones that step adds:

- one window per pane, dragged by its title bar, resized from its corner;
- a section folded, the book reopened, the section still folded;
- a section dragged over another and dropped: the order changes and survives a
  reopen;
- a section dragged out of the window and dropped: a second window follows the
  pointer, and the book reopened brings it back;
- that window dropped onto the first: the section returns in place;
- Escape during a drag: nothing moves;
- Reset panel layout: one window again, every section in it, unfolded;
- a hidden section still hidden after a reorder;
- a long section scrolled with the wheel over an unfocused field: the section
  moves, the value stays; focused, the wheel changes the value;
- the window over a light page and a dark page: readable text;
- the window on a light system palette with a dark reader theme: the sections
  keep the window's ground, no white block appears, and the cross-page combo's
  popup stays readable.

## 3. The eye

A person looks at the window over a real page:

- the glass takes the theme's ground, the text is legible, no section paints its
  own ground;
- a light theme and a dark theme both read, and the window changes when the theme
  does;
- the title bar's grip is visible and the pointer changes over it;
- the insertion line appears between blocks, not across a block;
- a folded block reads as a title, not as an empty box.

A change that only touches the store or the geometry does not need the eye. A
change to the glass, the fold arrow or the insertion line does.

# 0001 - One tool window with sections, not a window per tool

- Status: accepted
- Applies to: every floating panel of the reader

## The decision

The reader's tools share **one window per reading pane**, made of **sections**
that fold. A section may be dragged inside its window, and a later step lets it
be torn out into a window of its own or dropped on another window. The OCR note
and the capture workspace are not sections: they stay windows of their own.

## Why

The panels grew one at a time, each with its own drag, clamp, place key and fade.
By the time six of them existed, opening the webtoon controls, the source map,
the capture workspace and the note at once put four surfaces over the page, three
of them defaulting to the right edge. Adding the single-page operations would
have made it five.

The tools also share a life: a reader who turns a page in the processing mode
also joins a slice, looks at the cut and undoes a step. Keeping each in its own
window means a pile of small windows to move, fold and lose. Sections in one
window are a stack the reader arranges once.

## Options that were rejected

**A `QDockWidget` per tool.** A dock is a top-level window. It goes behind the
reader, does not follow it full screen, and cannot be a child of a comparison
pane. The existing panels rely on being child widgets: they lie on the page,
fade, and belong to one pane. The dock system also brings its own title bars and
float/dock machinery, which would replace the look rather than reuse it.

**A tab per tool.** Tabs show one tool at a time. Direction, the cut state and
the scan progress have to be visible together; a reader should not have to
switch a tab to find out whether the scan finished. A folded section is a
vertical tab that still shows its title, without a second tab mechanism.

**A separate floating window per tool, as today.** It is the cheapest change for
any one tool and the most expensive for the reader: overlapping defaults, one
position per tool to remember, and a new window for every future tool.

**Merging the note or the capture workspace in.** The note is laid out in the
gap above the page and moves with the page; the capture workspace is a task
surface with text and a splitter. Neither is a stackable control, and forcing
either into the window would break its placement rule or its size.

## Consequences

- The base panel, the section and the window are shared code; a new tool is a
  section, not a new drag implementation.
- A section's state (fold, order) belongs to its id, so a tear-off step can move
  it between windows without losing it.
- The reader's layout reset covers one namespace instead of four old keys.
- The old panels keep their own keys until they are moved; that migration is
  part of moving each one, not a global rewrite.

# 0006 - The window keeps the height the scroll area asked for

- Status: accepted
- Applies to: every tool window built on `ToolPanel`
- Refines: `X36`

## The decision

A tool window has two notions of "how tall the content is", and they are not the
same number:

- `contentHeight()` is the whole of it: the header, the status strip, every
  visible section and the spacing the layout puts between them.
- `naturalSize()` is that same height **clamped** to what a window may take
  (160..820). It is the size a window asks for when it is first placed.

Growing to the content (`ensureContentFits()`) uses the clamped one, on
purpose: a tool window should not take the whole reader just because its help
is long. When the clamp bites, the rest of the height comes from the scroll
area: the window is grown by what the vertical scroll bar still misses, and that
height belongs to the content as much as the clamped part does.

Giving height back (`shrinkToContent()`) therefore compares against
`contentHeight()`, never against the clamped value. It also counts the layout's
spacing, so the number it compares with is the one the scroll area actually
needs. A fold still passes the height it released and may give exactly that
back, even while the scroll bar is visible.

## Why

`setStatus()` runs on every measurement event of a webtoon, and it called
`shrinkToContent()` unconditionally. With a long tool list the content is above
820, so the window lived at `820 + what the scroll bar missed`. Each event
shrank it back to the clamped 820 and the next `fitWindow()` grew it again: the
bottom edge of the panel jumped between two heights for as long as the book was
being measured. The two callers disagreed about the height of the same content,
and the reader saw the disagreement.

The same comparison was a few pixels short even for a window under the cap: the
sum of the section hints left out the 2 px the layout puts between them, so a
shrink could always take those pixels and the scroll area always asked for them
back.

## Consequences

- `X39` states the rule; `X36` keeps its half ("a status line that gets shorter
  takes the height it lent back") and is read through this record.
- `aStatusUpdateKeepsTheHeightItDidNotRelease` holds it: a window settled above
  the cap does not move when an update changes nothing.
- `naturalSize()` keeps the cap. A window whose content is longer than 820 still
  scrolls on a short reader; it just no longer oscillates.

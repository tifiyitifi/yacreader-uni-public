# 0004 - The mode is entered by a setting

- Date: 2026-11-18
- Status: accepted

## Context

A webtoon is read page by page whether or not the reader wants to edit the
cuts. The mode is where the cuts are shown, and asking for it every time would
make the common case a menu trip. On the other hand, a page manga must never be
put in it.

## Decision

`WEBTOON_PROCESSING_AUTO_ENTER`, on by default, opens a book recognised as a
webtoon in the mode. `View > Webtoon processing` is the manual entry and exit.
The mode keeps the reader on pages and turns slicing on for this book when the
stored switch is off, without writing the switch. Leaving by hand is remembered
for the open book: the measurement goes on, the mode does not come back by
itself.

## Consequences

- No library entry point and no command-line flag: the mode belongs to reading a
  book, not to opening it.
- The automatic entry waits one event-loop turn after detection, when the table
  has settled.
- Comparison, OCR and the page editor stay out of each other's way: each leaves
  the others when it starts, and the mode leaves them when it starts.

# 0001 - The reader asks the library window to reveal the comic

## Status

Accepted.

## Context

The reader and the library are separate processes. The reader knows the comic it
has open, and the library owns the folder tree, the selection and the QML views.
A "locate in library" entry has to end with the library window showing the folder
of the comic, its row selected and a frame over the cover.

The reader also has to work when the library is not running: it was opened from a
library that has since been closed, or the reader was launched on its own.

## Options

1. **A new IPC message, handled by the running window.** The reader sends the
   library root, the comic id and the path over the existing local socket. The
   window navigates on its own thread. When no window is listening, the reader
   starts the library with the same target on the command line.
2. **The reader opens the library database and starts a second library window on
   the target.** The database read is possible, but the window's order, sidebar,
   history and unified page live in the running process. A second window would
   also be refused by the single-instance check.
3. **Reuse the library's "Show in library" action.** It exists only for a row of
   the All libraries page and only opens the folder, without selecting the comic
   or marking it. The reader is not on that page.

## Decision

Option 1. The local socket is the established seam between the two applications,
and the window is the only side that can navigate its own views. The request is
added as a new message value so an older peer ignores it and the reader reports a
compatible failure instead of corrupting a shared format.

The provider runs on the connection thread and marshals to the window with
`BlockingQueuedConnection`, like the unified-order and history providers. The
answer is sent after the navigation is committed, so the reader does not report
success for a folder that was never opened. The blue frame is scheduled after the
answer and never blocks the reader.

For the library that is not running, the request travels on the command line,
because there is no socket to answer and starting the process first would race
with the window's own load. The same entry point (`locateComicInLibrary`) serves
both paths, so a folder is opened the same way whichever one asked.

## Consequences

- A headless server holds the same socket name but has no provider: it answers
  that it has no window, and the reader shows that message.
- The root is sent with the id because a legacy id only names a library while the
  process that handed it out lives.
- The selection and the frame are two separate steps: the selection is synchronous,
  the scroll and the animation wait for the QML delegate of the row.

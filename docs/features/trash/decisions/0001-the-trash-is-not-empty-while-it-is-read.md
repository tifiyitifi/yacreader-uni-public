# 0001 - The Trash is not an empty list while it is being read

Date: 2026-12-02
Status: accepted

## Context

A reader deleted a comic with the default policy, the comic left the list, and
the Trash entry said it was empty. Checking again a moment later showed the
comic: the deletion had worked, and the page had been drawing an order that did
not exist yet.

Two things met there. `Session::setLibraries()` drops the order of a page whose
content changed, and the page drew that missing order with the empty-trash
message. And the build for the Trash was queued behind a build that was still
scanning every library for the page the reader had just left, so the missing
order lasted as long as that scan.

## Decision

A page has three states: no order yet, an order with no rows, and an order with
rows. Only the second is an empty page. While there is no order,
`LibraryWindow::showUnifiedPage()` keeps the comics view and names the page as
indexing; the empty Trash message is reserved for an order that was built and has
no rows.

A page switch stops the build of the page that is gone. `Session::rebuild()`
sets the cancellation flag when the build in flight was started for another list
or another content, and `readSortKeys()` reads that flag while it walks a
library. The pending build starts when the cancelled one returns.

## Consequences

- A deleted comic is never announced as lost because its page is still being read.
- The Trash opens after reading the trash table alone, not after a scan of the
  comics of every library.
- A cancelled build is reported as cancelled, not as a library that could not be
  read; the failed-library hint keeps meaning a real failure.

## Alternatives rejected

- Keep drawing the empty Trash and rely on the build finishing soon: on a big
  library the message was wrong for seconds, and that is the report.
- Build the Trash order synchronously: the window would freeze for the read it
  exists to move off the interface thread.
- Show a modal progress dialog for the switch: the page already has a title and a
  pager, and the read is short once it is not queued.

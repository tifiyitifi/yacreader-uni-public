# 0007 - File operations take the library maintenance lock

Date: 2026-12-26
Status: accepted

## Context

The reader registers a copy with the library and then deletes the original. The
registration starts a folder scan on the library creator thread, which holds
`LibraryMaintenanceLock` while it reads the folder and writes the comic rows.
The deletion path in `comic_deletion.cpp` opened the database and moved the file
without taking that lock. The two could therefore run at the same time: the scan
could re-add a row for a file the deletion had just moved, read a file while it
was being moved, or collide with the deletion's transaction.

Making the deletion fail immediately on a busy lock would break the normal save
flow, because the scan it just started is often still running when the delete
request arrives.

## Decision

The operations that move a comic file or write its deletion, recycle or restore
rows take `LibraryMaintenanceLock` before touching the file or the database.
They ask for the lock with a short wait (`tryLockFor()`, three seconds) instead
of failing at once, so a folder scan that has just started can finish first. A
lock that is still held after the wait makes the operation fail with the lock
error and leaves the file and every row untouched. Folder deletion takes the
lock once for the whole folder and calls the internal deletion body without
taking it again.

The reader's save panel also reads the shared delete policy for the wording of
its option that removes the original, so the label promises the same destination
the deletion uses.

## Consequences

- A deletion waits briefly behind a scan instead of racing it; on a library
  busy with a longer maintenance operation it fails safely and can be retried.
- The scan, update, backup, restore and delete paths that use the maintenance
  lock are now mutually exclusive for the file and the database.
- The three-second wait stays under the local client's five-second answer
  timeout, so a waiting deletion still replies before the reader gives up.
- The label and the actual destination agree under either delete policy.

## Alternatives rejected

- Make deletion fail immediately when the lock is held: the usual
  copy-then-delete flow would report failure while its own scan was still
  running.
- Wait indefinitely: a backup or restore holding the lock would freeze the
  library window or the reader's local connection with no way to report it.
- Serialize only inside the reader's save flow: other delete callers, such as
  the library window and the local server, would still race a scan.

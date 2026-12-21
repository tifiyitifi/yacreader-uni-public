# 0019 - The file is a snapshot, not a verdict

Date: 2026-11-28
Status: accepted

## Context

`I20` said a half-measured book stores nothing: `webtoonSliceDocument` returned
false until every page shape, every seam and every page's content had been
measured and every run cut. The reason was a table taken from a half-measured
strip: it describes a book that does not exist, and a page published from it is
frozen (`0013`), so the wrong rows would stay.

The rule contradicts the one the reader uses to *show* a page. `H31` says a page
is shown when its own content, the page below it and the two seams beside it are
measured. A 1825-page book therefore has pages that are final one at a time,
while `I20` kept all of them, the reader's lines and the seams off the disk until
the last page of the book.

On 2026-11-28 a reader corrected a long book up to its 37th file page. The
counters stood at `content 1135 · seams 533` of 1825 and 1824, the two numbers
matching the last saved state to the unit. The file next to the comic did not
exist and the "save the cut data now" button said nothing. The lines survived
only in the per-user measurement cache, which a version change, a re-measure or
the 64-book cap removes, and which cannot be read outside the reader.

`document.cuts` is not read back: `stateFrom` takes the sizes, the seams, the
content flags, the rotations and the layer, and rebuilds the table. The
"complete" check was therefore protecting an export, not the state the next open
needs.

## Decision

- The sidecar is a snapshot of what the reader knows now, not a verdict on the
  whole book. The pages, the machine's seam answers, the reader's layer, the
  background, the rotations, the forced splits and the cut anchors are written
  while the book is still being measured.
- `kind.complete` means "the cut table in this file covers the whole book". A
  snapshot has no `cuts`, no `measurement` and carries `complete: false`. A file
  without cuts is a valid file to resume from, not a broken one.
- The cut table and the measurement blob stay whole-book parts: the table because
  a virtual page number is book-global and a published page is frozen, the blob
  because it is 26 MB. They are written once, when the book completes.
- A burst of measured pages and seams is one write, 1.5 s after it settles. An
  explicit save (`Ctrl+S`, the panel's save, `Save and stay`) writes at once. The
  comic and a revision of the state are remembered, so a page turn or a panel
  refresh does not rewrite the table of a finished book.
- The end of the sequential load starts the content and seam sweeps. A sweep that
  moves neither counter for 45 s drops its in-flight jobs and asks again. A pair
  whose page (or shape) never arrived once the loader is done is settled without
  an answer: it is left out of `machineSeams`, not invented, and it no longer
  keeps the table off the disk.
- The reader's corrections and the machine's per-page measurement can be written
  as one dataset beside the comic (`W113`), because the rows a rule change is
  tuned against should not be read out of a binary cache.

## Alternatives rejected

- **Write a partial cut table.** The table is the whole book's page sequence;
  runs are cut nearest-first, so the pages that are final do not form a prefix,
  and a provisional row adopted by `0013` would never be cut again.
- **Keep the layer only in the cache.** That is the defect: the cache is capped,
  version-keyed and cleared by a re-measure.
- **Keep `I20` and make the sweep faster.** Speed does not answer a book whose
  sweep stopped, and it still throws the session away at any point before the
  last page.
- **Ask the reader to press save now and then.** The button existed and said
  nothing; a file that is only written when the reader guesses right is not a
  store.

## Consequences

- A book in the middle of a sweep has a file of about a hundred kilobytes; the
  completed table is five megabytes and is written once.
- A background write never carries an unsaved manual-cut draft: the layer is
  written when the reader saves it, so `Discard` can still take it back.
- A consumer of the file must read `kind.complete`: `cuts` empty means "not yet",
  not "nothing to cut".
- The database write follows the same triggers, so a library store is no longer
  all-or-nothing either.
- Two readers on the same book still race: the last writer wins, as before. The
  revision check only stops this session from rewriting what it already wrote; it
  does not merge another session's layer. That is a known limit, named here
  rather than guessed at in the store.

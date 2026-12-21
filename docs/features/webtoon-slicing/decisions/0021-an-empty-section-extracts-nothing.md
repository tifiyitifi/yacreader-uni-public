# 0021 - An empty section extracts nothing

- Status: accepted
- Applies to: `CompressedArchive::getAllData` (7z backend),
  `FileComic::getSections`, `FileComic::process`

## Context

A 1825-page book (a 2.0 GB zip whose entries are almost in page order, with
local swaps) is opened at page 43. `FileComic::getSections` splits the run of
archive indices that holds that page, because the load has to start at the page
the reader left. When the page is the first of its run, the split leaves an
empty half, and that empty vector is part of the section list.

`FileComic::process` then asks the archive for each section in turn. The 7z
backend's `CompressedArchive::getAllData` treated an empty index list as "no
filter" and called `IInArchive::Extract(nullptr, -1)`, which extracts **every**
entry. So each empty half re-read the whole book. The log of a real run showed
`[comic-load] extracted 40569 of 1825` before the window had left "Reading the
file…": the loader was not stuck, it was doing the same work again and again,
and `imagesLoaded` never arrived, so the sweep never started. The working set
reached about 3 GB.

The split also kept re-arming after the target section (`sectionIndex` and
`sectionCount` became equal again), so it produced one empty half for every later
run, not one in total. The libarchive and unarr backends already returned on an
empty list; only the 7z backend differed.

## Decision

`CompressedArchive::getAllData` returns immediately for an empty index list.
Empty means "nothing to extract" on every backend, and the loader may still be
handed an empty section by the split: that is a no-op, not a reason to read the
archive again.

`FileComic::getSections` keeps the split: it is what lets the load start at the
reader's page. Its empty half is harmless once the archive honours the contract.
Stopping the split from re-arming is an ordering change, not this defect, and is
left for a later pass.

## Consequences

- The 1825-page book loads in about 14 s (measured, release, the same machine)
  instead of about an hour; `imagesLoaded` arrives with 1825 of 1825 pages, the
  sweep starts, and the book completes (1824 seams, a complete sidecar).
- A book whose archive order is not its page order no longer pays for the whole
  archive once per run. On a solid archive the old path was worse still: each
  empty section decompressed the book from its start.
- A section with pages still extracts exactly its indices.
- `anEmptySectionExtractsNothing` extracts three entries on the old code and
  none on the new one.

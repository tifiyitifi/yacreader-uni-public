# 0014 - PDF, EPUB and folder writing are out of scope

- Date: 2026-11-18
- Status: accepted

## Context

The cut writer has one contract: it reads the pages of the source in order and
copies their bytes unchanged into a new zip. Nothing is decoded and nothing is
re-encoded, so a page that was a JPEG stays the same JPEG and the copy can be
compared with the original byte for byte. A `.cbz` or `.zip` source keeps its
suffix; a readable non-zip archive is repacked as a `.cbz`, because the bytes of
its entries are still just files inside a container.

Three source kinds do not fit that contract:

- A folder comic has no container to write, and turning it into a zip would
  change the kind of file the reader opened.
- A PDF stores pages as objects in a document with its own cross-reference
  table, resources and optional content, not as independent files in a zip.
- An EPUB is a zip, but its pages are XHTML documents and its reading order is
  the spine of a package document; copying entries would duplicate the container
  without cutting a page.

The save panel already classifies these sources (`SourceKind::Folder`,
`SourceKind::Pdf`, `SourceKind::Epub`), keeps the save button off and says why.
That is the current behaviour, not an accident of an unfinished branch.

## Decision

- The cutter writes zip containers only. A folder, a PDF and an EPUB are
  refused with the reason shown in the save panel; they are never silently
  converted.
- Writing them is not a hidden branch to be completed inside this writer. Each
  one needs a writer of its own: image files for a folder, a page tree for a
  PDF, and the spine plus its XHTML for an EPUB. If one is ever taken on, it
  starts as a feature with its own contract and its own tests.
- The refusal is stated in the feature documentation, so a reader does not read
  the off button as a bug waiting for a fix.

## Consequences

- The byte-for-byte guarantee stays simple and testable: one writer, one
  contract, and a comparison that can say a pair is identical.
- A reader with only PDFs or only folder comics cannot use the cutter yet. The
  panel says so before the name is typed.
- Repacking a readable non-zip archive as `.cbz` remains allowed: its entries
  are already independent files, so the same contract holds.

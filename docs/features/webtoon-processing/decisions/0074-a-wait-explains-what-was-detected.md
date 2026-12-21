# 0074 - A wait explains what was detected

Date: 2026-12-17
Status: accepted; it adds `W132`.

## Context

Opening a long archive for the first time can wait on the sequential read, the
first measurement of every page and, on a solid archive, the unpacking of the
pages before the one asked for. The panel only had its stage line and the
middle showed the generic `Loading... please wait!`, so the reader could not
tell a first measurement from a resumed one or from an archive that has to
unpack everything before a later page.

The facts are in the process, not in the file suffix: a RAR may be solid or not,
the 7z backend reports `kpidSolid`, the libarchive and unarr backends cannot
tell, Webtoon slicing is off by default, and the panel does not even exist until
the first page shape is measured. A previous explanation that called every long
RAR solid and every first open a full measurement was therefore wrong in several
cases.

## Decision

- `CompressedArchive::isSolid` returns `Unknown`, `NotSolid` or `Solid`, and only
  the 7z backend asks `IInArchive::GetArchiveProperty(kpidSolid)`. A missing or
  non-boolean property is `Unknown`.
- `FileComic::process` emits `archiveSolidKnown` after opening the archive, on
  the loader thread, queued to `Render`; the archive is never opened on the GUI
  thread to ask.
- `Render` records whether the measurement came from storage or the log
  (`Resumed`) or neither (`Fresh`), and whether the page on screen is waiting
  for bytes.
- `Webtoon::waitReasons` is the pure decision over those facts. It names the
  first measurement or the resumed measurement only when there is measurement
  work for a decided webtoon, and names a solid archive only when the backend
  reported `Solid` while measuring or waiting for a page. A finished book with
  nothing waiting yields no reason.
- `WebtoonTools` gets an explanation line in its status block; `setStatus` and
  `setWaitExplanation` update it only when its text changes, so progress ticks
  do not relay out the panel. When the panel is hidden, `Viewer` puts the same
  reasons under `Loading... please wait!` in the middle instead.

## Alternatives rejected

- Inferring solid from the `.rar` or `.cbr` suffix: the same extension covers
  non-solid archives, and other formats can be solid too.
- Always showing the explanation while the book is open: a ready book with no
  wait is not waiting for anything, and the line would become noise.
- Replacing `Loading... please wait!` unconditionally: the message is shared by
  ordinary page loads and other webtoon waits that are not a measurement or a
  solid archive.

## Consequences

`W132` holds it. `theWaitExplanationNamesOnlyWhatWasDetected` and
`theWaitExplanationFillsTheStatusBlockOnlyWhileItApplies` hold the decision and
the panel line; `thePanelExplainsTheFirstMeasurement` holds the first
measurement end to end; a real solid archive is the manual corpus check.

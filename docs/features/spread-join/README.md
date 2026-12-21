# Joining manga spreads

A page manga is often scanned one half of a spread at a time. Turn on **Join
manga spreads** and the reader joins the two halves that are one picture, so the
spread is shown whole — in double page mode and in single page mode alike. The
switch is a setting: the View menu, the Options dialog and the cross-page block
of the tool window all show the same one, and the menu entry has no key of its
own.

The scan runs in the background while the book can still be read. Its progress,
its sensitivity and the corrections are in the cross-page block, which appears
with the scan. Sensitivity is **Strict** (misses more spreads), **Balanced** (the
default) or **Loose** (joins doubtful pages). The auto-join switch in the block
turns joining off and on without leaving the page, and stays usable while the
join is off.

The scan is remembered with the book, in the library database for a comic that
belongs to one and in the reader's cache for a comic opened on its own. Opening
the same book again does not read its pages again; a scan interrupted by closing
the reader resumes where it stopped. **Measure again** in the block, or
**Measure page spreads again** in the View menu, forgets the automatic scan and
measures the book again, keeping the manual corrections. Changing Sensitivity or the overlap limit also measures the
book again, because the stored scan belongs to the settings it was measured
with.

When the automatic check cannot measure a pair — a scan that lost the middle of
a spread looks like this — the reader joins it by hand with *this page on the
left* or *this page on the right*. The page on screen and the next one become
one picture; pressing the direction that is already joined drops the verdict and
lets the scan decide again. **Not a spread** marks a pair the scan got wrong, and
pressing it again undoes it. The verdicts are remembered with the library record
of the comic (or in the reader's cache for a comic opened on its own), so another
machine still has them; the clear button drops every manual verdict of the open
comic. There is no menu action and no key for a single join: the corrections live
only in the block.

A joined spread is one view. A next or previous step crosses the whole spread,
and going back from one spread lands on the start of the previous one, not on
its hidden second half. Continuous scroll hides the second half and gives it no
room of its own. The picture is the two pages with their blank inner margins
trimmed, and with the strip both files share removed when the export duplicated
it.

A webtoon is never scanned. A book whose pages are all landscape, or too tall to
be half of a spread, stops the scan after a short run and reports no progress.
The × on the cross-page block hides it until K or the View menu brings it back.

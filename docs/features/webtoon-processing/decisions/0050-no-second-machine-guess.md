# 0050 - No second machine guess

Date: 2026-11-24
Status: accepted. The bullet that gives a folded page no way back is superseded by
[0051](0051-a-fold-is-a-join.md); removing `splitCurrentPage()` still stands.

## Context

A reader stopped on a page of a real book that held a drawing and a "to be
continued" credit, with the blank between them compressed away. The page was one
virtual page with two bands, both of the same file page. The Join group showed
only `Join above` and `Join below`: there was no way back, and the reader asked
for one.

There was nothing to take back. The page was not a join: `minPanelAspect` had
folded the flat credit into the drawing's page, and the two bands are how one
page shows two visible ranges. Two things made the report likely:

- `WebtoonTools::setLocation()` counted **bands** and said "joined across 2
  pages" whenever a page had more than one, so the panel itself called the page a
  join, whatever its bands were.
- The only action that could have cut the page again, `Split this page`
  (`Render::splitCurrentPage()`), cut the **tallest band in its middle**. On a
  folded page that is a cut through the drawing, chosen by the same rules the
  reader was disagreeing with.

The reader's rule: a request to change the machine's cut means the machine's
logic was wrong. A second guess by that logic is not the answer.

## Decision

- There is no action that lets the machine split a cut page again.
  `Render::splitCurrentPage()` and its `Split this page` entry in the View and
  right-click menus are removed. The manual cut is the only way to split a page:
  the reader draws the line, and that line is stored as their own mark.
- The way back is offered only for a page that was actually joined, and its words
  say who joined it: `Cancel the join` for the reader's own join, `Dismantle the
  join` for the machine's seam measurement (the seam is marked, never rewritten),
  and `Restore the automatic join` on either page beside a dismantled seam.
  `Render::currentWebtoonUnjoinAction()` decides which one the page offers.
- A page with several bands of one file page offers none of them, and the line
  under the page count says `%1 drawings on this page`; only bands from different
  file pages are `joined across %1 file pages`.

## Alternatives rejected

- Make `splitCurrentPage()` band-aware and cut at the blank between the bands:
  still the machine choosing a row, and on a page of three bands it would have to
  choose which blank; the reader's line is the same gesture and is unambiguous.
- Keep the split as a menu-only escape hatch while hiding it from the panel: the
  reader asked for no such button, and a hidden one is worse than none.
- Add a fold override (`do not fold this drawing`) so the reader's answer is a
  mark on the machine's decision: a forced cut already does that, survives a
  re-cut the same way, and needs no new field, version bump or slicer path.

## Consequences

- `aFoldedPageOffersNoWayBack` holds the rule; `theLocationLineNamesEachBand`
  holds the words; `theWayBackFollowsWhoJoinedThePage` holds the three labels.
- A page the machine cut as one page is corrected in the manual cut. Its line is a
  `UserCut`, like any other line the reader draws, and the session's save rules
  apply to it (`W2`, `W86`).
- A draft is dirtied in the tests by the strip's region toggle rather than by a
  split, because the split no longer exists outside the reader's own hand.

## Update (2026-11-25)

The words about a button label above are superseded by decisions/0053-one-boundary-one-answer.md: taking a join apart is always `Cancel the join` and putting it back is an ordinary join click. The mark and the mechanism (UserUnfold, the automatic table, no re-cut) stay as they are.

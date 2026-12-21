# Two comics side by side - recurrences

The symptoms that have come back and the couplings that let them back in. The
`Held by` column names the rule that states the behaviour; the fixture is named
by that rule's coverage token.

## R - the complaints

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| The bulb moves to the pane that finished loading last, especially after a swap | A page that arrives from a load is taken for a page the reader turned; the control has to move only on a click, the wheel, the focus, the switch key and the swap | B1, B8, B9 |
| The rings turn into a bulb on press, so the click releases as a request for the keyboard | The press itself gives the pane the focus, and the mouse focus was read as a pane choice | B10 |
| A press on the page widget the pane no longer shows takes the control back | The filter was left on the widget that was current when it was installed instead of being moved with the pane | B9 |
| Linking the pages jumps both panes to one page number | The link was implemented as an alignment instead of a rule for the next turn | B2, B3 |
| The pair falls apart at the end of the shorter comic | The difference was rewritten to the clamped page instead of being kept | B5 |
| The same comic gets two titles, one over each half | The pane titles were filled without asking whether the two paths name one file | B11 |
| A comparison opens half entered: a right pane appears, but the left viewer refuses the mode | The page editor and the comparison both own the pointer; the refusal has to happen before either pane is touched | B12 |
| The two panes disagree about what a page number means | Spread join or slicing was left on in one or both panes, so a virtual page met a file page | B13 |
| Deleting one comic closes the other pane or takes its page | The deletion was treated as the end of the comparison instead of an operation of one pane | B14 |
| Fit or zoom changes one pane and leaves the other at its old size | The mode was applied to the active viewer only instead of to the pair | B15 |

## C - the couplings

| Input read by several parts | What breaks when one part changes | Held by |
| --- | --- | --- |
| The pane that has the keys | A click, a wheel, a scrollbar, the toggle key, the bulb and the swap all move it; each has to send the keyboard to the new pane or the next arrow key goes to the old one | B8, B9, B10 |
| `leftPage` and `rightPage` | The link, the difference, the clamp and the swap all read them; a change to one page must pass through the session, never be written straight into a viewer | B3, B4, B5, B6 |
| The splitter | The overlay is a child of its pane, while the shared title is placed from the handle; both have to follow a drag and a programmatic resize | B11 |
| Spread join and webtoon slicing | The two panes force them off, the menu shows the forced state, and leaving restores the reader's own switches | B13 |
| The two pane lists | A deletion has to leave both copies of the list in step without moving the pane that did not show the comic | B14 |

A change to the active-side rule, the link or the pane lists moves the whole
table above; say which rows it moves.

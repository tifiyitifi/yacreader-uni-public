# Duplicate pages in a comparison - recurrences

The symptoms that have come back and the couplings that let them back in. The
`Held by` column names the rule that states the behaviour.

## R - the complaints

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| A run that was cancelled or replaced applies its pairs to the next pair of books | The result is applied without comparing the run id or the two book paths | Q6 |
| A late run writes pairs into a comparison the reader has already changed | The run owns the session instead of the window owning the run, or its paths are not checked at delivery | Q6, Q15 |
| A page cropped or margined a little is missed | The direct comparison is the only measurement, and a shifted thumbnail looks like another page | Q4 |
| The shift tolerance pairs two different pages | The second look is not gated by how far over the threshold the pair is | Q4 |
| Marking a page loses the mark when the detection runs again | The marks are stored with the pairs instead of with the pages | Q9 |
| A swap loses the pairs or turns a page number into the other book's | The session is keyed by pane, or a pair is matched by page number alone across the two books | Q7, Q8, Q13 |
| A sort renumbers the pairs | The row number is recomputed from the sorted position instead of travelling with the pair | Q10 |
| A merged export orders pages by analysis pairs instead of the user's preview | The export reads the detection result instead of the explicit preview order | Q12, Q19, Q22 |
| A mark is lost before the first analysis | The session file is written only after a run has produced pairs | Q17 |
| A mark or manual order comes back after a full application restart | Export marks and order are written into the persisted analysis session instead of the runtime export plan | Q24 |
| A reopened comparison loses its marks in the same run | The runtime plan is not keyed by the pair or is cleared with the analysis session | Q24 |
| The panel and export dialog show different orders or counts | Each view keeps its own copy instead of sharing one preview model | Q23 |
| The keep and delete controls read as two identical checkboxes, or an active delete fades with its excluded row | Both marks share one square box treatment, or the row opacity is applied over the mark icons too | Q26 |
| The right default puts delete before keep, or changing the default rewrites a user's custom column order | The right preset still mirrors every column, or stored settings are not distinguished from the old default | Q26 |
| Page numbers in an excluded or selected row become faint or lose digits at larger fonts | The row fade is applied to all text, or numeric column widths use fixed pixels instead of font metrics | Q27 |
| Preview action buttons look like inconsistent font symbols or do nothing visibly on hover/disable | Unicode glyphs and default tool buttons are mixed with the row delegate instead of one vector icon and shared ghost-button states | Q28 |
| Dragging a preview row seems to do nothing or only works in the middle of a row, and the list jumps to the top after a move | Row drop targets reject the top/bottom margins and empty area, a model reset loses scroll and selection, or the moved row is never scrolled into view | Q29 |
| The more button is missing or cannot be clicked in a narrow panel, or its menu leaves a pressed state | Rows ask for their natural width and hide the right edge behind a horizontal scrollbar, or the menu blocks inside the press handler | Q30 |
| A rerun analysis overwrites the page order the user arranged | Default order and manual order are not distinguished, or export reads analysis groups | Q22 |
| A merged archive always uses four digits, or a separate archive renames source pages | The writer ignores the exported count and source entry names | Q25 |
| The three export settings overwrite each other or reset on the next dialog | The tabs write one shared folder and name instead of three independent sets | Q18 |
| A long export file name is edited through a one-line window that hides most of it, or the target cannot be copied by part | The file name is a `QLineEdit` and the new-file target is one wrapped block instead of separate selectable lines and a wrapping multi-line field | Q31 |
| A merged export ignores the order edited in the preview | The writer recomputes an order from groups instead of reading the shared model | Q19, Q22 |
| An export dialog draws two settings pages on top of each other and a click edits the wrong layout | Every settings page is a visible child of the tab widget and the pages not added for the current layout are never hidden | Q20 |
| The export tile's hint is cut off at both ends on a narrow panel | The hint is a single unwrapped line inside a fixed-width tile | Q21 |
| The same file is compared with itself | The two panes are matched by name instead of by resolved path | Q15 |
| Two different comics share a session because they share a name | The key is built from the name only, not from the folder, size and date | Q13 |
| A hand-edited settings file makes the comparer divide by zero | The loaded values are used before `clamp()` | Q14 |
| The panel claims Manga while the values are not Manga's | The label is stored instead of derived from the values a profile owns | Q14 |
| Scrolling the comparison panel changes the sensitivity or list mode under the pointer | The panel's scrolling column has no wheel guard, so its unfocused controls take the wheel | Q16 |

## C - the couplings

| Input read by several parts | What breaks when one part changes | Held by |
| --- | --- | --- |
| `Book` (A or B) versus the pane | The session, the marks, the own pages, the groups and the merge all name a book; a pane is only how it is shown now | Q8, Q9, Q13 |
| The detection settings | The gates, the threshold, the reduced side, the frame, the shift tolerance and the profile label all read them; a change makes the stored pairs stale | Q2, Q4, Q14 |
| The pair list | The table, the groups, the marks and the red boxes read it; one run must be the only writer. The export preview does not read it | Q5, Q6, Q10, Q22 |
| The explicit export order | The side-panel preview, the export dialog and the writer all read one shared model; a second calculation would let the preview and archive diverge | Q19, Q22, Q23 |
| The page count of each book | The rows outside the counts are dropped on load, the default preview order interleaves by page number, and the export width follows the exported count | Q5, Q22, Q25 |
| The two file identities | The session file name, the same-file refusal and the session key all use them; a change to one must change all three | Q13, Q15 |

A change to the book key, the pair list or the stale flag moves the whole table
above; say which rows it moves.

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
| The merge writes from pairs the settings no longer describe | The merge tile reads the last run without asking whether the detection changed | Q12 |
| The same file is compared with itself | The two panes are matched by name instead of by resolved path | Q15 |
| Two different comics share a session because they share a name | The key is built from the name only, not from the folder, size and date | Q13 |
| A hand-edited settings file makes the comparer divide by zero | The loaded values are used before `clamp()` | Q14 |
| The panel claims Manga while the values are not Manga's | The label is stored instead of derived from the values a profile owns | Q14 |

## C - the couplings

| Input read by several parts | What breaks when one part changes | Held by |
| --- | --- | --- |
| `Book` (A or B) versus the pane | The session, the marks, the own pages, the groups and the merge all name a book; a pane is only how it is shown now | Q8, Q9, Q13 |
| The detection settings | The gates, the threshold, the reduced side, the frame, the shift tolerance and the profile label all read them; a change makes the stored pairs stale | Q2, Q4, Q14 |
| The pair list | The table, the groups, the marks, the red boxes and the merge all read it; one run must be the only writer | Q5, Q6, Q10, Q12 |
| The page count of each book | The rows outside the counts are dropped on load, and the merge walks the counts to place groups | Q5, Q12, Q13 |
| The two file identities | The session file name, the same-file refusal and the session key all use them; a change to one must change all three | Q13, Q15 |

A change to the book key, the pair list or the stale flag moves the whole table
above; say which rows it moves.

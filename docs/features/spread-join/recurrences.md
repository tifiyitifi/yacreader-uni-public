# Joining manga spreads - recurrences

The symptoms that have come back and the couplings that let them back in. The
`Held by` column names the rule that states the behaviour.

## R - the complaints

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| A right-to-left scan comes out with the two halves swapped | The file order is taken for the reading order instead of measuring which page holds the left edge | J2 |
| The white of both inner margins stays at the seam | The trims are applied to the stored outer edges, or the trims of the other order are reused after a manual flip | J1, J2, J9 |
| A page loses a strip of its own artwork | The paper-margin search is not bounded by the maximum trim fraction | J5 |
| Squared paper or two pages of the same scene are joined | The periodic-edge, duplicate-page or overlap-band gates are missing, or paper alone is accepted as an overlap | J4 |
| The scan never reaches the last page, so the reader keeps seeing it work | A page the decoder cannot read is not answered, and the grouping waits for a prefix that stops growing | J11 |
| A forced join is stored but drawn as two single pages | The grouping is rebuilt only from the scanned prefix, or the double-page offset is treated as forever | J8, J12 |
| A manual verdict is gone after a restart | The verdict is kept in memory, or the identity key no longer matches the file | J10 |
| The whole book is measured again on every open | The scan lives only in memory, or the stored row is never adopted because the page count or the settings are not compared | J16, J17, J18 |
| A scan measured with other settings keeps joining pages | The stored state is adopted without checking the detector version, the sensitivity or the overlap limit | J17 |
| A scan is lost when the database cannot take the write | The file fallback is not written, or the next load does not move it in | J19 |
| A manual correction is lost when the user cache is rebuilt, or is missing on another machine | The verdicts are still keyed by one machine's file identity instead of the library row | J10, J21 |
| A joined page makes the next page disappear | The hidden second half is counted twice by a step, or the grouping starts a new unit on top of a spread | J8, J13 |
| Continuous scroll draws the spread differently from the paged view | The two pipelines compose the pair separately instead of through the shared geometry | J9, J13 |
| The cross-page block cannot be brought back, or K does nothing | The panel visibility is a window state and not the same preference the menu and the key read | J14 |
| A webtoon or a landscape book is scanned page by page | The scan does not ask whether a page can be a half before decoding it | J7 |
| Turning the automatic join off locks the manual joins, or splits a pair joined by hand | The automatic switch and the manual verdicts share one "active" gate, and turning the switch off also clears the grouping of the manual verdicts | J24 |
| Unchecking auto join in paged reading still shows "Finding page spreads..." and reads the book | The scan is gated by either automatic switch, while the panel only shows and writes the switch of the mode on screen | J27, J28 |

## C - the couplings

| Input read by several parts | What breaks when one part changes | Held by |
| --- | --- | --- |
| `PairState::Unknown` and `PairState::NotSpread` | The scan, the grouping and the stored verdicts all read them; collapsing the two makes unscanned pages group differently from rejected ones | J4, J8, J10 |
| The reader rotation | `PageShape` is stored orientation, the grouping follows it, and only the composition swaps the axes; a rotation that reaches the detector changes the verdict | J8, J9 |
| The scan prefix | The grouping, the finality of a unit and the progress all read it; a result that is applied out of order moves the pages already on screen | J8, J11, J15 |
| The auto-join setting | The View menu, the Options dialog, the cross-page block and continuous scroll all read it; one writer has to keep the other three in step. It gates the automatic scan and its verdicts only, never the manual verdicts | J14, J24 |
| The file identity | The verdict store and the session key both name a comic; a change to the size, date or folder is a different book for both | J10 |
| The manual verdicts | The grouping, the pair status and the composed geometry all read them; a verdict must carry its own trims, not borrow the scan's | J2, J9, J12 |
| The stored scan's validity | The page count, the detector version, the sensitivity and the overlap limit all decide whether the row is the same measurement; dropping one lets another rule's verdict through | J17 |
| The two stores | The scan and the verdicts share a key and a library row shape but not a write: clearing one must not clear the other | J20, J21 |

A change to the page identity, the pair state or the scan prefix moves the whole
table above; say which rows it moves.

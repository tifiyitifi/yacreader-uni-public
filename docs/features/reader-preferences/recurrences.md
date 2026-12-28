# Reader preferences - recurrences

The symptoms that have come back and the couplings that let them back in.

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| A preference changed in the reader is lost after saving the library options | The library rewrites every key from a stale snapshot instead of only the keys it changed | V2 |
| The library and reader disagree about a platform-dependent default or an unknown stored mode | The default and normalization live in a second copy instead of the shared helper | V1 |
| The library magnifier ring can be changed while the loupe is square | The library page forgets the reader's dependency between the circular and ring controls | V3 |
| Scrolling the Reader page changes a spin box, combo box or slider value under the pointer | Value controls take the wheel while unfocused and the scroll page has no guard to keep it for scrolling | V4 |
| Turning the wheel over a field on a non-scrolling Options page changes the value under the pointer | The guard was attached only to the Reader page's scroll area instead of the whole Options dialog, and Qt's value controls keep the wheel while unfocused | V5 |

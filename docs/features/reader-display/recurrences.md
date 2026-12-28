# Reader display basics - recurrences

The symptoms that have come back and the couplings that let them back in.

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| A display setting changed in the reader is lost after saving the library options | The library rewrites every key from a stale snapshot instead of only the keys it changed | E2 |
| The library edits a file the reader never reads | The reader ini path is rebuilt from assumptions about the application folder instead of the shared resolver | E1 |

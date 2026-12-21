# Missing comic files - recurrences

| Symptom | What came back | Held by |
| --- | --- | --- |
| Clicking a comic whose file is gone opens an empty reader | The check was made in the reader only, or the library launched before checking | U1 |
| A history row moves to the top after a failed open | `markComicAsOpened()` ran after the process started, not after a book was read | U1 |
| A library loses every row while an external drive is away | The whole-library update was offered without checking the root, or ran automatically | U4, U10 |
| A file restored while the page is open is still refused | The missing state was cached in the model or the database | U7 |
| A missing comic is deleted from the library before the reader answered | The dialog or the preflight wrote, scanned or refreshed instead of only asking | U5, U7 |

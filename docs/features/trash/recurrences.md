# The trash of a library - recurrences

The symptoms that have come back and the couplings that let them back in.

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| The Trash looks empty after a delete | The page reads its order in a worker, and an order that does not exist yet is drawn with the empty-trash message | Z2 |
| The Trash looks empty a moment after a rebuild | A previously empty order is still on screen while the rebuild runs, and any empty order used to be drawn as an empty Trash | Z15 |
| The Trash waits for a scan of every library | A page switch queues its build behind the build in flight instead of stopping it | Z3 |
| Choosing a toolbar view leaves the Trash | The view change cleared the trash scope before it rebuilt the panel, as if the Trash were a destination rather than a page with a panel | Z6 |
| A waiting comic is shown under a folder that is not where it returns | The page read the path recorded at deletion time while restore followed the folder by id | Z13 |
| A deleted comic is not in the Trash but is on disk | The row and the file are written in separate steps; a failure after the move has to report and put the file back | Z1 |
| A trashed row opens nothing | The row outlived its file under `trash`, which is kept out of the page on purpose | Z4 |
| The Trash panel jumps to the real library | The panel plan falls back to the folder tree when the scope names one library | Z6 |
| Right-clicking the Trash offers the library commands | The sidebar used the widget's action menu instead of the entry's own actions | Z7 |
| The search page comes back with an empty field | The remembered text outlives the field, and a result the worker already read is delivered after the cancel | Z16 |
| All items shows 0 while another library has waiting comics | The panel narrowing stays on when the panel stops showing its rows | Z6 |
| A rebuild that was invalidated stamps its order as current | The stamps are read after the build, not at its start | Z17 |

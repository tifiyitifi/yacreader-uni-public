# Random comic - recurrences

The symptoms that have come back and the couplings that let them back in.

| Symptom | Why it returns | Held by |
| --- | --- | --- |
| Random keeps opening comics already read | The draw is uniform over the whole list, or a weight baked into the order goes stale after a page turn | R1, R7, `D:0001` |
| A finished comic can never be picked | A weight becomes zero or the finished weight is capped off | R1, R5, `D:0001`, `D:0002` |
| Uniform mode still favours unread comics | The reader or the library checks the weights before consulting the mode | R3, `D:0001`, `D:0002` |
| The library process and the reader disagree about the weight | The preference is stored in a per-app settings file instead of the shared common file | R6, R14, `D:0001`, `D:0002` |
| The window freezes on a random jump in a large library | The reading state is queried on the window thread instead of the server worker | R7, `D:0001` |
| A locked library makes random fail | A failed state query drops the whole draw instead of counting its rows as unread | R9, design.md |
| Random keeps returning the same comics | The recent random picks are not recorded, recorded in a process-local list, or the rank is not tied to the order in the history | R11, R13, `D:0002` |
| Newly downloaded comics never show up first, or an old bulk import stays boosted forever | Recent updates are never applied, use the wrong timestamp, or the window is not rolling | R10, `D:0002` |
| A finished recent comic beats an old unread one | Recent-update or history multipliers replace the reading-state weight instead of multiplying it | R12, `D:0002` |
| Two reader windows or the library process see different histories | The random history lives in a per-process variable or separate file instead of the locked shared store | R13, `D:0002` |

# Duplicate pages in a comparison

When two comics are side by side, the panel can find the pages they share.
Press the analyse button and it compares every page of one book with every page
of the other. The panel shows the progress and can stop the run; the pages stay
readable while it works. Two panes showing the same file are not compared, and
the panel says so.

The results are a table under the tools: one row per pair, numbered, with the
page of each side and how different they are. A page that is close to several
pages of the other book is a row with each of them, so two pages against three
are six rows. Clicking a row moves both panes to that pair; the back arrow
returns each side to the page the reader was at; turning a page by hand clears
the chosen row. Up and Down walk the pairs while the table has some, and give
the keys back to the page when it does not. The column titles sort the list, and
the number of a pair stays with its pair however the list is sorted.

The profile decides how close two pages have to be. **Manga** is the default: it
finds the same pages in two editions, scans or translations of a book, where the
lettering and the retouching differ. **AntiDupl** pairs only pages that are almost
the same image. Moving any value in the detection settings selects **Custom**;
the way the list is shown is not part of the profile. A change of the detection
does not run by itself: the pairs of the last run are kept and the panel says
they are out of date until the run is made again. The red boxes mark the places
that still differ; Sensitivity says how faint a difference still counts, and
Most how many of the loudest places are marked.

Pages can be marked for deletion while the panel is open: 1 marks the left page,
2 the right one and 3 both, and the same key takes the mark back. The panes carry
a small picture of the page too; a cross on it means the page goes. Undo and redo
walk the marks one step at a time. A marked page is crossed and counted in the
table, and the marks are saved with the pair of comics, so they are still there
when the same two books are opened again.

Merge writes a new comic with every page of both books except the pages marked
for deletion. The pages the detection joined are kept together around the pair
the run locked, earlier pages first and later ones after; the pages are copied,
not re-encoded. The dialog says how many pages are kept and how many are
discarded, names the file, and can put it in either comic's folder when the two
comics live apart. An existing file is never replaced, and the originals are
deleted only when the reader asks for it.

A comparison opened from the library runs the detection on its own, unless the
setting is off in the panel's settings, and the panes land on the first pair it
found. The back button then returns each side to the page its comic was last
read at.

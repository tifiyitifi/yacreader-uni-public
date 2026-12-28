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

The panel scrolls as one column. When the wheel is over the sensitivity, box
count or view mode control while it is unfocused, the panel scrolls and the
value stays; click into the control and the wheel changes it.
The profile decides how close two pages have to be. **Manga** is the default: it
finds the same pages in two editions, scans or translations of a book, where the
lettering and the retouching differ. **AntiDupl** pairs only pages that are almost
the same image. Moving any value in the detection settings selects **Custom**;
the way the list is shown is not part of the profile. A change of the detection
does not run by itself: the pairs of the last run are kept and the panel says
they are out of date until the run is made again. The red boxes mark the places
that still differ; Sensitivity says how faint a difference still counts, and
Most how many of the loudest places are marked.

Pages can be marked for deletion or to keep while the comparison is open. The
bottom row of the panel marks deletion: 1 the left page, 2 the right one and 3
both. The middle row keeps pages: 4 the left page, 5 the right one and 6 both.
The top row keeps whole books: 7 the left book, 8 the right book and 9 both
books, clearing their deletion marks. Every key and tile is a toggle: pressing
it again takes that mark back. A deleted page turns into a kept page when a
keep key is pressed, and a kept page turns into a deleted page when a delete key
is pressed; a page never wears both marks. A whole-book key on a book that is
not fully kept saves every page of it, and on a fully kept book clears all its
keep marks. The right-click menu of either pane marks the clicked pane's current
page to keep or delete and its whole book to keep, whatever pane has the
keyboard. The pane carries a small picture of its page too: a cross means the
page goes, a check means it is kept. Undo and redo walk the marks one step at a
time, including a whole-book press. Export marks and a manual page order are
kept for the running application only: closing the comparison and opening the
same two books again finds them, but a full restart starts clean.

The panel keeps the pairs and a **Merge preview** as two tabs. The preview is
the export plan, independent of the duplicate analysis: by default it interleaves
both books by original page number, the left page first when both have that
page. Drag a row from its handle or anywhere outside a mark or the more button,
or use the row's more menu (move up, down, top, bottom), to change the merged
order; dropping on a row's top or bottom edge and in the empty area below the
last row all work. The moved page stays selected and is brought into view, and
a plain click on a row still shows its page. Reset restores the default from the
current left pane. Left rows read `merged number, keep, delete, thumbnail, source
page` and right rows read `merged number, keep, delete, source page, thumbnail`,
so the two mark buttons sit together immediately after the merged number on both
sides and only the final outer column differs; the column order and thumbnail
size can be changed in the preview settings. In a narrow panel the handle and
more button stay at the row edges and the thumbnail gives way first, then the
numeric padding tightens before any page number is clipped; there is no hidden
horizontal overflow. The two mark controls are different toggle icons: a green
filled check badge when kept and a red filled cross badge when deleted, each a
dim neutral outline when off; a marked page keeps its icon bright even while the
rest of an excluded row is faded. Merged ordinals and source page numbers also
stay fully readable on excluded and selected rows and their columns grow with
the view font; only the thumbnail and non-numeric decorations fade. The toolbar
reset/settings buttons and the row grip/more buttons are quiet theme-drawn
vector icons with rounded hover, pressed and disabled states rather than font
symbols. The more menu opens under the button, disables an action that cannot
move that row, and closes after one choice. Clicking a mark icon marks that page,
its tooltip names the action, and every move or mark is one undo step. An
analysis or a re-run never changes the order.

Export marked pages writes one merged archive or two separate archives, and
either only the pages marked to keep or every page not marked for deletion. The
dialog shows the same live preview and marks as the panel, so edits in either
place update the other. A merged archive follows the preview order and numbers
its pages using enough digits for the exported page count, at least two (`01`,
`001`, `0001`). Separate archives keep each comic's page order and source entry
names when every page has a unique name; a comic without usable names, such as
a PDF, numbers its pages the same way. Separate layout disables the merged order
controls in the dialog and in the side panel and skips a side with no selected
page; two tabs aimed at the same folder and name show the numbered targets the
export will write. The dialog shows one settings
page for a merged archive and two tabs, left and right, for two separate
archives; each has its own saved folder and file name. The pages are copied, not
re-encoded, and an existing file is never replaced. The originals are deleted
only when the reader asks for it, only for a side whose pages were written to an archive, and only after every archive has been written
and read back. Under the folder and name fields, the new-file preview shows the
marker, the folder with a trailing separator, the file name stem and the
extension on four separately selectable lines, so one part can be copied into
the field above and changed. The file name is edited in a multi-line box at
least three lines tall that wraps long names and keeps one legal name: Enter
does not insert a line break and pasted line breaks are cleaned.

A comparison opened from the library runs the detection on its own, unless the
setting is off in the panel's settings, and the panes land on the first pair it
found. The back button then returns each side to the page its comic was last
read at.

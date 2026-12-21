# A comic whose file is gone

The library reads the disk on every open, not only when a folder is scanned. If
the file a row points at is not there, clicking the row does not start the
reader: an empty reader would have to be closed by hand, and the row would be
marked as opened even though nobody read it. A dialog names the path instead and
says whether the folder is still there, the folder is gone too, or the library
itself is not available.

The dialog offers **Update this folder** when the folder is still there, **Update
library** when the library root can be reached, and **Leave it**. **Leave it** is
the default: Enter, Escape and closing the dialog all choose it. It changes
nothing, so a file on an external drive that is only unplugged, or a network
location that is only away, keeps its row and opens normally when it comes back.

Nothing is scanned or refreshed automatically. A missing file is a question, not
a command: the update buttons run the same folder or library scan the window
already offers. When the library root itself is unavailable the dialog offers no
update at all, because a scan then would remove every entry it cannot see. The
same holds for a root that is there but holds nothing besides its own metadata
folder: the dialog says it is empty and offers no update, and the scan itself
refuses such a root as a last line of defence. A library that was emptied on
purpose is cleared from **Clear library contents...** in its menu instead: it
asks first, and can keep or delete the metadata of the removed comics.

The reader is not changed: a comic opened from a file manager or a command line
still has its own error path. This feature covers the library page, where the row
and its database are known.

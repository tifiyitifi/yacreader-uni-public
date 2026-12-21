# 0001 - A library entry writes to its own database

The sidebar's "Set type" menu used to decide what to do from the unified mode
alone. On the All libraries page, right-clicking a particular library therefore
set the page's view override: the comic opened from right to left, but nothing
was written to that library and the choice disappeared on restart. The menu
even called itself "View this page as..." and offered "Apply this type to all
libraries..." for a library that has a name and a database of its own.

The decision is that the clicked entry decides the target, not the mode. A
library is a library on every page; only the pinned All libraries entry is a
view. The help text in the menu already said so — the code now follows it.

Rejected: keeping the mode-based routing and telling the reader to use "Apply
this type to all libraries...". That writes every library when the reader named
one, and the confirmation dialog makes the accidental scope obvious only after
the fact. Also rejected: writing the page override into QSettings so it
survives a restart. The override is deliberately session-scoped; persisting it
would make one page's view silently outrank every library's stored type.

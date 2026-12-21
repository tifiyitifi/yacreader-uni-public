# 0001 - The page name is stored by the loader, not listed by the view

Date: 2026-12-11

## The question

The information label needs the name of the page's file. Where does it come
from?

## Options

1. **Ask the archive when the label updates.** `CompressedArchive(path).getFileNames()`
   in `Render` or `Viewer`, map the page index, take the name.
2. **Keep the list the loader already builds.** `FileComic::process()` computes
   `pageFileNames` in reading order and throws it away; `FolderComic` keeps
   `_pagePaths`. Store the names on `Comic` and expose one accessor.

## Decision

2.

## Why

The loader opens the archive anyway, and its list is already in the reading
order the reader uses (the heuristic sort, the EPUB index, the folder's natural
sort). Option 1 reads the archive directory on every page turn and would have to
repeat that ordering logic, with a second chance to disagree with the pages that
are actually displayed. The cost of 2 is one `QStringList` per open comic,
filled once.

The list is a member of `Comic`, not a new virtual method per subclass: the
virtual table is shared across the app, and one non-virtual accessor over a
member is the smallest change that serves `FileComic`, `FolderComic` and the PDF
backend (which leaves it empty).

The stored name keeps the archive's directories and is normalized to `/` once;
the display strips them. That keeps the data meaningful for anything that reads
it later, while the label stays a file name.

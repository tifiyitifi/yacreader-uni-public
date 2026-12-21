# Missing comic files - testing

## Automated

`missing_comic_test` holds the classification without a window:

```
ctest --test-dir build-release -R missing_comic_test --output-on-failure
```

`aPresentFileIsNotMissing` and `aFolderComicIsNotMissing` keep a present file
and a present folder comic openable. `aMissingFileInAnExistingFolderCanUpdateThatFolder`
checks that the folder button is offered and that a library update is still
possible. `aMissingFileWhoseFolderIsGoneNeedsALibraryUpdate` checks that the
folder button is gone but the library one is there. `anUnavailableLibraryRootIsNotAMissingComic`
checks that a missing root is its own state and offers no update. `anEmptyLibraryRootOffersNoUpdate`
checks the root that is there but holds only its data folder: it is `LibraryEmpty`
and offers no update either. `theDefaultChoiceKeepsTheComic` checks the default
answer.

The guard behind those choices is held in `library_maintenance_test`:
`aScanOfAnEmptyRootKeepsTheDatabase` scans a root with only its data folder and
expects the refusal, no `updated` signal and every row still in the database.
`aClearKeepsTheMetadataWhenItIsNotAskedFor` clears it and expects the comic and
folder rows and their list entries gone while the comic info and its covers
stay; `aClearCanDeleteTheMetadataToo` checks the other answer of the dialog, with
the covers removed. `aNormalScanKeepsTheListEntryOfADeletedComic` proves the
clear did not leak into the ordinary scan: the entry of a comic whose file was
already deleted survives an update.

The read-only latch is held by `library_window_test`:
`theReadOnlyLibraryIsRecheckedWhenItsFolderComesBack` moves a library's comics
away, opens its menu (Update goes grey), moves them back and opens it again
(Update is enabled), without a restart. `theEmptyLibraryEntryIsOnlyOfferedForAnEmptyRoot`
holds the clear entry to the same answer: it is offered only while the root is
there and empty, and goes away with the read-only state.

## Manual

Use the release library launcher for this machine (the local build knowledge
names it), with a throwaway library:

1. Note the position of a comic in Continue reading or in a reading list, then
   delete its file in Explorer without updating the library.
2. Click the row. No reader window appears. The dialog shows the full path and
   says that the file is missing but its folder exists.
3. Press Enter, or close the dialog, or press Escape. The row is still there, in
   the same place; the history order has not moved. Put the file back and click
   the row: it opens normally.
4. Delete the file again and choose **Update this folder**. The existing update
   progress runs, and the missing row leaves the page; files that are now in the
   folder are added.
5. Delete the folder as well and click a row of it. The dialog says the folder is
   missing too; only **Update library** and **Leave it** are offered.
6. Rename the library root so it cannot be reached, then click a row. The dialog
   says the library is unavailable and offers no update. Restore the root; the
   row opens again.
7. Move every comic out of the library root (keep only the data folder), then
   click a row: the dialog says the folder is empty and offers no update.
   Open the library menu: Update is grey. Move the comics back and open the menu
   again: Update is enabled without a restart. Put the comics away again and
   try a whole-library update from the panel: it refuses and the library keeps
   its rows.
8. With the root still empty, use **Clear library contents...** from the library
   menu. The dialog names the library, the default is **Keep It**, and the
   metadata box is unchecked. Clear once with it unchecked: the comics and
   folders leave the page, the reading lists and labels stay but lose the entries
   of those comics, and Show library info still counts the old comics. Restore
   from the automatic backup, clear again with the box checked: Show library info
   counts none and the covers are gone from the data folder.

# The trash of a library - testing

## Automated

`comic_file_deletion_test` holds the store, row and file together:

```
ctest --test-dir build-release -R comic_file_deletion_test --output-on-failure
```

`movesTheComicIntoTheTrash` writes the row and moves the file,
`restoresATrashedComic` puts both back, `permanentlyDeletesATrashedComic`
removes them together, `restoreUsesTheCurrentFolderPath` follows a folder that
moved while the comic waited, `renamingAFolderKeepsTheRecordedTrashPath` keeps
the recorded path in step with a rename,
`refusesATrashPathOutsideTheTrash` leaves a file
outside the trash alone when a damaged row or a link names it,
`refusesATrashPathThroughALink` does the same for a Windows junction under
the trash, `refusesTheTrashFolderItself` keeps the trash folder when a row
names it, and `refusesAComicPathOutsideTheLibrary` does the same for a damaged
comic row before either delete policy starts.

`delete_warning_test` holds the two confirmations without a window:
`aNormalDeletionAsksEveryTime` and `aPermanentDeletionAsksEveryTime` check that
there is no "do not show this again" and that the question comes back,
`theDeleteKeyAnswersANormalDeletion` and `theDeleteKeyAnswersAPermanentDeletion`
check the key, `aHeldDeleteKeyDoesNotAnswer` checks that its auto-repeat does not
answer it, `theArrowKeysMoveTheFocusToCancel` checks that Right reaches
**No** and Enter then cancels, `aRecycleTrashDeletionAsksWithNoInFocus` checks the
computer-recycle-bin question asks every time, has no checkbox and opens on **No**,
`aPermanentTrashDeletionNamesWhatCannotBeRecovered` checks the permanent
question's wording and default, and
`aSelectionInOneFolderAsksTheFileManagerOnce` checks that **Open containing
folder** has one reveal target per folder and prefers an existing file over a
missing one.

`unified_library_test` holds the read of the trash without a window:
`leavesOutDeletedComicsWhoseFileIsGone` keeps a row with no file out of the page,
`aRebuildForAnotherPageStopsTheBuildInFlight` checks that a page switch asks
the build of the page that is gone to stop instead of waiting for it,
`trashRowsReadTheDirectoryTheyWillBeRestoredInto` checks the folder wins over the
recorded path and the recorded path is the fallback,
`narrowsToARestoreDirectoryAndItsSubdirectories` checks the directory filter and
`isOrderCurrent()`, `anInvalidatedBuildIsNotTheCurrentOrder` checks that a build
invalidated while it runs does not stamp its order current,
`aSearchCancelledAfterItFinishedIsNotDelivered` checks that a result already read
is dropped when the search is cancelled, `buildsTheRestoreDirectoriesOfTheTrash`
checks the nested and flat rows with their counts, and `recycleIsOfferedOnlyOnTrashRows`
checks that the recycle action is supported only on rows of the Trash.

`library_window_test` holds the page:
`theTrashIsNotAnnouncedEmptyWhileItIsRead` opens the Trash from the all-libraries
list and checks that the content stays on the comics view until the order exists,
and `theTrashEntryShowsOnlyTheTrashedComics` checks the rows, the library column
and the path under `trash` once it does. `theTrashPanelSwitchesBetweenLibraries`
checks the All libraries row, one trash row per library, the scope of a chosen
row and the way back; `theTrashPanelKeepsItsView` checks that the three toolbar
views keep the page and only change the panel, and that the sidebar is the way
out; `allItemsLeavesTheLibraryNarrowingOfTheTrash` checks that All items shows the
waiting comics of every library again after a library row narrowed the page;
`aClearedSearchDoesNotComeBackAfterARebuild` checks that a build finishing after
the search field was cleared does not show the cleared search again;
`theTrashContextMenuOffersBothDeletions` checks that the Trash page right-click menu
offers both the computer recycle bin and the permanent deletion with no shortcut,
omits the warning-only Delete entry, and keeps a waiting comic when the recycle
confirmation is cancelled; `theComicsContextMenuKeepsTheUsualDeleteEntry` checks that
the other pages keep their usual Delete entry; `pinnedEntriesOfferTheirOwnContextMenu`
checks that a pinned entry never receives the library commands.

`unified_library_test` also holds the panel plan without a window:
`theTrashPageKeepsTheDirectoriesPanel` keeps the Trash on the directories model
for the path tree and the flat list, including the single-library scope.
`library_window_test` holds the folder panel's refresh after a scan:
`aCopyFolderUpdateRefreshesTheAllLibrariesDirectoryPanel` adds a folder to a
library while another library's model is loaded, runs the folder scan the
reader requests for a copy, and checks the new directory row appears in the
all-libraries panel without reopening the window.

## Manual

Use the release library launcher for this machine (the local build knowledge
names it), with the delete policy on **Move to the trash of its library**:

1. Open the All libraries list and wait for it to finish.
2. Delete a comic, accept the confirmation, and open **Trash** immediately. The
   title says "Trash - indexing…" and the page does not say it is empty while the
   read is still running; the deleted comic appears without reopening the app.
3. Delete another comic and answer the confirmation with **Delete** instead of
   the mouse: it deletes. Delete a third one, press Right so the focus is on
   **No**, then Enter: it does not delete. The question appears every time.
4. Shift+Delete a comic of the Trash: the permanent confirmation opens on **No**,
   and **Delete** answers it. The options page offers only the two policies.
5. With the folder panel on the path tree, the Trash lists **All libraries**
   first, then one row per library, and under a library the folders its waiting
   comics will be restored into. Choose a library: the page keeps the Trash
   title with that library's name and shows its trash; choose a subfolder: the
   page narrows to that folder and its own subfolders. Choose **All libraries**
   to bring every library back. Switch **Path tree**, **All directories** and
   **All items**: the panel changes, the Trash page stays, and only the sidebar
   returns to a library. All items clears the folder filter and the library the
   page was narrowed to.
6. Rename a folder that holds a waiting comic, then reopen the Trash: the comic
   is listed under the new name and **Restore** puts it there.
7. Right-click the pinned **Trash** entry: the menu offers **Manage trash…**,
   not Update/Rename/Remove. Right-click **All libraries**: it offers the page's
   own actions.
8. Open the comic from the Trash: it reads.
9. Restore it: it leaves the Trash and is back in its folder.
10. Delete it into the Trash again and press Shift+Delete: the row and the file
    under `<library>/.yacreaderunilibrary/trash` are gone.
11. Delete another comic into the Trash, right-click it there: the menu shows
    **Delete to the computer recycle bin** and **Delete permanently (cannot be
    recovered)**, and not the old Delete entry. Cancel the recycle question: the
    comic stays. Choose **Delete to the computer recycle bin** and accept: the row
    leaves the Trash and the file is in the computer's recycle bin. Repeat with
    **Delete permanently (cannot be recovered)**: the row and file are gone.
12. Set the delete policy to the system recycle bin, delete another comic: it
    does not appear in the Trash, and the system owns the file.

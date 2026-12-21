# Comic types of a library - testing

## Automated

`unified_library_test` builds two temporary libraries and holds the database
half of the register:

```
ctest --test-dir build-release -R unified_library_test --output-on-failure
```

`aTypeWrittenToALibraryIsStillThereAfterItsDatabaseIsReopened` writes Manga to
one library, then reads both its root folder and each of its comics through a
fresh connection, and checks the other library is untouched.
`showsTheTemporaryTypeOfThePage` holds the page override: the model shows the
chosen type while the rows keep the type of their own library.

`library_window_test` holds the panel half: `folderTypeAtReadsTheStoredTypeOfTheRow`
checks the loaded type of a folder row, and
`aTypeWrittenToTheLibraryRefreshesItsComics` checks that the grid reads the type
back after the library is written.

`update_translations` and `release_translations` are run for the new warning
string; the Chinese locales carry the translation.

## Manual

The menu route is a live widget and is checked by hand, not by a fixture. Use
the release library launcher for this machine (the local build knowledge names
it):

1. Open the app on the All libraries page.
2. Right-click a library in the sidebar. Its submenu is called **Set type** and
   checks the library's current type; it does not offer **Apply this type to
   all libraries...**.
3. Choose Manga, open a comic of that library: it reads from right to left.
4. Close the comic, close and restart the library app. The menu still checks
   Manga and the comic still reads from right to left.
5. Right-click the pinned All libraries entry: its submenu is **View this page
   as...**, checks the current override or nothing, and offers **Apply this
   type to all libraries...**. A type chosen there is gone on restart.
6. Right-click a folder on the same page: its submenu is **Set type**, checks
   the folder's stored type, and writes to the folder's library. A type chosen
   there survives a restart.
7. Check the other library was not changed by steps 3 and 6.
8. Switch the folder panel to **Path tree** (the page of library cards) and to
   **All directories** (every library): right-click the pinned **All libraries**
   entry; it no longer offers a type menu there. Right-click a library row or a
   folder row and set its type: the menu checks the stored type and the comics
   already on screen show the new type without reopening the page.

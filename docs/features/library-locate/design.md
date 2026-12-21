# Locate in library - design

## The request crosses two processes

The reader and the library are separate applications. The library already answers
the reader over `YACReaderLocalServer`; a locate request is one more
`YACReaderIPCMessages` value, `LocateComic`, sent by
`YACReaderLocalClient::locateComic()` and handled by
`YACReaderClientConnectionWorker`.

The message carries the legacy library id, the library root the reader knows, the
comic row id and the file path. The root is the identity that survives a restart:
an id is only meaningful while the library process that handed it out is running.
The answer is one boolean and one message, like the other request/answer messages.

`LocateComicProvider` is installed by `LibraryWindow` and is absent in the headless
server. The worker calls it on its own thread; the provider marshals the request to
the window with `BlockingQueuedConnection`, because only the window can navigate.
The provider is copied in `sendResponse()` like the unified, history and page-edit
providers, so installing or clearing it while a request is in flight cannot change
the request under its feet.

## The folder, not the list

`LibraryWindow::locateComicInLibrary()` reads the comic from its own library with
`DBHelper::getComicInfo()`, which gives the folder id. It then calls the body that
`showInLibrary()` also uses:

1. bring the window to the front;
2. force the path-tree panel and leave the All libraries list, the Trash, the
   history, a search and the folder-card page;
3. select the library in the sidebar without letting that selection start a second
   load;
4. show the folder, loading its library first when it is not the loaded one.

A load that lands in `applyLoadedLibrary()` carries the folder through
`pendingUnifiedFolder`. The comic to reveal travels separately in
`pendingLocateComic`, together with its library path: a load of another library
drops the request instead of revealing a row that is not in the folder it opened.

## The selection and the frame

`ComicsView::revealComic()` selects the row and scrolls it into sight. The grid and
the info flow override it:

- `GridComicsView` / `InfoComicsView` select the row synchronously, set
  `locateSourceRow` and bump `locateRevision`.
- The QML root scrolls with `positionViewAtIndex(..., Center)` once the event loop
  has handled the model reset of the folder load.
- The delegate draws `LocateHighlight.qml` over the cover while its `source_index`
  equals `locateSourceRow`. The revision restarts the frame when the same comic is
  requested twice.

Aves' `Sweeper` clips the whole border with a rotating 45 degree wedge. The QML
component does the same on a `Canvas`: a wedge from the top-left turns a full circle
in 650 ms, with a 150 ms fade in and a 150 ms fade out. The colour is the fixed blue
`#2E7DE9`, not the theme accent, so the frame is always the one the reader was told
about.

The row is kept for 2.5 s. The scroll can create the delegate after the request;
the delegate starts its own frame on completion while the row is still marked. It
is cleared afterwards, so a delegate recycled by a later scroll does not replay it.

## Starting the library

When no library is listening, the reader starts `YACReaderLibrary` with
`--locate-library-root` and `--locate-comic`. The command line is the request
because the window that would answer the socket does not exist yet. The library
parses the two options and calls the same `locateComicInLibrary()` after the window
has loaded its models.

## Invariants

- The blue frame never stays on screen: it is a notification, not a state.
- A locate request never edits a library: it only reads the database and moves the
  window.
- The reader is not blocked by the animation. The library answers after the
  navigation is committed; the frame is scheduled after the answer.
- A headless server answers "no window" rather than leaving the reader to time out.

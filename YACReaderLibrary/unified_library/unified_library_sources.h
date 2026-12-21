#ifndef UNIFIED_LIBRARY_SOURCES_H
#define UNIFIED_LIBRARY_SOURCES_H

#include "comic_db.h"
#include "placeholder.h"
#include "unified_library_order.h"

#include <QList>
#include <QSqlDatabase>

#include <optional>

namespace UnifiedLibrary {

// The configured libraries, in the order the app shows them: the natural order by name.
// Empty when no library is configured. `content` selects the comics or the trash.
QList<LibraryRef> libraryRefs(Content content = Content::Comics);

// One row of the unified list together with the library it came from, because `comic.id` is
// only unique inside its own library. A placeholder is a row with no file: `comic` is empty
// and `placeholder` carries the expected issue. `originalPath` is where a deleted comic lived
// before it was moved to `trash`; empty for the comics of a library.
struct ComicRow {
    RowRef row;
    ComicDB comic;
    std::optional<Placeholder> placeholder;
    QString originalPath;
};

// One openable row of a unified page: the comic, its library root and the legacy id the
// reader protocol uses. A placeholder has no file, so it never appears here.
struct SiblingComic {
    ComicDB comic;
    QString rootPath;
    qulonglong libraryId = 0;
};

// The comics behind `rows`, in the order they were asked for. A row whose comic vanished
// between the build and the page load is skipped, so the result can be shorter than the
// request; the caller matches the rows it got against the ones it asked for.
QList<ComicRow> loadRows(const QList<LibraryRef> &libraries, const QList<RowRef> &rows);

// The absolute path of a `trash_comic.storedPath`: it is written relative to the library
// root and starts with '/'. Empty when the path would fall outside this library's `trash`
// folder, either as text or through a link that resolves elsewhere, so a row can never name
// a file of the library or of another library.
QString trashComicPath(const LibraryRef &library, const QString &storedPath);

// Whether the file of a `trash_comic` row still waits in `trash`. The database keeps
// rows whose file was moved away by hand, so a list built from the table alone can show a
// comic that cannot be opened. The Trash page lists the folder, not the table: it hides
// those rows, while Manage trash still shows them so they can be cleaned up.
bool trashComicExists(const LibraryRef &library, const QString &storedPath);

// How long a read waits for a library another thread is writing. A read on the interface
// thread uses the short default, so a lock cannot freeze the window; a build of the order or a
// search runs on a worker thread and can wait as long as the rest of the application does.
constexpr int DefaultBusyTimeoutMs = 250;
constexpr int WorkerBusyTimeoutMs = 2000;

// Opens a library for one read of the unified library. The connection has a name of its own,
// so it does not replace the connection the rest of the window holds for the same file. The
// caller closes it and removes the connection, like DataBaseManagement::loadDatabase.
QSqlDatabase openLibraryDatabase(const LibraryRef &library, int busyTimeoutMs = DefaultBusyTimeoutMs);

}

#endif // UNIFIED_LIBRARY_SOURCES_H

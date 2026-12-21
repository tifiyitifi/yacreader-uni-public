#ifndef MISSING_COMIC_STATE_H
#define MISSING_COMIC_STATE_H

#include <QString>

namespace YACReader::MissingFiles {

// What the disk says about the path of a comic row. The classification is
// read-only: nothing here changes the database, the page or the history.
enum class PathState {
    Present,
    FileMissingFolderPresent,
    FolderMissing,
    LibraryUnavailable,
    // The root is there but holds nothing but its own metadata folder: the same
    // danger as an unavailable one, since a scan would remove every row it cannot see.
    LibraryEmpty,
};

// `relativePath` is the comic path stored in the row, relative to the library
// root and written with '/' separators. An unavailable library root is told
// apart from a missing file so an unplugged drive never looks like a deleted
// book.
PathState classifyPath(const QString &libraryRoot, const QString &relativePath);

// The same classification for a path that is already absolute. `libraryRoot`
// may be empty when the caller has no library to check.
PathState classifyAbsolutePath(const QString &absolutePath, const QString &libraryRoot = QString());

// The repair buttons a state can offer. A missing library root offers none:
// a scan while the drive is away would remove every row it cannot see.
struct Choices {
    bool updateFolder = false;
    bool updateLibrary = false;
};

Choices choicesFor(PathState state);

// What the dialog answers when the reader only closes it: keep the row, so a
// temporarily unavailable file can open again when it comes back.
enum class Action {
    None,
    UpdateFolder,
    UpdateLibrary,
};

Action defaultAction();

} // namespace YACReader::MissingFiles

#endif

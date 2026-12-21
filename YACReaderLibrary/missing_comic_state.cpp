#include "missing_comic_state.h"

#include "yacreader_global.h"

#include <QDir>
#include <QFileInfo>

namespace YACReader::MissingFiles {

namespace {
QString absolutePathFor(const QString &libraryRoot, const QString &relativePath)
{
    const QString path = QDir::fromNativeSeparators(relativePath);
    if (libraryRoot.isEmpty())
        return QDir::cleanPath(path);

    return QDir::cleanPath(libraryRoot + (path.startsWith(QLatin1Char('/')) ? path : QLatin1Char('/') + path));
}
}

PathState classifyPath(const QString &libraryRoot, const QString &relativePath)
{
    return classifyAbsolutePath(absolutePathFor(libraryRoot, relativePath), libraryRoot);
}

PathState classifyAbsolutePath(const QString &absolutePath, const QString &libraryRoot)
{
    // The root is checked first. A comic path under a disconnected drive is not
    // a deleted comic, and the difference decides whether a scan is offered.
    if (!libraryRoot.isEmpty()) {
        if (!QFileInfo(libraryRoot).isDir())
            return PathState::LibraryUnavailable;
        // A root that is still there but holds only its metadata folder is the
        // same case: the files are away, and a scan would remove their rows. A
        // plain empty folder is not a library at all, so it keeps its old answer.
        const bool hasMetadata = QFileInfo(LibraryPaths::libraryDataPath(libraryRoot)).isDir() ||
                QFileInfo(LibraryPaths::foreignLibraryDataPath(libraryRoot)).isDir();
        if (hasMetadata && !LibraryPaths::libraryRootHasContent(libraryRoot))
            return PathState::LibraryEmpty;
    }

    const QFileInfo comic(QDir::cleanPath(absolutePath));
    if (comic.exists())
        return PathState::Present;

    return QFileInfo(comic.absolutePath()).isDir() ? PathState::FileMissingFolderPresent : PathState::FolderMissing;
}

Choices choicesFor(PathState state)
{
    switch (state) {
    case PathState::Present:
        return { };
    case PathState::FileMissingFolderPresent:
        return { true, true };
    case PathState::FolderMissing:
        return { false, true };
    case PathState::LibraryUnavailable:
    case PathState::LibraryEmpty:
        return { false, false };
    }

    return { };
}

Action defaultAction()
{
    return Action::None;
}

} // namespace YACReader::MissingFiles

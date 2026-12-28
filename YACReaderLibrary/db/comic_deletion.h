#ifndef COMIC_DELETION_H
#define COMIC_DELETION_H

#include "yacreader_global.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace YACReader {

enum class DeleteMode {
    Normal,
    Permanent,
};

// One comic waiting in `.yacreaderunilibrary/trash`. The row points into the folder, so the
// file can be moved back or removed while the library keeps the metadata and cover.
struct TrashComic {
    qulonglong id = 0;
    qulonglong comicInfoId = 0;
    QString originalPath; // relative to the library root, with a leading slash
    QString storedPath; // relative to the library root, with a leading slash
    qulonglong originalFolderId = 0; // 0 when the folder is gone
    QString originalName;
    qint64 trashedAt = 0; // seconds since the epoch
    qint64 size = 0;
};

// Deletes one comic from the library at `libraryPath`.
//
// ToRemove moves the file under `.yacreaderunilibrary/trash`, inserts a `trash_comic` row,
// and deletes only the `comic` row: the `comic_info`, the cover, and the reading progress stay
// attached to the waiting entry. RecycleBin sends the file to the system trash and forgets the
// `comic` row. Permanent is refused: only comics that already wait in `trash` can be deleted
// for good, through `deleteTrashComicFromLibrary()`.
//
// Returns false, changing nothing but the file when the file could not be moved or removed,
// and filling `error` with the reason. The library connection is opened and closed here, so
// this can be called from the local server thread.
bool deleteComicFromLibrary(const QString &libraryPath, qulonglong comicId, DeletePolicy policy, DeleteMode mode, QString *error = nullptr);

// The default policy, kept for the callers that do not choose one yet.
bool deleteComicFromLibrary(const QString &libraryPath, qulonglong comicId, QString *error = nullptr);

// A comic that is already waiting in `trash` can only be restored or deleted for good.
// `DeleteMode::Normal` is refused, with an error that tells the caller to use Shift+Delete.
bool deleteTrashComicFromLibrary(const QString &libraryPath, qulonglong trashId, DeleteMode mode, QString *error = nullptr);

// The same operations for a selection of waiting comics of one library. The library lock is
// taken once for the whole batch, so a held lock cannot make the caller wait once per comic;
// each item that fails appends its error and the rest of the batch still runs.
bool deleteTrashComicsFromLibrary(const QString &libraryPath, const QList<qulonglong> &trashIds, QStringList *errors = nullptr);

// Moves the file of a waiting comic to the system recycle bin and forgets the entry.
bool recycleTrashComicFromLibrary(const QString &libraryPath, qulonglong trashId, QString *error = nullptr);
bool recycleTrashComicsFromLibrary(const QString &libraryPath, const QList<qulonglong> &trashIds, QStringList *errors = nullptr);

// Moves the file back to the library, inserting a `comic` row again with the metadata and
// progress that were kept. The original folder is used when it still exists; otherwise the
// path is recreated. A name that is taken gets a " (restored N)" suffix.
bool restoreTrashComic(const QString &libraryPath, qulonglong trashId, QString *error = nullptr);
bool restoreTrashComics(const QString &libraryPath, const QList<qulonglong> &trashIds, QStringList *errors = nullptr);

// The directory a waiting comic will be restored into, relative to the library root with a
// leading slash and no trailing one; empty for the library root. `folderPath` is the current
// path of the row's `originalFolderId`, or empty when that folder no longer exists.
//
// The folder wins over `originalPath`, which is the path recorded at deletion time: a folder
// renamed while the comic waited already moved, and restore follows the folder. The recorded
// path is the fallback for a folder that is gone; restore recreates it then.
QString trashRestoreDirectory(const QString &folderPath, const QString &originalPath);

// The path a waiting comic will be restored to: `trashRestoreDirectory()` plus its name.
// The tree of the Trash page and the restore itself read the same rule through this.
QString trashRestorePath(const QString &folderPath, const QString &originalPath, const QString &originalName);

// Every entry waiting in `trash`, the most recently deleted first.
QList<TrashComic> trashedComics(const QString &libraryPath, QString *error = nullptr);

// Deletes every comic under `folderId`, including the comics of its subfolders, one by one with
// `policy`. The folder rows are left for the caller, which removes them once the files are gone.
// A comic that cannot be deleted is kept, and its name is added to `failed`.
bool deleteComicsInFolderFromLibrary(const QString &libraryPath, qulonglong folderId, DeletePolicy policy, QStringList *failed = nullptr, QString *error = nullptr);

}

#endif // COMIC_DELETION_H

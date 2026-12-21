#ifndef UNIFIED_LIBRARY_ORDER_H
#define UNIFIED_LIBRARY_ORDER_H

#include "comic_db.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <atomic>
#include <functional>
#include <optional>

class QRandomGenerator;

// The unified browser shows the comics of every configured library as one list.
// This is the part that decides the order of that list: it reads each library once
// and sorts in C++, because the natural order is a QCollator concern and SQLite
// cannot reproduce it.
namespace UnifiedLibrary {

// Which table a library reference reads: its comics, or the comics waiting in its `trash`
// folder. The rest of the unified browser does not care: a trashed comic is a row too.
enum class Content : quint8 {
    Comics = 0,
    Trash = 1
};

// A library the unified browser reads from. `dataPath` is the `.yacreaderunilibrary`
// folder, which is what DataBaseManagement::loadDatabase expects.
struct LibraryRef {
    QUuid id;
    // the legacy numeric id the reader protocol uses
    qulonglong legacyId = 0;
    QString name;
    QString path;
    QString dataPath;
    Content content = Content::Comics;

    friend bool operator==(const LibraryRef &, const LibraryRef &) = default;
};

// A token that changes when the database of a library changes: the file and its WAL. It lets
// an order and the rows of the folder panel be reused until a library is written.
QString libraryStamp(const LibraryRef &library);
QStringList librariesStamp(const QList<LibraryRef> &libraries);

// A comic row: the library it belongs to and its `comic.id`. A placeholder is a row too:
// it has no file, so it is identified by the folder it is expected in and its
// `placeholder.id`, and the same placeholder can appear once per folder.
enum class RowKind : quint8 {
    Comic = 0,
    Placeholder = 1
};

struct RowRef {
    quint32 libraryIndex = 0;
    qint64 comicId = 0;
    quint64 folderId = 0;
    RowKind kind = RowKind::Comic;

    friend bool operator==(const RowRef &, const RowRef &) = default;
};

// The material the order is built from. It mirrors ComicItems::searchLessThan:
// series, volume, number and file name, each in natural order.
struct SortKey {
    QString series; // trimmed, like the search order
    QString volume; // trimmed, like the search order
    std::optional<QString> number; // nothing when the comic has no number
    QString fileName; // empty for a placeholder
    quint32 libraryIndex = 0;
    qint64 comicId = 0; // placeholder id for a placeholder
    quint64 folderId = 0;
    RowKind kind = RowKind::Comic;
};

// series -> volume -> number -> file name, all in natural order, then the row identity.
// The last step is (libraryIndex, comicId) instead of the path the search order uses:
// the order has to be total so that paging over it never repeats or loses a row.
bool sortKeyLessThan(const SortKey &left, const SortKey &right);

// One comic row picked at random among `rows`, never `exclude` (compared by library and
// comic id, which is what identifies a row; the folder and the kind are not part of it).
// Placeholders have no file, so they are never picked. Reservoir sampling: one pass and
// constant memory, because the unified order of a big library is a long list.
std::optional<RowRef> randomComicRow(const QList<RowRef> &rows, const RowRef &exclude, QRandomGenerator &generator);

// The sort material of one comic. The same projection readSortKeys() reads from the
// database, so a row sorted from a loaded comic lands where readSortKeys() puts it.
SortKey sortKeyOf(const ComicDB &comic, quint32 libraryIndex);

// The sort material of every comic of one library. Nothing when the library cannot be
// read, or when `cancelled` is set while it is read: the caller of a cancelled build throws
// the partial order away. A cancelled read is not a library that failed.
//
// For a Trash library, `trashDirectories` receives the directory each row will be restored
// into, keyed by the `trash_comic.id` the order uses. It is empty for the comics of a
// library. The directory is resolved by the same rule restore follows, so the page's
// folder panel and the restore cannot name different places.
std::optional<QList<SortKey>> readSortKeys(const LibraryRef &library, quint32 libraryIndex,
                                           const std::atomic_bool *cancelled = nullptr,
                                           QHash<qint64, QString> *trashDirectories = nullptr);

// Builds the row order of every library by sorting each one and merging the results.
class OrderBuilder
{
public:
    struct Result {
        QList<RowRef> rows;
        QStringList failedLibraries; // the names of the libraries that could not be read
        // Per library, the restore directory of each trash row, keyed by `trash_comic.id`.
        // Empty for the comics of a library. The list keeps the order of `libraries`, like
        // `rows`, so a row can be resolved by its library index.
        QList<QHash<qint64, QString>> trashDirectories;
        bool cancelled = false;
    };

    // `cancelled` lets a caller abandon a build that is no longer needed. `onLibraryDone`
    // runs after each library has been sorted, with (libraries done, libraries total). The
    // libraries are read at the same time, so it is called on more than one thread and has
    // to be thread safe.
    static Result build(const QList<LibraryRef> &libraries,
                        const std::atomic_bool *cancelled = nullptr,
                        const std::function<void(int, int)> &onLibraryDone = { });
};

}

#endif // UNIFIED_LIBRARY_ORDER_H

#ifndef WEBTOON_CACHE_H
#define WEBTOON_CACHE_H

#include "webtoon_state.h"

#include <QString>

namespace Webtoon {

// The measurement of a comic is cheap once the pages are in memory, but reading
// them again costs a full pass over the archive, so the result is also kept on
// disk. The key follows the file: a change of size or modification time, or a
// new format version, misses the cache. The slice aspect ratio is *not* part of
// the key: the page sizes do not depend on it, and the slices are rebuilt from
// them.
//
// A comic opened from a library keeps the same state in the database, next to
// its reading progress; this cache is what a comic opened on its own has.
class Cache
{
public:
    // False when the cache cannot be used (no cache directory), in which case
    // the caller simply measures the book again. `withContent` writes the page
    // measurement inside the file; the append log carries it when it is in use,
    // and the blob is then only the fallback for a book that cannot log.
    static bool load(const QString &comicPath, State *state);
    static void save(const QString &comicPath, const State &state, bool withContent = true);
    // Drops the stored state of one book, e.g. for "measure this comic again".
    static void remove(const QString &comicPath);
    // Drops every book of this feature, not the whole application cache.
    static void clear();
    static QString directory();

    static QString keyFor(const QString &comicPath);
    // Where the diagnostic cut table of a book is written: next to its
    // measurement, under the same key, with a `.cuts.txt` suffix.
    static QString cutsPathFor(const QString &comicPath);
};

} // namespace Webtoon

#endif // WEBTOON_CACHE_H

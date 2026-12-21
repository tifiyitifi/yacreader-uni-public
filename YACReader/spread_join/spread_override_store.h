#ifndef SPREAD_OVERRIDE_STORE_H
#define SPREAD_OVERRIDE_STORE_H

#include "spread_state.h"

#include <QHash>
#include <QString>

// spread-join: the reader's manual verdicts on adjacent pairs.
//
// The library database is the place of record, keyed by the comic_info row, so
// the verdicts travel with the library and are not tied to one machine's
// cache. A comic opened on its own, or a database that cannot take the write,
// leaves the same file the feature always wrote; the next load that can reach a
// database moves it in. A verdict is a SpreadAnalysis with `continuous` true
// (join this pair) or false (never join it); its trims and overlap are the
// geometry to join with. A pair without an entry follows the background scan.
namespace SpreadJoin {
class SpreadOverrideStore
{
public:
    // False when nothing was stored or the data cannot be read. A corrupt store
    // clears the caller's map instead of returning a partial one.
    static bool load(const SpreadStoreKey &key, QHash<int, SpreadAnalysis> *overrides);
    static bool save(const SpreadStoreKey &key, const QHash<int, SpreadAnalysis> &overrides);
    // False when something is still there: "clear all" must not report a
    // success the next load would contradict.
    static bool remove(const SpreadStoreKey &key);
    // Drops the file fallbacks of this feature. The database rows follow their
    // comic_info; this is the cleanup of the per-user copies.
    static void clear();
    static QString directory();
    static QString keyFor(const QString &comicPath);
    // Tests write into a temporary directory instead of the real profile.
    static void setDirectoryForTesting(const QString &directory);
    static void clearDirectoryOverride();
};

} // namespace SpreadJoin

#endif // SPREAD_OVERRIDE_STORE_H

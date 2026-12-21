#ifndef SPREAD_STATE_STORE_H
#define SPREAD_STATE_STORE_H

#include "spread_state.h"

#include <QString>

// spread-join: the automatic scan of one book.
//
// The library database is the place of record: the row travels with the library
// and a manual verdict is kept next to it. A comic opened on its own, or a
// database that cannot take the write, leaves a file in the reader's cache;
// the next load that can reach a database moves it in. A row whose comic_info
// is gone follows it: the rows are keyed by that column and cascade.
namespace SpreadJoin {

class SpreadStateStore
{
public:
    // False when nothing was stored, the file cannot be read, or the database
    // row is corrupt. A partial state is a successful load: `scannedThrough`
    // says where it stops and the scan resumes there.
    static bool load(const SpreadStoreKey &key, ScanState *state);
    static bool save(const SpreadStoreKey &key, const ScanState &state);
    static void clear(const SpreadStoreKey &key);

    static QString directory();
    static QString filePathFor(const QString &comicPath);
    // Tests write into a temporary directory instead of the real profile.
    static void setDirectoryForTesting(const QString &directory);
    static void clearDirectoryOverride();
};

} // namespace SpreadJoin

#endif // SPREAD_STATE_STORE_H

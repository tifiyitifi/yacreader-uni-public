#ifndef WEBTOON_STORE_H
#define WEBTOON_STORE_H

#include "webtoon_position.h"
#include "webtoon_state.h"

#include <QString>

// webtoon: the measurement of a comic, kept in the database of its library next
// to the reading progress. The file cache is the fallback for a comic opened on
// its own; a comic opened from a library must not depend on it.
namespace WebtoonStore {

// Empty state when nothing was stored, or when the database cannot be read.
Webtoon::State load(const QString &libraryRoot, qint64 comicInfoId);

// Stores the measurement. The reading position has its own row and writer, so
// a background save of the measurement never moves where the reader was.
bool save(const QString &libraryRoot, qint64 comicInfoId, const Webtoon::State &state);

// The exact slice of a sliced webtoon, kept beside the measurement whether the
// measurement itself lives in the database or next to the comic. A library the
// manager has not upgraded yet has no position table and answers false.
bool savePosition(const QString &libraryRoot, qint64 comicInfoId, const Webtoon::ReadingPosition &position);
bool loadPosition(const QString &libraryRoot, qint64 comicInfoId, Webtoon::ReadingPosition *position);
void clearPosition(const QString &libraryRoot, qint64 comicInfoId);

void clear(const QString &libraryRoot, qint64 comicInfoId);

} // namespace WebtoonStore

#endif // WEBTOON_STORE_H

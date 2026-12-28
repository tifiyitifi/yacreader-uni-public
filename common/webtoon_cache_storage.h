#ifndef __WEBTOON_CACHE_STORAGE_H
#define __WEBTOON_CACHE_STORAGE_H

#include <QString>

namespace YACReader::WebtoonCache {

// The shared cache folder of the reader's webtoon measurements, cut tables and
// measurement logs. Both applications resolve it the same way.
QString directory();
// Removes the feature's own cache files (*.bin, *.cuts.txt and *.measure) and
// leaves every other file in the folder alone.
void clear();

} // namespace YACReader::WebtoonCache

#endif // __WEBTOON_CACHE_STORAGE_H

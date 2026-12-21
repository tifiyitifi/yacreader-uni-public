#ifndef RANDOM_COMIC_HISTORY_H
#define RANDOM_COMIC_HISTORY_H

#include "comic_db.h"
#include "yacreader_global.h"

#include <QHash>
#include <QString>

namespace YACReader {

// The recent random picks, newest first, stored in the shared settings folder so the reader
// (which records and picks local lists) and the library process (which picks the unified
// order) read the same history.
struct RandomComicHistory {
    QHash<QString, int> ranks; // key -> 0-based rank, 0 = most recently picked
    int count = 0;

    double multiplier(const QString &key, const RandomComicPreferences &preferences) const;
};

// A comic of a library is identified by the stable library id and the comic id, not by the
// row index of the order (which changes with the libraries list).
QString randomHistoryKeyForLibrary(qulonglong libraryId, qint64 comicId);
// A comic opened on its own has no library id; its absolute file path is the identity.
QString randomHistoryKeyForFile(const QString &filePath);
QString randomComicHistoryFilePath();

// Reads at most `limit` newest records; `limit <= 0` disables the history and answers empty.
RandomComicHistory loadRandomComicHistory(int limit);
// Records a successful random pick: moves `key` to the front and trims the file to `limit`.
// Best effort: a lock timeout or a write error leaves the previous history in place.
void recordRandomComic(const QString &key, int limit);

}

#endif

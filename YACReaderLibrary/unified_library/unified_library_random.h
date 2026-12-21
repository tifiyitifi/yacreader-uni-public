#ifndef UNIFIED_LIBRARY_RANDOM_H
#define UNIFIED_LIBRARY_RANDOM_H

#include "random_comic.h"
#include "random_comic_history.h"
#include "unified_library_order.h"

#include <QHash>
#include <QList>
#include <QRandomGenerator>

#include <optional>

namespace UnifiedLibrary {

// The short-lived snapshot the window hands to the server worker: the rows of the order the
// reader is following and the libraries they index into. The read state is not part of the
// order (it changes whenever a page is read and must not rebuild the order), so the worker
// reads it from the library databases when it picks.
struct RandomCandidate {
    QList<RowRef> rows;
    QList<LibraryRef> libraries;
    RowRef exclude;
};

// The stored reading state and the update time of a comic, read at pick time.
struct RandomRowState {
    YACReader::ComicRandomState state = YACReader::ComicRandomState::Unread;
    qint64 added = 0;
};

using RandomStates = QList<QHash<qint64, RandomRowState>>;

// Picks from `rows` using the reading state, update time and random-pick history; placeholders
// and the excluded row are never picked. Pure, so a test can drive it with fixed states and a
// fixed time.
std::optional<RowRef> randomComicRowWeighted(const RandomCandidate &candidate,
                                             const RandomStates &states,
                                             const YACReader::RandomComicHistory &history,
                                             const YACReader::RandomComicPreferences &preferences,
                                             qint64 now,
                                             QRandomGenerator &generator);

// Reads the reading state and update time of every comic of each library, one query per
// library. A library that cannot be read answers an empty map: its rows then count as unread
// with no update time and still take part.
RandomStates readStatesFor(const QList<LibraryRef> &libraries);

// Picks one row of the candidate in the current mode. Uniform uses the historic uniform
// draw without touching any database or the history; weighted queries the libraries and
// applies the stored history and the current time.
std::optional<RowRef> pickRandomComic(const RandomCandidate &candidate,
                                      const YACReader::RandomComicPreferences &preferences,
                                      QRandomGenerator &generator);

// The same weighted pick with the history and clock supplied by the caller, so a test can
// check the recency and history weights against a database without touching the user's
// shared history file. Uniform still ignores both.
std::optional<RowRef> pickRandomComic(const RandomCandidate &candidate,
                                      const YACReader::RandomComicPreferences &preferences,
                                      const YACReader::RandomComicHistory &history,
                                      qint64 now,
                                      QRandomGenerator &generator);

}

#endif

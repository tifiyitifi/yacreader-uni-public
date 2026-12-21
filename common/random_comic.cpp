#include "random_comic.h"

namespace YACReader {

ComicRandomState comicRandomState(bool read, bool hasBeenOpened, int currentPage, int numPages)
{
    if (read)
        return ComicRandomState::Read;
    if (numPages > 0 && currentPage >= numPages)
        return ComicRandomState::Read;
    if (hasBeenOpened || currentPage > 0)
        return ComicRandomState::Started;
    return ComicRandomState::Unread;
}

ComicRandomState comicRandomState(const ComicInfo &comic)
{
    return comicRandomState(comic.read, comic.hasBeenOpened, comic.currentPage, comic.numPages.toInt());
}

double randomComicWeight(ComicRandomState state, const RandomComicPreferences &preferences)
{
    switch (state) {
    case ComicRandomState::Unread:
        return preferences.unreadWeight;
    case ComicRandomState::Started:
        return preferences.startedWeight;
    case ComicRandomState::Read:
        return preferences.readWeight;
    }
    return preferences.unreadWeight;
}

double randomUpdateMultiplier(qint64 addedEpochSeconds, qint64 nowEpochSeconds, const RandomComicPreferences &preferences)
{
    if (!preferences.recentUpdateEnabled || addedEpochSeconds <= 0 || preferences.recentUpdateDays <= 0)
        return 1.0;
    const qint64 windowSeconds = static_cast<qint64>(preferences.recentUpdateDays) * 86400;
    if (nowEpochSeconds - addedEpochSeconds > windowSeconds)
        return 1.0;
    const double multiplier = preferences.recentUpdateMultiplier;
    if (!std::isfinite(multiplier) || multiplier < 0.0)
        return 1.0;
    return multiplier;
}

double randomHistoryMultiplier(int rank, int count, const RandomComicPreferences &preferences)
{
    if (count <= 0 || rank < 0 || rank >= count)
        return 1.0;
    double minimum = preferences.historyMinMultiplier;
    if (!std::isfinite(minimum))
        minimum = RandomComicPreferences { }.historyMinMultiplier;
    minimum = qBound(0.0, minimum, 1.0);
    const double progress = count > 1 ? static_cast<double>(rank) / static_cast<double>(count - 1) : 0.0;
    return minimum + (1.0 - minimum) * progress;
}

}

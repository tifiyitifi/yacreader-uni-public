#ifndef RANDOM_COMIC_H
#define RANDOM_COMIC_H

#include "comic_db.h"
#include "yacreader_global.h"

#include <QList>
#include <QRandomGenerator>

#include <cmath>
#include <optional>

namespace YACReader {

// How a comic counts for the weighted random pick. Finished means the last page was reached
// (or the comic was marked as read); started means it was opened but not finished.
enum class ComicRandomState {
    Unread = 0,
    Started = 1,
    Read = 2
};

ComicRandomState comicRandomState(bool read, bool hasBeenOpened, int currentPage, int numPages);
ComicRandomState comicRandomState(const ComicInfo &comic);
double randomComicWeight(ComicRandomState state, const RandomComicPreferences &preferences);

// Multiplier for a comic whose stored update time is `addedEpochSeconds`: inside the recent
// window it is `recentUpdateMultiplier`, otherwise 1.0. A missing timestamp (<= 0) or a
// disabled preference keeps 1.0.
double randomUpdateMultiplier(qint64 addedEpochSeconds, qint64 nowEpochSeconds, const RandomComicPreferences &preferences);

// Multiplier for the entry at `rank` (0 = newest) of a random-pick history of `count` records.
// Missing/out-of-range entries keep 1.0; the newest record gets `historyMinMultiplier` and the
// oldest record moves linearly up to 1.0. Fewer records than the limit still span the range.
double randomHistoryMultiplier(int rank, int count, const RandomComicPreferences &preferences);

// Picks one allowed item, weighted by `weight` in Weighted mode and uniformly in Uniform mode.
// A zero or unusable total falls back to the uniform pick, so a list with a single item or all
// weights zero still answers something instead of failing. The caller excludes the current
// comic and any placeholder through `allowed`; this function never picks a disallowed item.
template<typename T, typename Allowed, typename Weight>
std::optional<T> pickWeightedRandom(const QList<T> &items, Allowed &&allowed, Weight &&weight,
                                    const RandomComicPreferences &preferences,
                                    QRandomGenerator &generator)
{
    int candidates = 0;
    for (const auto &item : items) {
        if (allowed(item))
            ++candidates;
    }
    if (candidates == 0)
        return std::nullopt;

    const auto pickUniformly = [&]() -> std::optional<T> {
        int seen = 0;
        std::optional<T> picked;
        for (const auto &item : items) {
            if (!allowed(item))
                continue;
            ++seen;
            // reservoir sampling: after n allowed items every one has had the same chance
            if (generator.bounded(seen) == 0)
                picked = item;
        }
        return picked;
    };

    if (preferences.mode == RandomComicMode::Uniform)
        return pickUniformly();

    double total = 0.0;
    for (const auto &item : items) {
        if (!allowed(item))
            continue;
        const double value = weight(item);
        if (value > 0.0 && std::isfinite(value))
            total += value;
    }
    if (!(total > 0.0) || !std::isfinite(total))
        return pickUniformly();

    double target = generator.generateDouble() * total;
    std::optional<T> lastPositive;
    for (const auto &item : items) {
        if (!allowed(item))
            continue;
        const double value = weight(item);
        if (!(value > 0.0) || !std::isfinite(value))
            continue;
        lastPositive = item;
        if (target < value)
            return item;
        target -= value;
    }
    return lastPositive;
}

}

#endif

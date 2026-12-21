#include "dupl_matcher.h"

#include "dupl_comparer.h"
#include "dupl_settings.h"

#include <algorithm>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

// Closest first, then by page so two runs and two builds list the same pairs in the same
// order. The greedy lock depends on this order: it keeps the first pair it sees for a page.
bool closerFirst(const Match &first, const Match &second)
{
    if (first.difference != second.difference) {
        return first.difference < second.difference;
    }
    if (first.leftPage != second.leftPage) {
        return first.leftPage < second.leftPage;
    }
    return first.rightPage < second.rightPage;
}

}

MatchSet matchBooks(const QVector<Feature> &left, const QVector<Feature> &right, const Settings &settings)
{
    MatchSet set;
    const CompareParams params = paramsFor(settings);

    for (int leftPage = 0; leftPage < left.size(); ++leftPage) {
        if (!left[leftPage].valid) {
            continue;
        }
        for (int rightPage = 0; rightPage < right.size(); ++rightPage) {
            if (!right[rightPage].valid) {
                continue;
            }
            const CompareOutcome outcome = compareTolerant(left[leftPage], right[rightPage], params);
            if (outcome.accepted) {
                Match match;
                match.leftPage = leftPage;
                match.rightPage = rightPage;
                match.difference = outcome.difference;
                set.matches.append(match);
            }
        }
    }

    std::sort(set.matches.begin(), set.matches.end(), closerFirst);

    // The greedy lock of the quick view. Every pair up to here is a real candidate; the lock
    // only decides which of them are shown as the one to one matching.
    QVector<bool> leftLocked(left.size(), false);
    QVector<bool> rightLocked(right.size(), false);
    for (Match &match : set.matches) {
        if (leftLocked[match.leftPage] || rightLocked[match.rightPage]) {
            continue;
        }
        leftLocked[match.leftPage] = true;
        rightLocked[match.rightPage] = true;
        match.locked = true;
        ++set.lockedCount;
    }

    return set;
}

}
}
}

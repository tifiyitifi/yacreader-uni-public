#ifndef YACREADER_COMPARE_DUPL_MATCHER_H
#define YACREADER_COMPARE_DUPL_MATCHER_H

#include "dupl_feature.h"

#include <QVector>

namespace YACReader {
namespace Compare {
namespace Dupl {

struct Settings;

// One accepted page pair. The page numbers are indexes into the two feature lists, which
// the analyzer builds in file page order, so they are the raw pages of each comic.
struct Match {
    int leftPage = -1;
    int rightPage = -1;
    double difference = 0.0;
    // Set by the greedy view: this pair is the one that owns both pages there.
    bool locked = false;
};

struct MatchSet {
    // Every accepted pair, closest first. This is the complete list: the greedy view is the
    // same list with `locked` set on the pairs it keeps, so both views cost one analysis.
    QVector<Match> matches;
    int lockedCount = 0;
};

// Compares every page of the left comic with every page of the right one. There is no
// comparison inside one comic, and no windows: the two books are small enough for the whole
// product, and a window would only decide which pairs are never looked at.
//
// A pair that the direct comparison only just rejects is measured again at a few small offsets
// (compareTolerant): a page cropped or scanned with a different margin sits a pixel or two
// away from its copy, and the pair is real all the same.
//
// The greedy lock of the "quick" view runs on the same candidates: the list is ordered by
// difference and a pair is kept when neither of its pages is kept by a closer one. A page of
// one book can therefore be the best match of several pages of the other in the complete
// list, but only one of them is locked.
MatchSet matchBooks(const QVector<Feature> &left, const QVector<Feature> &right, const Settings &settings);

}
}
}

#endif // YACREADER_COMPARE_DUPL_MATCHER_H

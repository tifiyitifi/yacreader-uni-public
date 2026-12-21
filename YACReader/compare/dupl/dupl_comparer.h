#ifndef YACREADER_COMPARE_DUPL_COMPARER_H
#define YACREADER_COMPARE_DUPL_COMPARER_H

#include "dupl_feature.h"

namespace YACReader {
namespace Compare {
namespace Dupl {

struct Settings;

// The thresholds TImageComparer derives once from the options (adImageComparer.cpp:41-80),
// so that a comparison of two thumbnails only adds and compares numbers.
struct CompareParams {
    int side = 0;
    int ignoreFrame = 0; // pixels, not the percentage of the settings
    int threshold = 5;
    quint64 fastThreshold = 0;
    quint64 mainThreshold = 0;
    quint64 maxDifference = 0; // 255^2 times the compared area
    bool ssim = false;
    bool ratioControl = true;
    bool sizeControl = false;
    bool typeControl = false;
    // The tolerance of the matcher for a page cropped or margined a little: when the direct
    // comparison is only just over the threshold, the pair is measured again at a few offsets
    // of the reduced image, up to `shiftRadius` pixels from the centre. `shiftGate` is how far
    // over the threshold a pair still gets that second look, so a pair of different pages does
    // not pay for it.
    bool shiftSearch = true;
    int shiftRadius = 2;
    double shiftGate = 20.0;
};

struct CompareOutcome {
    bool accepted = false;
    // Only meaningful when accepted: the difference in percent, on the scale of the
    // selected algorithm. 0 means the pixels are the same.
    double difference = 0.0;
};

CompareParams paramsFor(const Settings &settings);

// TImageComparer::IsDuplPair (adImageComparer.cpp:147-197) and its SSIM sibling
// (adImageComparer.cpp:342-398). The order of the tests is part of the result: the size,
// type and ratio controls come first, then the 4x4 pruning, then the reduced image.
CompareOutcome compare(const Feature &first, const Feature &second, const CompareParams &params);
CompareOutcome compare(const Feature &first, const Feature &second, const Settings &settings);

// The comparison the matcher runs: the same gates and the same metric as compare(), and, when
// a pair is only just over the threshold, a second look at a few small offsets of the reduced
// image. A page that was cropped or scanned with a different margin sits a pixel or two away
// from the same page in the other book, and the direct comparison then sees a different page;
// at the offset that lines the two up it does not.
//
// It only adds pairs. What compare() accepts is accepted here with the same difference, so the
// pairs of a run made before the tolerance existed keep their numbers and their order.
CompareOutcome compareTolerant(const Feature &first, const Feature &second, const CompareParams &params);
CompareOutcome compareTolerant(const Feature &first, const Feature &second, const Settings &settings);

// TImageComparer::PixelDifference (adImageComparer.cpp:199-205): equal hashes and equal
// dimensions mean the same pixels, whatever the file; otherwise the metric can never fall
// to zero, because two different pages are not identical just because their thumbnails are.
double pixelDifference(const Feature &first, const Feature &second, double metric);

}
}
}

#endif // YACREADER_COMPARE_DUPL_COMPARER_H

#include "dupl_comparer.h"

#include "dupl_settings.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

// adConfig.h.
constexpr int kPixelMaxDifference = 0xFF;
constexpr int kDenominator = 100;
constexpr int kFastDataSize = 16;
constexpr int kRatioThresholdDifference = 1;
// adConfig.h: the least difference of images whose decoded pixels differ.
constexpr double kMinDifferenceOfDifferentPixels = 0.0001;

quint64 squaredDifference(const quint8 *first, const quint8 *second, int count)
{
    quint64 difference = 0;
    for (int i = 0; i < count; ++i) {
        const int delta = static_cast<int>(first[i]) - static_cast<int>(second[i]);
        difference += static_cast<quint64>(delta * delta);
    }
    return difference;
}

// The SSIM of two planes from their moments (adImageComparer.cpp:342-398). Sum(a*b) ==
// Sum(a*a) == Sum(b*b) only for equal planes: the integer test makes them exactly 0, which
// floating point rounding cannot promise.
double ssimDifference(quint64 sumFirst, quint64 sumFirstSquare, quint64 sumSecond,
                      quint64 sumSecondSquare, quint64 correlation, double count)
{
    if (correlation == sumFirstSquare && correlation == sumSecondSquare) {
        return 0.0;
    }

    const double averageFirst = static_cast<double>(sumFirst) / count;
    const double averageSecond = static_cast<double>(sumSecond) / count;
    const double varianceFirst = static_cast<double>(sumFirstSquare) / count - averageFirst * averageFirst;
    const double varianceSecond = static_cast<double>(sumSecondSquare) / count - averageSecond * averageSecond;
    const double covariance = static_cast<double>(correlation) / count - averageFirst * averageSecond;

    const double c1 = std::pow(0.01 * kPixelMaxDifference, 2);
    const double c2 = std::pow(0.03 * kPixelMaxDifference, 2);
    const double ssim = (2 * averageFirst * averageSecond + c1) * (2 * covariance + c2) / ((averageFirst * averageFirst + averageSecond * averageSecond + c1) * (varianceFirst + varianceSecond + c2));
    const double difference = 100 * (1 - ssim);
    return difference < 0 ? 0 : difference;
}

// What the matcher measures when it looks at a pair again at an offset: the same metric as
// compare(), over the pixels both images cover once `second` is moved by (dx, dy). The frame
// of the settings is applied to both images, as the unshifted comparison applies it, so a
// shift never reaches into the border that was asked to be ignored. SSIM reads the whole
// plane in the original too, and is not masked here either.
struct OverlapMetric {
    double difference = 0.0;
    int pixels = 0;
};

OverlapMetric overlapMetric(const Feature &first, const Feature &second, const CompareParams &params,
                            int dx, int dy)
{
    OverlapMetric metric;
    const int side = first.side;
    const int frame = params.ssim ? 0 : params.ignoreFrame;
    const int last = side - frame;

    quint64 squared = 0;
    quint64 sumFirst = 0;
    quint64 sumFirstSquare = 0;
    quint64 sumSecond = 0;
    quint64 sumSecondSquare = 0;
    quint64 correlation = 0;
    for (int y = frame; y < last; ++y) {
        const int secondY = y + dy;
        if (secondY < frame || secondY >= last) {
            continue;
        }
        const quint8 *firstLine = first.main.constData() + y * side;
        const quint8 *secondLine = second.main.constData() + secondY * side;
        for (int x = frame; x < last; ++x) {
            const int secondX = x + dx;
            if (secondX < frame || secondX >= last) {
                continue;
            }
            const int firstValue = firstLine[x];
            const int secondValue = secondLine[secondX];
            const int delta = firstValue - secondValue;
            squared += static_cast<quint64>(delta * delta);
            if (params.ssim) {
                sumFirst += static_cast<quint64>(firstValue);
                sumFirstSquare += static_cast<quint64>(firstValue) * firstValue;
                sumSecond += static_cast<quint64>(secondValue);
                sumSecondSquare += static_cast<quint64>(secondValue) * secondValue;
                correlation += static_cast<quint64>(firstValue) * secondValue;
            }
            ++metric.pixels;
        }
    }

    if (metric.pixels == 0) {
        return metric;
    }

    if (params.ssim) {
        metric.difference = ssimDifference(sumFirst, sumFirstSquare, sumSecond, sumSecondSquare,
                                           correlation, static_cast<double>(metric.pixels));
    } else {
        const double maxDifference = static_cast<double>(kPixelMaxDifference) * kPixelMaxDifference * metric.pixels;
        metric.difference = std::sqrt(static_cast<double>(squared) / maxDifference) * 100;
    }
    return metric;
}

CompareOutcome compareSsim(const Feature &first, const Feature &second, const CompareParams &params)
{
    CompareOutcome outcome;

    // SimdCorrelationSum over the whole reduced image; the frame is not masked here, and
    // the sums come from FillMoments over the whole thumbnail too.
    quint64 correlationSum = 0;
    const int size = first.side * first.side;
    for (int i = 0; i < size; ++i) {
        correlationSum += static_cast<quint64>(first.main[i]) * second.main[i];
    }

    double difference = ssimDifference(first.sum, first.sumSquare, second.sum, second.sumSquare,
                                       correlationSum, static_cast<double>(size));
    difference = pixelDifference(first, second, difference);
    if (difference > params.threshold) {
        return outcome;
    }
    outcome.accepted = true;
    outcome.difference = difference;
    return outcome;
}

}

CompareParams paramsFor(const Settings &settings)
{
    CompareParams params;
    params.side = settings.reducedImageSize;
    params.ignoreFrame = ignoreFramePixelsFor(params.side, settings.ignoreFrameWidth);
    params.threshold = settings.threshold();
    params.ssim = settings.algorithm == Algorithm::Ssim;
    params.ratioControl = settings.ratioControl;
    params.sizeControl = settings.sizeControl;
    params.typeControl = settings.typeControl;
    params.shiftSearch = settings.shiftSearch;
    // Two pixels on the default 32 px thumbnail is about six percent of the page: the crop a
    // scan or a margin can add. A 16 px thumbnail has no room for two, so it gets one.
    params.shiftRadius = params.side >= 32 ? 2 : 1;
    // A page that is only just over the threshold is the one a small move can bring under it;
    // a pair of different pages is not, and does not pay for the offsets.
    params.shiftGate = params.threshold + 20.0;

    // adImageComparer.cpp:48-73. thresholdPerPixel is an integer division here, as it is
    // there, so the threshold budgets match AntiDupl's for the same settings.
    const int thresholdPerPixel = (params.threshold * kPixelMaxDifference) * (params.threshold * kPixelMaxDifference) / (kDenominator * kDenominator);
    params.fastThreshold = static_cast<quint64>(kFastDataSize) * thresholdPerPixel;

    const qint64 mainSize = static_cast<qint64>(params.side) * params.side;
    if (params.ignoreFrame > 0) {
        const qint64 inner = static_cast<qint64>(params.side - 2 * params.ignoreFrame);
        const qint64 effective = inner * inner;
        params.mainThreshold = static_cast<quint64>(effective * thresholdPerPixel);
        params.maxDifference = static_cast<quint64>(kPixelMaxDifference * kPixelMaxDifference * effective);
    } else {
        params.mainThreshold = static_cast<quint64>(mainSize * thresholdPerPixel);
        params.maxDifference = static_cast<quint64>(kPixelMaxDifference * kPixelMaxDifference * mainSize);
    }
    return params;
}

CompareOutcome compare(const Feature &first, const Feature &second, const Settings &settings)
{
    return compare(first, second, paramsFor(settings));
}

CompareOutcome compare(const Feature &first, const Feature &second, const CompareParams &params)
{
    CompareOutcome outcome;
    if (!first.valid || !second.valid || first.side != second.side || first.main.size() != second.main.size()) {
        return outcome;
    }

    // The order of IsDuplPair (adImageComparer.cpp:149-168): the cheap controls first.
    if (params.typeControl && first.imageType != second.imageType) {
        return outcome;
    }
    if (params.sizeControl && first.sourceSize != second.sourceSize) {
        return outcome;
    }
    if (params.ratioControl) {
        const int ratioDelta = first.ratio - second.ratio;
        if (ratioDelta * ratioDelta > kRatioThresholdDifference * kRatioThresholdDifference) {
            return outcome;
        }
    }

    if (params.ssim) {
        return compareSsim(first, second, params);
    }

    // The 4x4 thumbnail prunes before the reduced image is summed (adImageComparer.cpp:170-174).
    if (squaredDifference(first.fast.data(), second.fast.data(), kFastDataSize) > params.fastThreshold) {
        return outcome;
    }

    quint64 mainDifference = 0;
    const int side = first.side;
    if (params.ignoreFrame > 0) {
        // The mask of adImageComparer.cpp:53-68 keeps the inner square only.
        const int last = side - params.ignoreFrame;
        for (int row = params.ignoreFrame; row < last; ++row) {
            const int offset = row * side;
            mainDifference += squaredDifference(first.main.constData() + offset + params.ignoreFrame,
                                                second.main.constData() + offset + params.ignoreFrame,
                                                last - params.ignoreFrame);
        }
    } else {
        mainDifference = squaredDifference(first.main.constData(), second.main.constData(), side * side);
    }
    if (mainDifference > params.mainThreshold) {
        return outcome;
    }

    // sqrt(mainDifference / maxDifference) * 100: the explicit double makes the division
    // floating point, exactly as the original does.
    double difference = std::sqrt(static_cast<double>(mainDifference) / params.maxDifference) * 100;
    difference = pixelDifference(first, second, difference);
    if (difference > params.threshold) {
        return outcome;
    }
    outcome.accepted = true;
    outcome.difference = difference;
    return outcome;
}

double pixelDifference(const Feature &first, const Feature &second, double metric)
{
    if (first.pixelHash != 0 && first.pixelHash == second.pixelHash && first.sourceSize.width() == second.sourceSize.width() && first.sourceSize.height() == second.sourceSize.height()) {
        return 0;
    }
    return std::max(metric, kMinDifferenceOfDifferentPixels);
}

CompareOutcome compareTolerant(const Feature &first, const Feature &second, const Settings &settings)
{
    return compareTolerant(first, second, paramsFor(settings));
}

CompareOutcome compareTolerant(const Feature &first, const Feature &second, const CompareParams &params)
{
    // The direct comparison decides first, and it is the very one of compare(): a pair it
    // accepts keeps its difference and its place in the list, so turning the tolerance on or
    // off never moves a pair that was already found.
    const CompareOutcome direct = compare(first, second, params);
    if (direct.accepted || !params.shiftSearch) {
        return direct;
    }

    // The gates of compare() again: a page of another shape, size or type is not the same page
    // at any offset.
    if (!first.valid || !second.valid || first.side != second.side || first.main.size() != second.main.size()) {
        return direct;
    }
    if (params.typeControl && first.imageType != second.imageType) {
        return direct;
    }
    if (params.sizeControl && first.sourceSize != second.sourceSize) {
        return direct;
    }
    if (params.ratioControl) {
        const int ratioDelta = first.ratio - second.ratio;
        if (ratioDelta * ratioDelta > kRatioThresholdDifference * kRatioThresholdDifference) {
            return direct;
        }
    }

    // How far over the threshold the direct comparison was decides whether the second look is
    // worth its cost: a pair of different pages is not brought back by a two pixel move.
    const OverlapMetric unshiftedMetric = overlapMetric(first, second, params, 0, 0);
    if (unshiftedMetric.pixels == 0) {
        return direct;
    }
    const double unshifted = pixelDifference(first, second, unshiftedMetric.difference);
    if (unshifted > params.shiftGate) {
        return direct;
    }

    CompareOutcome outcome;
    double best = unshifted;
    double bestScore = unshifted;
    for (int dy = -params.shiftRadius; dy <= params.shiftRadius; ++dy) {
        for (int dx = -params.shiftRadius; dx <= params.shiftRadius; ++dx) {
            if (dx == 0 && dy == 0) {
                continue;
            }
            const OverlapMetric shifted = overlapMetric(first, second, params, dx, dy);
            if (shifted.pixels == 0) {
                continue;
            }
            const double difference = pixelDifference(first, second, shifted.difference);
            // The tiny term on the move keeps a tie at the smaller offset, as the alignment of
            // the red boxes does.
            const double score = difference + 0.001 * (std::abs(dx) + std::abs(dy));
            if (score < bestScore) {
                bestScore = score;
                best = difference;
            }
        }
    }

    if (best <= params.threshold) {
        outcome.accepted = true;
        outcome.difference = best;
    }
    return outcome;
}

}
}
}

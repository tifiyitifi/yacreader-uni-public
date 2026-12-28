#include "spread_detector.h"

#include <QtGlobal>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace SpreadJoin {
namespace {

// A downscaled grayscale copy, or the image itself when it is already small
// enough. Returned by reference so the caller decides the lifetime.
const QImage &toAnalysisImage(const QImage &source, int height, QImage &storage)
{
    QImage image = source;
    if (image.height() > height && height > 0) {
        // Smooth scaling of 8 bit grayscale images leaves the last column
        // uninitialised on some Qt versions, which would break the margin scan.
        // Scaling in 32 bit and converting afterwards is predictable.
        if (image.format() != QImage::Format_RGB32 && image.format() != QImage::Format_ARGB32) {
            image = image.convertToFormat(QImage::Format_RGB32);
        }
        image = image.scaledToHeight(height, Qt::SmoothTransformation);
    }
    if (image.format() != QImage::Format_Grayscale8) {
        image = image.convertToFormat(QImage::Format_Grayscale8);
    }
    storage = image;
    return storage;
}

struct ColumnStats {
    int mean = 0;
    int range = 0;
};

ColumnStats columnStats(const QImage &image, int x)
{
    const int height = image.height();
    const int stride = image.bytesPerLine();
    const uchar *const bits = image.constBits();

    int low = 255;
    int high = 0;
    qint64 sum = 0;
    for (int y = 0; y < height; ++y) {
        const int value = bits[y * stride + x];
        low = qMin(low, value);
        high = qMax(high, value);
        sum += value;
    }

    ColumnStats stats;
    stats.mean = height > 0 ? static_cast<int>(sum / height) : 0;
    stats.range = high - low;
    return stats;
}

bool isPaperColumn(const QImage &image, int x, const DetectorParams &params)
{
    const ColumnStats stats = columnStats(image, x);
    return stats.range <= params.paperMaxRange && stats.mean >= params.paperMinLevel;
}

QVector<int> columnProfile(const QImage &image, int x)
{
    const int height = image.height();
    const int stride = image.bytesPerLine();
    const uchar *const bits = image.constBits();

    QVector<int> profile(height);
    for (int y = 0; y < height; ++y) {
        profile[y] = bits[y * stride + x];
    }
    return profile;
}

double meanAbsoluteDifference(const QVector<int> &a, const QVector<int> &b)
{
    const int count = qMin(a.size(), b.size());
    if (count <= 0) {
        return 255.0;
    }

    qint64 sum = 0;
    for (int i = 0; i < count; ++i) {
        sum += qAbs(a.at(i) - b.at(i));
    }
    return static_cast<double>(sum) / count;
}

// The smallest difference between the content column and a column further inside
// the same page. A periodic edge (squared paper, screentone) gives a value near
// zero, and then an identical edge on the other page proves nothing.
double repeatDistance(const QImage &image, int x, int step, const DetectorParams &params)
{
    const QVector<int> edge = columnProfile(image, x);
    double best = 255.0;
    for (int k = 2; k <= params.repeatSearchDistance; ++k) {
        const int other = x + step * k;
        if (other < 0 || other >= image.width()) {
            break;
        }
        best = qMin(best, meanAbsoluteDifference(edge, columnProfile(image, other)));
    }
    return best;
}

// How much neighbouring columns differ near the edge, as a median over a few
// pairs. One single pair can be dominated by one line crossing the edge, which
// would make an unrelated page look like one more column step.
double localVariation(const QImage &image, int x, int step)
{
    constexpr int count = 8;
    QVector<double> values;
    values.reserve(count);
    for (int i = 0; i < count; ++i) {
        const int first = x + step * i;
        const int second = x + step * (i + 1);
        if (first < 0 || first >= image.width() || second < 0 || second >= image.width()) {
            break;
        }
        values.append(meanAbsoluteDifference(columnProfile(image, first), columnProfile(image, second)));
    }
    if (values.isEmpty()) {
        return 255.0;
    }
    std::sort(values.begin(), values.end());
    return values.at(values.size() / 2);
}

struct EdgeBand {
    int trim = 0; // paper columns found on the edge
    bool hasContent = false;
    bool contentRowsUsable = false;
    double repeat = 255.0;
};

// Measures the inner edge of a page: how much paper can be taken off, and
// whether there is artwork right next to it.
EdgeBand measureEdge(const QImage &image, bool rightEdge, const DetectorParams &params)
{
    EdgeBand band;
    const int width = image.width();
    const int height = image.height();
    if (width <= 0 || height <= 0) {
        return band;
    }

    const int step = rightEdge ? -1 : 1;
    const int edgeX = rightEdge ? width - 1 : 0;
    const int maxTrim = qMax(0, qMin(static_cast<int>(std::floor(width * params.maxTrimFraction)), width / 2));

    int trim = 0;
    while (trim < maxTrim && isPaperColumn(image, edgeX + step * trim, params)) {
        ++trim;
    }
    band.trim = trim;

    // The strip just inside the margin: it holds the artwork that would have to
    // continue on the other page.
    const int bandWidth = qMax(params.minBandWidth, static_cast<int>(std::lround(width * params.bandFraction)));
    const int firstX = edgeX + step * trim;
    int low = 255;
    int high = 0;
    const int stride = image.bytesPerLine();
    const uchar *const bits = image.constBits();
    for (int i = 0; i < bandWidth; ++i) {
        const int x = firstX + step * i;
        if (x < 0 || x >= width) {
            break;
        }
        for (int y = 0; y < height; ++y) {
            const int value = bits[y * stride + x];
            low = qMin(low, value);
            high = qMax(high, value);
        }
    }
    band.hasContent = (high - low) >= params.uniformRange;
    if (!band.hasContent) {
        return band;
    }

    // A single dark speck is not artwork crossing the seam: the edge column has
    // to leave the paper level over a real part of the page height.
    QVector<int> profile(height);
    for (int y = 0; y < height; ++y) {
        profile[y] = bits[y * stride + firstX];
    }
    QVector<int> sorted = profile;
    std::sort(sorted.begin(), sorted.end());
    const int background = sorted.at(sorted.size() / 2);
    int contentRows = 0;
    for (int y = 0; y < height; ++y) {
        if (qAbs(profile[y] - background) >= params.uniformRange) {
            ++contentRows;
        }
    }
    band.contentRowsUsable = contentRows * 100 >= height * params.minContentRowsPercent;
    if (band.contentRowsUsable) {
        band.repeat = repeatDistance(image, firstX, step, params);
    }
    return band;
}

QVector<int> verticalGradient(const QVector<int> &profile)
{
    if (profile.size() < 2) {
        return { };
    }
    QVector<int> gradient(profile.size() - 1);
    for (int i = 0; i + 1 < profile.size(); ++i) {
        gradient[i] = profile.at(i + 1) - profile.at(i);
    }
    return gradient;
}

double correlation(const QVector<int> &a, const QVector<int> &b)
{
    const int count = qMin(a.size(), b.size());
    if (count < 8) {
        return 0.0;
    }

    double meanA = 0.0;
    double meanB = 0.0;
    for (int i = 0; i < count; ++i) {
        meanA += a.at(i);
        meanB += b.at(i);
    }
    meanA /= count;
    meanB /= count;

    double covariance = 0.0;
    double varianceA = 0.0;
    double varianceB = 0.0;
    for (int i = 0; i < count; ++i) {
        const double da = a.at(i) - meanA;
        const double db = b.at(i) - meanB;
        covariance += da * db;
        varianceA += da * da;
        varianceB += db * db;
    }
    if (varianceA <= 1e-9 || varianceB <= 1e-9) {
        return 0.0;
    }
    return covariance / std::sqrt(varianceA * varianceB);
}

// Compares the whole pages on a small grid. Two halves of a spread are different
// pictures; two copies of one page are not.
double coarseDifference(const QImage &a, const QImage &b)
{
    constexpr int grid = 16;
    const QImage smallA = a.scaled(grid, grid, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                  .convertToFormat(QImage::Format_Grayscale8);
    const QImage smallB = b.scaled(grid, grid, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                  .convertToFormat(QImage::Format_Grayscale8);

    qint64 sum = 0;
    for (int y = 0; y < grid; ++y) {
        const uchar *lineA = smallA.constScanLine(y);
        const uchar *lineB = smallB.constScanLine(y);
        for (int x = 0; x < grid; ++x) {
            sum += qAbs(int(lineA[x]) - int(lineB[x]));
        }
    }
    return static_cast<double>(sum) / (grid * grid);
}

int scaleTrim(int analysisTrim, int analysisWidth, int storedWidth)
{
    if (analysisTrim <= 0 || analysisWidth <= 0 || storedWidth <= 0) {
        return 0;
    }
    const double scale = static_cast<double>(storedWidth) / analysisWidth;
    return qBound(0, static_cast<int>(std::lround(analysisTrim * scale)), storedWidth / 2);
}

// Mean absolute difference between the last `overlap` columns of `left` and the
// first `overlap` columns of `right`, both already in analysis scale and in
// grayscale. This is the cost of assuming the two files share that strip.
double edgeBandDifference(const QImage &left, const QImage &right, int overlap, int rowStep)
{
    if (overlap <= 0 || rowStep <= 0 || left.width() < overlap || right.width() < overlap) {
        return 255.0;
    }
    const int height = qMin(left.height(), right.height());
    if (height <= 0) {
        return 255.0;
    }

    const int strideLeft = left.bytesPerLine();
    const int strideRight = right.bytesPerLine();
    const uchar *const bitsLeft = left.constBits();
    const uchar *const bitsRight = right.constBits();
    const int startLeft = left.width() - overlap;

    qint64 sum = 0;
    qint64 count = 0;
    for (int y = 0; y < height; y += rowStep) {
        const uchar *rowLeft = bitsLeft + y * strideLeft + startLeft;
        const uchar *rowRight = bitsRight + y * strideRight;
        for (int x = 0; x < overlap; ++x) {
            sum += qAbs(int(rowLeft[x]) - int(rowRight[x]));
        }
        count += overlap;
    }
    return count > 0 ? static_cast<double>(sum) / count : 255.0;
}

// Grayscale spread of the shared band, read from both copies. Paper hitting
// paper is pixel-identical but carries no artwork, and that is what this
// separates from a real overlap.
int bandRange(const QImage &left, const QImage &right, int overlap)
{
    if (overlap <= 0 || left.width() < overlap || right.width() < overlap) {
        return 0;
    }
    const int height = qMin(left.height(), right.height());
    const int strideLeft = left.bytesPerLine();
    const int strideRight = right.bytesPerLine();
    const uchar *const bitsLeft = left.constBits();
    const uchar *const bitsRight = right.constBits();
    const int startLeft = left.width() - overlap;

    int low = 255;
    int high = 0;
    for (int y = 0; y < height; ++y) {
        const uchar *rowLeft = bitsLeft + y * strideLeft + startLeft;
        const uchar *rowRight = bitsRight + y * strideRight;
        for (int x = 0; x < overlap; ++x) {
            low = qMin(low, int(rowLeft[x]));
            high = qMax(high, int(rowLeft[x]));
            low = qMin(low, int(rowRight[x]));
            high = qMax(high, int(rowRight[x]));
        }
    }
    return high - low;
}

struct OverlapMatch {
    int overlap = 0; // analysis columns
    double difference = 255.0;
};

// Looks for the shift at which the right edge of `left` and the left edge of
// `right` carry the same pixels. Several shifts can line up (the paper margins
// at a small offset, the artwork further in), so every valley that could pass
// is tried, cheapest first.
bool findOverlap(const QImage &left, const QImage &right, const DetectorParams &params, OverlapMatch &match)
{
    match = OverlapMatch();

    const int width = qMin(left.width(), right.width());
    if (width < 8 || qMin(left.height(), right.height()) < 8) {
        return false;
    }

    const int minBand = qMax(1, static_cast<int>(std::ceil(width * params.minOverlapBandFraction)));
    const int minOverlap = minBand;
    const int maxOverlap = qMin(static_cast<int>(std::floor(width * params.maxOverlapFraction)), width / 2);
    if (maxOverlap < minOverlap) {
        return false;
    }

    // Rows are sampled for the first pass, columns never: the valley is only a
    // couple of columns wide and sampling could move it off the right column.
    constexpr int coarseRowStep = 4;
    QVector<double> cost(maxOverlap + 1, 255.0);
    for (int k = minOverlap; k <= maxOverlap; ++k) {
        cost[k] = edgeBandDifference(left, right, k, coarseRowStep);
    }

    QVector<int> candidates;
    for (int k = minOverlap; k <= maxOverlap; ++k) {
        const double before = k > minOverlap ? cost.at(k - 1) : 255.0;
        const double after = k < maxOverlap ? cost.at(k + 1) : 255.0;
        // Strictly lower than the previous keeps one entry per flat stretch: a
        // wide blank margin would otherwise fill the candidate list on its own.
        if (cost.at(k) < before && cost.at(k) <= after && cost.at(k) <= params.maxOverlapMae * 2.5) {
            candidates.append(k);
        }
    }
    std::sort(candidates.begin(), candidates.end(), [&cost](int first, int second) {
        return cost.at(first) < cost.at(second);
    });
    if (candidates.size() > 12) {
        candidates.resize(12);
    }

    bool found = false;
    for (int candidate : candidates) {
        int exactOverlap = 0;
        double exact = 255.0;
        const int last = qMin(maxOverlap, candidate + 2);
        for (int k = qMax(minBand, candidate - 2); k <= last; ++k) {
            const double value = edgeBandDifference(left, right, k, 1);
            if (value < exact) {
                exact = value;
                exactOverlap = k;
            }
        }
        if (exactOverlap == 0 || exactOverlap < minBand || exact > params.maxOverlapMae || exact >= match.difference) {
            continue;
        }
        if (bandRange(left, right, exactOverlap) < params.minOverlapBandRange) {
            continue;
        }
        // A periodic texture (screentone, squared paper) repeats its own columns,
        // so matching the other page at that column proves nothing.
        if (repeatDistance(left, left.width() - 1, -1, params) < params.minRepeatDistance ||
            repeatDistance(right, 0, 1, params) < params.minRepeatDistance) {
            continue;
        }
        match.overlap = exactOverlap;
        match.difference = exact;
        found = true;
    }
    return found;
}

// The second model: the two files carry the same strip near the seam. It needs
// a higher resolution than the paper-margin model: a real spread shares about
// 4.5% of its width, which is 33 columns at 1024 but only 17 at 512, and the
// rounding error of 512 is enough to turn a true spread into a miss.
SpreadAnalysis analyzeOverlap(const QImage &pageA, const QImage &pageB,
                              const QSize &storedA, const QSize &storedB,
                              const DetectorParams &params, SpreadAnalysis result)
{
    QImage storageA;
    QImage storageB;
    const QImage &a = toAnalysisImage(pageA, params.analysisHeight, storageA);
    const QImage &b = toAnalysisImage(pageB, params.analysisHeight, storageB);
    if (a.width() < 8 || b.width() < 8) {
        return result;
    }

    // A shared strip is one number of stored pixels only when the two pages have
    // one width. A larger difference means the halves do not come from one scan.
    const int widest = qMax(storedA.width(), storedB.width());
    if (widest <= 0 || qAbs(storedA.width() - storedB.width()) > qMax(2, int(widest * 0.02))) {
        return result;
    }

    OverlapMatch match;
    if (findOverlap(a, b, params, match)) {
        result.seamSide = SeamSide::AOnLeft;
    } else if (findOverlap(b, a, params, match)) {
        result.seamSide = SeamSide::BOnLeft;
    } else {
        result.seamSide = SeamSide::None;
        return result;
    }

    // k analysis columns of either page, converted back to the stored page.
    const double storedPerAnalysis = 0.5 * (double(storedA.width()) / a.width() + double(storedB.width()) / b.width());
    result.overlap = qMax(0, static_cast<int>(std::lround(match.overlap * storedPerAnalysis)));
    // The geometry is exact now: this is not a paper margin, so nothing is cut.
    result.trimA = 0;
    result.trimB = 0;
    result.aHasContent = true;
    result.bHasContent = true;
    result.continuous = result.overlap > 0;
    return result;
}

// The result of one paper-margin orientation: `left` holds the left half of
// the picture, `right` the right half. Trims are in stored pixels of the
// respective stored pages, `left`/`right` follow the geometric order, not the
// A/B order.
struct PaperOutcome {
    bool continuous = false;
    float score = 0.0f;
    float seamDifference = 0.0f;
    float localDifference = 0.0f;
    float correlation = 0.0f;
    float gradientCorrelation = 0.0f;
    float ratio = 0.0f;
    int leftTrim = 0;
    int rightTrim = 0;
    bool leftHasContent = false;
    bool rightHasContent = false;
    float leftRepeat = 255.0f;
    float rightRepeat = 255.0f;
};

// One orientation of the paper-margin model: left's right edge against right's
// left edge. The images are already scaled to the legacy height.
PaperOutcome tryPaperSeam(const QImage &left, const QImage &right, const QSize &storedLeft, const QSize &storedRight, const DetectorParams &params)
{
    PaperOutcome outcome;
    const EdgeBand bandLeft = measureEdge(left, true, params);
    const EdgeBand bandRight = measureEdge(right, false, params);
    outcome.leftTrim = scaleTrim(bandLeft.trim, left.width(), storedLeft.width());
    outcome.rightTrim = scaleTrim(bandRight.trim, right.width(), storedRight.width());
    outcome.leftHasContent = bandLeft.hasContent && bandLeft.contentRowsUsable;
    outcome.rightHasContent = bandRight.hasContent && bandRight.contentRowsUsable;
    outcome.leftRepeat = static_cast<float>(bandLeft.repeat);
    outcome.rightRepeat = static_cast<float>(bandRight.repeat);
    if (!outcome.leftHasContent || !outcome.rightHasContent) {
        return outcome;
    }

    const int lastContentLeft = left.width() - 1 - bandLeft.trim;
    const int firstContentRight = bandRight.trim;
    if (lastContentLeft < 0 || firstContentRight >= right.width()) {
        return outcome;
    }
    const QVector<int> seamLeft = columnProfile(left, lastContentLeft);
    const QVector<int> seamRight = columnProfile(right, firstContentRight);

    outcome.seamDifference = static_cast<float>(meanAbsoluteDifference(seamLeft, seamRight));
    const double localLeft = localVariation(left, lastContentLeft, -1);
    const double localRight = localVariation(right, firstContentRight, 1);
    outcome.localDifference = static_cast<float>(qMax(localLeft, localRight));
    outcome.correlation = static_cast<float>(correlation(seamLeft, seamRight));
    outcome.gradientCorrelation = static_cast<float>(correlation(verticalGradient(seamLeft), verticalGradient(seamRight)));

    const double reference = qMax(double(outcome.localDifference), 4.0);
    const double ratio = outcome.seamDifference / reference;
    outcome.ratio = static_cast<float>(ratio);

    const double continuity = 1.0 / (1.0 + 0.8 * qMax(0.0, ratio - 1.0));
    const double structure = qBound(0.0, double(outcome.gradientCorrelation), 1.0);
    outcome.score = static_cast<float>(0.6 * qMin(1.0, structure / 0.6) + 0.4 * continuity);

    outcome.continuous = outcome.leftRepeat >= params.minRepeatDistance && outcome.rightRepeat >= params.minRepeatDistance && ratio <= params.maxRatio && structure >= params.minGradientCorrelation && outcome.seamDifference <= params.maxSeamDifference && outcome.score >= params.minScore;
    return outcome;
}

// Maps one paper-margin orientation to the page A/B fields. `aOnLeft` says
// whether the orientation was A against B (A holds the left half) or B against A.
SpreadAnalysis analysisFromPaper(const PaperOutcome &outcome, SeamSide side, bool aOnLeft)
{
    SpreadAnalysis analysis;
    analysis.continuous = outcome.continuous;
    analysis.seamSide = side;
    analysis.trimA = aOnLeft ? outcome.leftTrim : outcome.rightTrim;
    analysis.trimB = aOnLeft ? outcome.rightTrim : outcome.leftTrim;
    analysis.aHasContent = aOnLeft ? outcome.leftHasContent : outcome.rightHasContent;
    analysis.bHasContent = aOnLeft ? outcome.rightHasContent : outcome.leftHasContent;
    analysis.repeatA = aOnLeft ? outcome.leftRepeat : outcome.rightRepeat;
    analysis.repeatB = aOnLeft ? outcome.rightRepeat : outcome.leftRepeat;
    analysis.seamDifference = outcome.seamDifference;
    analysis.localDifference = outcome.localDifference;
    analysis.correlation = outcome.correlation;
    analysis.gradientCorrelation = outcome.gradientCorrelation;
    analysis.ratio = outcome.ratio;
    analysis.score = outcome.score;
    return analysis;
}

} // namespace

SeamCandidates analyzeSeamCandidates(const QImage &pageA, const QImage &pageB,
                                     const QSize &sourceSizeA, const QSize &sourceSizeB,
                                     const DetectorParams &params)
{
    SeamCandidates candidates;
    if (pageA.isNull() || pageB.isNull()) {
        return candidates;
    }

    const QSize storedA = sourceSizeA.isEmpty() ? pageA.size() : sourceSizeA;
    const QSize storedB = sourceSizeB.isEmpty() ? pageB.size() : sourceSizeB;
    if (storedA.isEmpty() || storedB.isEmpty()) {
        return candidates;
    }

    // Two halves of one scan share the page height. When they do not, the join
    // would have to stretch one of them and the artwork would break at the seam.
    const int tallest = qMax(storedA.height(), storedB.height());
    if (tallest <= 0 || qAbs(storedA.height() - storedB.height()) > qMax(2, int(tallest * 0.02))) {
        return candidates;
    }

    QImage legacyStorageA;
    QImage legacyStorageB;
    const QImage &a = toAnalysisImage(pageA, params.legacyAnalysisHeight, legacyStorageA);
    const QImage &b = toAnalysisImage(pageB, params.legacyAnalysisHeight, legacyStorageB);
    if (a.width() < 8 || b.width() < 8) {
        return candidates;
    }

    // Two copies of one page are not two halves of a picture, whatever their
    // edges look like. Checked once, before either model.
    if (coarseDifference(a, b) < params.duplicateDifference) {
        return candidates;
    }

    // --- the pages were split with paper between them ----------------------
    //
    // This is the original model and keeps its own resolution: its thresholds
    // were tuned against it and the overlap search must not retune them. Both
    // reading orders are measured: a left-to-right scan stores its halves in
    // the order they are shown, a right-to-left scan stores them in reading
    // order, so the left half is the second file. The orientation that passes
    // with the higher score wins; the diagnostics of a losing orientation are
    // kept for the manual join, which may pick that side on purpose.
    const PaperOutcome onLeft = tryPaperSeam(a, b, storedA, storedB, params);
    const PaperOutcome onRight = tryPaperSeam(b, a, storedB, storedA, params);

    candidates.aOnLeft.analysis = analysisFromPaper(onLeft, SeamSide::AOnLeft, true);
    candidates.aOnLeft.measured = onLeft.leftHasContent || onLeft.rightHasContent;
    candidates.bOnLeft.analysis = analysisFromPaper(onRight, SeamSide::BOnLeft, false);
    candidates.bOnLeft.measured = onRight.leftHasContent || onRight.rightHasContent;

    // --- the two files share a strip near the seam -------------------------
    //
    // Only when the paper model found nothing: the shared strip is a digital
    // export artefact. It is measured once for the order that matches; a manual
    // join to the other order does not reuse it.
    if (!onLeft.continuous && !onRight.continuous) {
        const SpreadAnalysis overlap = analyzeOverlap(pageA, pageB, storedA, storedB, params, candidates.aOnLeft.analysis);
        if (overlap.continuous) {
            if (overlap.seamSide == SeamSide::AOnLeft) {
                candidates.aOnLeft.analysis = overlap;
                candidates.aOnLeft.measured = true;
            } else {
                candidates.bOnLeft.analysis = overlap;
                candidates.bOnLeft.measured = true;
            }
        }
    }

    if (candidates.aOnLeft.analysis.continuous &&
        (!candidates.bOnLeft.analysis.continuous || candidates.aOnLeft.analysis.score >= candidates.bOnLeft.analysis.score)) {
        candidates.preferred = SeamSide::AOnLeft;
    } else if (candidates.bOnLeft.analysis.continuous) {
        candidates.preferred = SeamSide::BOnLeft;
    }
    return candidates;
}

SpreadAnalysis analyzeHorizontalSeam(const QImage &pageA, const QImage &pageB,
                                     const QSize &sourceSizeA, const QSize &sourceSizeB,
                                     const DetectorParams &params)
{
    const SeamCandidates candidates = analyzeSeamCandidates(pageA, pageB, sourceSizeA, sourceSizeB, params);
    if (candidates.preferred == SeamSide::AOnLeft) {
        return candidates.aOnLeft.analysis;
    }
    if (candidates.preferred == SeamSide::BOnLeft) {
        return candidates.bOnLeft.analysis;
    }

    // Neither order passes. Keep the A-on-left diagnostics: the calibration tool
    // and the panel read them, and the side stays None so nothing is drawn.
    SpreadAnalysis result = candidates.aOnLeft.analysis;
    result.continuous = false;
    result.seamSide = SeamSide::None;
    return result;
}

namespace {

bool pairIsSpread(const QVector<PageShape> &pages, const QVector<PairState> &pairs, int index,
                  const QVector<int> &forcedPairs)
{
    if (index < 0 || index + 1 >= pages.size() || index >= pairs.size()) {
        return false;
    }
    if (pairs.at(index) != PairState::Spread) {
        return false;
    }
    // spread-join: a pair the reader joined by hand is made whatever the page
    // shapes are. The scan only pairs portrait pages because the two halves of a
    // printed spread are portrait; an explicit verdict does not have to obey that.
    if (forcedPairs.contains(index)) {
        return true;
    }
    return pages.at(index).portrait() && pages.at(index + 1).portrait();
}

bool bothPortrait(const QVector<PageShape> &pages, int index)
{
    return index + 1 < pages.size() && pages.at(index).portrait() && pages.at(index + 1).portrait();
}

} // namespace

QVector<QVector<int>> buildUnits(const QVector<PageShape> &pages,
                                 const QVector<PairState> &pairs,
                                 bool coverAlone,
                                 const QVector<int> &forcedPairs)
{
    QVector<QVector<int>> units;
    const int count = pages.size();
    int index = 0;
    while (index < count) {
        if (coverAlone && index == 0 && !forcedPairs.contains(0)) {
            units.append(QVector<int> { 0 });
            index = 1;
            continue;
        }

        if (pairIsSpread(pages, pairs, index, forcedPairs)) {
            units.append(QVector<int> { index, index + 1 });
            index += 2;
            continue;
        }

        // The page after this one starts a spread: this page stands alone so the
        // spread can be shown as one pair.
        if (index + 2 < count && pairIsSpread(pages, pairs, index + 1, forcedPairs)) {
            units.append(QVector<int> { index });
            index += 1;
            continue;
        }

        // No spread here: the reader's own rule, two portrait pages side by side.
        if (bothPortrait(pages, index)) {
            units.append(QVector<int> { index, index + 1 });
            index += 2;
            continue;
        }

        units.append(QVector<int> { index });
        index += 1;
    }
    return units;
}

bool couldBeSpreadHalf(const QSize &storedSize, const DetectorParams &params)
{
    if (!storedSize.isValid() || storedSize.isEmpty()) {
        // The size is unknown: the caller has to decode to learn the shape.
        return true;
    }

    const int width = storedSize.width();
    const int height = storedSize.height();
    if (width <= 0 || height <= 0) {
        return true;
    }

    // Wider than tall: `pairIsSpread` and `bothPortrait` both require portrait
    // pages, so a landscape page is never part of a pair.
    if (width >= height) {
        return false;
    }

    // A vertical strip. Two halves of a spread are around 2:3; anything past the
    // threshold is a webtoon page, and its seam analysis is meaningless.
    return height <= width * params.maxSpreadHalfAspect;
}

Sensitivity sensitivityFromInt(int value)
{
    switch (value) {
    case static_cast<int>(Sensitivity::Strict):
        return Sensitivity::Strict;
    case static_cast<int>(Sensitivity::Loose):
        return Sensitivity::Loose;
    case static_cast<int>(Sensitivity::Custom):
        return Sensitivity::Custom;
    case static_cast<int>(Sensitivity::Balanced):
    default:
        return Sensitivity::Balanced;
    }
}

DetectorParams detectorParamsForSensitivity(Sensitivity level, qreal maxOverlapFraction)
{
    DetectorParams params;
    params.maxOverlapFraction = maxOverlapFraction;
    // Balanced and Custom share a level: Custom only says the reader changed
    // something that no preset names, so it must not change the thresholds.
    switch (level) {
    case Sensitivity::Strict:
        params.minGradientCorrelation = 0.50;
        params.maxRatio = 1.15;
        params.maxSeamDifference = 22;
        params.minScore = 0.75;
        params.minRepeatDistance = 6.0;
        params.minContentRowsPercent = 25;
        break;
    case Sensitivity::Loose:
        params.minGradientCorrelation = 0.18;
        params.maxRatio = 1.90;
        params.maxSeamDifference = 72;
        params.minScore = 0.55;
        params.minRepeatDistance = 2.0;
        params.minContentRowsPercent = 10;
        break;
    case Sensitivity::Custom:
    case Sensitivity::Balanced:
    default:
        params.minGradientCorrelation = 0.42;
        params.maxRatio = 1.35;
        params.maxSeamDifference = 56;
        params.minScore = 0.66;
        params.minRepeatDistance = 4.0;
        params.minContentRowsPercent = 15;
        break;
    }
    return params;
}

} // namespace SpreadJoin

#include "webtoon_detector.h"

#include <QHash>
#include <QRect>

#include <algorithm>
#include <cmath>

namespace Webtoon {
namespace {

// A page at least this tall for its width reads as a webtoon strip.
constexpr qreal kTallAspect = 2.2;
// A page at most this tall for its width reads as a page-manga page.
constexpr qreal kShortAspect = 1.7;
// A row flatter than this carries no drawing: two blank margins look
// "continuous" with anything. It is also how the seam finds the nearest content
// row on each side.
constexpr qreal kContentRowStdDev = 6.0;
// How many thumbnail rows are searched on each side of the seam for a drawing
// that reaches it. A thumbnail is about a tenth of the stored page, so eight
// rows is tens of stored pixels: enough for the padding of an export, not enough
// for a blank margin between two drawings.
constexpr int kSeamContentProbe = 8;
// Mean grey difference between the two bands that still counts as continuous.
constexpr qreal kSeamDifference = 30.0;
// A seam whose bands correlate like one drawing still joins above that: the two
// files may come from different exports, and a brightness shift is the export,
// not the drawing. The correlation is what keeps a coincidental match out, so
// the band is narrow (measured on the 1825-page book: 11 reader joins caught,
// one seam the reader left alone).
constexpr qreal kCorrelatedSeamDifference = 35.0;
constexpr qreal kCorrelatedSeamCorrelation = 0.5;
// Above `kSeamDifference` a seam still joins when the shapes crossing it line
// up: the two files may be a pixel or two off, or one of them rescaled.
constexpr qreal kLooseSeamDifference = 52.0;
constexpr qreal kLooseCorrelation = 0.35;
// How many rows of each side are compared, and how far the two bands may be off
// vertically. A thumbnail is about a tenth of the stored page, so two rows is
// tens of stored pixels: enough for an export that cut a few pixels apart.
constexpr int kSeamBandRows = 4;
constexpr int kMaxSeamOffset = 2;
// How many vertical slices of the page the two bands are compared in, and how
// much a slice may differ. Two soft pictures can average to almost the same grey
// while their composition is nothing alike; that is what made pages 7 and 8 of
// the han book join at 96 pixels wide. The column profile is the shape of the
// page, not its brightness.
constexpr int kSeamColumns = 16;
constexpr qreal kSeamColumnTolerance = 40;
constexpr qreal kSeamColumnMedian = 12;
// The correlated path also needs the two column profiles to point the same way:
// a correlation between a flat band and a textured one is decided by noise
// (the one seam the reader left alone that the path matched had one band at
// std 14 against 92, and a profile correlation of -0.16; every real join is
// above 0.3).
constexpr qreal kSeamProfileCorrelation = 0.0;

// Rows of the bottom of `before` and the top of `after` that are compared, and
// the mean absolute difference of the best vertical alignment. Also reports how
// flat each band is, which is what turns a seam into "blank paper".
struct SeamMeasurement {
    qreal difference = 255;
    qreal correlation = 0;
    qreal stdDevBefore = 0;
    qreal stdDevAfter = 0;
    // How far the page shape of the two bands is apart: the median difference of
    // the `kSeamColumns` slices, and how many slices agree.
    qreal columnMedian = 255;
    int columnMatches = 0;
    // The Pearson correlation of the two 16-slice profiles: 1 when the shapes
    // point the same way, negative when one is the inverse of the other. Used
    // only by the correlated path, which needs two shapes to compare.
    qreal profileCorrelation = 0;
};

qreal meanOf(const QImage &image, int top, int bottom)
{
    qreal sum = 0;
    int count = 0;
    for (int row = top; row < bottom; ++row) {
        const uchar *line = image.constScanLine(row);
        for (int column = 0; column < image.width(); ++column) {
            sum += line[column];
            ++count;
        }
    }
    return count > 0 ? sum / count : 0;
}

qreal stdDevOf(const QImage &image, int top, int bottom)
{
    if (bottom <= top) {
        return 0;
    }
    const qreal mean = meanOf(image, top, bottom);
    qreal sumSquares = 0;
    int count = 0;
    for (int row = top; row < bottom; ++row) {
        const uchar *line = image.constScanLine(row);
        for (int column = 0; column < image.width(); ++column) {
            const qreal value = line[column] - mean;
            sumSquares += value * value;
            ++count;
        }
    }
    return count > 0 ? std::sqrt(sumSquares / count) : 0;
}

// Pearson correlation of the horizontal gradients of two rows: the last content
// row of the first page and the first content row of the next one. Two halves of
// one picture carry the same shapes across the seam, so their gradients line up
// even when their brightness does not.
qreal gradientCorrelation(const QImage &before, int beforeRow, const QImage &after, int afterRow)
{
    const int width = before.width();
    if (width < 3) {
        return 0;
    }
    const uchar *lineBefore = before.constScanLine(beforeRow);
    const uchar *lineAfter = after.constScanLine(afterRow);

    qreal sumA = 0;
    qreal sumB = 0;
    qreal sumAA = 0;
    qreal sumBB = 0;
    qreal sumAB = 0;
    const int count = width - 1;
    for (int column = 0; column < count; ++column) {
        const qreal a = qreal(lineBefore[column + 1]) - lineBefore[column];
        const qreal b = qreal(lineAfter[column + 1]) - lineAfter[column];
        sumA += a;
        sumB += b;
        sumAA += a * a;
        sumBB += b * b;
        sumAB += a * b;
    }
    const qreal meanA = sumA / count;
    const qreal meanB = sumB / count;
    const qreal varianceA = qMax<qreal>(0, sumAA / count - meanA * meanA);
    const qreal varianceB = qMax<qreal>(0, sumBB / count - meanB * meanB);
    if (varianceA <= 0.5 || varianceB <= 0.5) {
        return 0;
    }
    return (sumAB / count - meanA * meanB) / std::sqrt(varianceA * varianceB);
}

// How many rows from the seam the nearest drawing is: 0 when the artwork reaches
// the seam, -1 when the probe found nothing but blank rows. `fromBottom` walks up
// from the last row of the first page, otherwise down from the first row of the
// next one.
int contentDistance(const QImage &image, bool fromBottom, int maxRows)
{
    if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
        return -1;
    }
    const int probe = qMin(maxRows, image.height());
    for (int step = 0; step < probe; ++step) {
        const int row = fromBottom ? image.height() - 1 - step : step;
        if (stdDevOf(image, row, row + 1) > kContentRowStdDev) {
            return step;
        }
    }
    return -1;
}

SeamMeasurement measureSeam(const QImage &before, int beforeRow, const QImage &after, int afterRow)
{
    SeamMeasurement measurement;
    const int band = qMin(kSeamBandRows, qMin(beforeRow + 1, after.height() - afterRow));
    if (band <= 0) {
        return measurement;
    }

    for (int offset = -kMaxSeamOffset; offset <= kMaxSeamOffset; ++offset) {
        // The two content rows are compared in order: the last drawing row of
        // the first page with the first drawing row of the next one, then one
        // row further away on both sides. A uniform shift is tolerated, not a
        // mirrored one.
        qreal difference = 0;
        int count = 0;
        for (int row = 0; row < band; ++row) {
            const int rowBefore = beforeRow - row;
            const int rowAfter = afterRow + offset + row;
            if (rowBefore < 0 || rowAfter < 0 || rowAfter >= after.height()) {
                continue;
            }
            const uchar *lineBefore = before.constScanLine(rowBefore);
            const uchar *lineAfter = after.constScanLine(rowAfter);
            for (int column = 0; column < before.width(); ++column) {
                difference += qAbs(int(lineBefore[column]) - int(lineAfter[column]));
                ++count;
            }
        }
        const qreal value = count > 0 ? difference / count : 255;
        if (value < measurement.difference) {
            measurement.difference = value;
        }
    }

    measurement.stdDevBefore = stdDevOf(before, qMax(0, beforeRow + 1 - band), beforeRow + 1);
    measurement.stdDevAfter = stdDevOf(after, afterRow, qMin(after.height(), afterRow + band));
    if (beforeRow + 1 - band >= 0 && afterRow + band < after.height()) {
        measurement.correlation = gradientCorrelation(before, beforeRow, after, afterRow);
    }

    // The shape of the page on each side of the seam: sixteen slices of the two
    // bands, compared one by one. A drawing that continues has the same
    // left-to-right profile on both sides even when the export changed its
    // brightness; two unrelated pictures do not line up however soft they are.
    QVector<qreal> profileBefore(kSeamColumns, 0);
    QVector<qreal> profileAfter(kSeamColumns, 0);
    const int profileTop = beforeRow + 1 - band;
    const int profileRows = qMax(1, band);
    for (int row = 0; row < profileRows; ++row) {
        const uchar *above = before.constScanLine(profileTop + row);
        const uchar *below = after.constScanLine(afterRow + row);
        for (int column = 0; column < before.width(); ++column) {
            const int slice = qMin(kSeamColumns - 1, column * kSeamColumns / before.width());
            profileBefore[slice] += above[column];
            profileAfter[slice] += below[column];
        }
    }
    QVector<qreal> differences;
    differences.reserve(kSeamColumns);
    int matches = 0;
    for (int slice = 0; slice < kSeamColumns; ++slice) {
        const qreal difference = qAbs(profileBefore.at(slice) - profileAfter.at(slice)) / profileRows;
        differences.append(difference);
        if (difference <= kSeamColumnTolerance) {
            ++matches;
        }
    }
    std::sort(differences.begin(), differences.end());
    measurement.columnMedian = differences.at(kSeamColumns / 2);
    measurement.columnMatches = matches;

    // The same two profiles as a correlation: the guard of the correlated path.
    qreal meanBefore = 0;
    qreal meanAfter = 0;
    for (int slice = 0; slice < kSeamColumns; ++slice) {
        meanBefore += profileBefore.at(slice);
        meanAfter += profileAfter.at(slice);
    }
    meanBefore /= kSeamColumns;
    meanAfter /= kSeamColumns;
    qreal varianceBefore = 0;
    qreal varianceAfter = 0;
    qreal covariance = 0;
    for (int slice = 0; slice < kSeamColumns; ++slice) {
        const qreal a = profileBefore.at(slice) - meanBefore;
        const qreal b = profileAfter.at(slice) - meanAfter;
        varianceBefore += a * a;
        varianceAfter += b * b;
        covariance += a * b;
    }
    if (varianceBefore > 0 && varianceAfter > 0) {
        measurement.profileCorrelation = covariance / std::sqrt(varianceBefore * varianceAfter);
    }
    return measurement;
}

} // namespace

Seam seamState(const QImage &previous, const QImage &next, qreal *difference)
{
    if (previous.isNull() || next.isNull()) {
        return Seam::Unknown;
    }

    // Grayscale is all the seam needs, and it makes the comparison independent of
    // the colour layout of the two files.
    QImage before = previous.convertToFormat(QImage::Format_Grayscale8);
    QImage after = next.convertToFormat(QImage::Format_Grayscale8);
    if (before.width() != after.width()) {
        after = after.scaledToWidth(before.width(), Qt::SmoothTransformation);
    }
    if (before.width() <= 0 || before.height() <= 0 || after.height() <= 0) {
        return Seam::Unknown;
    }

    // A seam joins only when a drawing reaches it from both sides. If either
    // side has a blank margin first, the drawing above the seam is finished and
    // the next file starts a new one: nothing may be stitched across the blank.
    const int beforeDistance = contentDistance(before, true, kSeamContentProbe);
    const int afterDistance = contentDistance(after, false, kSeamContentProbe);
    if (beforeDistance < 0 || afterDistance < 0) {
        if (difference != nullptr) {
            *difference = 255;
        }
        return Seam::Blank;
    }

    const int beforeRow = before.height() - 1 - beforeDistance;
    const int afterRow = afterDistance;
    const SeamMeasurement measurement = measureSeam(before, beforeRow, after, afterRow);
    if (difference != nullptr) {
        *difference = measurement.difference;
    }

    if (measurement.difference <= kSeamDifference) {
        return Seam::Continue;
    }
    // The brightness may be off by the export: the shapes still line up. Both
    // shapes have to exist: a correlation with a flat side is noise.
    if (measurement.difference <= kCorrelatedSeamDifference &&
        measurement.correlation >= kCorrelatedSeamCorrelation &&
        measurement.profileCorrelation >= kSeamProfileCorrelation) {
        return Seam::Continue;
    }
    // The artwork may be a pixel or two off, or one of the two files rescaled:
    // when the shapes crossing the seam line up, the brightness difference is
    // the export, not the drawing. The column profile has to agree as well: a
    // soft picture on each side can correlate a little by accident.
    if (measurement.difference <= kLooseSeamDifference && measurement.correlation >= kLooseCorrelation &&
        measurement.columnMedian <= kSeamColumnMedian && measurement.columnMatches >= kSeamColumns - 2) {
        return Seam::Continue;
    }
    return Seam::Break;
}

bool seamContinues(const QImage &previous, const QImage &next, qreal *difference)
{
    return seamState(previous, next, difference) == Seam::Continue;
}

Detection detect(const QVector<PageShape> &pages, const QVector<int> &pairsKnown, int pairsAsked)
{
    Detection detection;
    detection.pairsAsked = pairsAsked;
    int validPages = 0;
    int tallPages = 0;
    int shortPages = 0;
    QHash<int, int> widthCounts;
    int mostCommonWidth = 0;
    for (const PageShape &page : pages) {
        if (!page.isValid()) {
            continue;
        }
        ++validPages;
        if (page.aspect() >= kTallAspect) {
            ++tallPages;
        }
        if (page.aspect() <= kShortAspect) {
            ++shortPages;
        }
        mostCommonWidth = qMax(mostCommonWidth, ++widthCounts[page.width]);
    }

    if (validPages == 0) {
        return detection;
    }

    detection.tallFraction = qreal(tallPages) / validPages;
    detection.shortFraction = qreal(shortPages) / validPages;
    detection.sameWidthFraction = qreal(mostCommonWidth) / validPages;

    int knownPairs = 0;
    int continuousPairs = 0;
    for (int state : pairsKnown) {
        if (state < 0) {
            continue;
        }
        ++knownPairs;
        // A blank side is a measurement, but it is not evidence of one picture
        // split in two: a page manga has blank margins on every page.
        if (state == int(Seam::Continue)) {
            ++continuousPairs;
        }
    }
    detection.measuredPairs = knownPairs;
    if (knownPairs > 0) {
        detection.seamContinuity = qreal(continuousPairs) / knownPairs;
    }

    // The aspect ratio is the clear signal when it is clear. In the band between
    // the two thresholds the seam decides, and a page manga is the default.
    if (detection.shortFraction >= 0.6) {
        detection.webtoon = false;
    } else if (detection.tallFraction >= 0.6) {
        detection.webtoon = true;
    } else if (knownPairs >= 2 && detection.seamContinuity >= 0.6 &&
               (pairsAsked == 0 || detection.seamSampleConfirmed())) {
        detection.webtoon = true;
    } else {
        // Not sure: a page manga is the safe interpretation.
        detection.webtoon = false;
    }
    return detection;
}

} // namespace Webtoon

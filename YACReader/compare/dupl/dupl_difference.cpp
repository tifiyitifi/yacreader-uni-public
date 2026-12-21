#include "dupl_difference.h"

#include "dupl_settings.h"

#include <QPair>
#include <QPoint>

#include <algorithm>
#include <cmath>
#include <limits>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

// A pixel this far from the paper level is ink. The scans of the two editions are grey by
// different amounts, and the bar is only here to tell paper from artwork.
constexpr int kInkDelta = 24;
// Half a percent of the ink is trimmed from each side of the box. A speck of dust or a page
// number cannot move the crop, and with it the registration of the whole page.
constexpr int kInkTrimDivisor = 200;
// Less ink than this is a blank page, and a blank page has no artwork to crop to.
constexpr int kBlankInkDivisor = 1000;
// The search for the alignment: coarse on a small copy, then a refinement around it. The
// refinement runs at half the side and its result is doubled, which is a pixel of the square
// with a tenth of the work.
constexpr int kCoarseSide = 128;
constexpr int kCoarseRadius = 6;
constexpr int kFineSide = 256;
constexpr int kFineRadius = 2;
// A 2x2 average, RGB32 in and out. Halving first makes the smooth scale to the square cheap
// enough to run on every page turn: the scans are three times the side of the square, and a
// straight smooth scale of that many pixels is the most expensive part of the measurement.
QImage halfSize(const QImage &source)
{
    const QImage image = source.format() == QImage::Format_RGB32 ? source : source.convertToFormat(QImage::Format_RGB32);
    const int width = image.width() / 2;
    const int height = image.height() / 2;
    QImage half(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
        const QRgb *first = reinterpret_cast<const QRgb *>(image.constScanLine(2 * y));
        const QRgb *second = reinterpret_cast<const QRgb *>(image.constScanLine(2 * y + 1));
        QRgb *out = reinterpret_cast<QRgb *>(half.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const QRgb one = first[2 * x];
            const QRgb other = first[2 * x + 1];
            const QRgb third = second[2 * x];
            const QRgb fourth = second[2 * x + 1];
            out[x] = qRgb((qRed(one) + qRed(other) + qRed(third) + qRed(fourth) + 2) / 4,
                          (qGreen(one) + qGreen(other) + qGreen(third) + qGreen(fourth) + 2) / 4,
                          (qBlue(one) + qBlue(other) + qBlue(third) + qBlue(fourth) + 2) / 4);
        }
    }
    return half;
}

// The local grey mean and the local contrast, from two integral images over a window. A window
// smooths the pixel noise of a scan and is barely moved by the pixel or two the two scans are
// apart, which a per-pixel difference is not: without it every stroke of the page is a
// difference. The contrast is what tells a redrawn or retouched area from the same strokes
// printed lighter, and it is cheap enough to run on every page turn.
constexpr int kStatsRadius = 4;

void localStatistics(const QImage &gray, QVector<quint8> &means, QVector<quint8> &deviations)
{
    const int side = gray.width();
    const int stride = side + 1;
    QVector<qint64> sums(stride * stride, 0);
    QVector<qint64> squares(stride * stride, 0);
    for (int y = 0; y < side; ++y) {
        const uchar *line = gray.constScanLine(y);
        qint64 rowSum = 0;
        qint64 rowSquares = 0;
        for (int x = 0; x < side; ++x) {
            const qint64 value = line[x];
            rowSum += value;
            rowSquares += value * value;
            sums[(y + 1) * stride + x + 1] = sums[y * stride + x + 1] + rowSum;
            squares[(y + 1) * stride + x + 1] = squares[y * stride + x + 1] + rowSquares;
        }
    }

    means.resize(side * side);
    deviations.resize(side * side);
    const qint64 *sumData = sums.constData();
    const qint64 *squareData = squares.constData();
    for (int y = 0; y < side; ++y) {
        const int top = qMax(0, y - kStatsRadius);
        const int bottom = qMin(side, y + kStatsRadius + 1);
        for (int x = 0; x < side; ++x) {
            const int left = qMax(0, x - kStatsRadius);
            const int right = qMin(side, x + kStatsRadius + 1);
            const qint64 count = static_cast<qint64>(right - left) * (bottom - top);
            const qint64 total = sumData[bottom * stride + right] - sumData[top * stride + right] - sumData[bottom * stride + left] + sumData[top * stride + left];
            const qint64 square = squareData[bottom * stride + right] - squareData[top * stride + right] - squareData[bottom * stride + left] + squareData[top * stride + left];
            const double mean = static_cast<double>(total) / count;
            const double variance = static_cast<double>(square) / count - mean * mean;
            const int index = y * side + x;
            means[index] = static_cast<quint8>(qMin(255, qRound(mean)));
            deviations[index] = static_cast<quint8>(qMin(255, qRound(std::sqrt(qMax(0.0, variance)))));
        }
    }
}

// The mean grey difference of first(x, y) against second(x - dx, y - dy) over the part that
// both cover. The pages are the same square, so a shift of a few pixels always leaves most of
// them to compare.
double meanAbsDifference(const QImage &first, const QImage &second, int dx, int dy)
{
    const int width = first.width();
    const int height = first.height();
    const int left = qMax(0, dx);
    const int right = qMin(width, width + dx);
    const int top = qMax(0, dy);
    const int bottom = qMin(height, height + dy);
    if (left >= right || top >= bottom) {
        return 255.0;
    }

    qint64 sum = 0;
    for (int y = top; y < bottom; ++y) {
        const uchar *line = first.constScanLine(y);
        const uchar *other = second.constScanLine(y - dy);
        for (int x = left; x < right; ++x) {
            sum += qAbs(static_cast<int>(line[x]) - static_cast<int>(other[x - dx]));
        }
    }
    return static_cast<double>(sum) / (static_cast<double>(right - left) * (bottom - top));
}

// The shift that puts the right page on the left one. A coarse pass on a small copy finds the
// page that was cropped a little differently, a fine pass settles it to the pixel.
QPoint alignShift(const QImage &left, const QImage &right)
{
    const QImage coarseLeft = left.scaled(kCoarseSide, kCoarseSide, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage coarseRight = right.scaled(kCoarseSide, kCoarseSide, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const int coarseScale = kDifferenceSide / kCoarseSide;

    QPoint best(0, 0);
    double bestScore = std::numeric_limits<double>::max();
    for (int dy = -kCoarseRadius; dy <= kCoarseRadius; ++dy) {
        for (int dx = -kCoarseRadius; dx <= kCoarseRadius; ++dx) {
            // The tiny term on the shift itself keeps a tie at the unshifted page.
            const double score = meanAbsDifference(coarseLeft, coarseRight, dx, dy) + 0.001 * (qAbs(dx) + qAbs(dy));
            if (score < bestScore) {
                bestScore = score;
                best = QPoint(dx, dy);
            }
        }
    }

    const QPoint seed(best.x() * coarseScale, best.y() * coarseScale);
    const QImage fineLeft = left.scaled(kFineSide, kFineSide, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage fineRight = right.scaled(kFineSide, kFineSide, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    QPoint bestFine(0, 0);
    bestScore = std::numeric_limits<double>::max();
    for (int dy = -kFineRadius; dy <= kFineRadius; ++dy) {
        for (int dx = -kFineRadius; dx <= kFineRadius; ++dx) {
            const double score = meanAbsDifference(fineLeft, fineRight, dx, dy) + 0.001 * (qAbs(dx) + qAbs(dy));
            if (score < bestScore) {
                bestScore = score;
                bestFine = QPoint(dx, dy);
            }
        }
    }
    const int fineScale = kDifferenceSide / kFineSide;
    return QPoint(seed.x() + bestFine.x() * fineScale, seed.y() + bestFine.y() * fineScale);
}

struct Box {
    QRect rect;
    qint64 mass = 0;
};

// The boxes come from a grid of small cells, not from the connected shape of the mask: the
// frame of a page, its speech bubbles and its panel borders touch each other, so one changed
// line is enough to join the whole page into a single shape whose rectangle is the page.
constexpr int kCellSide = 16;

// A cell counts when at least this percent of its pixels are over the threshold. The average
// of the whole cell asks nearly all of it to change, so a strong difference that covers only
// part of the cell was averaged away; counting the strong pixels marks the place the
// difference is actually at.
constexpr int kStrongPercent = 8;

QVector<Box> findBoxes(const QVector<quint8> &score, int threshold, int maxBoxes)
{
    constexpr int cells = kDifferenceSide / kCellSide;
    QVector<qint64> masses(cells * cells, 0);
    for (int y = 0; y < kDifferenceSide; ++y) {
        const quint8 *line = score.constData() + y * kDifferenceSide;
        const int row = (y / kCellSide) * cells;
        for (int x = 0; x < kDifferenceSide; ++x) {
            masses[row + x / kCellSide] += line[x];
        }
    }

    const QVector<quint8> selected = selectedCells(score, threshold);

    QVector<int> labels(cells * cells, 0);
    QVector<Box> boxes;
    QVector<int> stack;
    for (int start = 0; start < selected.size(); ++start) {
        if (selected[start] == 0 || labels[start] != 0) {
            continue;
        }

        Box box;
        const int label = boxes.size() + 1;
        labels[start] = label;
        stack.append(start);
        while (!stack.isEmpty()) {
            const int cell = stack.takeLast();
            const int x = cell % cells;
            const int y = cell / cells;
            const QRect square(x * kCellSide, y * kCellSide, kCellSide, kCellSide);
            box.rect = box.rect.isNull() ? square : box.rect.united(square);
            box.mass += masses[cell];
            for (int dy = -1; dy <= 1; ++dy) {
                const int otherY = y + dy;
                if (otherY < 0 || otherY >= cells) {
                    continue;
                }
                for (int dx = -1; dx <= 1; ++dx) {
                    const int otherX = x + dx;
                    if ((dx == 0 && dy == 0) || otherX < 0 || otherX >= cells) {
                        continue;
                    }
                    const int other = otherY * cells + otherX;
                    if (selected[other] != 0 && labels[other] == 0) {
                        labels[other] = label;
                        stack.append(other);
                    }
                }
            }
        }
        boxes.append(box);
    }

    // The loudest areas first, and the rest when the limit is reached: giving up on the whole
    // page because one panel was redrawn hides the changes the user is looking for.
    std::sort(boxes.begin(), boxes.end(), [](const Box &first, const Box &second) {
        return first.mass > second.mass;
    });
    if (maxBoxes > 0 && boxes.size() > maxBoxes) {
        boxes.resize(maxBoxes);
    }
    std::sort(boxes.begin(), boxes.end(), [](const Box &first, const Box &second) {
        if (first.rect.top() != second.rect.top()) {
            return first.rect.top() < second.rect.top();
        }
        return first.rect.left() < second.rect.left();
    });
    return boxes;
}
QRect toPage(const QRect &rect, const QRect &content, const QPoint &offset)
{
    const double scaleX = static_cast<double>(content.width()) / kDifferenceSide;
    const double scaleY = static_cast<double>(content.height()) / kDifferenceSide;
    return QRect(content.left() + qRound((rect.left() - offset.x()) * scaleX),
                 content.top() + qRound((rect.top() - offset.y()) * scaleY),
                 qMax(1, qRound(rect.width() * scaleX)),
                 qMax(1, qRound(rect.height() * scaleY)));
}

}

QVector<quint8> selectedCells(const QVector<quint8> &score, int threshold)
{
    constexpr int cells = kDifferenceSide / kCellSide;
    constexpr int cellPixels = kCellSide * kCellSide;
    QVector<quint8> selected(cells * cells, 0);
    if (score.size() != kDifferenceSide * kDifferenceSide) {
        return selected;
    }

    QVector<int> strong(cells * cells, 0);
    for (int y = 0; y < kDifferenceSide; ++y) {
        const quint8 *line = score.constData() + y * kDifferenceSide;
        const int row = (y / kCellSide) * cells;
        for (int x = 0; x < kDifferenceSide; ++x) {
            if (line[x] > threshold) {
                ++strong[row + x / kCellSide];
            }
        }
    }

    for (int i = 0; i < selected.size(); ++i) {
        if (strong.at(i) * 100 >= cellPixels * kStrongPercent) {
            selected[i] = 1;
        }
    }
    return selected;
}

ContentBox pageContentBox(const QImage &page)
{
    ContentBox box;
    if (page.isNull()) {
        return box;
    }

    box.rect = page.rect();
    const int width = page.width();
    const int height = page.height();
    if (width < 8 || height < 8) {
        return box;
    }

    // Every second row and column: a quarter of the pixels, and the ink edges of two scans of
    // the same artwork are still exact to a pixel. A resampled small copy is not: each page is
    // scaled by its own factor, the paper edge bleeds into the ink differently, and the two
    // crops end up a few pixels apart, which is enough to light up every stroke of the page.
    constexpr int kStride = 2;
    const QImage rgb = page.format() == QImage::Format_RGB32 ? page : page.convertToFormat(QImage::Format_RGB32);
    const auto luminance = [](QRgb pixel) {
        return (qRed(pixel) * 299 + qGreen(pixel) * 587 + qBlue(pixel) * 114) / 1000;
    };

    // The paper is the median of the border, which a few pixels of artwork cannot move.
    int histogram[256] = { };
    int border = 0;
    const QRgb *top = reinterpret_cast<const QRgb *>(rgb.constScanLine(0));
    const QRgb *bottom = reinterpret_cast<const QRgb *>(rgb.constScanLine(height - 1));
    for (int x = 0; x < width; x += kStride) {
        ++histogram[luminance(top[x])];
        ++histogram[luminance(bottom[x])];
        border += 2;
    }
    for (int y = kStride; y < height - 1; y += kStride) {
        const QRgb *line = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
        ++histogram[luminance(line[0])];
        ++histogram[luminance(line[width - 1])];
        border += 2;
    }
    int paper = 255;
    int seen = 0;
    for (int value = 0; value < 256; ++value) {
        seen += histogram[value];
        if (seen * 2 >= border) {
            paper = value;
            break;
        }
    }

    QVector<int> columns(width, 0);
    QVector<int> rows(height, 0);
    qint64 ink = 0;
    qint64 sampled = 0;
    for (int y = 0; y < height; y += kStride) {
        const QRgb *line = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
        int inRow = 0;
        for (int x = 0; x < width; x += kStride) {
            if (qAbs(luminance(line[x]) - paper) > kInkDelta) {
                ++columns[x];
                ++inRow;
            }
        }
        rows[y] = inRow;
        ink += inRow;
        sampled += (width + kStride - 1) / kStride;
    }

    if (ink * kBlankInkDivisor < sampled) {
        return box;
    }

    const int trim = qMax(1, static_cast<int>(ink / kInkTrimDivisor));
    const auto bounds = [trim](const QVector<int> &counts) {
        const int size = counts.size();
        int low = 0;
        int seen = 0;
        while (low + 1 < size && seen + counts[low] < trim) {
            seen += counts[low];
            ++low;
        }
        int high = size - 1;
        seen = 0;
        while (high - 1 > low && seen + counts[high] < trim) {
            seen += counts[high];
            --high;
        }
        return QPair<int, int>(low, high);
    };

    const QPair<int, int> horizontal = bounds(columns);
    const QPair<int, int> vertical = bounds(rows);
    // The margin is a percent of the artwork, not of the page: two scans of the same page on
    // paper of different sizes then give the same crop, which is what the alignment needs.
    const int artWidth = horizontal.second - horizontal.first + 1;
    const int artHeight = vertical.second - vertical.first + 1;
    const int marginX = qMax(1, artWidth / 100);
    const int marginY = qMax(1, artHeight / 100);

    // A box of a tenth of the page is not artwork: it is a stamp, a logo, or the paper level
    // was wrong. Cropping to it would compare two unrelated corners, so the whole page is the
    // safe frame.
    if (artWidth * 10 < width || artHeight * 10 < height) {
        return box;
    }

    const QRect content(horizontal.first - marginX, vertical.first - marginY,
                        artWidth + 2 * marginX, artHeight + 2 * marginY);
    box.rect = content.intersected(page.rect());
    box.found = true;
    return box;
}

NormalizedPage normalizePage(const QImage &page)
{
    NormalizedPage normalized;
    normalized.content = pageContentBox(page);
    if (page.isNull()) {
        return normalized;
    }

    // The scans are about three times the side of the square. Halving first is what keeps a
    // page turn cheap: the smooth scale of the whole page was the slowest step by far.
    const QImage art = page.copy(normalized.content.rect).convertToFormat(QImage::Format_RGB32);
    QImage reduced = art.width() > 2 * kDifferenceSide ? halfSize(art) : art;
    while (reduced.width() > 4 * kDifferenceSide) {
        reduced = halfSize(reduced);
    }
    const QImage square = reduced.scaled(kDifferenceSide, kDifferenceSide, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // Scaling 8 bit grey leaves the last column unset on some Qt versions: the square is
    // scaled in colour and turned into grey afterwards.
    normalized.gray = square.convertToFormat(QImage::Format_Grayscale8);
    return normalized;
}

int differenceThresholdFor(int sensitivity)
{
    const int value = std::clamp(sensitivity, 0, 100);
    return std::clamp(160 - value * 7 / 5, 16, 160);
}

Difference measureDifference(const QImage &left, const QImage &right, const Settings &settings)
{
    Difference difference;
    if (left.isNull() || right.isNull()) {
        return difference;
    }

    const NormalizedPage normalizedLeft = normalizePage(left);
    const NormalizedPage normalizedRight = normalizePage(right);
    if (normalizedLeft.gray.isNull() || normalizedRight.gray.isNull()) {
        return difference;
    }

    const QPoint shift = alignShift(normalizedLeft.gray, normalizedRight.gray);

    QVector<quint8> leftMean;
    QVector<quint8> leftContrast;
    QVector<quint8> rightMean;
    QVector<quint8> rightContrast;
    localStatistics(normalizedLeft.gray, leftMean, leftContrast);
    localStatistics(normalizedRight.gray, rightMean, rightContrast);

    const int side = kDifferenceSide;
    const int threshold = differenceThresholdFor(settings.highlightSensitivity);
    QVector<quint8> score(side * side, 0);
    for (int y = 0; y < side; ++y) {
        const int sourceY = y - shift.y();
        if (sourceY < 0 || sourceY >= side) {
            continue;
        }
        for (int x = 0; x < side; ++x) {
            const int sourceX = x - shift.x();
            if (sourceX < 0 || sourceX >= side) {
                continue;
            }
            const int index = y * side + x;
            const int other = sourceY * side + sourceX;
            const int tone = qAbs(static_cast<int>(leftMean[index]) - static_cast<int>(rightMean[other]));
            // The contrast counts double: a flat fill where a screentone was, or a screentone
            // where a line drawing was, is a difference of texture even when the grey stays.
            const int texture = qAbs(static_cast<int>(leftContrast[index]) - static_cast<int>(rightContrast[other])) * 2;
            score[index] = static_cast<quint8>(qMin(255, qMax(tone, texture)));
        }
    }

    const QVector<Box> boxes = findBoxes(score, threshold, settings.maxBoxes);

    const QRect leftContent = normalizedLeft.content.rect;
    const QRect rightContent = normalizedRight.content.rect;
    for (const Box &box : boxes) {
        difference.leftBoxes.append(toPage(box.rect, leftContent, QPoint(0, 0)));
        difference.rightBoxes.append(toPage(box.rect, rightContent, shift));
    }

    const double leftAspect = static_cast<double>(leftContent.width()) / leftContent.height();
    const double rightAspect = static_cast<double>(rightContent.width()) / rightContent.height();
    if (rightAspect > 0.0) {
        difference.aspectDriftPercent = static_cast<int>(std::lround(std::abs(leftAspect / rightAspect - 1.0) * 100.0));
    }
    difference.measured = true;
    return difference;
}

}
}
}

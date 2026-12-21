#include "ocr_tiling.h"

#include <QtGlobal>

#include <cmath>

namespace Ocr {
namespace {

struct Interval {
    int start = 0;
    int length = 0;
};

QVector<Interval> axisIntervals(int length, int maxSide, int overlap)
{
    QVector<Interval> intervals;
    if (length <= 0) {
        return intervals;
    }

    const int side = qMax(1, maxSide);
    if (length <= side) {
        intervals.append({ 0, length });
        return intervals;
    }

    const int shared = qBound(0, overlap, side - 1);
    const int step = side - shared;
    int count = (length - shared + step - 1) / step;
    count = qMax(2, count);

    for (int index = 0; index < count; ++index) {
        int start = qRound(static_cast<double>(index) * (length - side) / (count - 1));
        start = qBound(0, start, length - side);
        intervals.append({ start, side });
    }
    return intervals;
}

} // namespace

QVector<QRect> tileRects(const QSize &size, int maxSide, int overlap)
{
    QVector<QRect> tiles;
    if (size.width() <= 0 || size.height() <= 0) {
        return tiles;
    }
    if (maxSide <= 0) {
        tiles.append(QRect(QPoint(0, 0), size));
        return tiles;
    }

    const QVector<Interval> columns = axisIntervals(size.width(), maxSide, overlap);
    const QVector<Interval> rows = axisIntervals(size.height(), maxSide, overlap);
    tiles.reserve(columns.size() * rows.size());
    for (const Interval &row : rows) {
        for (const Interval &column : columns) {
            tiles.append(QRect(column.start, row.start, column.length, row.length));
        }
    }
    return tiles;
}

} // namespace Ocr

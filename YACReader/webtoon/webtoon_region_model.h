#ifndef WEBTOON_REGION_MODEL_H
#define WEBTOON_REGION_MODEL_H

#include "webtoon_user_layer.h"

#include <QVector>

namespace Webtoon {

// One band of one file page between two boundaries, as the line editor sees
// it: the rows the reader can keep or drop as a whole. `bottom` is exclusive,
// like the `Slice` it comes from.
struct CutRegion {
    qint32 page = 0;
    qint32 top = 0;
    qint32 bottom = 0;
    // The line at `top` is one the reader drew, so clicking it removes the line
    // instead of choosing the region.
    bool topIsUserLine = false;
    // Every row of the region is inside a dropped range: the editor dims it and
    // puts a minus badge in the middle.
    bool discarded = false;

    bool isEmpty() const { return bottom <= top; }
};

inline bool operator==(const CutRegion &left, const CutRegion &right)
{
    return left.page == right.page && left.top == right.top && left.bottom == right.bottom &&
            left.topIsUserLine == right.topIsUserLine && left.discarded == right.discarded;
}

inline bool operator!=(const CutRegion &left, const CutRegion &right)
{
    return !(left == right);
}

// The regions of one page, in reading order. They tile the page: the first
// starts at row 0, each one starts where the one above ended, and the last ends
// at `height`.
struct PageRegions {
    qint32 page = 0;
    qint32 height = 0;
    QVector<CutRegion> regions;

    bool isEmpty() const { return regions.isEmpty(); }
};

// The regions of one file page.
//
// `boundaries` are the cut rows the page already has, in any order, with or
// without the page edges. The reader's lines and the edges of every dropped
// range are added again, so the answer does not depend on the caller having
// passed them: every interval between two rows is a region, and a range that
// drops only part of a region cannot exist, because its own edges split it.
//
// Rows outside `0..pageHeight` are clamped, duplicates collapse, and an empty
// interval is not a region. A page with no height has no regions at all.
PageRegions buildPageRegions(qint32 page, qint32 pageHeight, const QVector<int> &boundaries,
                             const UserMarks &marks);

// The index of the region whose rows contain `row`, or -1. A row on a boundary
// belongs to the region below it; the bottom edge of the page has no region.
int regionAtRow(const PageRegions &page, int row);

// The index in `marks.cuts` of the reader's line on `page` within `tolerance`
// rows of `row`, or -1. A line is also a boundary, so the editor looks for one
// before it picks the region under the pointer.
int userLineNear(const UserMarks &marks, qint32 page, int row, int tolerance);

// The layer with one region switched.
//
// A kept region becomes a dropped range. A dropped one is cut out of the
// ranges that cover it: the rows the reader dropped earlier, above and below
// the region, stay dropped. The decision is taken from `marks`, not from
// `region.discarded`, so a stale region cannot invert the answer.
UserMarks toggleRegionDiscard(const UserMarks &marks, const CutRegion &region);

} // namespace Webtoon

#endif // WEBTOON_REGION_MODEL_H

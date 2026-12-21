#include "webtoon_region_model.h"

#include <algorithm>
#include <utility>

namespace Webtoon {
namespace {

// Every row the page is cut at, plus the page edges: the reader's lines and the
// edges of the dropped ranges are always part of it, whatever the caller passed
// in `boundaries`.
QVector<int> edgesOf(qint32 page, qint32 height, const QVector<int> &boundaries, const UserMarks &marks)
{
    QVector<int> edges;
    edges.reserve(boundaries.size() + marks.cuts.size() + marks.discards.size() + 2);
    edges.append(0);
    edges.append(height);

    const auto add = [height, &edges](int row) {
        if (row > 0 && row < height) {
            edges.append(row);
        }
    };
    for (const int row : boundaries) {
        add(row);
    }
    for (const UserCut &cut : marks.cuts) {
        if (cut.page == page) {
            add(cut.row);
        }
    }
    for (const UserDiscard &discard : marks.discards) {
        if (discard.page == page) {
            add(discard.top);
            add(discard.bottom);
        }
    }

    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    return edges;
}

bool coveredByADiscard(const UserMarks &marks, qint32 page, int top, int bottom)
{
    for (const UserDiscard &discard : marks.discards) {
        if (discard.page == page && discard.top <= top && discard.bottom >= bottom) {
            return true;
        }
    }
    return false;
}

} // namespace

PageRegions buildPageRegions(qint32 page, qint32 pageHeight, const QVector<int> &boundaries,
                             const UserMarks &marks)
{
    PageRegions result;
    result.page = page;
    result.height = qMax(0, pageHeight);
    if (result.height <= 0) {
        return result;
    }

    const UserMarks layer = normalizeUserMarks(marks);
    const QVector<int> edges = edgesOf(page, result.height, boundaries, layer);
    result.regions.reserve(edges.size());

    for (int index = 0; index + 1 < edges.size(); ++index) {
        CutRegion region;
        region.page = page;
        region.top = edges.at(index);
        region.bottom = edges.at(index + 1);
        if (region.isEmpty()) {
            continue;
        }
        region.topIsUserLine = userLineNear(layer, page, region.top, 0) >= 0;
        region.discarded = coveredByADiscard(layer, page, region.top, region.bottom);
        result.regions.append(region);
    }

    return result;
}

int regionAtRow(const PageRegions &page, int row)
{
    for (int index = 0; index < page.regions.size(); ++index) {
        const CutRegion &region = page.regions.at(index);
        if (region.top <= row && row < region.bottom) {
            return index;
        }
    }
    return -1;
}

int userLineNear(const UserMarks &marks, qint32 page, int row, int tolerance)
{
    const int span = qMax(0, tolerance);
    int nearest = -1;
    int nearestDistance = span + 1;
    for (int index = 0; index < marks.cuts.size(); ++index) {
        const UserCut &cut = marks.cuts.at(index);
        if (cut.page != page) {
            continue;
        }
        const int distance = qAbs(int(cut.row) - row);
        if (distance <= span && distance < nearestDistance) {
            nearest = index;
            nearestDistance = distance;
        }
    }
    return nearest;
}

UserMarks toggleRegionDiscard(const UserMarks &marks, const CutRegion &region)
{
    UserMarks result = normalizeUserMarks(marks);
    if (region.isEmpty()) {
        return result;
    }

    if (!coveredByADiscard(result, region.page, region.top, region.bottom)) {
        UserDiscard discard;
        discard.page = region.page;
        discard.top = region.top;
        discard.bottom = region.bottom;
        result.discards.append(discard);
        return normalizeUserMarks(result);
    }

    QVector<UserDiscard> kept;
    kept.reserve(result.discards.size() + 1);
    for (const UserDiscard &discard : std::as_const(result.discards)) {
        const bool touches = discard.page == region.page && discard.top < region.bottom &&
                discard.bottom > region.top;
        if (!touches) {
            kept.append(discard);
            continue;
        }
        // What the reader dropped above the region stays dropped...
        if (discard.top < region.top) {
            UserDiscard above = discard;
            above.bottom = region.top;
            kept.append(above);
        }
        // ...and so does what it dropped below it.
        if (discard.bottom > region.bottom) {
            UserDiscard below = discard;
            below.top = region.bottom;
            kept.append(below);
        }
    }
    result.discards = kept;
    return normalizeUserMarks(result);
}

} // namespace Webtoon

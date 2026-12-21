#include "continuous_view_model.h"

#include <QtMath>

#include <algorithm>
#include <limits>

ContinuousViewModel::ContinuousViewModel(int maximumLayoutHeight, QObject *parent)
    : QObject(parent),
      maximumLayoutHeightValue(std::max(1, maximumLayoutHeight))
{
}

void ContinuousViewModel::reset()
{
    numPagesValue = 0;
    pageSizes.clear();
    joinedStarts.clear();
    filteredOut.clear();
    defaultPageSize = QSize(800, 1200);
    scrollYValue = 0;
    anchorPage = -1;
    zoomFactorValue = 100;
    fitModeValue = FitMode::Width;
    fixedScaleValue = 0.0;
    layoutSnapshot = LayoutSnapshot();
    emit stateChanged();
}

void ContinuousViewModel::setNumPages(int count)
{
    numPagesValue = std::max(0, count);
    pageSizes.fill(QSize(0, 0), numPagesValue);
    joinedStarts.fill(false, numPagesValue);
    filteredOut.clear();
    defaultPageSize = QSize(800, 1200);
    recompute(RecomputePolicy::PreserveScrollClamped);
}

void ContinuousViewModel::setFitMode(FitMode mode)
{
    if (fitModeValue == mode) {
        return;
    }

    fitModeValue = mode;
    recompute(RecomputePolicy::PreserveViewportAnchor);
}

void ContinuousViewModel::setZoomFactor(int zoom)
{
    if (zoomFactorValue == zoom) {
        return;
    }

    zoomFactorValue = zoom;
    recompute(RecomputePolicy::PreserveViewportAnchor);
}

void ContinuousViewModel::setViewportSize(int width, int height)
{
    width = std::max(0, width);
    height = std::max(0, height);

    if (viewportWidth == width && viewportHeightValue == height) {
        return;
    }

    viewportWidth = width;
    viewportHeightValue = height;
    recompute(RecomputePolicy::PreserveViewportAnchor);
}

void ContinuousViewModel::setScrollYFromUser(int scrollY)
{
    scrollYValue = std::max(0, scrollY);
    recompute(RecomputePolicy::PreserveScrollClamped);
}

void ContinuousViewModel::setAnchorPage(int page)
{
    if (page < 0 || page >= numPagesValue) {
        return;
    }

    anchorPage = visiblePageFor(page);
}

void ContinuousViewModel::setCurrentPage(int page)
{
    if (page < 0 || page >= numPagesValue) {
        return;
    }

    anchorPage = visiblePageFor(page);
    recompute(RecomputePolicy::ScrollToPageTop, anchorPage);
}

void ContinuousViewModel::setPageNaturalSize(int pageIndex, const QSize &size)
{
    if (pageIndex < 0 || pageIndex >= numPagesValue || size.isEmpty()) {
        return;
    }

    // spread-join: the hidden half has no size of its own; the composed picture
    // sets the size of the slot.
    if (pageIsHidden(pageIndex)) {
        return;
    }

    if (defaultPageSize == QSize(800, 1200)) {
        defaultPageSize = size;
    }

    if (pageSizes[pageIndex] == size) {
        return;
    }

    pageSizes[pageIndex] = size;
    recompute(RecomputePolicy::PreserveViewportAnchor);
}

void ContinuousViewModel::setPageNaturalSizes(const QVector<QSize> &sizes)
{
    const int count = std::min(numPagesValue, static_cast<int>(sizes.size()));
    bool changed = false;
    for (int page = 0; page < count; ++page) {
        const QSize size = sizes.at(page);
        if (!size.isValid() || pageIsHidden(page) || pageSizes.at(page) == size) {
            continue;
        }
        if (defaultPageSize == QSize(800, 1200)) {
            defaultPageSize = size;
        }
        pageSizes[page] = size;
        changed = true;
    }
    if (changed) {
        recompute(RecomputePolicy::PreserveViewportAnchor);
    }
}

void ContinuousViewModel::setFixedScale(qreal scale)
{
    const qreal wanted = scale > 0.0 ? scale : 0.0;
    if (qFuzzyCompare(fixedScaleValue + 1.0, wanted + 1.0)) {
        return;
    }
    fixedScaleValue = wanted;
    recompute(RecomputePolicy::PreserveViewportAnchor);
}

bool ContinuousViewModel::setJoinedPairs(const QVector<bool> &starts)
{
    if (joinedStarts == starts) {
        return false;
    }
    joinedStarts = starts;
    recompute(RecomputePolicy::PreserveViewportAnchor);
    return true;
}

bool ContinuousViewModel::pageIsHidden(int page) const
{
    if (page >= 0 && page < filteredOut.size() && filteredOut.at(page)) {
        return true;
    }
    return page > 0 && page - 1 < joinedStarts.size() && joinedStarts.at(page - 1);
}

void ContinuousViewModel::setFilteredPages(const QVector<bool> &visible)
{
    QVector<bool> hidden;
    if (visible.size() == numPagesValue) {
        hidden.fill(false, visible.size());
        bool anyHidden = false;
        for (int page = 0; page < visible.size(); ++page) {
            hidden[page] = !visible.at(page);
            anyHidden = anyHidden || hidden.at(page);
        }
        if (!anyHidden) {
            hidden.clear();
        }
    }
    if (hidden == filteredOut) {
        return;
    }
    filteredOut = hidden;
    recompute(RecomputePolicy::PreserveViewportAnchor);
}

int ContinuousViewModel::slotStartFor(int page) const
{
    return pageIsHidden(page) ? page - 1 : page;
}

int ContinuousViewModel::visiblePageFor(int page) const
{
    if (page < 0 || page >= numPagesValue) {
        return page;
    }
    if (!pageIsHidden(page)) {
        return page;
    }
    for (int candidate = page - 1; candidate >= 0; --candidate) {
        if (!pageIsHidden(candidate)) {
            return candidate;
        }
    }
    for (int candidate = page + 1; candidate < numPagesValue; ++candidate) {
        if (!pageIsHidden(candidate)) {
            return candidate;
        }
    }
    return page;
}

int ContinuousViewModel::numPages() const
{
    return numPagesValue;
}

int ContinuousViewModel::totalHeight() const
{
    return layoutSnapshot.totalHeight;
}

int ContinuousViewModel::scrollY() const
{
    return scrollYValue;
}

int ContinuousViewModel::viewportHeight() const
{
    return viewportHeightValue;
}

int ContinuousViewModel::zoomFactor() const
{
    return zoomFactorValue;
}

int ContinuousViewModel::centerPage() const
{
    const int centerY = scrollYValue + std::max(0, viewportHeightValue / 2);
    return pageAtY(centerY);
}

int ContinuousViewModel::readingProgressPage() const
{
    if (numPagesValue <= 0) {
        return 0;
    }

    // The last page can be the hidden half of a pair; the progress belongs to
    // the first half then.
    const int lastPage = visiblePageFor(numPagesValue - 1);
    const int lastPageMidY = yPositionForPage(lastPage) + scaledPageSize(lastPage).height() / 2;
    const int viewportBottomY = scrollYValue + std::max(0, viewportHeightValue - 1);
    if (viewportBottomY >= lastPageMidY) {
        return lastPage;
    }

    return centerPage();
}

int ContinuousViewModel::yPositionForPage(int pageIndex) const
{
    if (pageIndex < 0 || pageIndex >= layoutSnapshot.yPositions.size()) {
        return 0;
    }

    return layoutSnapshot.yPositions[pageIndex];
}

int ContinuousViewModel::pageAtY(int y) const
{
    return visiblePageFor(pageAtY(layoutSnapshot, y));
}

QSize ContinuousViewModel::scaledPageSize(int pageIndex) const
{
    if (pageIndex < 0 || pageIndex >= layoutSnapshot.scaledSizes.size()) {
        return QSize();
    }

    return layoutSnapshot.scaledSizes[pageIndex];
}

void ContinuousViewModel::recompute(RecomputePolicy policy, int targetPage)
{
    const LayoutSnapshot oldSnapshot = layoutSnapshot;

    const int effectiveWidth = viewportWidth > 0 ? viewportWidth : defaultPageSize.width();

    ViewportAnchor anchor;
    if (policy == RecomputePolicy::PreserveViewportAnchor) {
        if (!oldSnapshot.yPositions.isEmpty() && viewportHeightValue > 0) {
            anchor = anchorFromViewport(oldSnapshot, scrollYValue, viewportHeightValue);
        } else if (anchorPage >= 0) {
            anchor.pageIndex = anchorPage;
            anchor.offsetRatio = 0.5f;
            anchor.valid = true;
        }
    }

    layoutSnapshot = buildLayoutSnapshot(effectiveWidth);

    if (policy == RecomputePolicy::ScrollToPageTop) {
        scrollYValue = yPositionForPage(targetPage);
    } else if (policy == RecomputePolicy::PreserveViewportAnchor && anchor.valid && viewportHeightValue > 0) {
        scrollYValue = resolveAnchorToScrollY(layoutSnapshot, anchor, viewportHeightValue);
    }

    scrollYValue = qBound(0, scrollYValue, maxScrollFor(layoutSnapshot));

    emit stateChanged();
}

ContinuousViewModel::LayoutSnapshot ContinuousViewModel::buildLayoutSnapshot(int width) const
{
    LayoutSnapshot snapshot;

    if (numPagesValue <= 0 || width <= 0) {
        return snapshot;
    }

    snapshot.yPositions.resize(numPagesValue);
    snapshot.scaledSizes.resize(numPagesValue);

    qint64 y = 0;
    for (int i = 0; i < numPagesValue; ++i) {
        snapshot.yPositions[i] = static_cast<int>(std::min<qint64>(y, std::numeric_limits<int>::max()));
        // spread-join: the hidden half of a pair takes no room; the slot belongs
        // to the composed picture of the first half.
        if (pageIsHidden(i)) {
            snapshot.scaledSizes[i] = QSize(0, 0);
            continue;
        }
        QSize scaled = scaledPageSizeForWidth(i, width);
        scaled.setWidth(std::max(1, scaled.width()));
        scaled.setHeight(std::max(1, scaled.height()));
        snapshot.scaledSizes[i] = scaled;
        y += scaled.height();
    }

    snapshot.totalHeight = static_cast<int>(std::min<qint64>(y, maximumLayoutHeightValue));
    return snapshot;
}

ContinuousViewModel::ViewportAnchor ContinuousViewModel::anchorFromViewport(const LayoutSnapshot &snapshot, int scrollY, int viewportHeight) const
{
    ViewportAnchor anchor;

    if (snapshot.yPositions.isEmpty() || viewportHeight <= 0) {
        return anchor;
    }

    const int maxScroll = std::max(0, snapshot.totalHeight - viewportHeight);
    const int clampedScroll = qBound(0, scrollY, maxScroll);
    const int anchorY = clampedScroll + viewportHeight / 2;
    const int page = visiblePageFor(pageAtY(snapshot, anchorY));

    if (page < 0 || page >= snapshot.scaledSizes.size()) {
        return anchor;
    }

    const int pageTop = snapshot.yPositions[page];
    const int pageHeight = std::max(1, snapshot.scaledSizes[page].height());
    const float ratio = static_cast<float>(anchorY - pageTop) / static_cast<float>(pageHeight);

    anchor.pageIndex = page;
    anchor.offsetRatio = qBound(0.0f, ratio, 1.0f);
    anchor.valid = true;
    return anchor;
}

int ContinuousViewModel::resolveAnchorToScrollY(const LayoutSnapshot &snapshot, const ViewportAnchor &anchor, int viewportHeight) const
{
    if (!anchor.valid || viewportHeight <= 0 || snapshot.yPositions.isEmpty()) {
        return 0;
    }

    if (anchor.pageIndex < 0 || anchor.pageIndex >= snapshot.yPositions.size() || anchor.pageIndex >= snapshot.scaledSizes.size()) {
        return 0;
    }

    const int pageTop = snapshot.yPositions[anchor.pageIndex];
    const int pageHeight = std::max(1, snapshot.scaledSizes[anchor.pageIndex].height());
    const int anchorY = pageTop + qRound(anchor.offsetRatio * pageHeight);
    const int maxScroll = std::max(0, snapshot.totalHeight - viewportHeight);
    const int target = anchorY - viewportHeight / 2;
    return qBound(0, target, maxScroll);
}

int ContinuousViewModel::pageAtY(const LayoutSnapshot &snapshot, int y) const
{
    if (snapshot.yPositions.isEmpty()) {
        return 0;
    }

    auto it = std::upper_bound(snapshot.yPositions.constBegin(), snapshot.yPositions.constEnd(), y);
    if (it == snapshot.yPositions.constBegin()) {
        return 0;
    }

    --it;
    return static_cast<int>(it - snapshot.yPositions.constBegin());
}

int ContinuousViewModel::maxScrollFor(const LayoutSnapshot &snapshot) const
{
    return std::max(0, snapshot.totalHeight - viewportHeightValue);
}

QSize ContinuousViewModel::scaledPageSizeForWidth(int pageIndex, int width) const
{
    QSize natural = (pageIndex < pageSizes.size() && pageSizes[pageIndex].width() > 0 && pageSizes[pageIndex].height() > 0)
            ? pageSizes[pageIndex]
            : defaultPageSize;

    const float scale = scaleForPage(pageIndex, width);
    const int scaledW = std::max(1, qRound(natural.width() * scale));
    const int scaledH = std::max(1, qRound(natural.height() * scale));
    return QSize(scaledW, scaledH);
}

float ContinuousViewModel::scaleForPage(int pageIndex, int width) const
{
    if (fixedScaleValue > 0.0) {
        return static_cast<float>(fixedScaleValue);
    }

    QSize natural = (pageIndex < pageSizes.size() && pageSizes[pageIndex].width() > 0 && pageSizes[pageIndex].height() > 0)
            ? pageSizes[pageIndex]
            : defaultPageSize;

    if (natural.width() <= 0 || natural.height() <= 0 || width <= 0) {
        return 1.0f;
    }

    const float widthScale = static_cast<float>(width) / natural.width();
    const float heightScale = viewportHeightValue > 0 ? static_cast<float>(viewportHeightValue) / natural.height()
                                                      : widthScale;
    float baseScale = widthScale;
    switch (fitModeValue) {
    case FitMode::Height:
        baseScale = heightScale;
        break;
    case FitMode::Page:
        baseScale = std::min(widthScale, heightScale);
        break;
    case FitMode::FullSize:
        baseScale = 1.0f;
        break;
    case FitMode::Width:
    default:
        break;
    }
    const float zoomMultiplier = zoomFactorValue / 100.0f;
    return baseScale * zoomMultiplier;
}

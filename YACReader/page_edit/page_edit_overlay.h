#ifndef YACREADER_PAGE_EDIT_OVERLAY_H
#define YACREADER_PAGE_EDIT_OVERLAY_H

#include <QColor>
#include <QPointF>
#include <QRectF>

class QPainter;

namespace YACReader {
namespace PageEdit {

// The badge that marks a page for removal, and the little handle that
// resizes it. The badge is a floating widget of the reader, so the geometry
// below works on any rectangle: the circle is centred where the reader put it
// and kept whole inside the rectangle it is allowed to use.
struct MarkBadge {
    QRectF circle;
    QRectF handle;
};

// The badge takes half of the page's shorter side unless the reader changed it.
constexpr qreal DefaultMarkScale = 0.5;
constexpr qreal MinMarkScale = 0.2;
constexpr qreal MaxMarkScale = 0.95;

// The circle of a badge that wants `diameter`, pulled inside `area` when the
// centre would push it out. The area is the reader's viewport, not the page: the
// badge may sit over the margin so it does not cover the drawing.
QRectF markBadgeCircleIn(const QRectF &area, const QPointF &center, qreal diameter);

// The centre that keeps the badge inside the area, which is what the drag stores.
QPointF markBadgeCenterFor(const QRectF &area, const QPointF &center, qreal diameter);

// The resize handle, on the lower-right edge of the disc at 45 degrees.
MarkBadge markBadgeForCircle(const QRectF &circle);

// The scale a pointer asks for when the handle is dragged: the distance from the
// centre gives the radius. Kept between MinMarkScale and MaxMarkScale.
qreal markBadgeScaleFor(qreal pageShortSide, const QPointF &center, const QPointF &pointer);

qreal clampMarkScale(qreal scale);

// The badge itself: the disc and the minus, in the removal colour of the cut
// mode settings. The page shade belongs to the caller, because the paged reader
// and the continuous strip paint it differently.
void drawMarkBadge(QPainter &painter, const QRectF &circle, const QColor &color);

// The grip that resizes the badge, at its lower-right edge.
void drawMarkBadgeHandle(QPainter &painter, const QRectF &circle);

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_OVERLAY_H

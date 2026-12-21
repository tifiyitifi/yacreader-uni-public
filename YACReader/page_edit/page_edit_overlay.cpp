#include "page_edit_overlay.h"

#include <QLineF>
#include <QPainter>
#include <QPen>

#include <cmath>

namespace YACReader {
namespace PageEdit {
namespace {

// The handle is a share of the badge, kept between a size a pointer can hit and
// a size that does not eat the page.
qreal handleSizeFor(qreal diameter)
{
    return qBound(9.0, diameter * 0.18, 20.0);
}

} // namespace

qreal clampMarkScale(qreal scale)
{
    if (!std::isfinite(scale)) {
        return DefaultMarkScale;
    }
    return qBound(MinMarkScale, scale, MaxMarkScale);
}

QPointF markBadgeCenterFor(const QRectF &area, const QPointF &center, qreal diameter)
{
    if (area.isEmpty() || diameter <= 0.0) {
        return area.center();
    }

    const qreal radius = diameter / 2.0;
    qreal x = center.x();
    qreal y = center.y();
    if (area.width() >= diameter) {
        x = qBound(area.left() + radius, x, area.right() - radius);
    } else {
        x = area.center().x();
    }
    if (area.height() >= diameter) {
        y = qBound(area.top() + radius, y, area.bottom() - radius);
    } else {
        y = area.center().y();
    }
    return QPointF(x, y);
}

QRectF markBadgeCircleIn(const QRectF &area, const QPointF &center, qreal diameter)
{
    if (area.isEmpty() || diameter <= 0.0) {
        return { };
    }

    const qreal radius = diameter / 2.0;
    const QPointF clamped = markBadgeCenterFor(area, center, diameter);
    return QRectF(clamped.x() - radius, clamped.y() - radius, diameter, diameter);
}

MarkBadge markBadgeForCircle(const QRectF &circle)
{
    MarkBadge badge;
    badge.circle = circle;
    if (circle.isEmpty()) {
        return badge;
    }

    // The handle sits on the lower-right edge of the disc, at 45 degrees, which
    // is where the corner of its bounding box would be.
    const qreal size = handleSizeFor(circle.width());
    const QPointF centre = circle.center();
    const qreal offset = circle.width() / 2.0 * 0.70710678;
    badge.handle = QRectF(centre.x() + offset - size / 2.0, centre.y() + offset - size / 2.0, size, size);
    return badge;
}

qreal markBadgeScaleFor(qreal pageShortSide, const QPointF &center, const QPointF &pointer)
{
    if (pageShortSide <= 0.0) {
        return DefaultMarkScale;
    }
    const qreal radius = QLineF(center, pointer).length();
    return clampMarkScale(2.0 * radius / pageShortSide);
}

void drawMarkBadge(QPainter &painter, const QRectF &circle, const QColor &color)
{
    if (circle.width() < 12.0) {
        return;
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal radius = circle.width() / 2.0;
    const QPointF centre = circle.center();
    painter.setPen(QPen(QColor(0, 0, 0, 70), qMax(1.0, circle.width() * 0.02)));
    QColor disc = color;
    disc.setAlpha(235);
    painter.setBrush(disc);
    painter.drawEllipse(centre, radius, radius);

    // The reader can pick a pale removal colour, so the minus is inked for the
    // disc it sits on instead of always being white.
    const qreal luma = 0.299 * disc.redF() + 0.587 * disc.greenF() + 0.114 * disc.blueF();
    painter.setPen(QPen(luma > 0.6 ? QColor(20, 20, 20) : QColor(255, 255, 255),
                        circle.width() * 0.06, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(centre.x() - radius * 0.56, centre.y()),
                     QPointF(centre.x() + radius * 0.56, centre.y()));

    painter.restore();
}

void drawMarkBadgeHandle(QPainter &painter, const QRectF &circle)
{
    const MarkBadge badge = markBadgeForCircle(circle);
    if (badge.handle.isEmpty()) {
        return;
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(QColor(30, 30, 30, 200), 1.0));
    painter.setBrush(QColor(245, 245, 245, 240));
    painter.drawEllipse(badge.handle.adjusted(1.0, 1.0, -1.0, -1.0));

    // A tiny diagonal grip, the usual sign of a corner that drags.
    const QPointF centre = badge.handle.center();
    const qreal reach = badge.handle.width() * 0.22;
    painter.setPen(QPen(QColor(60, 60, 60), 1.2, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(centre + QPointF(-reach, 0.0), centre + QPointF(0.0, reach));
    painter.drawLine(centre + QPointF(0.0, -reach), centre + QPointF(reach, 0.0));
    painter.restore();
}

} // namespace PageEdit
} // namespace YACReader

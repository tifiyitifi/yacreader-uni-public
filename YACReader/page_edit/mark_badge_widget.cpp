#include "mark_badge_widget.h"

#include "page_edit_overlay.h"

#include <QLineF>
#include <QMouseEvent>
#include <QPainter>

#include <cmath>

namespace YACReader {
namespace PageEdit {

MarkBadgeWidget::MarkBadgeWidget(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("markBadgeWidget"));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    setToolTip(tr("Drag the minus anywhere in the window; drag its corner to resize"));
    hide();
    initCutColors(this);
}

void MarkBadgeWidget::applyCutColors(const CutColors &colors)
{
    discColor = colors.removal;
    update();
}

void MarkBadgeWidget::setPageShortSide(qreal side)
{
    if (qFuzzyCompare(pageSide, side)) {
        return;
    }
    pageSide = qMax(0.0, side);
    setDiameter(pageSide * clampMarkScale(scale()));
}

qreal MarkBadgeWidget::scale() const
{
    if (pageSide <= 0.0) {
        return DefaultMarkScale;
    }
    return clampMarkScale(badgeDiameter / pageSide);
}

void MarkBadgeWidget::setDiameter(qreal diameter)
{
    const qreal value = qMax(1.0, diameter);
    if (qFuzzyCompare(badgeDiameter, value)) {
        return;
    }
    badgeDiameter = value;
    const int margin = qRound(handleMargin());
    setFixedSize(qRound(badgeDiameter) + 2 * margin, qRound(badgeDiameter) + 2 * margin);
    reposition();
    update();
}

qreal MarkBadgeWidget::handleMargin() const
{
    // The handle is on the lower-right edge at 45 degrees, so the widget needs
    // room for about a third of the diameter plus the handle itself.
    return badgeDiameter * 0.36 + 14.0;
}

QRectF MarkBadgeWidget::circleRect() const
{
    const int margin = qRound(handleMargin());
    return QRectF(margin, margin, qRound(badgeDiameter), qRound(badgeDiameter));
}

QPointF MarkBadgeWidget::circleCenter() const
{
    return mapToParent(circleRect().center().toPoint());
}

QRectF MarkBadgeWidget::handleRect() const
{
    return markBadgeForCircle(circleRect()).handle;
}

void MarkBadgeWidget::setPositionFraction(const QPointF &fraction)
{
    position = QPointF(qBound(0.0, fraction.x(), 1.0), qBound(0.0, fraction.y(), 1.0));
    // No early return on the same value: the parent may have changed size, and
    // the fraction has to be laid out again in the new rectangle.
    reposition();
}

QPointF MarkBadgeWidget::positionFraction() const
{
    QWidget *area = parentWidget();
    if (area == nullptr || area->width() <= 0 || area->height() <= 0) {
        return position;
    }
    const QPointF centre = circleCenter();
    return QPointF(centre.x() / area->width(), centre.y() / area->height());
}

void MarkBadgeWidget::reposition()
{
    QWidget *area = parentWidget();
    if (area == nullptr) {
        return;
    }
    const QRectF rect(area->rect());
    const QPointF wanted(rect.left() + rect.width() * position.x(), rect.top() + rect.height() * position.y());
    const QPointF centre = markBadgeCenterFor(rect, wanted, badgeDiameter);
    const QPointF local = centre - QPointF(circleRect().center().x(), circleRect().center().y());
    move(local.toPoint());
}

void MarkBadgeWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    const QRectF circle = circleRect();
    drawMarkBadge(painter, circle, discColor);
    drawMarkBadgeHandle(painter, circle);
}

void MarkBadgeWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    const MarkBadge badge = markBadgeForCircle(circleRect());
    if (badge.handle.contains(event->position())) {
        drag = Drag::Resize;
        setCursor(Qt::SizeFDiagCursor);
        event->accept();
        return;
    }
    if (badge.circle.contains(event->position())) {
        QWidget *area = parentWidget();
        if (area != nullptr) {
            drag = Drag::Move;
            // The offset is kept in the parent's coordinates: the disc's centre
            // and the pointer are both known there. A screen position mixed with
            // them would move the badge by wherever the parent sits on screen.
            dragOffset = circleCenter() - QPointF(area->mapFromGlobal(event->globalPosition().toPoint()));
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
    }

    QWidget::mousePressEvent(event);
}

void MarkBadgeWidget::mouseMoveEvent(QMouseEvent *event)
{
    QWidget *area = parentWidget();
    if (drag == Drag::None || area == nullptr) {
        updateHoverCursor(event->position());
        QWidget::mouseMoveEvent(event);
        return;
    }

    if (drag == Drag::Move) {
        // The pointer may leave the badge while it drags it; the offset taken at
        // the press keeps the disc under the same part of the pointer.
        const QPointF pointer = area->mapFromGlobal(event->globalPosition().toPoint());
        const QPointF wanted = pointer + dragOffset;
        const QRectF rect(area->rect());
        const QPointF centre = markBadgeCenterFor(rect, wanted, badgeDiameter);
        const QPointF fraction((centre.x() - rect.left()) / qMax(1.0, rect.width()),
                               (centre.y() - rect.top()) / qMax(1.0, rect.height()));
        setPositionFraction(fraction);
        emit positionChanged(positionFraction());
    } else {
        const QPointF pointer = area->mapFromGlobal(event->globalPosition().toPoint());
        const qreal distance = QLineF(circleCenter(), pointer).length();
        const qreal scale = markBadgeScaleFor(pageSide, circleCenter(), circleCenter() + QPointF(0, distance));
        setDiameter(pageSide * scale);
        setPositionFraction(position);
        emit scaleChanged(scale);
    }

    event->accept();
}

void MarkBadgeWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (drag != Drag::None && event->button() == Qt::LeftButton) {
        drag = Drag::None;
        updateHoverCursor(event->position());
        emit positionChanged(positionFraction());
        event->accept();
        return;
    }

    QWidget::mouseReleaseEvent(event);
}

void MarkBadgeWidget::leaveEvent(QEvent *event)
{
    if (drag == Drag::None) {
        unsetCursor();
    }
    QWidget::leaveEvent(event);
}

void MarkBadgeWidget::updateHoverCursor(const QPointF &position)
{
    const MarkBadge badge = markBadgeForCircle(circleRect());
    if (badge.handle.contains(position)) {
        setCursor(Qt::SizeFDiagCursor);
        return;
    }
    if (badge.circle.contains(position)) {
        setCursor(Qt::OpenHandCursor);
        return;
    }
    unsetCursor();
}

} // namespace PageEdit
} // namespace YACReader

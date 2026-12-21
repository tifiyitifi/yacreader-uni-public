#include "ocr_crop_geometry.h"

#include <QtGlobal>

namespace Ocr {
namespace {

bool nearCorner(const QRect &rect, const QPoint &corner, const QPoint &pos, int margin)
{
    return qAbs(pos.x() - corner.x()) <= margin && qAbs(pos.y() - corner.y()) <= margin;
}

bool insideBand(int value, int low, int high)
{
    return value >= low && value <= high;
}

} // namespace

CropHandle cropHandleAt(const QRect &rect, const QPoint &pos, int margin)
{
    if (rect.isEmpty()) {
        return CropHandle::None;
    }

    const int limit = qMax(1, margin);
    const QPoint topLeft = rect.topLeft();
    const QPoint topRight = rect.topRight();
    const QPoint bottomLeft = rect.bottomLeft();
    const QPoint bottomRight = rect.bottomRight();

    // Corners first: they overlap the edge bands when the rectangle is small.
    if (nearCorner(rect, topLeft, pos, limit)) {
        return CropHandle::TopLeft;
    }
    if (nearCorner(rect, topRight, pos, limit)) {
        return CropHandle::TopRight;
    }
    if (nearCorner(rect, bottomLeft, pos, limit)) {
        return CropHandle::BottomLeft;
    }
    if (nearCorner(rect, bottomRight, pos, limit)) {
        return CropHandle::BottomRight;
    }

    if (insideBand(pos.x(), rect.left(), rect.right())) {
        if (qAbs(pos.y() - rect.top()) <= limit) {
            return CropHandle::Top;
        }
        if (qAbs(pos.y() - rect.bottom()) <= limit) {
            return CropHandle::Bottom;
        }
    }
    if (insideBand(pos.y(), rect.top(), rect.bottom())) {
        if (qAbs(pos.x() - rect.left()) <= limit) {
            return CropHandle::Left;
        }
        if (qAbs(pos.x() - rect.right()) <= limit) {
            return CropHandle::Right;
        }
    }

    if (rect.contains(pos)) {
        return CropHandle::Inside;
    }
    return CropHandle::None;
}

QRect cropResizedRect(const QRect &rect, CropHandle handle, const QPoint &delta,
                      const QRect &bounds, int minSize)
{
    const int minimum = qMax(1, minSize);
    const int span = minimum - 1;

    if (handle == CropHandle::None) {
        return rect;
    }

    if (handle == CropHandle::Inside) {
        QRect moved = rect.translated(delta);
        if (!bounds.isEmpty()) {
            if (moved.left() < bounds.left()) {
                moved.moveLeft(bounds.left());
            }
            if (moved.top() < bounds.top()) {
                moved.moveTop(bounds.top());
            }
            if (moved.right() > bounds.right()) {
                moved.moveRight(bounds.right());
            }
            if (moved.bottom() > bounds.bottom()) {
                moved.moveBottom(bounds.bottom());
            }
        }
        return moved;
    }

    int left = rect.left();
    int right = rect.right();
    int top = rect.top();
    int bottom = rect.bottom();

    const bool moveLeft = handle == CropHandle::Left || handle == CropHandle::TopLeft || handle == CropHandle::BottomLeft;
    const bool moveRight = handle == CropHandle::Right || handle == CropHandle::TopRight || handle == CropHandle::BottomRight;
    const bool moveTop = handle == CropHandle::Top || handle == CropHandle::TopLeft || handle == CropHandle::TopRight;
    const bool moveBottom = handle == CropHandle::Bottom || handle == CropHandle::BottomLeft || handle == CropHandle::BottomRight;

    if (moveLeft) {
        left = qMin(rect.left() + delta.x(), right - span);
        if (!bounds.isEmpty()) {
            left = qMax(left, bounds.left());
        }
    }
    if (moveRight) {
        right = qMax(rect.right() + delta.x(), left + span);
        if (!bounds.isEmpty()) {
            right = qMin(right, bounds.right());
        }
    }
    if (moveTop) {
        top = qMin(rect.top() + delta.y(), bottom - span);
        if (!bounds.isEmpty()) {
            top = qMax(top, bounds.top());
        }
    }
    if (moveBottom) {
        bottom = qMax(rect.bottom() + delta.y(), top + span);
        if (!bounds.isEmpty()) {
            bottom = qMin(bottom, bounds.bottom());
        }
    }

    return QRect(QPoint(left, top), QPoint(right, bottom)).normalized();
}

} // namespace Ocr

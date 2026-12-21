#include "ocr_selection_overlay.h"

#include <QPainter>
#include <QRegion>

namespace Ocr {

SelectionOverlay::SelectionOverlay(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_TranslucentBackground);
    setFocusPolicy(Qt::NoFocus);
    hide();
}

void SelectionOverlay::setSelection(const QRect &rect)
{
    selectionRect = rect.normalized();
    if (selectionRect.isEmpty()) {
        boxes.clear();
        hide();
        return;
    }
    show();
    raise();
    update();
}

void SelectionOverlay::clearSelection()
{
    selectionRect = QRect();
    boxes.clear();
    hide();
}

QRect SelectionOverlay::selection() const
{
    return selectionRect;
}

void SelectionOverlay::setTextBoxes(const QVector<QRect> &rects)
{
    if (boxes == rects) {
        return;
    }
    boxes = rects;
    update();
}

void SelectionOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    if (selectionRect.isEmpty()) {
        return;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);

    // Dim everything outside the selection so the crop stands out without
    // hiding the text inside it.
    QRegion outside(rect());
    outside = outside.subtracted(QRegion(selectionRect));
    painter.setClipRegion(outside);
    painter.fillRect(rect(), QColor(0, 0, 0, 70));
    painter.setClipping(false);

    // The lines the recognizer found, dashed so they read as an annotation and
    // not as another crop: the solid rectangle keeps the eight handles.
    if (!boxes.isEmpty()) {
        painter.setPen(QPen(QColor(0, 170, 255, 220), 1, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        for (const QRect &box : boxes) {
            painter.drawRect(box);
        }
    }

    painter.setPen(QPen(QColor(0, 170, 255), 2));
    painter.drawRect(selectionRect.adjusted(1, 1, -1, -1));

    // Eight handles, same affordance as digiKam's RegionFrameItem: corners and
    // edge midpoints can be dragged to resize the crop.
    constexpr int handleSize = 9;
    const QPoint midTop(selectionRect.center().x(), selectionRect.top());
    const QPoint midBottom(selectionRect.center().x(), selectionRect.bottom());
    const QPoint midLeft(selectionRect.left(), selectionRect.center().y());
    const QPoint midRight(selectionRect.right(), selectionRect.center().y());
    const QPoint points[] = {
        selectionRect.topLeft(), selectionRect.topRight(),
        selectionRect.bottomLeft(), selectionRect.bottomRight(),
        midTop, midBottom, midLeft, midRight
    };

    painter.setPen(QPen(QColor(0, 120, 200), 1));
    painter.setBrush(QColor(255, 255, 255));
    for (const QPoint &point : points) {
        painter.drawRect(QRect(point - QPoint(handleSize / 2, handleSize / 2),
                               QSize(handleSize, handleSize)));
    }
}

} // namespace Ocr

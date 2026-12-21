#ifndef YACREADER_PAGE_EDIT_MARK_BADGE_WIDGET_H
#define YACREADER_PAGE_EDIT_MARK_BADGE_WIDGET_H

#include "cut_colors.h"

#include <QColor>
#include <QPointF>
#include <QWidget>

namespace YACReader {
namespace PageEdit {

// page-edit: the removal badge, floating over the reader.
//
// The page label cannot paint it: the label is exactly as large as the page, so
// a badge that leaves the paper is clipped. This widget lives on the reader's
// viewport instead, which is also what the reader asked for: the badge can be
// moved onto the margin so it covers no drawing. Its place is one value for the
// whole reader, stored as a fraction of the viewport, and its size is the
// current page's shorter side times the reader's scale. Its colour is the
// removal colour of the cut mode settings.
class MarkBadgeWidget : public QWidget, protected CutColorable
{
    Q_OBJECT
public:
    explicit MarkBadgeWidget(QWidget *parent = nullptr);

    // The badge's diameter in pixels. `pageShortSide` is the page the size is
    // relative to, so dragging the corner can be turned back into a scale.
    void setPageShortSide(qreal side);
    qreal shortSide() const { return pageSide; }
    void setDiameter(qreal diameter);
    qreal diameter() const { return badgeDiameter; }
    qreal scale() const;

    // The badge's centre in the parent, 0..1 on each axis. A centre that would
    // push the badge out of the parent is pulled back; the stored value is the
    // one that was asked for, so a larger window puts the badge back where it was.
    void setPositionFraction(const QPointF &fraction);
    QPointF positionFraction() const;

    // The disc and the handle in this widget's coordinates. The tests use them to
    // find the parts to drag; the drag itself goes through the mouse events.
    QRectF circleRect() const;
    QRectF handleRect() const;
    // True while the pointer is moving or resizing the badge; the reader leaves
    // its geometry alone then, so a page load cannot pull it out from under the
    // drag.
    bool isDragging() const { return drag != Drag::None; }
    // The colour the disc is drawn with, as the cut mode settings hold it.
    const QColor &removalColor() const { return discColor; }

signals:
    // The reader stores the new place, and the new size as a scale, so the next
    // page and the next session show the badge where it was left.
    void positionChanged(QPointF fraction);
    void scaleChanged(qreal scale);

protected:
    void paintEvent(QPaintEvent *event) override;
    void applyCutColors(const CutColors &colors) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    enum class Drag {
        None,
        Move,
        Resize,
    };

    QPointF circleCenter() const;
    void reposition();
    void updateHoverCursor(const QPointF &position);
    qreal handleMargin() const;

    qreal pageSide = 0.0;
    qreal badgeDiameter = 0.0;
    QPointF position = QPointF(0.5, 0.5);
    Drag drag = Drag::None;
    // The pointer's offset from the disc's centre, in the parent's coordinates.
    QPointF dragOffset;
    QColor discColor = AppearanceConfiguration::defaultCutRemovalColor();
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_MARK_BADGE_WIDGET_H

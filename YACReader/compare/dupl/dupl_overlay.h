#ifndef YACREADER_COMPARE_DUPL_OVERLAY_H
#define YACREADER_COMPARE_DUPL_OVERLAY_H

#include <QRect>
#include <QSize>
#include <QVector>
#include <QWidget>

namespace YACReader {
namespace Compare {
namespace Dupl {

// The red boxes of the places that differ, drawn over the page on screen.
//
// AntiDupl copies the page bitmap, draws the rectangles into the copy and shows the copy
// (PictureBoxPanel::SetDifference). Here the page is left alone and the boxes are drawn by a
// child widget on top of it: same rectangles, same pen, no second copy of the image and no
// page resample per highlight.
//
// The rectangles are in the pixels of the page they were measured on, and the widget is that
// page scaled to the pane, so each axis is scaled on its own: `(int)` truncation on every
// coordinate, like the multipliers of PictureBoxPanel.
class Overlay : public QWidget
{
    Q_OBJECT
public:
    explicit Overlay(QWidget *parent = nullptr);

    // `pageSize` is the size of the page the rectangles belong to, in its own pixels; an
    // empty list drops the boxes. `penThickness` is given against a 512 px page, so the
    // default pen of 2 looks the same on a page of any size.
    void setRectangles(const QVector<QRect> &rectangles, const QSize &pageSize, int penThickness);

    // The page changed, or the pair is no longer the one on screen.
    void clear();

    // What the overlay is currently drawing, for the tests and for the window.
    const QVector<QRect> &rectangles() const { return boxes; }
    QSize pageSize() const { return page; }
    int penThickness() const { return pen; }

    // A rectangle in the coordinates of the page on screen: each axis scaled by its own size,
    // `(int)` truncation, as PictureBoxPanel::SetDifference does.
    QRect pageRectangle(const QRect &rect) const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void fillParent();

    QVector<QRect> boxes;
    QSize page;
    int pen = 2;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_OVERLAY_H

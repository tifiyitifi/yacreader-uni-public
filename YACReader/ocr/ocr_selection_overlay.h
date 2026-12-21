#ifndef OCR_SELECTION_OVERLAY_H
#define OCR_SELECTION_OVERLAY_H

#include <QRect>
#include <QVector>
#include <QWidget>

namespace Ocr {

// Transparent child of the reader viewport that paints the capture rectangle.
// It never takes mouse events: the reader keeps receiving the drag and this
// widget only follows it.
class SelectionOverlay : public QWidget
{
    Q_OBJECT

public:
    explicit SelectionOverlay(QWidget *parent = nullptr);

    void setSelection(const QRect &rect);
    void clearSelection();
    QRect selection() const;

    // The text lines the recognizer found in the selection, in viewport
    // coordinates. They are outlined inside the rectangle, not dimmed.
    void setTextBoxes(const QVector<QRect> &rects);
    QVector<QRect> textBoxes() const { return boxes; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QRect selectionRect;
    QVector<QRect> boxes;
};

} // namespace Ocr

#endif // OCR_SELECTION_OVERLAY_H

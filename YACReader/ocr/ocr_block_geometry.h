#ifndef OCR_BLOCK_GEOMETRY_H
#define OCR_BLOCK_GEOMETRY_H

#include "ocr_types.h"

#include <QPoint>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QTransform>
#include <QVector>

namespace Ocr {

// Where one answer came from: the upright crop image the recognizer read, the
// rectangle of the displayed page picture it was cut from, and the turn between
// the two. `display` maps the upright page to the picture on screen (the view
// rotation over the page transform), the same transform ocrSelectionImage()
// inverts before it crops.
struct CropMapping {
    QRect displayedCrop;
    QSize cropSize;
    QTransform display;

    bool isValid() const { return !displayedCrop.isEmpty() && !cropSize.isEmpty(); }

    // Between the coordinates of the upright crop image and the displayed page
    // picture. Exact for the quarter turns and mirrors the reader applies.
    QRectF cropToDisplayed(const QRectF &rect) const;
    QRectF displayedToCrop(const QRectF &rect) const;
};

// The displayed page picture is scaled into the viewport; this maps a rectangle
// of the picture into the viewport. `contentRect` is the picture widget's
// rectangle in viewport coordinates and `imageSize` the picture's own size.
QRectF displayedToViewport(const QRectF &displayedRect, const QRect &contentRect,
                           const QSize &imageSize);

enum class Reuse {
    None, // the worker has to read the selection
    Kept // `kept` holds every block inside the selection and none was cut
};

// Decides whether a new selection can keep the previous answer instead of
// asking the worker. The answer is reusable when the selection lies inside the
// rectangle it was read from and no block crosses the new edge: a block cut in
// half would otherwise keep half its text. `kept` receives the blocks that lie
// fully inside the selection, in reading order.
Reuse reuseRecognizedBlocks(const CropMapping &mapping, const QVector<Block> &blocks,
                            const QRect &selectionDisplayed, QVector<Block> *kept);

} // namespace Ocr

#endif // OCR_BLOCK_GEOMETRY_H

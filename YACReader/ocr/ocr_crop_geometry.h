#ifndef OCR_CROP_GEOMETRY_H
#define OCR_CROP_GEOMETRY_H

#include <QPoint>
#include <QRect>

namespace Ocr {

// The eight handles of a crop rectangle plus its inside. Kept free of Qt GUI
// types so the interaction can be tested without a viewer.
enum class CropHandle {
    None,
    Inside,
    Left,
    Right,
    Top,
    Bottom,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight
};

// Hit-tests `pos` against `rect`. Corners win over edges and edges over the
// inside, so a small rectangle still exposes every handle.
CropHandle cropHandleAt(const QRect &rect, const QPoint &pos, int margin = 6);

// Applies a drag of `delta` to `rect`. A handle keeps the opposite edge fixed,
// `Inside` moves the whole rectangle; the result stays at least `minSize` on
// each side and inside `bounds` when that rectangle is not empty.
QRect cropResizedRect(const QRect &rect, CropHandle handle, const QPoint &delta,
                      const QRect &bounds, int minSize = 8);

} // namespace Ocr

#endif // OCR_CROP_GEOMETRY_H

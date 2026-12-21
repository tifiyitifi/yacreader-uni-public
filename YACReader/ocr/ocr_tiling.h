#ifndef OCR_TILING_H
#define OCR_TILING_H

#include <QRect>
#include <QSize>
#include <QVector>

namespace Ocr {

// Tiles covering `size`, each with a long side of at most `maxSide` pixels.
// Neighbouring tiles overlap by at least `overlap` pixels (clamped so a tile
// always advances), which keeps a text line on a cut from being lost. A size
// that already fits is returned as a single full-size tile.
QVector<QRect> tileRects(const QSize &size, int maxSide, int overlap);

} // namespace Ocr

#endif // OCR_TILING_H

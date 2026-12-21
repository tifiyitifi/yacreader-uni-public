#ifndef WEBTOON_SLICE_IMAGE_H
#define WEBTOON_SLICE_IMAGE_H

#include "webtoon_slicer.h"

#include <QImage>

#include <functional>

namespace Webtoon {

// The largest image the recognizer is handed. A webtoon page is 800 x 9633 on
// the book this was written against, and a slice joined across pages is taller
// still: handing that to the worker means decoding, copying and running the
// model over tens of megabytes to read a handful of words. The cap is a pixel
// count, not a long side, because shrinking a strip to 2000 rows would make its
// text unreadable; scaling the same strip to four megapixels keeps it legible.
constexpr qint64 kMaxRecognisedPixels = 4 * 1000 * 1000;

// The share of a size the recognizer should see: 1.0 when it already fits.
qreal recognisedScale(int width, int height, qint64 maxPixels = kMaxRecognisedPixels);

// `image` scaled inside the bound, unchanged when it already fits. The scale is
// kept proportional, so a rotated page keeps its shape and its lines.
QImage boundedForRecognition(const QImage &image, qint64 maxPixels = kMaxRecognisedPixels);

// The virtual page `bands` make, before any page transform is applied: every
// band is cropped out of its stored page and the crops are stacked in reading
// order. This is the image the recognizer must see when a slice is shown
// sideways: `Render::webtoonBandImage` would apply the reader's rotation, which
// is exactly what must not reach the recognizer.
//
// `pageImage` returns a file page in stored orientation, the way
// `Render::webtoonPageImage` does. A band whose page is not decoded fails the
// whole composition: half a page of text is worse than no text. `error`, when
// given, says why the result is null.
//
// The result never exceeds `maxPixels`: the bands are scaled as they are
// copied, so the full strip is never allocated on the way (see
// `kMaxRecognisedPixels` for why the bound is an area).
QImage composeUprightSlice(const QVector<Slice> &bands,
                           const std::function<QImage(int sourcePage)> &pageImage,
                           QString *error = nullptr,
                           qint64 maxPixels = kMaxRecognisedPixels);

} // namespace Webtoon

#endif // WEBTOON_SLICE_IMAGE_H

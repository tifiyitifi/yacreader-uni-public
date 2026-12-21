#ifndef OCR_NOTE_LAYOUT_H
#define OCR_NOTE_LAYOUT_H

#include <QRect>
#include <QSize>

namespace Ocr {

// Where the dialogue of a turned unit goes, in viewport coordinates.
//
// The default is the gap between the top of the page and the true top of the
// view: the card is centred on the page and ends `margin` pixels above it. A
// gap shorter than the card cannot hold it, so the card is pinned to
// `topInset`, below the reader's top edge, and is allowed to cover the top of
// the drawing; there is no other place it could go.
//
// `avoid` is a rectangle the card must not cover, such as a visible tool
// window: the card keeps its distance from that side and only uses the page
// area beside it. The result is always inside `viewport`; a card larger than
// the view is clipped to it.
QRect noteRect(const QRect &viewport, const QRect &page,
               const QSize &preferredSize, int margin = 8,
               int topInset = 0, const QRect &avoid = QRect());

} // namespace Ocr

#endif // OCR_NOTE_LAYOUT_H

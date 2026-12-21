#ifndef SPREAD_COMPOSE_H
#define SPREAD_COMPOSE_H

#include <QImage>

namespace SpreadJoin {

// spread-join: the geometry of a joined spread, shared by the page reader
// (Render) and by continuous scroll (ContinuousPageProvider), so both pipelines
// draw the same picture for the same two pages.
//
// The images are the pages as they are displayed, that is, already rotated by
// the reader. `rotation` only tells which canvas axis is used: at 0/180 the two
// halves sit side by side and at 90/270 one above the other.
//
// `trimA` / `trimB` are the blank inner margins measured on the stored pages
// (the legacy model), `overlap` is the strip both files share (the overlap
// model); only one of the two is ever non-zero. trimA is A's own inner edge and
// trimB is B's own, so which page is on the left decides which of them is cut
// on which side.
QImage composeSpread(const QImage &pageA, const QImage &pageB, int rotation,
                     bool pageAOnLeft, int trimA, int trimB, int overlap,
                     qreal *seamRatio = nullptr, Qt::Orientation *seamOrientation = nullptr);

} // namespace SpreadJoin

#endif // SPREAD_COMPOSE_H

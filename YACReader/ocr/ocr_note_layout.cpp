#include "ocr_note_layout.h"

#include <QtGlobal>

#include <algorithm>

namespace Ocr {

QRect noteRect(const QRect &viewport, const QRect &page,
               const QSize &preferredSize, int margin, int topInset,
               const QRect &avoid)
{
    if (viewport.isEmpty() || preferredSize.isEmpty()) {
        return QRect();
    }

    // Work in the view's own coordinates: the caller may hand a rect whose
    // origin is not (0, 0), while the page and the view are in the same space.
    const QRect local(0, 0, viewport.width(), viewport.height());
    const QRect localPage = page.translated(-viewport.topLeft());

    const int safeMargin = qMax(0, margin);
    const int safeInset = qMax(0, topInset);

    // A tool window on the page is a place the card does not go: the card is
    // laid out in the page area beside it, on the side the page has room for.
    // A window that covers the middle leaves no side; the page gap rule is the
    // fallback there, because the drawing is the only place left.
    int left = safeMargin;
    int right = local.width() - safeMargin;
    if (!avoid.isEmpty()) {
        const QRect localAvoid = avoid.translated(-viewport.topLeft());
        if (localAvoid.intersects(local)) {
            if (localAvoid.center().x() < local.center().x()) {
                left = qMax(left, localAvoid.right() + 1 + safeMargin);
            } else {
                right = qMin(right, localAvoid.left() - safeMargin);
            }
        }
    }

    const int width = qMin(preferredSize.width(), qMax(0, right - left));
    const int height = qMin(preferredSize.height(), qMax(0, local.height() - 2 * safeMargin));
    if (width <= 0 || height <= 0) {
        return QRect();
    }

    // The page may be wider than the view when it is zoomed; the panel still
    // stays on the page's centre and is clamped to the view.
    const int pageCenter = localPage.isEmpty() ? local.center().x() : localPage.center().x();
    // QRect's centre of an even width is the left one of its two middle columns.
    int x = pageCenter - (width - 1) / 2;
    x = qBound(left, x, qMax(left, right - width));

    int y = localPage.isEmpty() ? local.top() + safeMargin : localPage.top() - height - safeMargin;
    if (y < safeInset) {
        // Not enough room above the page: pin it below the reader's top edge and
        // let it overlap the drawing rather than leaving the view or hiding the
        // words.
        y = safeInset;
    }
    if (y + height > local.bottom() + 1) {
        y = qMax(safeInset, local.bottom() + 1 - height);
    }

    return QRect(viewport.topLeft() + QPoint(x, y), QSize(width, height));
}

} // namespace Ocr

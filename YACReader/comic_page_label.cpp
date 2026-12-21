#include "comic_page_label.h"

#include "book_fold_shadow.h"

#include <QFont>
#include <QPaintEvent>
#include <QPainter>
#include <QStyle>

ComicPageLabel::ComicPageLabel(QWidget *parent)
    : QLabel(parent)
{
    // The mark colours are the reader's, not the theme's: ask once and follow
    // every later change.
    initCutColors(this);
}

void ComicPageLabel::applyCutColors(const YACReader::PageEdit::CutColors &newColors)
{
    colors = newColors;
    update();
}

void ComicPageLabel::setBookFoldShadow(bool enabled, qreal seamRatio, Qt::Orientation seamOrientation)
{
    foldShadowEnabled = enabled;
    foldSeamRatio = seamRatio;
    foldSeamOrientation = seamOrientation;
    update();
}

void ComicPageLabel::setPageStates(const QList<YACReader::PageEdit::PageOverlayState> &pageStates)
{
    if (states == pageStates) {
        return;
    }
    states = pageStates;
    update();
}

QRectF ComicPageLabel::pageArea() const
{
    if (pixmap().isNull()) {
        return { };
    }
    return QRectF(style()->itemPixmapRect(contentsRect(), alignment(), pixmap()));
}

QRectF ComicPageLabel::pageAreaForSide(int side) const
{
    const QRectF area = pageArea();
    if (area.isEmpty() || states.size() <= 1) {
        return area;
    }
    const int sides = states.size();
    if (side < 0 || side >= sides) {
        return { };
    }
    const qreal left = area.left() + area.width() * side / sides;
    const qreal right = area.left() + area.width() * (side + 1) / sides;
    return QRectF(QPointF(left, area.top()), QPointF(right - 1, area.bottom()));
}

void ComicPageLabel::paintEvent(QPaintEvent *event)
{
    QLabel::paintEvent(event);
    if (pixmap().isNull()) {
        return;
    }

    QPainter painter(this);
    painter.setClipRegion(event->region());
    if (foldShadowEnabled) {
        drawBookFoldShadow(painter, contentsRect(), foldSeamRatio, foldSeamOrientation);
    }
    drawPageStates(painter);
}

// The big minus of a page that will not be written to the copy, and the teal
// edge of a page an in/out range keeps. The two can be on the same page: an
// in/out range can hold a page the reader also marked for removal, and the
// save dialog decides which rule wins.
void ComicPageLabel::drawPageStates(QPainter &painter) const
{
    if (states.isEmpty()) {
        return;
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int sides = states.size();
    for (int side = 0; side < sides; ++side) {
        const YACReader::PageEdit::PageOverlayState &state = states.at(side);
        const QRectF half = pageAreaForSide(side);
        if (half.isEmpty()) {
            continue;
        }

        if (state.inRange) {
            QPen border(colors.inOut, 3);
            painter.setPen(border);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(half.adjusted(1, 1, -1, -1));
        }

        if (state.removed) {
            painter.fillRect(half, QColor(0, 0, 0, 120));
        }

        if (state.inPoint || state.outPoint) {
            const QString label = state.inPoint && state.outPoint ? tr("IN/OUT") : (state.inPoint ? tr("IN") : tr("OUT"));
            QFont badgeFont = painter.font();
            badgeFont.setBold(true);
            painter.setFont(badgeFont);

            const int margin = 6;
            const QRect badge(int(half.left()) + margin, int(half.top()) + margin,
                              painter.fontMetrics().horizontalAdvance(label) + 12,
                              painter.fontMetrics().height() + 4);
            painter.setPen(Qt::NoPen);
            // The badge is the in/out colour, one step darker so it reads as a
            // label on top of the frame rather than a second frame.
            QColor badgeColor = colors.inOut.darker(140);
            badgeColor.setAlpha(225);
            painter.setBrush(badgeColor);
            painter.drawRoundedRect(badge, 3, 3);
            painter.setPen(YACReader::PageEdit::cutContrastColor(badgeColor));
            painter.drawText(badge, Qt::AlignCenter, label);
        }
    }

    painter.restore();
}

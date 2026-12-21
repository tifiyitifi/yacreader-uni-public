#include "compare_frame_overlay.h"

#include <QPainter>
#include <QPen>

namespace YACReader {
namespace Compare {

namespace {

// Saturated enough to read on white paper as well as on a dark page.
const QColor kSameComicColor(0xE5, 0x39, 0x35);
const QColor kActivePaneColor(0x1E, 0x88, 0xE5);

}

CompareFrameOverlay::CompareFrameOverlay(QWidget *parent)
    : QWidget(parent)
{
    // The page under the frame keeps the mouse, the focus and the keys: the overlay is only
    // paint, and it draws no background of its own.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    setAutoFillBackground(false);

    hide();
}

int CompareFrameOverlay::lineWidth()
{
    return 2;
}

void CompareFrameOverlay::setFrame(const QRect &rect, Kind kind)
{
    if (rect.isEmpty() || kind == Kind::None) {
        clear();
        return;
    }

    // A scroll or a zoom fires many times without moving the frame: showing and
    // repainting an unchanged rectangle is wasted work on every tick.
    if (isVisible() && rect == frame && kind == frameKind)
        return;

    frame = rect;
    frameKind = kind;
    frameColor = kind == Kind::SameComic ? kSameComicColor : kActivePaneColor;
    show();
    update();
}

void CompareFrameOverlay::clear()
{
    if (frameKind == Kind::None && frame.isEmpty())
        return;

    frame = QRect();
    frameKind = Kind::None;
    frameColor = QColor();
    hide();
    update();
}

void CompareFrameOverlay::paintEvent(QPaintEvent *)
{
    if (frame.isEmpty() || frameKind == Kind::None)
        return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);

    QPen pen(frameColor);
    pen.setWidth(lineWidth());
    pen.setJoinStyle(Qt::MiterJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(frame);
}

}
}

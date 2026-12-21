#include "dupl_overlay.h"

#include <QEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QShowEvent>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {
// The page side the pen width is given against: 2 on a 512 px page is the AntiDupl pen.
constexpr int kPenReferenceSide = 512;
}

Overlay::Overlay(QWidget *parent)
    : QWidget(parent)
{
    // The page under the boxes keeps the mouse, the focus and the keys: the overlay is only
    // paint. It has no background of its own, so what the page drew stays under the boxes.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    setAutoFillBackground(false);

    if (parent != nullptr) {
        parent->installEventFilter(this);
        fillParent();
    }
    hide();
}

void Overlay::setRectangles(const QVector<QRect> &rectangles, const QSize &pageSize, int penThickness)
{
    boxes = rectangles;
    page = pageSize;
    pen = qMax(0, penThickness);
    // A resize that happened while the page was hidden is only delivered when it is shown;
    // the first boxes must already sit on the page they belong to.
    fillParent();
    setVisible(!boxes.isEmpty());
    update();
}

void Overlay::clear()
{
    boxes.clear();
    hide();
    update();
}

void Overlay::paintEvent(QPaintEvent *event)
{
    if (boxes.isEmpty() || parentWidget() == nullptr) {
        return;
    }

    QPainter painter(this);
    painter.setClipRegion(event->region());

    // PictureBoxPanel::SetDifference: a pen of min(width, height) * penThickness / 512, in
    // integer arithmetic. A width of 0 is a cosmetic one-pixel pen in Qt, which is the floor
    // AntiDupl would get from the division as well.
    const int thickness = qMin(width(), height()) * pen / kPenReferenceSide;

    QPen boxPen(Qt::red);
    boxPen.setWidth(thickness);
    boxPen.setJoinStyle(Qt::MiterJoin);
    painter.setPen(boxPen);
    painter.setBrush(Qt::NoBrush);
    painter.setRenderHint(QPainter::Antialiasing, false);

    for (const QRect &box : boxes) {
        painter.drawRect(pageRectangle(box));
    }
}

QRect Overlay::pageRectangle(const QRect &rect) const
{
    if (page.isEmpty()) {
        return QRect();
    }

    const qreal multiplierX = qreal(width()) / page.width();
    const qreal multiplierY = qreal(height()) / page.height();
    return QRect(int(rect.x() * multiplierX), int(rect.y() * multiplierY),
                 int(rect.width() * multiplierX), int(rect.height() * multiplierY));
}

void Overlay::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    fillParent();
}

bool Overlay::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        fillParent();
    }

    return QWidget::eventFilter(watched, event);
}

void Overlay::fillParent()
{
    QWidget *widget = parentWidget();
    if (widget == nullptr) {
        return;
    }

    setGeometry(0, 0, widget->width(), widget->height());
}

}
}
}

#include "overlap_slider.h"

#include <QPainter>
#include <QStyle>
#include <QStyleOptionSlider>

OverlapSlider::OverlapSlider(QWidget *parent)
    : QSlider(Qt::Horizontal, parent)
{
}

void OverlapSlider::setTickValues(const QVector<int> &values)
{
    tickValues = values;
    update();
}

void OverlapSlider::paintEvent(QPaintEvent *event)
{
    QSlider::paintEvent(event);
    if (tickValues.isEmpty() || maximum() <= minimum()) {
        return;
    }

    QStyleOptionSlider option;
    initStyleOption(&option);
    const QRect groove = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
    if (groove.isEmpty()) {
        return;
    }

    QPainter painter(this);
    painter.setPen(QPen(palette().color(QPalette::Mid), 1));
    const qreal perValue = qreal(groove.width()) / (maximum() - minimum());
    const int top = qMin(height() - 4, groove.bottom() + 1);
    const int bottom = qMin(height() - 2, top + 3);
    for (int value : std::as_const(tickValues)) {
        const int x = groove.left() + qRound((value - minimum()) * perValue);
        painter.drawLine(x, top, x, bottom);
    }
}

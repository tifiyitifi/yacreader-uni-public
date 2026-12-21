#include "notifications_label_widget.h"

#include <QAbstractAnimation>
#include <QEasingCurve>
#include <QFontMetrics>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QTimer>
#include <QVBoxLayout>

namespace {
// How long a plain notification stays readable before it fades. Callers that
// have something to read pass their own time to flashFor().
constexpr int kDefaultFlashMs = 500;
} // namespace

NotificationsLabelWidget::NotificationsLabelWidget(QWidget *parent)
    : QWidget(parent)
{
    auto layout = new QVBoxLayout;
    layout->setSpacing(0);
    layout->setContentsMargins(0, 0, 0, 0);

    setAttribute(Qt::WA_LayoutUsesWidgetRect, true);
    effect = new QGraphicsOpacityEffect(this);
    effect->setOpacity(1.0);

    anim = new QPropertyAnimation(effect, "opacity");
    anim->setDuration(500);
    anim->setStartValue(1.0);
    anim->setEndValue(0.0);
    anim->setEasingCurve(QEasingCurve::InExpo);

    connect(anim, &QAbstractAnimation::finished, this, &QWidget::hide);

    textLabel = new QLabel(this);
    textLabel->setAlignment(Qt::AlignVCenter | Qt::AlignHCenter);
    textLabel->setWordWrap(true);
    textLabel->setStyleSheet("QLabel { color : white; }");
    // The size comes from the font below, not from the style sheet: the card
    // measures the text with textLabel->font() to size itself.
    QFont messageFont = textLabel->font();
    messageFont.setPixelSize(24);
    textLabel->setFont(messageFont);
    textLabel->setAttribute(Qt::WA_LayoutUsesWidgetRect, true);

    textLabel->setFixedSize(200, 120);

    // TODO check if the effects are still broken in OSX
#ifndef Q_OS_MACOS
    this->setGraphicsEffect(effect);
#endif

    layout->addWidget(textLabel);
    setLayout(layout);

    setFixedSize(200, 120);
    updatePosition();
}

void NotificationsLabelWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, width(), height()), 5.0, 5.0);
    painter.setPen(Qt::NoPen);
    painter.fillPath(path, QColor(0xBB000000));
    painter.drawPath(path);
}

void NotificationsLabelWidget::flash()
{
    flashFor(kDefaultFlashMs);
}

void NotificationsLabelWidget::flashFor(int msecs)
{
    updatePosition();
    setPersistent(true);
    if (fadeTimer == nullptr) {
        fadeTimer = new QTimer(this);
        fadeTimer->setSingleShot(true);
        connect(fadeTimer, &QTimer::timeout, this, &NotificationsLabelWidget::fade);
    }
    // A longer message may have changed the card's size since it was centered.
    updatePosition();
    fadeTimer->start(qMax(0, msecs));
}

void NotificationsLabelWidget::setPersistent(bool persistent)
{
    if (!persistent) {
        return;
    }
    if (fadeTimer != nullptr) {
        fadeTimer->stop();
    }
    anim->stop();
    effect->setOpacity(1.0);
    updatePosition();
    setVisible(true);
}

void NotificationsLabelWidget::fade()
{
    if (fadeTimer != nullptr) {
        fadeTimer->stop();
    }
    anim->stop();
    anim->start();
}

void NotificationsLabelWidget::setText(const QString &text)
{
    textLabel->setText(text);

    // The card grows with the text. It used to be a fixed 200x120 box at 24 px,
    // so a file name or a full sentence was clipped before it could be read.
    const QWidget *area = parentWidget();
    const int available = area != nullptr ? qMax(200, area->width() - 40) : 480;
    const int maxWidth = qMin(available, 720);
    const QFontMetrics metrics(textLabel->font());
    const QRect bounds = metrics.boundingRect(QRect(0, 0, maxWidth - 40, 2000),
                                              Qt::AlignCenter | Qt::TextWordWrap, text);
    const QSize size(qBound(160, bounds.width() + 40, maxWidth), qMax(64, bounds.height() + 28));
    textLabel->setFixedSize(size);
    setFixedSize(size);
    updatePosition();
}

void NotificationsLabelWidget::updatePosition()
{
    auto parent = dynamic_cast<QWidget *>(this->parent());
    if (parent == nullptr) {
        return;
    }
    move(QPoint((parent->geometry().size().width() - this->width()) / 2, (parent->geometry().size().height() - this->height()) / 2));
}

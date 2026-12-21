#include "page_label_widget.h"

#include <QApplication>
#include <QFontMetrics>
#include <QLabel>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScreen>
#include <QVBoxLayout>

PageLabelWidget::PageLabelWidget(QWidget *parent)
    : QWidget(parent)
{
    animation = new QPropertyAnimation(this, "pos");
    animation->setDuration(150);

    QScreen *screen = parent != nullptr ? parent->window()->screen() : nullptr;
    if (screen == nullptr) {
        screen = QApplication::screens().constFirst();
    }

    int verticalRes = screen != nullptr ? screen->size().height() : 600;

    auto layout = new QVBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    textLabel = new QLabel(this);
    textLabel->setObjectName(QStringLiteral("pageInfoText"));
    textLabel->setAlignment(Qt::AlignVCenter | Qt::AlignHCenter);
    textLabel->setWordWrap(false); // Wrapping needs to be disabled, we need to show all the text in one line

    // The page's file name, under the page number. Hidden until a source that
    // names its pages sets one.
    fileLabel = new QLabel(this);
    fileLabel->setObjectName(QStringLiteral("pageInfoFile"));
    fileLabel->setAlignment(Qt::AlignVCenter | Qt::AlignHCenter);
    fileLabel->setWordWrap(false);
    fileLabel->hide();

    int contentMargin = 0;
    if (verticalRes <= 1024) {
        fontSizePx = 12;
        contentMargin = 12;
    } else if (verticalRes <= 1200) {
        fontSizePx = 16;
        contentMargin = 16;
    } else {
        fontSizePx = 20;
        contentMargin = 20;
    }

    setContentsMargins(contentMargin * 2.3, contentMargin / 2.3, contentMargin * 2.3, contentMargin / 2.3);

    // Instead of fixed size, allow dynamic sizing
    textLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    fileLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    layout->addWidget(textLabel, 0, Qt::AlignCenter);
    layout->addWidget(fileLabel, 0, Qt::AlignCenter);
    setLayout(layout);

    adjustSize(); // Resize to fit content

    if (parent != nullptr) {
        animation->setEndValue(QPoint(anchorX(parent), -this->height()));
        move(QPoint(anchorX(parent), -this->height()));
    } else {
        animation->setEndValue(QPoint(0, -this->height()));
    }

    initTheme(this);
}

void PageLabelWidget::setAnchor(Anchor newAnchor)
{
    if (labelAnchor == newAnchor) {
        return;
    }

    labelAnchor = newAnchor;
    updatePosition();
}

PageLabelWidget::Anchor PageLabelWidget::anchor() const
{
    return labelAnchor;
}

int PageLabelWidget::anchorX(const QWidget *parent) const
{
    if (parent == nullptr) {
        return 0;
    }

    // The left anchor wants the label against the left edge; the right one keeps it against
    // the right edge as the reader has always shown it.
    return labelAnchor == Anchor::Left ? 0 : parent->width() - width();
}

void PageLabelWidget::show()
{
    if (this->pos().y() <= 0 && animation->state() != QPropertyAnimation::Running) {
        auto parent = dynamic_cast<QWidget *>(this->parent());
        if (parent == nullptr) {
            return;
        }

        QWidget::show();
        // connect(animation,SIGNAL(finished()),this,SLOT(QWidget::hide()));
        animation->disconnect();

        const int x = anchorX(parent);
        animation->setStartValue(QPoint(x, -this->height()));
        animation->setEndValue(QPoint(x, 0));
        animation->start();
    }
}

void PageLabelWidget::hide()
{
    if (this->pos().y() >= 0 && animation->state() != QPropertyAnimation::Running) {
        auto parent = dynamic_cast<QWidget *>(this->parent());
        if (parent == nullptr) {
            return;
        }
        // connect(animation,SIGNAL(finished()),this,SLOT(setHidden()));
        const int x = anchorX(parent);
        animation->setStartValue(QPoint(x, 0));
        animation->setEndValue(QPoint(x, -this->height()));
        animation->start();
    }
}

void PageLabelWidget::setText(const QString &text)
{
    textLabel->setText(text);
}

void PageLabelWidget::setFileText(const QString &text)
{
    fileText = text;
    updateFileText();
}

void PageLabelWidget::updateFileText()
{
    // The label is one unwrapped line: a long archive entry would grow over the
    // page. Elide the middle instead, at a share of the window that leaves the
    // artwork readable.
    const QWidget *p = parentWidget();
    const int maxWidth = p != nullptr && p->width() > 0 ? qMax(160, int(p->width() * 0.55)) : 600;
    const QString shown = fileText.isEmpty()
            ? QString()
            : QFontMetrics(fileLabel->font()).elidedText(fileText, Qt::ElideMiddle, maxWidth);
    fileLabel->setText(shown);
    fileLabel->setVisible(!shown.isEmpty());
    adjustSize();
}

void PageLabelWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);

    painter.fillRect(rect(), infoBackgroundColor);
}

void PageLabelWidget::updatePosition()
{
    auto parent = dynamic_cast<QWidget *>(this->parent());
    if (parent == nullptr) {
        return;
    }

    animation->stop();
    const int x = anchorX(parent);
    if (animation->endValue().toPoint().y() == 0)
        move(QPoint(x, 0));
    else
        move(QPoint(x, -this->height()));
}

void PageLabelWidget::applyTheme(const Theme &theme)
{
    const auto viewerTheme = theme.viewer;

    infoBackgroundColor = viewerTheme.infoBackgroundColor;

    // One style for both lines: the second line is the same label, not a
    // smaller caption of its own.
    setStyleSheet(viewerTheme.infoLabelQSS.arg(fontSizePx));

    update();
}

#include "pair_page_view.h"

#include <QPainter>
#include <QPainterPath>

namespace YACReader {
namespace PageEdit {
namespace {

constexpr int kMargin = 12;

} // namespace

PairPageView::PairPageView(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("pairPageView"));
    setMinimumSize(240, 320);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    initTheme(this);
}

void PairPageView::setPage(const QImage &page)
{
    mode = Mode::Page;
    image = page;
    title.clear();
    detail.clear();
    update();
}

void PairPageView::setMissing(int count, int first, int last)
{
    mode = Mode::Missing;
    image = QImage();
    if (count == 1) {
        title = tr("1 page is missing here");
        detail = tr("Page %1 of the original").arg(first + 1);
    } else {
        title = tr("%1 pages are missing here").arg(count);
        detail = tr("Pages %1–%2 of the original").arg(first + 1).arg(last + 1);
    }
    update();
}

void PairPageView::setExtra(int count, int first, int last)
{
    mode = Mode::Extra;
    image = QImage();
    if (count == 1) {
        title = tr("This page has no counterpart in the original");
        detail = tr("Page %1 of the copy").arg(first + 1);
    } else {
        title = tr("%1 pages have no counterpart in the original").arg(count);
        detail = tr("Pages %1–%2 of the copy").arg(first + 1).arg(last + 1);
    }
    update();
}

void PairPageView::setFailure(const QString &text)
{
    mode = Mode::Failure;
    image = QImage();
    title = text;
    detail.clear();
    update();
}

void PairPageView::setEmpty(const QString &text)
{
    mode = Mode::Empty;
    image = QImage();
    title = text;
    detail.clear();
    update();
}

QRect PairPageView::fittedRect() const
{
    if (image.isNull()) {
        return { };
    }

    const QSize available = size() - QSize(2 * kMargin, 2 * kMargin);
    QSize target = image.size();
    if (target.width() > available.width() || target.height() > available.height()) {
        target.scale(available, Qt::KeepAspectRatio);
    }
    return QRect(QPoint((width() - target.width()) / 2, (height() - target.height()) / 2), target);
}

void PairPageView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), pageBackground);

    if (mode == Mode::Page && !image.isNull()) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(fittedRect(), image);
        return;
    }

    if (title.isEmpty()) {
        return;
    }

    // A dashed box where the page would be: the eye finds the hole in the walk
    // without reading the text first.
    const QRect box = rect().adjusted(24, 24, -24, -24);
    QPen pen(pageText, 1.5, Qt::DashLine);
    pen.setDashPattern({ 5, 5 });
    painter.setPen(pen);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.drawRoundedRect(box, 8, 8);

    QFont titleFont = painter.font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.15);
    titleFont.setBold(true);
    painter.setFont(titleFont);
    painter.setPen(pageText);

    QRect textRect = box.adjusted(16, 16, -16, -16);
    const QFontMetrics titleMetrics(titleFont);
    const int titleHeight = titleMetrics.boundingRect(textRect, Qt::AlignCenter | Qt::TextWordWrap, title).height();
    QFont detailFont = painter.font();
    detailFont.setBold(false);
    detailFont.setPointSizeF(detailFont.pointSizeF() * 0.85);
    const QFontMetrics detailMetrics(detailFont);
    const int detailHeight = detail.isEmpty() ? 0 : detailMetrics.boundingRect(textRect, Qt::AlignCenter | Qt::TextWordWrap, detail).height();
    const int gap = detail.isEmpty() ? 0 : 8;
    const int total = titleHeight + gap + detailHeight;

    QRect titleRect(textRect.left(), textRect.center().y() - total / 2, textRect.width(), titleHeight);
    painter.drawText(titleRect, Qt::AlignCenter | Qt::TextWordWrap, title);

    if (!detail.isEmpty()) {
        painter.setFont(detailFont);
        QRect detailRect(textRect.left(), titleRect.bottom() + gap, textRect.width(), detailHeight);
        painter.drawText(detailRect, Qt::AlignCenter | Qt::TextWordWrap, detail);
    }
}

void PairPageView::applyTheme(const Theme &theme)
{
    pageBackground = theme.viewer.defaultBackgroundColor;
    pageText = theme.viewer.defaultTextColor;
    update();
}

} // namespace PageEdit
} // namespace YACReader

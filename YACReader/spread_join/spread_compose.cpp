#include "spread_compose.h"

#include <QPainter>
#include <QRect>
#include <QSize>

namespace SpreadJoin {
namespace {

// The part of one page that survives the inner paper margin. Expressed in the
// page as the reader holds it, that is, already rotated.
QRect sourceRectFor(const QImage &image, bool first, int trim, int rotation)
{
    const QRect whole(QPoint(0, 0), image.size());
    if (trim <= 0) {
        return whole;
    }

    const bool rotated = rotation == 90 || rotation == 270;
    const QSize size = image.size();
    const int width = qMax(1, size.width() - (rotated ? 0 : trim));
    const int height = qMax(1, size.height() - (rotated ? trim : 0));
    switch (rotation) {
    case 0:
        return first ? QRect(0, 0, width, height) : QRect(trim, 0, width, height);
    case 180:
        return first ? QRect(trim, 0, width, height) : QRect(0, 0, width, height);
    case 90:
        return first ? QRect(0, 0, width, height) : QRect(0, trim, width, height);
    case 270:
        return first ? QRect(0, trim, width, height) : QRect(0, 0, width, height);
    default:
        return whole;
    }
}

} // namespace

QImage composeSpread(const QImage &pageA, const QImage &pageB, int rotation,
                     bool pageAOnLeft, int trimA, int trimB, int overlap,
                     qreal *seamRatio, Qt::Orientation *seamOrientation)
{
    // trimA / trimB are the inner-edge margins of A and B. Which page sits on
    // the left decides what is trimmed where: the left page gives up its far
    // edge, the right page its near edge, whichever way round A and B are. The
    // shared strip is dropped once, from the page further along the canvas
    // axis.
    const int leftTrim = pageAOnLeft ? trimA : trimB;
    const int rightTrim = pageAOnLeft ? trimB : trimA;
    QRect leftSource = sourceRectFor(pageAOnLeft ? pageA : pageB, true, leftTrim, rotation);
    QRect rightSource = sourceRectFor(pageAOnLeft ? pageB : pageA, false, rightTrim, rotation);

    // The page placed further along the canvas axis after the rotation gives up
    // the shared strip: the other one keeps it, so it is drawn once. In buffer
    // coordinates the seam side of that page is always its left (rotations 0 and
    // 180) or its top (90 and 270).
    if (overlap > 0) {
        QRect &secondSource = (rotation == 0 || rotation == 90) ? rightSource : leftSource;
        switch (rotation) {
        case 0:
        case 180: {
            const int cropped = qMin(overlap, qMax(0, secondSource.width() - 1));
            secondSource.setLeft(secondSource.left() + cropped);
            break;
        }
        case 90:
        case 270: {
            const int cropped = qMin(overlap, qMax(0, secondSource.height() - 1));
            secondSource.setTop(secondSource.top() + cropped);
            break;
        }
        default:
            break;
        }
    }

    QPoint leftPage(0, 0);
    QPoint rightPage(0, 0);
    QSize leftSize = leftSource.size();
    QSize rightSize = rightSource.size();
    int totalWidth = 0;
    int totalHeight = 0;
    switch (rotation) {
    case 0:
        totalHeight = qMax(leftSize.height(), rightSize.height());
        leftSize.scale(leftSize.width(), totalHeight, Qt::KeepAspectRatioByExpanding);
        rightSize.scale(rightSize.width(), totalHeight, Qt::KeepAspectRatioByExpanding);
        totalWidth = leftSize.width() + rightSize.width();
        rightPage.setX(leftSize.width());
        break;
    case 90:
        totalWidth = qMax(leftSize.width(), rightSize.width());
        leftSize.scale(totalWidth, leftSize.height(), Qt::KeepAspectRatioByExpanding);
        rightSize.scale(totalWidth, rightSize.height(), Qt::KeepAspectRatioByExpanding);
        totalHeight = leftSize.height() + rightSize.height();
        rightPage.setY(leftSize.height());
        break;
    case 180:
        totalHeight = qMax(leftSize.height(), rightSize.height());
        leftSize.scale(leftSize.width(), totalHeight, Qt::KeepAspectRatioByExpanding);
        rightSize.scale(rightSize.width(), totalHeight, Qt::KeepAspectRatioByExpanding);
        totalWidth = leftSize.width() + rightSize.width();
        leftPage.setX(rightSize.width());
        break;
    case 270:
        totalWidth = qMax(leftSize.width(), rightSize.width());
        leftSize.scale(totalWidth, leftSize.height(), Qt::KeepAspectRatioByExpanding);
        rightSize.scale(totalWidth, rightSize.height(), Qt::KeepAspectRatioByExpanding);
        totalHeight = leftSize.height() + rightSize.height();
        leftPage.setY(rightSize.height());
        break;
    default:
        return QImage();
    }

    const QImage &leftImage = pageAOnLeft ? pageA : pageB;
    const QImage &rightImage = pageAOnLeft ? pageB : pageA;

    QImage page(totalWidth, totalHeight, QImage::Format_ARGB32_Premultiplied);
    page.fill(Qt::transparent);
    if (page.isNull()) {
        return page;
    }

    QPainter painter(&page);
    painter.drawImage(QRect(leftPage, leftSize), leftImage, leftSource);
    painter.drawImage(QRect(rightPage, rightSize), rightImage, rightSource);
    painter.end();

    const bool verticalSeam = rotation == 0 || rotation == 180;
    if (seamRatio != nullptr) {
        const int seamPosition = verticalSeam ? qMax(leftPage.x(), rightPage.x()) : qMax(leftPage.y(), rightPage.y());
        *seamRatio = static_cast<qreal>(seamPosition) / (verticalSeam ? totalWidth : totalHeight);
    }
    if (seamOrientation != nullptr) {
        *seamOrientation = verticalSeam ? Qt::Vertical : Qt::Horizontal;
    }
    return page;
}

} // namespace SpreadJoin

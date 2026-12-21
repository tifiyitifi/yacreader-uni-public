#include "webtoon_slice_image.h"

#include <QPainter>

#include <cmath>

namespace Webtoon {

qreal recognisedScale(int width, int height, qint64 maxPixels)
{
    if (width <= 0 || height <= 0 || maxPixels <= 0) {
        return 1.0;
    }
    const qint64 pixels = qint64(width) * height;
    if (pixels <= maxPixels) {
        return 1.0;
    }
    return std::sqrt(qreal(maxPixels) / qreal(pixels));
}

QImage boundedForRecognition(const QImage &image, qint64 maxPixels)
{
    if (image.isNull()) {
        return image;
    }
    const qreal scale = recognisedScale(image.width(), image.height(), maxPixels);
    if (scale >= 1.0) {
        return image;
    }
    return image.scaled(qMax(1, qRound(image.width() * scale)),
                        qMax(1, qRound(image.height() * scale)),
                        Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QImage composeUprightSlice(const QVector<Slice> &bands,
                           const std::function<QImage(int sourcePage)> &pageImage,
                           QString *error, qint64 maxPixels)
{
    if (error != nullptr) {
        error->clear();
    }
    if (bands.isEmpty() || !pageImage) {
        if (error != nullptr) {
            *error = QStringLiteral("the slice has no bands");
        }
        return QImage();
    }

    // The pages are held only while the slice is composed: these are references
    // to the render's decoded cache, not copies, and asking twice would decode a
    // page a second time.
    QVector<QImage> pages;
    QVector<QRect> crops;
    pages.reserve(bands.size());
    crops.reserve(bands.size());
    int width = 1;
    qint64 height = 0;
    for (const Slice &band : bands) {
        const QImage page = pageImage(band.sourcePage);
        if (page.isNull()) {
            if (error != nullptr) {
                *error = QStringLiteral("page %1 is not available").arg(band.sourcePage);
            }
            return QImage();
        }
        const int top = qBound(0, band.top, page.height() - 1);
        const int bottom = qBound(top + 1, band.bottom, page.height());
        crops.append(QRect(0, top, page.width(), bottom - top));
        pages.append(page);
        width = qMax(width, page.width());
        height += bottom - top;
    }

    // The bound is applied while each band is copied out, so the strip at its
    // stored size is never allocated.
    const qreal scale = recognisedScale(width, height, maxPixels);
    QVector<QSize> sizes;
    sizes.reserve(crops.size());
    int composedHeight = 0;
    for (const QRect &crop : crops) {
        const QSize size(qMax(1, qRound(crop.width() * scale)),
                         qMax(1, qRound(crop.height() * scale)));
        sizes.append(size);
        composedHeight += size.height();
    }

    if (sizes.size() == 1) {
        QImage part = pages.first().copy(crops.first());
        if (part.size() != sizes.first()) {
            part = part.scaled(sizes.first(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        return part;
    }

    QImage composed(width, composedHeight, QImage::Format_ARGB32_Premultiplied);
    composed.fill(Qt::transparent);
    QPainter painter(&composed);
    int y = 0;
    for (int index = 0; index < crops.size(); ++index) {
        QImage part = pages.at(index).copy(crops.at(index));
        if (part.size() != sizes.at(index)) {
            part = part.scaled(sizes.at(index), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        painter.drawImage(0, y, part);
        y += part.height();
    }
    painter.end();
    return composed;
}

} // namespace Webtoon

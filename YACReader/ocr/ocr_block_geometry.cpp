#include "ocr_block_geometry.h"

namespace Ocr {
namespace {

// QImage::transformed() puts the transformed picture at the origin, moving it
// by the top-left of the mapped rectangle. This is that shift for the upright
// crop, so a crop point can be put back on the displayed page.
QPoint cropOriginShift(const CropMapping &mapping)
{
    return mapping.display.inverted()
            .mapRect(QRect(QPoint(0, 0), mapping.displayedCrop.size()))
            .topLeft();
}

} // namespace

QRectF CropMapping::cropToDisplayed(const QRectF &rect) const
{
    if (!isValid() || rect.isEmpty()) {
        return QRectF();
    }
    const QPoint shift = cropOriginShift(*this);
    return display.mapRect(rect.translated(QPointF(shift))).translated(QPointF(displayedCrop.topLeft()));
}

QRectF CropMapping::displayedToCrop(const QRectF &rect) const
{
    if (!isValid() || rect.isEmpty()) {
        return QRectF();
    }
    const QPoint shift = cropOriginShift(*this);
    return display.inverted()
            .mapRect(rect.translated(-displayedCrop.topLeft()))
            .translated(-QPointF(shift));
}

QRectF displayedToViewport(const QRectF &displayedRect, const QRect &contentRect,
                           const QSize &imageSize)
{
    if (displayedRect.isEmpty() || contentRect.isEmpty() || imageSize.isEmpty()) {
        return QRectF();
    }
    const double scaleX = static_cast<double>(contentRect.width()) / imageSize.width();
    const double scaleY = static_cast<double>(contentRect.height()) / imageSize.height();
    return QRectF(contentRect.x() + displayedRect.x() * scaleX,
                  contentRect.y() + displayedRect.y() * scaleY,
                  displayedRect.width() * scaleX,
                  displayedRect.height() * scaleY);
}

Reuse reuseRecognizedBlocks(const CropMapping &mapping, const QVector<Block> &blocks,
                            const QRect &selectionDisplayed, QVector<Block> *kept)
{
    if (kept != nullptr) {
        kept->clear();
    }
    if (!mapping.isValid() || selectionDisplayed.isEmpty() || !mapping.displayedCrop.contains(selectionDisplayed)) {
        return Reuse::None;
    }

    const QRectF selection = mapping.displayedToCrop(QRectF(selectionDisplayed));
    for (const Block &block : blocks) {
        const QRectF bounds = block.bounds();
        if (selection.contains(bounds)) {
            if (kept != nullptr) {
                kept->append(block);
            }
        } else if (selection.intersects(bounds)) {
            // Half a line inside is not a line to keep.
            if (kept != nullptr) {
                kept->clear();
            }
            return Reuse::None;
        }
    }
    return Reuse::Kept;
}

} // namespace Ocr

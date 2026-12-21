#include "webtoon_cut_overlay.h"

#include "page_edit_overlay.h"

#include <QContextMenuEvent>
#include <QFontMetrics>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <cmath>
#include <utility>

namespace {

// The line sticks out of the drawing on both sides, so the reader can see that
// it crosses the whole page instead of stopping at an edge. The setting offers
// the same range.
constexpr int kMaxOverhang = 200;

// A marked band is outlined and washed very lightly, so the drawing under it
// stays readable: the reader marks a band to check what the cut hid, and the
// minus badge carries the meaning on a page that is dark itself.
constexpr int kMarkWashAlpha = 20;
constexpr qreal kLineWidth = 2.0;
constexpr qreal kAutomaticLineWidth = 1.0;
constexpr qreal kBadgeMaxDiameter = 44.0;
constexpr qreal kBadgeMinDiameter = 12.0;

// The seam between two file pages of one joined slice: a long dash whose core
// follows the interface theme, with a thin casing in the opposite colour so the
// line reads on white paper and on a dark drawing alike.
constexpr qreal kSeamCasingWidth = 3.0;
constexpr qreal kSeamCoreWidth = 1.0;
constexpr int kSeamLabelPixelSize = 11;
constexpr int kSeamLabelMargin = 4;

} // namespace

WebtoonCutOverlay::WebtoonCutOverlay(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("webtoonCutOverlay"));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::CrossCursor);
}

void WebtoonCutOverlay::setPage(qint32 page, qint32 pageHeight)
{
    currentPage = page;
    pageRows = qMax(0, pageHeight);
    if (currentRegion.page != page) {
        currentRegion = CurrentRegion();
    }
    update();
}

void WebtoonCutOverlay::setRowWindow(qint32 firstRow, qreal pixelsPerRow)
{
    rowWindowFirst = firstRow;
    rowScale = qMax(0.0001, pixelsPerRow);
    update();
}

void WebtoonCutOverlay::setRegions(const QVector<Webtoon::CutRegion> &regions)
{
    pageRegions = regions;
    update();
}

void WebtoonCutOverlay::setCompressedRanges(int page, const QVector<QPair<int, int>> &ranges)
{
    compressedPage = page;
    compressedRanges = ranges;
    update();
}

void WebtoonCutOverlay::setLines(const QVector<int> &automaticRows, const QVector<int> &disabledRows,
                                 const QVector<int> &userRows)
{
    automaticLines = automaticRows;
    disabledLines = disabledRows;
    userLines = userRows;
    if (selectedRow >= 0 && !automaticLines.contains(selectedRow) && !disabledLines.contains(selectedRow) &&
        !userLines.contains(selectedRow)) {
        selectedRow = -1;
    }
    update();
}

void WebtoonCutOverlay::setFrozenImage(const QPixmap &image, const QRect &source)
{
    frozen = image;
    frozenArea = source;
    update();
}

void WebtoonCutOverlay::clearFrozenImage()
{
    frozen = QPixmap();
    frozenArea = QRect();
    update();
}

void WebtoonCutOverlay::setSelectedLine(qint32 page, int row)
{
    // The viewer routes the selection to every band of the page. A row outside
    // this band's window is not on its widget: taking it would paint the casing
    // and the handles against the band's edge, which reads as extra lines.
    const int wanted = row > 0 && page == currentPage && pageRows > 0 && rowInWindow(row) ? row : -1;
    if (selectedRow == wanted) {
        return;
    }
    selectedRow = wanted;
    update();
}

void WebtoonCutOverlay::clearSelection()
{
    if (selectedRow < 0) {
        return;
    }
    selectedRow = -1;
    update();
}

void WebtoonCutOverlay::setRegionPickEnabled(bool enabled)
{
    regionPick = enabled;
}

void WebtoonCutOverlay::setCurrentRegion(qint32 page, int top, int bottom)
{
    if (bottom <= top || page != currentPage) {
        page = -1;
        top = 0;
        bottom = 0;
    }
    if (currentRegion.page == page && currentRegion.top == top && currentRegion.bottom == bottom) {
        return;
    }
    currentRegion.page = page;
    currentRegion.top = top;
    currentRegion.bottom = bottom;
    update();
}

bool WebtoonCutOverlay::hoveredRegion(int *page, int *top, int *bottom) const
{
    if (hoveredRow < 0 || pageRows <= 0) {
        return false;
    }
    const Webtoon::CutRegion *region = regionUnder(hoveredRow);
    if (region == nullptr) {
        return false;
    }
    if (page != nullptr) {
        *page = int(region->page);
    }
    if (top != nullptr) {
        *top = int(region->top);
    }
    if (bottom != nullptr) {
        *bottom = int(region->bottom);
    }
    return true;
}

void WebtoonCutOverlay::setDrawingEnabled(bool enabled)
{
    if (drawingEnabled == enabled) {
        return;
    }
    drawingEnabled = enabled;
    if (!drawingEnabled) {
        cancelPreview();
        clearSelection();
        movingLine = false;
        movingRow = -1;
    }
    update();
}

void WebtoonCutOverlay::setOverhang(int pixels)
{
    lineOverhang = qBound(0, pixels, kMaxOverhang);
    update();
}

void WebtoonCutOverlay::setFrameEdges(bool top, bool bottom, bool left, bool right)
{
    if (drawFrameTop == top && drawFrameBottom == bottom && drawFrameLeft == left && drawFrameRight == right) {
        return;
    }
    drawFrameTop = top;
    drawFrameBottom = bottom;
    drawFrameLeft = left;
    drawFrameRight = right;
    update();
}

void WebtoonCutOverlay::setSeam(const QString &label)
{
    if (seamText == label) {
        return;
    }
    seamText = label;
    update();
}

void WebtoonCutOverlay::clearSeam()
{
    if (seamText.isEmpty()) {
        return;
    }
    seamText.clear();
    update();
}

qreal WebtoonCutOverlay::seamY() const
{
    if (seamText.isEmpty() || pageRows <= 0) {
        return -1.0;
    }
    const QRect area = pageRect();
    if (area.isEmpty()) {
        return -1.0;
    }
    // One pixel inside the bottom edge, so the line is not half clipped by the
    // widget and the band below does not paint a second one over it.
    return area.height() >= 4 ? qreal(area.bottom()) - 1.0 : qreal(area.center().y());
}

void WebtoonCutOverlay::setFocusClickGuard(bool armed)
{
    focusClickArmed = armed;
}

void WebtoonCutOverlay::setCutColor(const QColor &color)
{
    lineColor = color;
    update();
}

void WebtoonCutOverlay::setRemovalColor(const QColor &color)
{
    removal = color;
    update();
}

void WebtoonCutOverlay::setAutomaticColor(const QColor &color)
{
    automatic = color;
    update();
}

void WebtoonCutOverlay::setDisabledColor(const QColor &color)
{
    disabled = color;
    update();
}

QRect WebtoonCutOverlay::pageRect() const
{
    return QRect(lineOverhang, 0, qMax(0, width() - 2 * lineOverhang), height());
}

QLineF WebtoonCutOverlay::lineForRow(int row) const
{
    const qreal y = yForRow(row);
    return QLineF(0.0, y, width(), y);
}

QRectF WebtoonCutOverlay::regionRect(const Webtoon::CutRegion &region) const
{
    if (region.page != currentPage || region.bottom <= region.top) {
        return { };
    }
    const int lastVisible = rowWindowFirst + visibleRows();
    const int top = qMax(int(region.top), int(rowWindowFirst));
    const int bottom = qMin(int(region.bottom), lastVisible);
    if (bottom <= top) {
        return { };
    }
    const QRect area = pageRect();
    const qreal topY = yForRow(top);
    return QRectF(area.left(), topY, area.width(), yForRow(bottom) - topY);
}

int WebtoonCutOverlay::rowAt(qreal y) const
{
    return int(rowWindowFirst) + qRound(y / rowScale);
}

qreal WebtoonCutOverlay::yForRow(int row) const
{
    return (row - rowWindowFirst) * rowScale;
}

void WebtoonCutOverlay::cancelPreview()
{
    if (pending < 0 && !pressed && !dragged) {
        return;
    }
    pressed = false;
    dragged = false;
    pending = -1;
    movingLine = false;
    movingRow = -1;
    update();
}

void WebtoonCutOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    const QRect area = pageRect();
    if (area.isEmpty() || pageRows <= 0) {
        return;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // The frozen page of the drawing session. It is the page the reader entered
    // on, so adding a line does not make the image below shrink and jump. A
    // joined page is one image shown through two overlays, each asking for its
    // own band of it.
    if (!frozen.isNull()) {
        if (frozenArea.isNull()) {
            painter.drawPixmap(area, frozen);
        } else {
            painter.drawPixmap(area, frozen, frozenArea);
        }
    }

    // The blank bands the automatic cut compressed, on this page. They are the
    // machine's data: the same badge a band the reader dropped carries, in grey,
    // because the shape says "hidden" and the colour says who hid it. The
    // reader's own dropped ranges are painted after them, so a red minus is
    // never hidden under a grey one.
    if (compressedPage == currentPage && !compressedRanges.isEmpty()) {
        for (const QPair<int, int> &gap : std::as_const(compressedRanges)) {
            Webtoon::CutRegion compressedRange;
            compressedRange.page = currentPage;
            compressedRange.top = gap.first;
            compressedRange.bottom = gap.second;
            const QRectF rangeArea = regionRect(compressedRange);
            if (rangeArea.isEmpty()) {
                continue;
            }
            QColor wash = disabled;
            wash.setAlpha(kMarkWashAlpha);
            painter.fillRect(rangeArea, wash);
            painter.setPen(QPen(disabled, 1.0, Qt::DashLine));
            painter.drawRect(rangeArea.adjusted(0.5, 0.5, -0.5, -0.5));
            const qreal diameter = qBound(kBadgeMinDiameter, qMin(rangeArea.width() * 0.3, rangeArea.height() * 0.6),
                                          kBadgeMaxDiameter);
            if (diameter < kBadgeMinDiameter) {
                continue;
            }
            const QPointF centre = rangeArea.center();
            const QRectF circle(centre.x() - diameter / 2.0, centre.y() - diameter / 2.0, diameter, diameter);
            YACReader::PageEdit::drawMarkBadge(painter, circle, disabled);
        }
    }

    // What the reader dropped, under the lines.
    for (const Webtoon::CutRegion &region : std::as_const(pageRegions)) {
        if (!region.discarded || region.page != currentPage) {
            continue;
        }
        const QRectF regionArea = regionRect(region);
        if (regionArea.isEmpty()) {
            continue;
        }
        QColor wash = removal;
        wash.setAlpha(kMarkWashAlpha);
        painter.fillRect(regionArea, wash);
        painter.setPen(QPen(removal, 1.0, Qt::DashLine));
        painter.drawRect(regionArea.adjusted(0.5, 0.5, -0.5, -0.5));

        const qreal diameter = qBound(kBadgeMinDiameter, qMin(regionArea.width() * 0.3, regionArea.height() * 0.6),
                                      kBadgeMaxDiameter);
        if (diameter < kBadgeMinDiameter) {
            continue;
        }
        const QPointF centre = regionArea.center();
        const QRectF circle(centre.x() - diameter / 2.0, centre.y() - diameter / 2.0, diameter, diameter);
        YACReader::PageEdit::drawMarkBadge(painter, circle, removal);
    }

    // The region the cut session is on. The whole page shows many regions at
    // once; this outline is what tells the reader which one the panel, the strip
    // and the sliced page will use.
    if (drawingEnabled && currentRegion.page == currentPage && currentRegion.bottom > currentRegion.top) {
        Webtoon::CutRegion marked;
        marked.page = currentRegion.page;
        marked.top = currentRegion.top;
        marked.bottom = currentRegion.bottom;
        const QRectF markedArea = regionRect(marked);
        if (!markedArea.isEmpty()) {
            QColor tint = lineColor;
            tint.setAlpha(28);
            painter.fillRect(markedArea, tint);
            QColor edge = lineColor;
            edge.setAlpha(190);
            QPen pen(edge, 1.0, Qt::DashLine);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(markedArea.adjusted(0.5, 0.5, -0.5, -0.5));
        }
    }

    // The lines of the page, by kind. Automatic cuts are neutral, the ones the
    // reader disabled are grey, and the reader's own are the accent colour.
    const auto drawLine = [&painter, this](int row, const QColor &color, qreal penWidth, Qt::PenStyle style) {
        if (row <= 0 || row >= pageRows) {
            return;
        }
        const qreal y = yForRow(row);
        if (y < -1.0 || y > height() + 1.0) {
            return;
        }
        // The rows at the top and the bottom of the slice sit on the edge of
        // the widget. A two-pixel pen there loses half its width, and the bottom
        // edge loses all of it, so the one cut line the reader has on screen
        // looked like no mark at all. Keep it inside, where its whole width
        // paints.
        const qreal paintedY = height() >= 4 ? qBound(1.0, y, qreal(height() - 2)) : y;
        painter.setPen(QPen(color, penWidth, style));
        painter.drawLine(QLineF(0.0, paintedY, width(), paintedY));
    };
    for (const int row : std::as_const(automaticLines)) {
        drawLine(row, automatic, kAutomaticLineWidth, Qt::SolidLine);
    }
    for (const int row : std::as_const(disabledLines)) {
        QColor grey = disabled;
        grey.setAlpha(190);
        drawLine(row, grey, kAutomaticLineWidth, Qt::DashLine);
    }
    for (const int row : std::as_const(userLines)) {
        drawLine(row, lineColor, kLineWidth, Qt::SolidLine);
    }
    // A selection made while the overlay held the row survives a row window
    // that moves to another band; it is drawn only by the band that holds it.
    if (selectedRow > 0 && rowInWindow(selectedRow)) {
        // The selection is a shape, not a thicker line: a casing in the opposite
        // of the drawing's tone, then the line's own colour, and a handle at each
        // end in the margins (W91, 0046).
        const qreal y = height() >= 4 ? qBound(1.0, yForRow(selectedRow), qreal(height() - 2)) : yForRow(selectedRow);
        const QColor casing = contrastAgainstRow(selectedRow);
        painter.setPen(QPen(casing, 7.0, Qt::SolidLine));
        painter.drawLine(QLineF(0.0, y, width(), y));
        painter.setPen(QPen(isUserLine(selectedRow) ? lineColor : automatic, kLineWidth, Qt::SolidLine));
        painter.drawLine(QLineF(0.0, y, width(), y));

        const qreal radius = 4.0;
        const qreal handleX = qBound<qreal>(radius + 2.0, lineOverhang > 0 ? lineOverhang / 2.0 : 6.0,
                                            qMax(radius + 2.0, width() / 2.0));
        const qreal handleY = qBound(radius + 2.0, y, qMax(radius + 2.0, height() - radius - 2.0));
        painter.setPen(Qt::NoPen);
        for (const qreal x : { handleX, width() - handleX }) {
            painter.setBrush(casing);
            painter.drawEllipse(QPointF(x, handleY), radius + 1.5, radius + 1.5);
            painter.setBrush(lineColor);
            painter.drawEllipse(QPointF(x, handleY), radius, radius);
        }
        painter.setBrush(Qt::NoBrush);
    }

    // The line being dragged follows the pointer until the reader lets go. It
    // uses the same inner clamp as the stored lines: a line dropped on the top
    // or bottom row must be visible while it is being chosen too.
    if (pending >= 0) {
        QColor preview = movingLine ? automatic : lineColor;
        preview.setAlpha(220);
        const qreal y = height() >= 4 ? qBound(1.0, yForRow(pending), qreal(height() - 2)) : yForRow(pending);
        painter.setPen(QPen(preview, kLineWidth, Qt::DashLine));
        painter.drawLine(QLineF(0.0, y, width(), y));
    }

    // Where two file pages meet inside a joined slice: the deliberate mark of
    // the junction, with the number of the page above and below it. It belongs
    // to the band above, so the pair is drawn once.
    const qreal seam = seamY();
    if (seam >= 0.0 && drawingEnabled) {
        const bool darkTheme = palette().color(QPalette::Window).lightness() < 128;
        const QColor core = darkTheme ? QColor(255, 255, 255) : QColor(0, 0, 0);
        QColor casing = darkTheme ? QColor(0, 0, 0) : QColor(255, 255, 255);
        casing.setAlpha(215);
        // One absolute dash pattern for both pens: the casing is wider, so its
        // pattern is divided by its width to keep the dashes on top of the core.
        QPen casingPen(casing, kSeamCasingWidth);
        casingPen.setDashPattern({ 6.0 / kSeamCasingWidth, 4.0 / kSeamCasingWidth });
        casingPen.setCapStyle(Qt::FlatCap);
        QPen corePen(core, kSeamCoreWidth);
        corePen.setDashPattern({ 6.0 * kSeamCoreWidth, 4.0 * kSeamCoreWidth });
        corePen.setCapStyle(Qt::FlatCap);
        painter.setPen(casingPen);
        painter.drawLine(QLineF(area.left(), seam, area.right(), seam));
        painter.setPen(corePen);
        painter.drawLine(QLineF(area.left(), seam, area.right(), seam));

        QFont font = painter.font();
        font.setPixelSize(kSeamLabelPixelSize);
        font.setBold(true);
        const QFontMetrics metrics(font);
        const int right = area.right() - kSeamLabelMargin;
        const int left = right - metrics.horizontalAdvance(seamText);
        int top = qRound(seam) - metrics.height() - kSeamLabelMargin;
        if (top < 0) {
            top = qRound(seam) + kSeamLabelMargin;
        }
        QPainterPath text;
        text.addText(QPointF(left, top + metrics.ascent()), font, seamText);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(casing, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(text);
        painter.setPen(Qt::NoPen);
        painter.setBrush(core);
        painter.drawPath(text);
        painter.setBrush(Qt::NoBrush);
    }

    // The page is being edited: a thin frame says so, and it also says where
    // the page ends when the drawing is dark right up to its edge. Each edge can
    // be left out, so a joined slice frames the whole frozen page once.
    if (drawingEnabled) {
        QColor frame = lineColor;
        frame.setAlpha(110);
        painter.setPen(QPen(frame, 1.0));
        painter.setBrush(Qt::NoBrush);
        const QRectF edges = QRectF(area).adjusted(0.5, 0.5, -0.5, -0.5);
        if (drawFrameTop) {
            painter.drawLine(edges.topLeft(), edges.topRight());
        }
        if (drawFrameBottom) {
            painter.drawLine(edges.bottomLeft(), edges.bottomRight());
        }
        if (drawFrameLeft) {
            painter.drawLine(edges.topLeft(), edges.bottomLeft());
        }
        if (drawFrameRight) {
            painter.drawLine(edges.topRight(), edges.bottomRight());
        }
    }
}

void WebtoonCutOverlay::mousePressEvent(QMouseEvent *event)
{
    // Coming back to the reader window: the press that brings the window forward
    // only brings it forward. It must not leave a line where the reader happened
    // to click while reaching for the window.
    if (event->button() == Qt::LeftButton && focusClickArmed) {
        focusClickArmed = false;
        if (QWidget *top = window()) {
            top->activateWindow();
        }
        emit focusGuardUsed();
        event->accept();
        return;
    }
    // The manual cut owns the pointer: even a page it cannot draw on (a joined
    // or turned slice) keeps the press, so the page underneath does not turn
    // while the frozen page is on screen.
    if (!drawingEnabled || event->button() != Qt::LeftButton || pageRows <= 0) {
        event->accept();
        return;
    }
    pressed = true;
    dragged = false;
    pressPosition = event->pos();
    const int row = qBound(0, rowAt(event->pos().y()), pageRows);
    int kind = 0;
    const int line = lineNear(row, &kind);
    movingLine = line >= 0;
    movingRow = line;
    movingKind = kind;
    pending = movingLine ? line : row;
    update();
    event->accept();
}

void WebtoonCutOverlay::mouseMoveEvent(QMouseEvent *event)
{
    if (!pressed) {
        hoveredRow = qBound(0, rowAt(event->pos().y()), pageRows);
        // The page says what can be dragged before the click: a line under the
        // pointer, or a place where a click adds one (W91, 0046).
        setCursor(!drawingEnabled ? Qt::ArrowCursor
                                  : (pageRows > 0 && lineNear(hoveredRow, nullptr) >= 0 ? Qt::SizeVerCursor : Qt::CrossCursor));
        // Accepted on purpose: an ignored move would reach the viewer and open
        // the bottom page flow over the frozen page.
        event->accept();
        return;
    }
    if (!dragged && (event->pos() - pressPosition).manhattanLength() < DragThreshold) {
        event->accept();
        return;
    }
    dragged = true;
    pending = qBound(0, rowAt(event->pos().y()), pageRows);
    update();
    event->accept();
}

void WebtoonCutOverlay::mouseReleaseEvent(QMouseEvent *event)
{
    if (!pressed || event->button() != Qt::LeftButton) {
        event->accept();
        return;
    }

    const bool wasDrag = dragged;
    const int row = qBound(0, rowAt(event->pos().y()), pageRows);
    pressed = false;
    dragged = false;
    pending = -1;
    update();
    event->accept();

    if (movingLine) {
        const int oldRow = movingRow;
        movingLine = false;
        movingRow = -1;
        if (!wasDrag) {
            selectedRow = oldRow;
            emit lineSelected(int(currentPage), oldRow);
            update();
            return;
        }
        if (row != oldRow && row > 0 && row < pageRows) {
            selectedRow = row;
            emit lineMoved(int(currentPage), oldRow, row);
        }
        return;
    }

    if (!wasDrag) {
        // A click is a line: the reader points at the row they want and gets it
        // selected, so it can be dragged or deleted without another step. A row
        // that already has a line, or the page edge, only clears the selection.
        if (canCutAt(row)) {
            selectedRow = row;
            emit cutRequested(int(currentPage), row);
        } else if (selectedRow >= 0) {
            selectedRow = -1;
            emit lineSelected(int(currentPage), -1);
        }
        update();
        return;
    }

    if (!canCutAt(row)) {
        return;
    }
    selectedRow = row;
    emit cutRequested(int(currentPage), row);
}

void WebtoonCutOverlay::contextMenuEvent(QContextMenuEvent *event)
{
    // The left button adds lines, so the right button is where the page's
    // commands are offered. The overlay only reports the row under the pointer:
    // the window owns the actions, so the menu and the tool window say the same
    // thing in the same state. A page that cannot be edited (a turned slice)
    // still asks for the menu: saving and leaving the session are page commands.
    event->accept();
    if (pageRows <= 0) {
        return;
    }

    Webtoon::MenuContext context;
    context.page = currentPage;
    context.row = qBound(0, rowAt(event->pos().y()), pageRows);
    context.drawable = drawingEnabled;

    if (drawingEnabled) {
        int kind = -1;
        const int line = lineNear(context.row, &kind);
        if (line >= 0) {
            context.lineRow = line;
            context.lineKind = kind;
            // The menu acts on the line the pointer is on. Selecting it here is
            // the state a left click leaves, so the panel names the same line.
            setSelectedLine(currentPage, line);
            emit lineSelected(int(currentPage), line);
        }
    }
    if (context.lineKind < 0) {
        if (compressedPage == currentPage) {
            for (const QPair<int, int> &gap : std::as_const(compressedRanges)) {
                if (context.row >= gap.first && context.row < gap.second) {
                    context.onCompressedBand = true;
                    context.compressedTop = gap.first;
                    context.compressedBottom = gap.second;
                    break;
                }
            }
        }
        if (!context.onCompressedBand && (drawingEnabled || regionPick)) {
            if (const Webtoon::CutRegion *region = regionUnder(context.row)) {
                context.onRegion = true;
                context.regionTop = int(region->top);
                context.regionBottom = int(region->bottom);
                context.regionDiscarded = region->discarded;
                context.canSetCurrentRegion = drawingEnabled && regionPick;
            }
        }
    }

    emit contextMenuRequested(context, event->globalPos());
}

void WebtoonCutOverlay::requestRegionToggle(int row)
{
    if (!drawingEnabled || pageRows <= 0) {
        return;
    }
    if (compressedPage == currentPage) {
        for (const QPair<int, int> &gap : std::as_const(compressedRanges)) {
            if (row >= gap.first && row < gap.second) {
                emit compressedToggled(int(currentPage), gap.first, gap.second);
                return;
            }
        }
    }
    const Webtoon::CutRegion *region = regionUnder(qBound(0, row, pageRows));
    if (region != nullptr) {
        emit discardToggled(int(currentPage), int(region->top), int(region->bottom));
    }
}

const Webtoon::CutRegion *WebtoonCutOverlay::regionUnder(int row) const
{
    for (const Webtoon::CutRegion &region : pageRegions) {
        if (region.page == currentPage && region.top <= row && row < region.bottom) {
            return &region;
        }
    }
    return nullptr;
}

bool WebtoonCutOverlay::isUserLine(int row) const
{
    return userLines.contains(row);
}

bool WebtoonCutOverlay::isDisabledLine(int row) const
{
    return disabledLines.contains(row);
}

bool WebtoonCutOverlay::canCutAt(int row) const
{
    if (row <= 0 || row >= pageRows) {
        return false;
    }
    const int tolerance = rowTolerance();
    const auto nearALine = [row, tolerance](const QVector<int> &rows) {
        for (const int line : rows) {
            if (qAbs(row - line) <= tolerance) {
                return true;
            }
        }
        return false;
    };
    return !nearALine(automaticLines) && !nearALine(disabledLines) && !nearALine(userLines);
}

int WebtoonCutOverlay::lineNear(int row, int *kind) const
{
    const int tolerance = rowTolerance();
    int best = -1;
    int bestDistance = tolerance + 1;
    int bestKind = 0;
    const auto consider = [&](const QVector<int> &rows, int lineKind) {
        for (const int line : rows) {
            const int distance = qAbs(row - line);
            if (distance < bestDistance || (distance == bestDistance && lineKind > bestKind)) {
                best = line;
                bestDistance = distance;
                bestKind = lineKind;
            }
        }
    };
    consider(automaticLines, 0);
    consider(disabledLines, 1);
    consider(userLines, 2);
    if (kind != nullptr) {
        *kind = bestKind;
    }
    return best;
}

int WebtoonCutOverlay::rowTolerance() const
{
    // A click within four screen pixels of a line still means that line, at any
    // zoom. At least one row, so a heavily zoomed-out page keeps a hit area.
    return qMax(1, qRound(4.0 / rowScale));
}

QColor WebtoonCutOverlay::contrastAgainstRow(int row) const
{
    const qint64 key = (qint64(row) << 32) ^ frozen.cacheKey();
    if (toneKey == key) {
        return selectedCasing;
    }
    toneKey = key;
    const bool darkTheme = palette().color(QPalette::Window).lightness() < 128;
    const QColor darkCasing(0, 0, 0, 235);
    const QColor lightCasing(255, 255, 255, 235);
    const QColor fallback = darkTheme ? lightCasing : darkCasing;
    const QRect area = pageRect();
    if (frozen.isNull() || pageRows <= 0 || row <= 0 || area.isEmpty()) {
        selectedCasing = fallback;
        return selectedCasing;
    }

    const QImage image = frozen.toImage();
    const QRect source = frozenArea.isNull() ? image.rect() : frozenArea;
    if (source.isEmpty()) {
        selectedCasing = fallback;
        return selectedCasing;
    }
    const int sy = source.y() + qBound(0, int((yForRow(row) - area.y()) * source.height() / qMax(1, area.height())), source.height() - 1);
    quint64 sum = 0;
    int samples = 0;
    for (int step = 1; step <= 8; ++step) {
        const int sx = source.x() + source.width() * step / 9;
        sum += qGray(image.pixel(qBound(source.x(), sx, source.right()), sy));
        ++samples;
    }
    const int tone = samples > 0 ? int(sum / samples) : 128;
    selectedCasing = tone < 128 ? lightCasing : darkCasing;
    return selectedCasing;
}

int WebtoonCutOverlay::visibleRows() const
{
    return qMax(1, int(std::ceil(height() / rowScale)));
}

bool WebtoonCutOverlay::rowInWindow(int row) const
{
    return row >= rowWindowFirst && row < rowWindowFirst + visibleRows();
}

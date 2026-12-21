#include "webtoon_source_map.h"

#include "page_edit_overlay.h"
#include "webtoon_region_model.h"

#include <QContextMenuEvent>
#include <QCursor>
#include <QFont>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QTimer>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <utility>

namespace {

// The pages of a joined drawing sit next to each other; the gap is where the
// strip says they are one picture.
constexpr int kPageGap = 4;
constexpr int kStripDimAlpha = 155;
constexpr int kBandDimAlpha = 22;
// The page-number slot: the 10px font it is written in, the room left of and
// right of the number, and a pixel of slack so the last digit never touches the
// slot's edge. The slot is measured with these, so a number can never be wider
// than the room it is painted in.
constexpr int kNumberFontPixelSize = 10;
constexpr int kNumberLeftInset = 2;
constexpr int kNumberRightInset = 3;
constexpr int kNumberSlack = 1;
// A widget taller than this is not safe to ask Qt for. A whole book can be
// taller at fit width or at a deep zoom; the full view then lays out a window
// of pages around the one on screen.
constexpr int kMaxCanvasHeight = 12000000;

} // namespace

// The scrolling content: only painting, no events of its own beyond the ones
// the strip hands it while drawing is on. It asks the strip for the data so the
// strip stays the only owner of it.
class WebtoonSourceMap::Canvas : public QWidget
{
public:
    explicit Canvas(WebtoonSourceMap *owner)
        : QWidget(nullptr), map(owner)
    {
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAutoFillBackground(false);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QPainter painter(this);
        painter.setClipRect(event->rect());
        painter.setRenderHint(QPainter::Antialiasing, true);
        map->paintCanvas(painter);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }
        map->canvasPressed(event->pos());
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        map->canvasMoved(event->pos());
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        map->canvasReleased(event->pos());
        event->accept();
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        map->showRegionMenu(event->pos());
        event->accept();
    }

private:
    WebtoonSourceMap *map;
};

WebtoonSourceMap::WebtoonSourceMap(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("webtoonSourceMap"));
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);

    scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("webtoonSourceMapScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }"));
    canvas = new Canvas(this);
    canvas->setMouseTracking(true);
    scroll->setWidget(canvas);
    // The wheel scrolls in every view; the full view only takes it for zoom
    // when Ctrl is down, like the reader.
    scroll->viewport()->installEventFilter(this);
    canvas->installEventFilter(this);
    scroll->verticalScrollBar()->installEventFilter(this);

    // The strip follows the reader: a wheel over it scrolls the source pages,
    // and the pages the viewport shows are the ones the window has to decode.
    connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int) {
        if (canvas != nullptr) {
            canvas->update();
        }
        emitVisiblePages();
        emit positionChanged();
    });

    // The reader's own zoom HUD sits under this view, so the view says the
    // percentage itself, for a moment.
    zoomNoticeTimer = new QTimer(this);
    zoomNoticeTimer->setSingleShot(true);
    zoomNoticeTimer->setInterval(1200);
    connect(zoomNoticeTimer, &QTimer::timeout, this, [this] {
        zoomNotice = 0;
        if (canvas != nullptr) {
            canvas->update();
        }
    });
}

void WebtoonSourceMap::setSourcePages(int count, const QVector<QSize> &sizes)
{
    const int wanted = qMax(0, count);
    if (wanted == bookPageCount && sizes == pageSizes) {
        // The same book, page for page: the layout, the page window and the
        // scroll position are already right. A state change that did not move
        // a page must not rebuild them.
        return;
    }
    const bool anotherBook = wanted != bookPageCount;
    bookPageCount = wanted;
    pageSizes = sizes;
    if (anotherBook) {
        // The page the fit is measured on belongs to the old book.
        displayReference = QSize();
    }
    pageWindowFirst = 0;
    pageWindowLast = -1;
    invalidateLayout(false);
}

void WebtoonSourceMap::resetPageData()
{
    boundaries.clear();
    automaticBoundaries.clear();
    compressedRanges.clear();
    images.clear();
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setBands(const QVector<Webtoon::Slice> &bands, bool follow, bool forceFollow)
{
    const bool sameBands = bands == currentBands;
    currentBands = bands;
    const int page = bands.isEmpty() ? -1 : bands.first().sourcePage;
    const int top = bands.isEmpty() ? -1 : bands.first().top;
    // A page turn, or the next slice of the same page, moves the band; an edit
    // that leaves it where it is must not pull the strip away from the reader.
    const bool movedBand = page != lastFollowedPage || top != lastFollowedTop;
    lastFollowedPage = page;
    lastFollowedTop = top;
    if (sameBands && !forceFollow) {
        // A state change that did not move the band: the layout is already the
        // one these bands need, and following would only scroll to where the
        // strip already is. A forced follow is the reader asking for the jump.
        return;
    }
    // The whole-page view changes the box because the reader scrolled: following
    // the band there would drag the view back under the pointer. Opening the
    // view is the exception: it has to land on the cut the reader is on, even
    // when the band did not move.
    invalidateLayout(follow && (movedBand || forceFollow), forceFollow);
}

void WebtoonSourceMap::setPageImage(int page, const QImage &image)
{
    const int heightBefore = storedPageHeight(page);
    if (image.isNull()) {
        images.remove(page);
    } else {
        images.insert(page, image);
    }
    // An image is what gives an unmeasured page its height; the layout has to
    // know only when that height changes. A page whose stored size is already
    // known keeps its layout, and an arrival is never a page change: repaint the
    // strip instead of rebuilding it (W126).
    if (heightBefore > 0 && storedPageHeight(page) == heightBefore) {
        if (canvas != nullptr) {
            canvas->update();
        }
        return;
    }
    invalidateLayout(false);
}

void WebtoonSourceMap::setBoundaries(int page, const QVector<int> &rows)
{
    if (boundaries.value(page) == rows) {
        return;
    }
    boundaries.insert(page, rows);
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setAutomaticBoundaries(int page, const QVector<int> &rows)
{
    if (automaticBoundaries.value(page) == rows) {
        return;
    }
    automaticBoundaries.insert(page, rows);
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setDisabledCuts(const QVector<Webtoon::DisabledCut> &cuts)
{
    disabledCuts = cuts;
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setCompressedRanges(int page, const QVector<QPair<int, int>> &ranges)
{
    if (compressedRanges.value(page) == ranges) {
        return;
    }
    compressedRanges.insert(page, ranges);
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::selectLine(int page, int row)
{
    selectedPage = page;
    selectedRow = row;
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::clearSelection()
{
    selectedPage = -1;
    selectedRow = -1;
    if (canvas != nullptr) {
        canvas->update();
    }
}

bool WebtoonSourceMap::eventFilter(QObject *watched, QEvent *event)
{
    // The page-number slot is measured with the canvas' font. A font change
    // moves the slot and every page's width with it, so the layout is rebuilt.
    if (watched == canvas && event->type() == QEvent::FontChange) {
        invalidateLayout(false);
        if (canvas != nullptr) {
            canvas->update();
        }
    }
    // The handle is a sliver of this widget's own right edge, so a move that
    // reaches a child is off it: the resize cursor is given back even when this
    // widget itself never sees the move.
    if ((event->type() == QEvent::MouseMove || event->type() == QEvent::Leave) && handleHovered && !resizing) {
        handleHovered = false;
        refreshCursor();
        update();
    }
    // The wheel scrolls the pages, as it does everywhere else. Only Ctrl+wheel
    // is a zoom, and only in the full view, matching the reader.
    if (event->type() == QEvent::Wheel && fullView) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (wheel->modifiers().testFlag(Qt::ControlModifier)) {
            const int delta = wheel->angleDelta().y() != 0 ? wheel->angleDelta().y() : wheel->pixelDelta().y();
            if (delta != 0) {
                emit zoomRequested(delta < 0 ? 1 : -1);
                event->accept();
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

bool WebtoonSourceMap::hoveredRegion(int *page, int *top, int *bottom) const
{
    if (hoverPage < 0 || hoverRow < 0) {
        return false;
    }
    const Webtoon::PageRegions regions =
            Webtoon::buildPageRegions(hoverPage, storedPageHeight(hoverPage), boundaries.value(hoverPage), layerMarks());
    const int index = Webtoon::regionAtRow(regions, hoverRow);
    if (index < 0) {
        return false;
    }
    if (page != nullptr) {
        *page = hoverPage;
    }
    if (top != nullptr) {
        *top = int(regions.regions.at(index).top);
    }
    if (bottom != nullptr) {
        *bottom = int(regions.regions.at(index).bottom);
    }
    return true;
}

void WebtoonSourceMap::setUserCuts(const QVector<Webtoon::UserCut> &cuts)
{
    userCuts = cuts;
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setDiscards(const QVector<Webtoon::UserDiscard> &discards)
{
    this->discards = discards;
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setBoxColor(const QColor &color)
{
    boxColor = color;
    update();
}

void WebtoonSourceMap::setCutColor(const QColor &color)
{
    cutColor = color;
    update();
}

void WebtoonSourceMap::setDimColor(const QColor &color)
{
    dimColor = color;
    update();
}

void WebtoonSourceMap::setRemovalColor(const QColor &color)
{
    removal = color;
    update();
}

void WebtoonSourceMap::setAutomaticColor(const QColor &color)
{
    automaticColor = color;
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setDisabledColor(const QColor &color)
{
    disabledColor = color;
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setGroundColor(const QColor &color)
{
    if (!color.isValid() || groundColor == color) {
        return;
    }
    groundColor = color;
    update();
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setDisplayReferencePage(int page)
{
    // The stored sizes arrive with the view; a placeholder sampled now would
    // measure the whole book from a guess.
    if (page < 0 || page >= pageSizes.size() || !pageSizes.at(page).isValid()) {
        return;
    }
    const QSize size = pageSizes.at(page);
    if (size.width() <= 0 || size.height() <= 0 || size == displayReference) {
        return;
    }
    displayReference = size;
    invalidateLayout(false);
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::showZoomNotice(int percent)
{
    if (!fullView) {
        return;
    }
    zoomNotice = qBound(30, percent, 500);
    if (zoomNoticeTimer != nullptr) {
        zoomNoticeTimer->start();
    }
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setFullView(bool full)
{
    if (fullView == full) {
        return;
    }
    fullView = full;
    if (scroll != nullptr) {
        // A zoomed full view may be wider than the reader area; the strip never
        // is, and its number slot would sit under a bar. The vertical bar stays
        // on in the full view: its width is part of the layout, and a bar that
        // comes and goes would move every page.
        scroll->setHorizontalScrollBarPolicy(full ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(full ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAsNeeded);
    }
    if (canvas != nullptr) {
        // In the full view the canvas paints every pixel of itself, so the
        // reader's page and the previous frame can never show through a margin
        // or a page boundary.
        canvas->setAttribute(Qt::WA_OpaquePaintEvent, full);
        canvas->setCursor(drawingEnabled && fullView ? Qt::CrossCursor : Qt::ArrowCursor);
    }
    update();
    invalidateLayout(false);
}

void WebtoonSourceMap::setDisplayFit(DisplayFit fit)
{
    if (displayFitValue == fit) {
        return;
    }
    displayFitValue = fit;
    invalidateLayout(false);
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::setDisplayZoom(int percent)
{
    const int wanted = qBound(30, percent, 500);
    if (displayZoomValue == wanted) {
        return;
    }
    displayZoomValue = wanted;
    invalidateLayout(false);
    if (canvas != nullptr) {
        canvas->update();
    }
}

int WebtoonSourceMap::displayedPageWidth() const
{
    if (!fullView) {
        return qMax(1, contentWidth() - numberGutter() - scrollbarGutter());
    }

    const int availableWidth = fullViewAreaWidth();
    const int availableHeight = fullViewAreaHeight();

    // The fit is measured on the page the view opened on, taken once. Measuring
    // the bands on screen instead would resize the whole book every time a
    // scroll moved the slice to another page. A joined slice asks for the
    // taller of its file pages.
    QSize reference = displayReference;
    if (!reference.isValid()) {
        const QVector<int> pages = referencePages();
        for (const int page : pages) {
            const QSize size = pageSizeOf(page);
            if (size.width() <= 0 || size.height() <= 0) {
                continue;
            }
            if (!reference.isValid() || qreal(size.height()) / size.width() > qreal(reference.height()) / reference.width()) {
                reference = size;
            }
        }
    }
    int base = availableWidth;
    if (displayFitValue != DisplayFit::Width && reference.isValid()) {
        const qreal aspect = qreal(reference.height()) / reference.width();
        const int heightFit = qMax(1, int(availableHeight / qMax(aspect, 0.01)));
        switch (displayFitValue) {
        case DisplayFit::Height:
            base = heightFit;
            break;
        case DisplayFit::Page:
            base = qMin(availableWidth, heightFit);
            break;
        case DisplayFit::FullSize:
            base = reference.width();
            break;
        case DisplayFit::Width:
            break;
        }
    }
    return qMax(1, int(qRound(base * displayZoomValue / 100.0)));
}

QVector<int> WebtoonSourceMap::referencePages() const
{
    QVector<int> pages;
    if (!currentBands.isEmpty()) {
        for (const Webtoon::Slice &band : currentBands) {
            if (!pages.contains(band.sourcePage)) {
                pages.append(band.sourcePage);
            }
        }
    }
    if (pages.isEmpty()) {
        const QVector<int> shown = shownPages();
        if (!shown.isEmpty()) {
            pages.append(shown.first());
        }
    }
    return pages;
}

int WebtoonSourceMap::fullViewAreaWidth() const
{
    if (scroll == nullptr || scroll->width() <= 0) {
        return qMax(1, contentWidth());
    }
    // The full view keeps the vertical bar on, so this width does not depend on
    // whether the bar happens to be visible at the current scroll position.
    return qMax(1, scroll->width() - scroll->verticalScrollBar()->sizeHint().width());
}

int WebtoonSourceMap::fullViewAreaHeight() const
{
    if (scroll == nullptr || scroll->height() <= 0) {
        return qMax(1, height());
    }
    const int bar = scroll->horizontalScrollBar()->isVisible() ? scroll->horizontalScrollBar()->height() : 0;
    return qMax(1, scroll->height() - bar);
}

void WebtoonSourceMap::setDrawingEnabled(bool enabled)
{
    if (drawingEnabled == enabled) {
        return;
    }
    drawingEnabled = enabled;
    pendingPage = -1;
    pendingRow = -1;
    pressed = false;
    dragged = false;
    movingLine = false;
    movingPage = -1;
    movingRow = -1;
    if (!enabled) {
        clearSelection();
    }
    if (canvas != nullptr) {
        canvas->setCursor(enabled ? Qt::CrossCursor : Qt::ArrowCursor);
        canvas->update();
    }
    refreshCursor();
}

void WebtoonSourceMap::setBandsEditable(bool editable)
{
    bandsEditable = editable;
    if (!bandsEditable) {
        pendingBand = -1;
        pendingEdge = -1;
        pendingBandRow = -1;
        bandDragging = false;
    }
    if (canvas != nullptr) {
        canvas->setCursor(editable ? Qt::SizeVerCursor : (drawingEnabled ? Qt::CrossCursor : Qt::ArrowCursor));
    }
}

void WebtoonSourceMap::setFocusClickGuard(bool armed)
{
    focusClickArmed = armed;
}

bool WebtoonSourceMap::centerPosition(int *page, int *row) const
{
    if (page == nullptr || row == nullptr || scroll == nullptr) {
        return false;
    }
    const int y = scrollOffset() + scroll->viewport()->height() / 2;
    const int found = pageAtY(y);
    if (found < 0) {
        return false;
    }
    *page = found;
    *row = rowAt(found, y);
    return true;
}

int WebtoonSourceMap::handleWidth() const
{
    return fullView ? 0 : HandleWidth;
}

bool WebtoonSourceMap::overHandle(const QPoint &position) const
{
    return !fullView && position.x() >= width() - HandleWidth;
}

void WebtoonSourceMap::refreshCursor()
{
    // The edge is a resize during the drag and while the pointer is over it;
    // everywhere else the strip keeps the cursor of the mode it is in. Unsetting
    // it (rather than setting an arrow) matters: a child without a cursor of its
    // own inherits this widget's, so a resize cursor left here would follow the
    // pointer into the pages.
    if (resizing || handleHovered) {
        setCursor(Qt::SizeHorCursor);
        return;
    }
    if (drawingEnabled) {
        setCursor(Qt::CrossCursor);
        return;
    }
    unsetCursor();
}

int WebtoonSourceMap::numberGutter() const
{
    if (fullView) {
        return 0;
    }
    // The slot holds the widest number this book can write, not the three
    // digits of a page count under a thousand: a four-digit number was wider
    // than the fixed slot, and since it is right aligned its first digit was
    // cut off at the slot's left edge.
    int widest = bookPageCount;
    for (const Webtoon::Slice &band : currentBands) {
        widest = qMax(widest, band.sourcePage + 1);
    }
    QFont font = canvas != nullptr ? canvas->font() : this->font();
    font.setPixelSize(kNumberFontPixelSize);
    const int text = QFontMetrics(font).horizontalAdvance(QString::number(qMax(1, widest)));
    return qMax(NumberGutter, text + kNumberLeftInset + kNumberRightInset + kNumberSlack);
}

int WebtoonSourceMap::scrollbarGutter() const
{
    // The scroll area is as wide as the strip minus the handle, and its viewport
    // loses the vertical bar when the whole book is taller than it. The page and
    // the number slot are laid out inside the viewport, so the bar never covers
    // them; before this the bar hid the right edge of every page, and the slot
    // that was added there disappeared under it.
    if (fullView || scroll == nullptr) {
        return 0;
    }
    return scroll->verticalScrollBar()->sizeHint().width();
}

int WebtoonSourceMap::pageWidth() const
{
    if (fullView) {
        return layoutPageWidth > 0 ? layoutPageWidth : displayedPageWidth();
    }
    return qMax(1, contentWidth() - numberGutter() - scrollbarGutter());
}

QVector<int> WebtoonSourceMap::shownPages() const
{
    if (bookPageCount > 0) {
        int first = 0;
        int last = bookPageCount - 1;
        if (pageWindowLast >= pageWindowFirst) {
            first = qBound(0, pageWindowFirst, bookPageCount - 1);
            last = qBound(first, pageWindowLast, bookPageCount - 1);
        }
        QVector<int> pages;
        pages.reserve(last - first + 1);
        for (int page = first; page <= last; ++page) {
            pages.append(page);
        }
        return pages;
    }

    QVector<int> pages;
    pages.reserve(currentBands.size());
    for (const Webtoon::Slice &band : currentBands) {
        if (!pages.contains(band.sourcePage)) {
            pages.append(band.sourcePage);
        }
    }
    return pages;
}

QSize WebtoonSourceMap::pageSizeOf(int page) const
{
    if (page >= 0 && page < pageSizes.size()) {
        const QSize size = pageSizes.at(page);
        if (size.isValid() && size.width() > 0 && size.height() > 0) {
            return size;
        }
    }
    const QImage image = images.value(page);
    if (!image.isNull()) {
        return image.size();
    }
    // A page the measurement has not named yet: a portrait page, which is what a
    // webtoon page usually is.
    return QSize(2, 5);
}

int WebtoonSourceMap::storedPageHeight(int page) const
{
    if (page >= 0 && page < pageSizes.size() && pageSizes.at(page).height() > 0) {
        return pageSizes.at(page).height();
    }
    const QImage image = images.value(page);
    return image.isNull() ? 0 : image.height();
}

qreal WebtoonSourceMap::scaleOf(int page) const
{
    const int rows = storedPageHeight(page);
    const int height = pageHeights.value(page, 0);
    if (rows <= 0 || height <= 0) {
        return 1.0;
    }
    return qreal(height) / rows;
}

void WebtoonSourceMap::rebuildLayout(int focusPage)
{
    ++layoutBuildsMade;
    pageTops.clear();
    pageHeights.clear();
    totalHeight = 0;

    layoutPageWidth = fullView ? displayedPageWidth()
                               : qMax(1, contentWidth() - numberGutter() - scrollbarGutter());
    layoutPageLeft = fullView ? qMax(0, (fullViewAreaWidth() - layoutPageWidth) / 2) : 0;
    updatePageWindow(focusPage);

    // The full view is the book read continuously: the pages touch, and only
    // the strip keeps a gap so a joined drawing still reads as two pages.
    const int gap = fullView ? 0 : kPageGap;
    const int width = layoutPageWidth;
    bool first = true;
    for (const int page : shownPages()) {
        const QSize size = pageSizeOf(page);
        const int height = size.width() > 0 ? qMax(1, qRound(qreal(qMax(1, width)) * size.height() / size.width()))
                                            : qMax(1, width);
        if (!first) {
            totalHeight += gap;
        }
        pageTops.insert(page, totalHeight);
        pageHeights.insert(page, height);
        totalHeight += height;
        first = false;
    }
}

void WebtoonSourceMap::updatePageWindow(int focusPage)
{
    pageWindowFirst = 0;
    pageWindowLast = -1;
    if (bookPageCount <= 0) {
        return;
    }

    const int width = layoutPageWidth > 0 ? layoutPageWidth : displayedPageWidth();
    const auto heightOf = [this, width](int page) {
        const QSize size = pageSizeOf(page);
        return size.width() > 0 ? qMax(1, qRound(qreal(qMax(1, width)) * size.height() / size.width()))
                                : qMax(1, width);
    };

    qint64 total = 0;
    for (int page = 0; page < bookPageCount; ++page) {
        total += heightOf(page);
    }
    if (total <= kMaxCanvasHeight) {
        // The whole book fits in one widget.
        pageWindowLast = bookPageCount - 1;
        return;
    }

    int focus = focusPage;
    if (focus < 0) {
        const QVector<int> references = referencePages();
        focus = references.isEmpty() ? 0 : references.first();
    }
    focus = qBound(0, focus, bookPageCount - 1);
    int first = focus;
    int last = focus;
    qint64 used = heightOf(focus);
    bool growUp = true;
    bool growDown = true;
    while (growUp || growDown) {
        if (growDown) {
            const int next = last + 1;
            const qint64 height = next < bookPageCount ? heightOf(next) : 0;
            if (next < bookPageCount && used + height <= kMaxCanvasHeight) {
                last = next;
                used += height;
            } else {
                growDown = false;
            }
        }
        if (growUp) {
            const int previous = first - 1;
            const qint64 height = previous >= 0 ? heightOf(previous) : 0;
            if (previous >= 0 && used + height <= kMaxCanvasHeight) {
                first = previous;
                used += height;
            } else {
                growUp = false;
            }
        }
    }
    pageWindowFirst = first;
    pageWindowLast = last;
}

void WebtoonSourceMap::applyLayoutGeometry()
{
    if (scroll == nullptr || canvas == nullptr) {
        return;
    }
    scroll->setGeometry(0, 0, contentWidth(), height());
    // The canvas is exactly as wide as the viewport the full view will have, so
    // the vertical bar never brings a horizontal one with it. A zoom past the
    // area widens it so the page can be reached.
    const int canvasWidth = fullView ? qMax(fullViewAreaWidth(), layoutPageLeft + layoutPageWidth)
                                     : contentWidth();
    canvas->resize(canvasWidth, qMin(totalHeight, kMaxCanvasHeight));
    if (fullView) {
        // One wheel notch is a readable step, not the few pixels of the default.
        scroll->verticalScrollBar()->setSingleStep(qMax(48, scroll->height() / 8));
    }
    canvas->update();
    emitVisiblePages();
}

void WebtoonSourceMap::invalidateLayout(bool followBand, bool forceFollow)
{
    if (scroll == nullptr || canvas == nullptr) {
        return;
    }
    // A resize or a fit change with the pointer away from the band must not drag
    // the whole-page view back to the slice it started on: keep the rows in the
    // middle of the viewport where they are. Opening the view is the exception.
    int centerPage = -1;
    int centerRow = 0;
    const bool keepCenter = fullView && !followBand && !forceFollow && centerPosition(&centerPage, &centerRow);
    rebuildLayout(keepCenter ? centerPage : -1);
    applyLayoutGeometry();
    if (keepCenter) {
        scrollToRow(centerPage, centerRow);
    } else if (forceFollow) {
        // The reader asked for this view, so it opens on the cut they are on,
        // even when the band and the view's own width did not move.
        scrollToCurrentBand();
    } else if (followBand && !fullView) {
        // The strip follows the slice it belongs to; the whole-page view never
        // does. There the reader is adjusting the book and the view is where
        // they put it: a page turn or a new cut must not drag it back.
        scrollToCurrentBand();
    }
}

void WebtoonSourceMap::emitVisiblePages()
{
    const QPair<int, int> range = visiblePageRange();
    if (range == lastVisibleRange) {
        return;
    }
    lastVisibleRange = range;
    emit visiblePagesChanged(range.first, range.second);
}

QRect WebtoonSourceMap::pageRect(int page) const
{
    if (!pageTops.contains(page)) {
        return { };
    }
    return QRect(layoutPageLeft, pageTops.value(page), pageWidth(), pageHeights.value(page));
}

QRect WebtoonSourceMap::pageNumberRect(int page) const
{
    const QRect area = pageRect(page);
    if (area.isEmpty() || numberGutter() <= 0) {
        return { };
    }
    return QRect(area.right() + 1, area.top(), numberGutter(), area.height());
}

QRect WebtoonSourceMap::rowRect(int page, int top, int bottom) const
{
    const QRect area = pageRect(page);
    if (area.isEmpty() || bottom <= top) {
        return { };
    }
    const int rows = storedPageHeight(page);
    if (rows <= 0) {
        return { };
    }
    const int first = qBound(0, top, rows);
    const int last = qBound(0, bottom, rows);
    if (last <= first) {
        return { };
    }
    const qreal scale = qreal(area.height()) / qMax(1, rows);
    const int y = area.top() + qRound(first * scale);
    const int height = qMax(1, qRound((last - first) * scale));
    return QRect(area.left(), y, area.width(), height);
}

QRect WebtoonSourceMap::bandRect(int index) const
{
    if (index < 0 || index >= currentBands.size()) {
        return { };
    }
    const Webtoon::Slice &band = currentBands.at(index);
    return rowRect(band.sourcePage, band.top, band.bottom);
}

int WebtoonSourceMap::contentHeight() const
{
    return totalHeight;
}

int WebtoonSourceMap::contentWidth() const
{
    return qMax(0, width() - handleWidth());
}

int WebtoonSourceMap::scrollOffset() const
{
    return scroll != nullptr ? scroll->verticalScrollBar()->value() : 0;
}

int WebtoonSourceMap::viewportHeight() const
{
    return scroll != nullptr ? scroll->viewport()->height() : height();
}

QPair<int, int> WebtoonSourceMap::visiblePageRange() const
{
    if (scroll == nullptr) {
        return qMakePair(-1, -1);
    }
    const int top = scrollOffset();
    const int bottom = top + qMax(0, viewportHeight());
    int first = -1;
    int last = -1;
    for (const int page : shownPages()) {
        const QRect area = pageRect(page);
        if (area.isEmpty()) {
            continue;
        }
        if (area.bottom() >= top && area.top() <= bottom) {
            if (first < 0) {
                first = page;
            }
            last = page;
        } else if (first >= 0 && area.top() > bottom) {
            break;
        }
    }
    return qMakePair(first, last);
}

int WebtoonSourceMap::fittedWidth(int availableHeight, int fallback) const
{
    const int upper = qMax(MinimumWidth, fallback);
    if (bookPageCount <= 0 || currentBands.isEmpty() || availableHeight <= 0) {
        return upper;
    }
    const QSize size = pageSizeOf(currentBands.first().sourcePage);
    if (!size.isValid() || size.height() <= 0) {
        return upper;
    }
    const int fit = qRound(qreal(availableHeight) * size.width() / size.height());
    // The page is fitted beside the number slot and the scroll bar, and inside
    // the drag handle; the strip has to be that much wider for the page to be
    // shown whole.
    return qBound(MinimumWidth, fit + numberGutter() + scrollbarGutter() + handleWidth(), upper);
}

void WebtoonSourceMap::scrollToCurrentBand()
{
    if (scroll == nullptr || currentBands.isEmpty()) {
        return;
    }
    const Webtoon::Slice &band = currentBands.first();
    const QRect area = rowRect(band.sourcePage, band.top, band.bottom);
    if (area.isEmpty()) {
        return;
    }
    const int viewport = viewportHeight();
    int target = area.height() >= viewport ? area.top() : area.center().y() - viewport / 2;
    QScrollBar *bar = scroll->verticalScrollBar();
    const int maximum = qMax(0, bar->maximum());
    target = qBound(0, target, maximum);
    bar->setValue(target);
}

void WebtoonSourceMap::followCurrentBand()
{
    scrollToCurrentBand();
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::scrollToRow(int page, int row)
{
    if (scroll == nullptr) {
        return;
    }
    const QRect area = pageRect(page);
    if (area.isEmpty()) {
        return;
    }
    const qreal scale = scaleOf(page);
    const int y = area.top() + qRound(qBound(0, row, storedPageHeight(page)) * scale);
    scroll->ensureVisible(area.center().x(), y, 0, viewportHeight() / 2);
}

void WebtoonSourceMap::scrollToPage(int page)
{
    if (scroll == nullptr) {
        return;
    }
    if (!pageTops.contains(page)) {
        // The page is outside the window the cap allowed: move the window to it
        // before asking for its top.
        rebuildLayout(page);
        applyLayoutGeometry();
    }
    const QRect area = pageRect(page);
    if (area.isEmpty()) {
        return;
    }
    QScrollBar *bar = scroll->verticalScrollBar();
    bar->setValue(qBound(0, area.top(), qMax(0, bar->maximum())));
}

void WebtoonSourceMap::scrollBy(int pixels)
{
    if (scroll == nullptr || pixels == 0) {
        return;
    }
    QScrollBar *bar = scroll->verticalScrollBar();
    bar->setValue(qBound(0, bar->value() + pixels, qMax(0, bar->maximum())));
}

void WebtoonSourceMap::retainPageImages(int first, int last)
{
    const QList<int> pages = images.keys();
    for (const int page : pages) {
        if (page >= first && page <= last) {
            continue;
        }
        bool onScreen = false;
        for (const Webtoon::Slice &band : currentBands) {
            if (band.sourcePage == page) {
                onScreen = true;
                break;
            }
        }
        if (!onScreen) {
            images.remove(page);
        }
    }
}

int WebtoonSourceMap::pageAtY(int y) const
{
    for (const int page : shownPages()) {
        const QRect area = pageRect(page);
        if (y >= area.top() && y <= area.bottom()) {
            return page;
        }
    }
    return -1;
}

int WebtoonSourceMap::pageAtPosition(const QPoint &position) const
{
    const int page = pageAtY(position.y());
    if (page < 0 || !pageRect(page).contains(position)) {
        return -1;
    }
    return page;
}

int WebtoonSourceMap::rowAt(int page, int y) const
{
    const QRect area = pageRect(page);
    if (area.isEmpty()) {
        return 0;
    }
    const qreal scale = scaleOf(page);
    return qBound(0, int(qRound((y - area.top()) / scale)), storedPageHeight(page));
}

Webtoon::UserMarks WebtoonSourceMap::layerMarks() const
{
    Webtoon::UserMarks marks;
    marks.cuts = userCuts;
    marks.discards = discards;
    return Webtoon::normalizeUserMarks(marks);
}

void WebtoonSourceMap::canvasPressed(const QPoint &position)
{
    // The page-number gutter belongs to the numbers, not to the pages: a click
    // there is not a row of a page.
    if (numberGutter() > 0 && position.x() >= pageWidth()) {
        return;
    }
    if (focusClickArmed) {
        focusClickArmed = false;
        if (QWidget *top = window()) {
            top->activateWindow();
        }
        emit focusGuardUsed();
        return;
    }
    // The page is centred in the full view; the dark margin beside it is not a
    // row of the page, so a click there draws nothing.
    if (fullView && pageAtPosition(position) < 0) {
        return;
    }
    // Browsing: the strip is a way through the book, not a drawing surface. A
    // click is remembered here and becomes a jump when it is released without a
    // drag; the cut's own strip keeps the pointer for its edges and box.
    if (!fullView && !bandsEditable && !drawingEnabled) {
        pressed = true;
        dragged = false;
        pressPosition = position;
        return;
    }
    if (bandsEditable && !currentBands.isEmpty()) {
        const QRect first = bandRect(0);
        const QRect last = bandRect(currentBands.size() - 1);
        const int edgeTolerance = 5;
        if (!first.isEmpty() && qAbs(position.y() - first.top()) <= edgeTolerance) {
            bandDragging = true;
            pressed = true;
            dragged = false;
            pressPosition = position;
            pendingBand = 0;
            pendingEdge = 0;
            pendingBandRow = currentBands.first().top;
            if (canvas != nullptr) {
                canvas->update();
            }
            return;
        }
        if (!last.isEmpty() && qAbs(position.y() - last.bottom()) <= edgeTolerance) {
            bandDragging = true;
            pressed = true;
            dragged = false;
            pressPosition = position;
            pendingBand = currentBands.size() - 1;
            pendingEdge = 1;
            pendingBandRow = currentBands.last().bottom;
            if (canvas != nullptr) {
                canvas->update();
            }
            return;
        }
        if (currentBands.size() == 1 && !first.isEmpty() &&
            position.y() > first.top() + edgeTolerance && position.y() < last.bottom() - edgeTolerance) {
            const Webtoon::Slice &band = currentBands.first();
            boxDragging = true;
            pressed = true;
            dragged = false;
            pressPosition = position;
            boxPage = band.sourcePage;
            boxStartRow = rowAt(boxPage, position.y());
            boxOldTop = band.top;
            boxOldBottom = band.bottom;
            boxNewTop = band.top;
            boxNewBottom = band.bottom;
            if (canvas != nullptr) {
                canvas->update();
            }
            return;
        }
    }
    if (!drawingEnabled) {
        return;
    }
    const int page = pageAtY(position.y());
    if (page < 0) {
        return;
    }
    pressed = true;
    dragged = false;
    pressPosition = position;
    pendingPage = page;
    pendingRow = rowAt(page, position.y());
    int kind = 0;
    const int line = lineNear(page, pendingRow, &kind);
    movingLine = line >= 0;
    movingPage = page;
    movingRow = line;
    if (movingLine) {
        pendingRow = line;
    }
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::canvasMoved(const QPoint &position)
{
    if (boxDragging && pressed) {
        const int row = rowAt(boxPage, position.y());
        const int delta = row - boxStartRow;
        const int minimum = 16;
        int top = boxOldTop + delta;
        int bottom = boxOldBottom + delta;
        const int height = storedPageHeight(boxPage);
        if (top < 0) {
            bottom -= top;
            top = 0;
        }
        if (bottom > height) {
            top -= bottom - height;
            bottom = height;
        }
        if (bottom - top < minimum) {
            if (delta >= 0) {
                top = bottom - minimum;
            } else {
                bottom = top + minimum;
            }
        }
        boxNewTop = qBound(0, top, height);
        boxNewBottom = qBound(boxNewTop + 1, bottom, height);
        dragged = true;
        if (canvas != nullptr) {
            canvas->update();
        }
        return;
    }
    if (bandDragging && pressed) {
        const int index = qBound(0, pendingBand, currentBands.size() - 1);
        if (index >= 0) {
            const Webtoon::Slice &band = currentBands.at(index);
            const int row = rowAt(band.sourcePage, position.y());
            const int minimum = 16;
            if (pendingEdge == 0) {
                pendingBandRow = qMin(row, band.bottom - minimum);
            } else {
                pendingBandRow = qMax(row, band.top + minimum);
            }
            dragged = true;
            if (canvas != nullptr) {
                canvas->update();
            }
        }
        return;
    }
    if (pressed && !fullView && !bandsEditable && !drawingEnabled) {
        if (!dragged && (position - pressPosition).manhattanLength() >= 4) {
            dragged = true;
        }
        return;
    }
    if (!pressed) {
        if (drawingEnabled) {
            hoverPage = pageAtPosition(position);
            hoverRow = hoverPage >= 0 ? rowAt(hoverPage, position.y()) : -1;
        }
        if (bandsEditable && canvas != nullptr && !currentBands.isEmpty()) {
            const QRect first = bandRect(0);
            const QRect last = bandRect(currentBands.size() - 1);
            const bool nearEdge = (!first.isEmpty() && qAbs(position.y() - first.top()) <= 5) ||
                    (!last.isEmpty() && qAbs(position.y() - last.bottom()) <= 5);
            canvas->setCursor(nearEdge ? Qt::SizeVerCursor : Qt::ArrowCursor);
        }
        return;
    }
    if (!dragged && (position - pressPosition).manhattanLength() < 4) {
        return;
    }
    dragged = true;
    const int page = pageAtY(position.y());
    if (page < 0) {
        return;
    }
    pendingPage = page;
    pendingRow = rowAt(page, position.y());
    if (canvas != nullptr) {
        canvas->update();
    }
}

void WebtoonSourceMap::canvasReleased(const QPoint &position)
{
    if (!pressed) {
        return;
    }
    if (!fullView && !bandsEditable && !drawingEnabled) {
        const bool wasDrag = dragged;
        pressed = false;
        dragged = false;
        if (canvas != nullptr) {
            canvas->update();
        }
        if (wasDrag) {
            return;
        }
        const int page = pageAtY(position.y());
        if (page < 0 || !pageRect(page).contains(position)) {
            return;
        }
        emit regionActivated(page, rowAt(page, position.y()));
        return;
    }
    if (boxDragging) {
        boxDragging = false;
        pressed = false;
        const bool moved = dragged;
        const int page = boxPage;
        const int oldTop = boxOldTop;
        const int oldBottom = boxOldBottom;
        const int newTop = boxNewTop;
        const int newBottom = boxNewBottom;
        boxPage = -1;
        dragged = false;
        if (canvas != nullptr) {
            canvas->update();
        }
        if (moved && page >= 0 && (newTop != oldTop || newBottom != oldBottom)) {
            emit bandBoxMoved(page, oldTop, oldBottom, newTop, newBottom);
        }
        return;
    }
    if (bandDragging) {
        bandDragging = false;
        pressed = false;
        const int index = pendingBand;
        const int edge = pendingEdge;
        const int row = pendingBandRow;
        pendingBand = -1;
        pendingEdge = -1;
        pendingBandRow = -1;
        if (canvas != nullptr) {
            canvas->update();
        }
        if (dragged && index >= 0 && index < currentBands.size()) {
            const Webtoon::Slice &band = currentBands.at(index);
            const int oldRow = edge == 0 ? band.top : band.bottom;
            emit bandMoved(band.sourcePage, oldRow, row);
        }
        return;
    }
    const bool wasDrag = dragged;
    const int page = pageAtY(position.y());
    const int row = page >= 0 ? rowAt(page, position.y()) : 0;
    pressed = false;
    dragged = false;
    pendingPage = -1;
    pendingRow = -1;
    if (canvas != nullptr) {
        canvas->update();
    }
    if (page < 0) {
        movingLine = false;
        movingPage = -1;
        movingRow = -1;
        return;
    }

    if (movingLine) {
        const int oldPage = movingPage;
        const int oldRow = movingRow;
        movingLine = false;
        movingPage = -1;
        movingRow = -1;
        if (!wasDrag) {
            selectedPage = oldPage;
            selectedRow = oldRow;
            emit lineSelected(oldPage, oldRow);
            if (canvas != nullptr) {
                canvas->update();
            }
            return;
        }
        if (page == oldPage && row != oldRow && row > 0 && row < storedPageHeight(page)) {
            selectedPage = page;
            selectedRow = row;
            emit lineMoved(page, oldRow, row);
        }
        return;
    }

    const qreal scale = scaleOf(page);
    const int tolerance = qMax(1, qRound(4.0 / qMax(0.0001, scale)));
    if (!wasDrag) {
        // A click is a line at the row under the pointer, exactly like a click
        // in the middle. A click on a line selected it above; the page edge and a
        // row that already has a cut only clear the selection.
        const bool onTheEdge = row <= 0 || row >= storedPageHeight(page);
        if (!onTheEdge && lineNear(page, row, nullptr) < 0) {
            selectedPage = page;
            selectedRow = row;
            emit cutRequested(page, row);
            return;
        }
        if (selectedRow > 0) {
            selectedPage = -1;
            selectedRow = -1;
            emit lineSelected(page, -1);
        }
        return;
    }

    if (row <= 0 || row >= storedPageHeight(page)) {
        return;
    }
    for (const int boundary : boundaries.value(page)) {
        if (qAbs(row - boundary) <= tolerance) {
            return;
        }
    }
    for (const Webtoon::UserCut &cut : std::as_const(userCuts)) {
        if (cut.page == page && qAbs(row - int(cut.row)) <= tolerance) {
            return;
        }
    }
    selectedPage = page;
    selectedRow = row;
    emit cutRequested(page, row);
}

int WebtoonSourceMap::lineNear(int page, int row, int *kind) const
{
    const qreal scale = scaleOf(page);
    const int tolerance = qMax(1, qRound(4.0 / qMax(0.0001, scale)));
    int best = -1;
    int bestDistance = tolerance + 1;
    int bestKind = 0;
    const auto consider = [&](int line, int lineKind) {
        const int distance = qAbs(row - line);
        if (distance < bestDistance || (distance == bestDistance && lineKind > bestKind)) {
            best = line;
            bestDistance = distance;
            bestKind = lineKind;
        }
    };
    for (const int line : automaticBoundaries.value(page)) {
        consider(line, 0);
    }
    for (const Webtoon::DisabledCut &cut : std::as_const(disabledCuts)) {
        if (cut.page == page) {
            consider(int(cut.row), 1);
        }
    }
    for (const Webtoon::UserCut &cut : std::as_const(userCuts)) {
        if (cut.page == page) {
            consider(int(cut.row), 2);
        }
    }
    if (kind != nullptr) {
        *kind = bestKind;
    }
    return best;
}

void WebtoonSourceMap::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // The page heights follow the width, so a resize moves the band; keep it on
    // screen. The whole-page view is where the reader scrolled to, so it keeps
    // its centre instead of jumping back to the slice the session started on.
    invalidateLayout(!fullView);
}

void WebtoonSourceMap::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // A strip shown for the first time gets its viewport only now; the band
    // that was asked for before can be reached.
    invalidateLayout(true);
}

void WebtoonSourceMap::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (fullView) {
        // The middle view owns the reader area: the same ground the reader
        // paints, so the book is read on the reader's own background.
        painter.fillRect(rect(), groundColor);
        return;
    }
    // The strip floats over the page, so it carries its own dark ground.
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(15, 15, 18, 215));
    painter.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 4, 4);

    // The grip that changes the width, on the right edge: a faint line down the
    // edge says where the strip ends, and the handle in the middle lights up
    // under the pointer, so the edge reads as something to drag.
    const bool active = handleHovered || resizing;
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, 26));
    painter.drawRect(QRect(width() - 1, 6, 1, qMax(0, height() - 12)));
    painter.setBrush(QColor(255, 255, 255, active ? 180 : 90));
    const int gripHeight = qMin(active ? 72 : 56, height() / 4);
    painter.drawRoundedRect(QRect(width() - 6, (height() - gripHeight) / 2, 3, gripHeight), 1, 1);
}

void WebtoonSourceMap::paintCanvas(QPainter &painter) const
{
    // Every pixel of the full view belongs to this canvas: the ground is painted
    // first, so a page that moved, a book shorter than the viewport or a margin
    // beside a centred page can never leave the reader's page or the previous
    // frame showing through.
    if (fullView) {
        painter.fillRect(canvas->rect(), groundColor);
    }

    const QPair<int, int> range = visiblePageRange();
    if (range.first < 0) {
        return;
    }

    // The pages, in order; a page whose image has not arrived is a placeholder
    // with its number, so the strip never looks broken while it decodes.
    for (int page = range.first; page <= range.second; ++page) {
        const QRect area = pageRect(page);
        if (area.isEmpty()) {
            continue;
        }
        const QImage image = images.value(page);
        if (image.isNull()) {
            painter.fillRect(area, QColor(42, 42, 48));
            if (area.height() > 40) {
                painter.setPen(QColor(210, 210, 215, 150));
                painter.drawText(area.adjusted(0, 10, 0, 0), Qt::AlignHCenter | Qt::AlignTop,
                                 QString::number(page + 1));
            }
        } else {
            painter.drawImage(area, image);
        }
        // The strip marks every page; the reading view does not draw a frame
        // around the page it is reading.
        if (!fullView) {
            painter.setPen(QPen(QColor(255, 255, 255, 24), 1.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(area.adjusted(0, 0, -1, -1));
        }
    }

    // The full view is the book, not a spotlight: dimming every page but the
    // slice would darken the whole book the reader came to adjust. Its slice
    // stays marked by the box below.
    const int top = scrollOffset();
    const int viewport = qMax(0, viewportHeight());
    if (!fullView) {
        // The spotlight: everything that is not the band on screen goes dark, so
        // the strip does not compete with the page in the middle.
        QPainterPath shadePath;
        shadePath.addRect(QRectF(0, top, contentWidth(), viewport));
        for (int index = 0; index < currentBands.size(); ++index) {
            const QRect band = bandRect(index);
            if (!band.isEmpty()) {
                shadePath.addRect(band);
            }
        }
        shadePath.setFillRule(Qt::OddEvenFill);
        QColor shade = dimColor;
        shade.setAlpha(kStripDimAlpha);
        painter.fillPath(shadePath, shade);
    }

    // The full view has no number slot, so each page carries its number on its
    // own corner. It is the page a bug report can name.
    if (fullView) {
        QFont font = painter.font();
        font.setPixelSize(11);
        painter.setFont(font);
        for (int page = range.first; page <= range.second; ++page) {
            const QRect area = pageRect(page);
            if (area.isEmpty() || area.width() < 48) {
                continue;
            }
            // Top left: the panel opens at the top right and would cover the
            // number of the page it is describing.
            const QRect box(area.left() + 6, area.top() + 6, 38, 16);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 150));
            painter.drawRoundedRect(box, 3, 3);
            painter.setPen(QColor(255, 255, 255, 210));
            painter.drawText(box, Qt::AlignCenter, QString::number(page + 1));
        }
    }

    // The page numbers, on the right of the pages instead of over them: each
    // file page gets its number and a separator, and the page on screen is the
    // bright one. They are painted after the shade so they stay readable.
    const int gutter = numberGutter();
    if (gutter > 0) {
        painter.save();
        painter.setClipRect(QRect(pageWidth(), 0, gutter, contentHeight()));
        QFont font = painter.font();
        font.setPixelSize(kNumberFontPixelSize);
        painter.setFont(font);
        for (int page = range.first; page <= range.second; ++page) {
            const QRect area = pageRect(page);
            if (area.isEmpty()) {
                continue;
            }
            painter.setPen(QPen(QColor(255, 255, 255, 46), 1.0));
            painter.drawLine(pageWidth() + 2, area.top(), contentWidth() - scrollbarGutter() - 3, area.top());
            bool current = false;
            for (const Webtoon::Slice &band : currentBands) {
                if (band.sourcePage == page) {
                    current = true;
                    break;
                }
            }
            painter.setPen(current ? QColor(238, 238, 242, 235) : QColor(190, 190, 200, 130));
            painter.drawText(QRect(pageWidth() + kNumberLeftInset, area.top() + 3,
                                   gutter - kNumberLeftInset - kNumberRightInset, 16),
                             Qt::AlignRight | Qt::AlignTop, QString::number(page + 1));
        }
        const QRect last = pageRect(range.second);
        if (!last.isEmpty()) {
            painter.setPen(QPen(QColor(255, 255, 255, 46), 1.0));
            painter.drawLine(pageWidth() + 2, last.bottom(), contentWidth() - scrollbarGutter() - 3, last.bottom());
        }
        painter.restore();
    }

    // The band itself: the page again, undimmed, then a touch darker than the
    // reading page so the middle keeps the attention.
    for (int index = 0; index < currentBands.size(); ++index) {
        const Webtoon::Slice &band = currentBands.at(index);
        const QRect area = bandRect(index);
        if (area.isEmpty()) {
            continue;
        }
        const QImage image = images.value(band.sourcePage);
        if (!image.isNull() && image.height() > 0) {
            const QRectF source(0, band.top, image.width(), band.bottom - band.top);
            painter.drawImage(area, image, source);
        }
        QColor veil = dimColor;
        veil.setAlpha(kBandDimAlpha);
        painter.fillRect(area, veil);

        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(boxColor, 2.0));
        painter.drawRect(area.adjusted(1, 1, -1, -1));
    }

    // A slice that joins two files: the view shows them as two original pages,
    // so the junction carries the same dashed mark and the two numbers the
    // sliced page carries.
    if (fullView) {
        for (int index = 1; index < currentBands.size(); ++index) {
            const Webtoon::Slice &above = currentBands.at(index - 1);
            const Webtoon::Slice &below = currentBands.at(index);
            if (above.sourcePage == below.sourcePage) {
                continue;
            }
            const QRect area = pageRect(below.sourcePage);
            if (area.isEmpty()) {
                continue;
            }
            const qreal y = area.top();
            QColor core = cutColor;
            core.setAlpha(235);
            QPen casingPen(QColor(0, 0, 0, 150), 3.0);
            casingPen.setDashPattern({ 6.0 / 3.0, 4.0 / 3.0 });
            painter.setPen(casingPen);
            painter.drawLine(QLineF(area.left() + 8, y, area.right() - 8, y));
            QPen corePen(core, 1.0);
            corePen.setDashPattern({ 6.0, 4.0 });
            painter.setPen(corePen);
            painter.drawLine(QLineF(area.left() + 8, y, area.right() - 8, y));

            QFont font = painter.font();
            font.setPixelSize(11);
            painter.setFont(font);
            const QString label = QString::number(above.sourcePage + 1) + QStringLiteral("│") + QString::number(below.sourcePage + 1);
            const QFontMetrics metrics(font);
            const int labelWidth = metrics.horizontalAdvance(label);
            const int right = area.right() - 6;
            const QRect box(right - labelWidth - 4, int(y) - metrics.height() - 5, labelWidth + 8,
                            metrics.height() + 2);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 130));
            painter.drawRoundedRect(box, 2, 2);
            painter.setPen(core);
            painter.drawText(box, Qt::AlignCenter, label);
        }
    }

    // The edge of the box being dragged: the cut it would move.
    if (bandDragging && pendingBand >= 0 && pendingBand < currentBands.size() && pendingBandRow >= 0) {
        const Webtoon::Slice &band = currentBands.at(pendingBand);
        const QRect line = rowRect(band.sourcePage, pendingBandRow, pendingBandRow + 1);
        if (!line.isEmpty()) {
            painter.setPen(QPen(boxColor, 2.0, Qt::DashLine));
            painter.drawLine(line.left(), line.top(), line.right(), line.top());
        }
    }
    if (boxDragging && boxPage >= 0) {
        painter.setPen(QPen(boxColor, 2.0, Qt::DashLine));
        for (const int row : { boxNewTop, boxNewBottom }) {
            const QRect line = rowRect(boxPage, row, row + 1);
            if (!line.isEmpty()) {
                painter.drawLine(line.left(), line.top(), line.right(), line.top());
            }
        }
    }

    // The blank ranges the machine compressed inside a page: a band the reader
    // can bring back. They carry the same badge as a band the reader dropped,
    // in grey: the shape says "this band is hidden", the colour says who hid it.
    // A user keep or discard hides the reminder (the Viewer filters these
    // ranges); when one is still here, nobody has decided about it yet.
    //
    // The badge is the whole mark: the strip is where the reader checks what the
    // automatic cut hid, so the drawing under the band has to stay visible. A
    // wash over it turned a dark region into a flat grey block (W14).
    for (int page = range.first; page <= range.second; ++page) {
        for (const QPair<int, int> &gap : compressedRanges.value(page)) {
            const QRect area = rowRect(page, gap.first, gap.second);
            if (area.isEmpty()) {
                continue;
            }
            if (area.height() > 24 && area.width() > 60) {
                const qreal diameter = qBound(12.0, qMin(area.width() * 0.22, area.height() * 0.5), 34.0);
                const QPointF centre = area.center();
                const QRectF circle(centre.x() - diameter / 2.0, centre.y() - diameter / 2.0, diameter, diameter);
                YACReader::PageEdit::drawMarkBadge(painter, circle, disabledColor);
            }
        }
    }

    // The ranges the reader dropped: marked the same way, over the spotlight so
    // the badge stays readable in the dark part of the strip too. They are
    // painted after the machine's compressed bands: the reader's red minus wins.
    for (const Webtoon::UserDiscard &discard : discards) {
        if (discard.page < range.first || discard.page > range.second) {
            continue;
        }
        const QRect area = rowRect(discard.page, discard.top, discard.bottom);
        if (area.isEmpty()) {
            continue;
        }
        if (area.height() > 24 && area.width() > 60) {
            const qreal diameter = qBound(12.0, qMin(area.width() * 0.22, area.height() * 0.5), 34.0);
            const QPointF centre = area.center();
            const QRectF circle(centre.x() - diameter / 2.0, centre.y() - diameter / 2.0, diameter, diameter);
            YACReader::PageEdit::drawMarkBadge(painter, circle, removal);
        }
    }

    // The machine's cuts, the ones the reader turned off, and the reader's own
    // lines. They are drawn over the spotlight so a line never disappears under
    // the veil.
    for (int page = range.first; page <= range.second; ++page) {
        const auto drawRow = [&painter, this, page](int row, const QColor &color, qreal width, Qt::PenStyle style) {
            if (row <= 0 || row >= storedPageHeight(page)) {
                return;
            }
            const QRect rect = rowRect(page, row, row + 1);
            painter.setPen(QPen(color, width, style));
            painter.drawLine(rect.left(), rect.top(), rect.right(), rect.top());
        };
        for (const int row : automaticBoundaries.value(page)) {
            drawRow(row, automaticColor, 1.2, Qt::SolidLine);
        }
        const bool machineKnown = automaticBoundaries.contains(page);
        for (const Webtoon::DisabledCut &cut : std::as_const(disabledCuts)) {
            if (cut.page != page) {
                continue;
            }
            // A disabled cut names a cut the machine made. Where the strip knows
            // the machine's cuts of this page and one is no longer there, the grey
            // line would point at nothing: the mark is kept, but it has no line.
            if (machineKnown && !automaticBoundaries.value(page).contains(int(cut.row))) {
                continue;
            }
            QColor grey = disabledColor;
            grey.setAlpha(190);
            drawRow(int(cut.row), grey, 1.0, Qt::DashLine);
        }
        for (const Webtoon::UserCut &cut : std::as_const(userCuts)) {
            if (cut.page != page) {
                continue;
            }
            drawRow(int(cut.row), cutColor, 1.8, Qt::SolidLine);
        }
        if (selectedPage == page && selectedRow > 0) {
            QColor halo = cutColor;
            halo.setAlpha(70);
            drawRow(selectedRow, halo, 7.0, Qt::SolidLine);
        }
    }

    // The line being dragged follows the pointer until the reader lets go.
    if (pendingPage >= 0 && pendingRow >= 0 && images.contains(pendingPage)) {
        const QRect area = pageRect(pendingPage);
        const int y = area.top() + qRound(pendingRow * scaleOf(pendingPage));
        QColor preview = cutColor;
        preview.setAlpha(220);
        painter.setPen(QPen(preview, 2.0, Qt::DashLine));
        painter.drawLine(area.left(), y, area.right(), y);
    }

    // The reader's own zoom HUD sits under this view; the view says the zoom
    // itself, in the same corner, for a moment.
    if (fullView && zoomNotice > 0) {
        QFont font = painter.font();
        font.setPixelSize(13);
        font.setBold(true);
        painter.setFont(font);
        const QString text = QStringLiteral("%1%").arg(zoomNotice);
        const QFontMetrics metrics(font);
        const int boxWidth = metrics.horizontalAdvance(text) + 18;
        const int boxHeight = metrics.height() + 8;
        const QRect box(fullViewAreaWidth() - boxWidth - 14, scrollOffset() + 14, boxWidth, boxHeight);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 175));
        painter.drawRoundedRect(box, 4, 4);
        painter.setPen(QColor(255, 255, 255, 235));
        painter.drawText(box, Qt::AlignCenter, text);
    }
}

void WebtoonSourceMap::mousePressEvent(QMouseEvent *event)
{
    if (!overHandle(event->position().toPoint()) || event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    resizing = true;
    handleHovered = true;
    resizeStartX = int(event->globalPosition().x());
    resizeStartWidth = width();
    refreshCursor();
    event->accept();
}

void WebtoonSourceMap::mouseMoveEvent(QMouseEvent *event)
{
    if (!resizing) {
        const bool over = overHandle(event->position().toPoint());
        if (over != handleHovered) {
            handleHovered = over;
            refreshCursor();
            update();
        }
        QWidget::mouseMoveEvent(event);
        return;
    }
    const int delta = int(event->globalPosition().x()) - resizeStartX;
    emit widthDragged(resizeStartWidth + delta);
    event->accept();
}

void WebtoonSourceMap::mouseReleaseEvent(QMouseEvent *event)
{
    if (!resizing || event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    resizing = false;
    handleHovered = overHandle(event->position().toPoint());
    refreshCursor();
    update();
    event->accept();
}

void WebtoonSourceMap::leaveEvent(QEvent *event)
{
    if (handleHovered && !resizing) {
        handleHovered = false;
        refreshCursor();
        update();
    }
    QWidget::leaveEvent(event);
}

bool WebtoonSourceMap::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        if (overHandle(help->pos())) {
            // The handle is 8 pixels wide and carries no text of its own: say
            // what it does where the pointer is, not over the whole strip.
            QToolTip::showText(help->globalPos(), tr("Drag to change the width; double click to fit the page"), this);
            return true;
        }
    }
    return QWidget::event(event);
}

void WebtoonSourceMap::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (overHandle(event->position().toPoint()) && event->button() == Qt::LeftButton) {
        emit fitRequested();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void WebtoonSourceMap::contextMenuEvent(QContextMenuEvent *event)
{
    showRegionMenu(event->pos() + QPoint(0, scrollOffset()));
}

void WebtoonSourceMap::showRegionMenu(const QPoint &contentPosition)
{
    // The strip edits bands; the full view edits regions with the line editor.
    if (!bandsEditable && !drawingEnabled) {
        if (QMenu *menu = createBrowseRegionMenu(contentPosition)) {
            menu->exec(QCursor::pos());
            delete menu;
        }
        return;
    }
    const int page = fullView ? pageAtPosition(contentPosition) : pageAtY(contentPosition.y());
    if (page < 0) {
        return;
    }
    const int row = rowAt(page, contentPosition.y());
    for (const QPair<int, int> &gap : compressedRanges.value(page)) {
        if (row >= gap.first && row < gap.second) {
            QMenu menu(this);
            QAction *show = menu.addAction(tr("Show this band"));
            if (menu.exec(QCursor::pos()) == show) {
                emit compressedToggled(page, gap.first, gap.second);
            }
            return;
        }
    }
    const Webtoon::PageRegions regions =
            Webtoon::buildPageRegions(page, storedPageHeight(page), boundaries.value(page), layerMarks());
    const int index = Webtoon::regionAtRow(regions, row);
    if (index < 0) {
        return;
    }
    const Webtoon::CutRegion &region = regions.regions.at(index);
    bool discarded = false;
    for (const Webtoon::UserDiscard &discard : std::as_const(discards)) {
        if (discard.page == page && discard.top <= region.top && discard.bottom >= region.bottom) {
            discarded = true;
            break;
        }
    }
    QMenu menu(this);
    QAction *toggle = menu.addAction(discarded ? tr("Mark as shown") : tr("Mark as compressed"));
    if (menu.exec(QCursor::pos()) == toggle) {
        emit discardToggled(page, int(region.top), int(region.bottom));
    }
}

QMenu *WebtoonSourceMap::createBrowseRegionMenu(const QPoint &contentPosition)
{
    // Browsing the strip is not editing the full source page: the middle source
    // view has its own line editor and keeps it.
    if (fullView) {
        return nullptr;
    }
    const int page = pageAtY(contentPosition.y());
    if (page < 0 || !pageRect(page).contains(contentPosition)) {
        return nullptr;
    }
    const int row = rowAt(page, contentPosition.y());
    for (const QPair<int, int> &gap : compressedRanges.value(page)) {
        if (row >= gap.first && row < gap.second) {
            auto *menu = new QMenu(this);
            QAction *action = menu->addAction(tr("Show this band and edit"));
            action->setObjectName(QStringLiteral("webtoonStripShowBand"));
            connect(action, &QAction::triggered, this, [this, page, gap] {
                emit regionEditRequested(page, gap.first, gap.second, true);
            });
            return menu;
        }
    }
    const Webtoon::PageRegions regions =
            Webtoon::buildPageRegions(page, storedPageHeight(page), boundaries.value(page), layerMarks());
    const int index = Webtoon::regionAtRow(regions, row);
    if (index < 0) {
        return nullptr;
    }
    const Webtoon::CutRegion &region = regions.regions.at(index);
    bool discarded = false;
    for (const Webtoon::UserDiscard &discard : std::as_const(discards)) {
        if (discard.page == page && discard.top <= region.top && discard.bottom >= region.bottom) {
            discarded = true;
            break;
        }
    }
    auto *menu = new QMenu(this);
    QAction *action = menu->addAction(discarded ? tr("Mark as shown and edit") : tr("Mark as compressed and edit"));
    action->setObjectName(QStringLiteral("webtoonStripEditRegion"));
    connect(action, &QAction::triggered, this, [this, page, region] {
        emit regionEditRequested(page, int(region.top), int(region.bottom), false);
    });
    return menu;
}

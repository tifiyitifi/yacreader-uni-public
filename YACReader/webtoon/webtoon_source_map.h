#ifndef WEBTOON_SOURCE_MAP_H
#define WEBTOON_SOURCE_MAP_H

#include "webtoon_user_layer.h"

#include <QColor>
#include <QHash>
#include <QImage>
#include <QPair>
#include <QVector>
#include <QWidget>

class QEvent;
class QMouseEvent;
class QContextMenuEvent;
class QMenu;
class QPainter;
class QPaintEvent;
class QResizeEvent;
class QScrollArea;
class QShowEvent;
class QTimer;

// The source pages of a webtoon.
//
// In the processing mode it is the strip beside the page: the whole book, one
// file page under the other, scrolled to the band on screen. Everything except
// that band is dimmed, so the strip says "the page in the middle is this part
// of the source"; the band itself is a little dimmer than the page in the
// middle, so the reading page keeps the attention. Only the pages the viewport
// shows are painted and decoded.
//
// It is also the full source view of the middle: the same widget with the bands
// of the page on screen and the pointer enabled, where a line across two
// drawings is drawn.
//
// It is an overlay of the window, not a column of its layout: the page stays
// centred in the whole window. The strip owns a scroll area but the rest of
// the reader does not scroll with it.
class WebtoonSourceMap : public QWidget
{
    Q_OBJECT

public:
    explicit WebtoonSourceMap(QWidget *parent = nullptr);

    // The whole book: how many file pages it has and the stored size of each.
    // With this set the strip lays out every page; the full source view leaves
    // it unset and shows the bands of the page on screen instead.
    void setSourcePages(int count, const QVector<QSize> &sizes);
    bool showsWholeBook() const { return bookPageCount > 0; }
    // Drops everything this map knows about the pages of one book: their rows,
    // their bands, their decoded images. A new book starts from the same page
    // numbers and must not inherit the old drawings' marks.
    void resetPageData();

    // The bands of the virtual page on screen, in reading order. They are the
    // box, the lit part of the strip and the pages the full view highlights.
    // `follow` is false when the caller is only moving the box because the
    // reader scrolled: the view must keep its place. `forceFollow` scrolls even
    // when the band did not move, which is what opening the view needs.
    void setBands(const QVector<Webtoon::Slice> &bands, bool follow = true, bool forceFollow = false);
    // The stored image of a file page. A page without one is a placeholder.
    void setPageImage(int page, const QImage &image);
    bool hasPageImage(int page) const { return images.contains(page); }
    // Every row the page is cut at (automatic and the reader's), in any order.
    void setBoundaries(int page, const QVector<int> &rows);
    // The machine's own rows, and the rows of them the reader disabled. They are
    // painted white and grey; `setBoundaries` is the effective cut used for the
    // regions, so it can leave a disabled row out.
    void setAutomaticBoundaries(int page, const QVector<int> &rows);
    void setDisabledCuts(const QVector<Webtoon::DisabledCut> &cuts);
    // The blank ranges the automatic cut compressed between two bands. They are
    // painted as a band to bring back.
    void setCompressedRanges(int page, const QVector<QPair<int, int>> &ranges);
    void setUserCuts(const QVector<Webtoon::UserCut> &cuts);
    void setDiscards(const QVector<Webtoon::UserDiscard> &discards);
    // The line the reader selected, or -1.
    void selectLine(int page, int row);
    void clearSelection();
    bool hoveredRegion(int *page, int *top, int *bottom) const;

    void setBoxColor(const QColor &color);
    void setCutColor(const QColor &color);
    void setDimColor(const QColor &color);
    void setRemovalColor(const QColor &color);
    void setAutomaticColor(const QColor &color);
    void setDisabledColor(const QColor &color);
    // The ground of the full view: the reader's own background, so the book is
    // read on the colour the reader chose, not on a slab of its own.
    void setGroundColor(const QColor &color);
    // The file page the full view fits and centres on. It is taken once, when
    // the view opens, so scrolling from page to page does not resize the book.
    void setDisplayReferencePage(int page);

    // The full view of the processing mode: no drag handle and no translucent
    // ground. The strip keeps the default, a narrow overlay with a handle.
    void setFullView(bool full);
    bool isFullView() const { return fullView; }

    // How the full view lays the pages out. The manual cut's whole-page view
    // owns it and stores it; the strip is always fit width and ignores it.
    // `Page` is the default, because a page that is being adjusted has to be on
    // screen whole. The strip keeps its own width.
    enum class DisplayFit {
        Width,
        Height,
        Page,
        FullSize,
    };
    void setDisplayFit(DisplayFit fit);
    DisplayFit displayFit() const { return displayFitValue; }
    void setDisplayZoom(int percent);
    int displayZoom() const { return displayZoomValue; }
    // The width of one page in the full view, after the fit mode and the zoom.
    int displayedPageWidth() const;
    // The area a page is laid out in, in the full view. The vertical bar is
    // always on there and its width is taken out here, so the page never changes
    // width when the bar comes and goes.
    int fullViewAreaWidth() const;
    int fullViewAreaHeight() const;
    // A short "120%" notice drawn over the full view: the reader's own zoom HUD
    // is under this widget, so the view says it itself.
    void showZoomNotice(int percent);

    // Whether the pointer may draw on the pages. The strip never draws; the full
    // view does.
    void setDrawingEnabled(bool enabled);
    bool isDrawingEnabled() const { return drawingEnabled; }

    // The strip's boxes become editable while the line editor is on: the top and
    // bottom edge of the page on screen move the two cuts.
    void setBandsEditable(bool editable);
    bool areBandsEditable() const { return bandsEditable; }

    // A press that only brings the window back to the front must not draw either.
    void setFocusClickGuard(bool armed);
    bool focusClickGuard() const { return focusClickArmed; }

    // The page and stored row in the middle of the viewport, for the way back to
    // the sliced view. False when no page is there.
    bool centerPosition(int *page, int *row) const;

    // Geometry in the strip's content coordinates, where the pages are stacked.
    // A page the strip does not show answers an empty rectangle.
    QRect pageRect(int page) const;
    // The page-number slot on the right of the pages, one per file page, beside
    // the page instead of over it. Empty in the full view.
    QRect pageNumberRect(int page) const;
    int numberGutter() const;
    // The width the vertical scroll bar takes on the right of the strip, 0 in
    // the full view. It sits outside the page and the number slot, so neither
    // is ever painted under it.
    int scrollbarGutter() const;
    QRect rowRect(int page, int top, int bottom) const;
    QRect bandRect(int index) const;
    int contentHeight() const;
    int contentWidth() const;
    // How many times the pages were laid out. Feeding the same book again is
    // not a build: the strip is laid out once per real change, and a caller
    // that refreshes on every state change must not cost a pass each time.
    int layoutBuilds() const { return layoutBuildsMade; }
    // The width of a page, without the number gutter and the drag handle.
    int pageWidth() const;
    // The first row of the strip that the viewport shows.
    int scrollOffset() const;
    int viewportHeight() const;
    // The first and last file page the viewport shows, or (-1, -1).
    QPair<int, int> visiblePageRange() const;
    // The width that shows the page on screen whole in `availableHeight`, kept in
    // 96..fallback. `fallback` is the width the reader chose.
    int fittedWidth(int availableHeight, int fallback) const;

    // Puts the middle of the current band in the middle of the viewport.
    void scrollToCurrentBand();
    // Does it again even when the band did not move, and repaints the box: an
    // edit that ends on the band the strip is already following has to bring the
    // strip back if the reader scrolled it somewhere else meanwhile.
    void followCurrentBand();
    // Puts one row of one page in the middle of the viewport.
    void scrollToRow(int page, int row);
    // Puts the top of one page at the top of the viewport. A page the view does
    // not lay out does nothing.
    void scrollToPage(int page);
    // Moves the strip by pixels, the way a key scroll does.
    void scrollBy(int pixels);
    // Drops the images outside `first`..`last`, except the pages of the bands on
    // screen. A whole-book view cannot keep every decoded page.
    void retainPageImages(int first, int last);
    // Browsing the strip: the menu of the region under a content position, or
    // nullptr when no page or region is there. Public so the window and the
    // tests can reach the actions without a blocking `exec`.
    QMenu *createBrowseRegionMenu(const QPoint &contentPosition);

    // The width of the page area, without the drag handle.
    static constexpr int HandleWidth = 8;
    // The narrowest slot on the right of the pages that carries the file-page
    // numbers. The slot grows past it when a book's numbers need more room, so
    // a four-digit page number is never cut off.
    static constexpr int NumberGutter = 24;
    // The narrowest the strip may be, so a very tall page can still be shown
    // whole beside the reading page.
    static constexpr int MinimumWidth = 96;

signals:
    // A drag of the right edge asks for a new width. The caller owns the
    // setting and the layout, so the strip itself does not grow.
    void widthDragged(int width);
    // A double click on the right edge asks the caller to fit the strip to the
    // page on screen again.
    void fitRequested();
    // The pages the viewport shows changed; the caller feeds their images.
    void visiblePagesChanged(int first, int last);
    // The reader scrolled the view. The whole-page view uses it to let the page
    // in the middle become the current slice.
    void positionChanged();
    // A Ctrl+wheel over the full view: the caller zooms like the reader does.
    void zoomRequested(int direction);
    // Browsing the strip: a click landed on this row of a file page. The caller
    // jumps to the slice that shows it, or to the nearest one on that page when
    // the row is a band the cut compressed.
    void regionActivated(int page, int row);
    // Browsing the strip: the reader asked to hide or show this region and edit
    // it. `compressed` is a band the automatic cut compressed, not a region the
    // reader can drop; the caller opens the manual cut there with the toggle
    // already applied.
    void regionEditRequested(int page, int top, int bottom, bool compressed);
    // The pointer asked for a line, removed one, or switched a region.
    void cutRequested(int page, int row);
    void cutRemoved(int page, int row);
    void discardToggled(int page, int top, int bottom);
    void lineSelected(int page, int row);
    void lineMoved(int page, int oldRow, int newRow);
    // A click in a blank range the automatic cut compressed: the caller adds or
    // removes a keep.
    void compressedToggled(int page, int top, int bottom);
    // The reader dragged the top (0) or bottom (1) edge of a current band to a
    // new stored row. The caller moves that cut.
    void bandMoved(int page, int oldRow, int newRow);
    // The reader dragged the whole box of a single-band page: both cuts move by
    // the same amount.
    void bandBoxMoved(int page, int oldTop, int oldBottom, int newTop, int newBottom);
    // The focus click guard consumed the press.
    void focusGuardUsed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void leaveEvent(QEvent *event) override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    class Canvas;

    int handleWidth() const;
    // Whether a point is on the drag handle of the right edge.
    bool overHandle(const QPoint &position) const;
    // The pointer says what the edge does: a left-right cursor over the handle
    // (or while it is dragged), the drawing cursor everywhere else.
    void refreshCursor();
    QVector<int> shownPages() const;
    QVector<int> referencePages() const;
    QSize pageSizeOf(int page) const;
    int storedPageHeight(int page) const;
    qreal scaleOf(int page) const;
    int pageAtY(int y) const;
    // The page under a point, but only inside its rectangle: the whole-page view
    // centres a page and leaves a margin on each side, and a click there is not a
    // row of the page.
    int pageAtPosition(const QPoint &position) const;
    int rowAt(int page, int y) const;
    Webtoon::UserMarks layerMarks() const;
    void rebuildLayout(int focusPage = -1);
    void invalidateLayout(bool followBand, bool forceFollow = false);
    // A whole book can be taller than a widget may be. The full view then lays
    // out the pages that fit around `focusPage`; a page turn moves the window.
    void updatePageWindow(int focusPage);
    void applyLayoutGeometry();
    void emitVisiblePages();
    void canvasPressed(const QPoint &position);
    void canvasMoved(const QPoint &position);
    void canvasReleased(const QPoint &position);
    int lineNear(int page, int row, int *kind) const;
    void showRegionMenu(const QPoint &contentPosition);
    void paintCanvas(QPainter &painter) const;

    QScrollArea *scroll = nullptr;
    Canvas *canvas = nullptr;

    QVector<Webtoon::Slice> currentBands;
    QHash<int, QImage> images;
    QHash<int, QVector<int>> boundaries;
    QHash<int, QVector<int>> automaticBoundaries;
    QHash<int, QVector<QPair<int, int>>> compressedRanges;
    QVector<Webtoon::UserCut> userCuts;
    QVector<Webtoon::UserDiscard> discards;
    QVector<Webtoon::DisabledCut> disabledCuts;

    // The whole book, when the view shows it.
    int bookPageCount = 0;
    QVector<QSize> pageSizes;
    // The slice of the book laid out in the full view, for a book too tall for
    // one widget. `last < first` means the whole book.
    int pageWindowFirst = 0;
    int pageWindowLast = -1;
    QHash<int, int> pageTops;
    QHash<int, int> pageHeights;
    int totalHeight = 0;
    // The width and the left edge every page of the layout was built with. The
    // painter uses them, never a width it computes again: a page rectangle can
    // not mix a new width with heights from another one.
    int layoutPageWidth = 0;
    int layoutPageLeft = 0;
    int layoutBuildsMade = 0;
    int lastFollowedPage = -1;
    int lastFollowedTop = -1;
    QPair<int, int> lastVisibleRange = qMakePair(-1, -1);

    QColor boxColor = QColor(0x5B, 0x9B, 0xD5);
    QColor cutColor = QColor(0x5B, 0x9B, 0xD5);
    QColor dimColor = QColor(0, 0, 0);
    QColor removal = QColor(0xC6, 0x28, 0x28);
    QColor automaticColor = QColor(238, 238, 242);
    QColor disabledColor = QColor(140, 140, 148);
    // The full view's ground: the reader's background colour.
    QColor groundColor = QColor(18, 18, 21);

    bool fullView = false;
    // The full view's display: a fit mode and a zoom percent, both owned by the
    // manual cut's whole-page view and stored with it. The strip ignores them
    // and fills its width.
    DisplayFit displayFitValue = DisplayFit::Page;
    int displayZoomValue = 100;
    // The page the fit is measured on, taken once when the view opens.
    QSize displayReference;
    int zoomNotice = 0;
    QTimer *zoomNoticeTimer = nullptr;
    bool drawingEnabled = false;
    bool bandsEditable = false;
    int pendingBand = -1;
    int pendingEdge = -1;
    int pendingBandRow = -1;
    bool bandDragging = false;
    bool boxDragging = false;
    int boxPage = -1;
    int boxStartRow = 0;
    int boxOldTop = 0;
    int boxOldBottom = 0;
    int boxNewTop = 0;
    int boxNewBottom = 0;
    int selectedPage = -1;
    int selectedRow = -1;

    bool resizing = false;
    int resizeStartX = 0;
    int resizeStartWidth = 0;
    // The pointer is on the drag handle: the grip lights up and the cursor says
    // the edge can be dragged.
    bool handleHovered = false;
    bool focusClickArmed = false;
    bool pressed = false;
    bool dragged = false;
    QPoint pressPosition;
    int pendingPage = -1;
    int pendingRow = -1;
    bool movingLine = false;
    int movingPage = -1;
    int movingRow = -1;
    int hoverPage = -1;
    int hoverRow = -1;
};

#endif // WEBTOON_SOURCE_MAP_H

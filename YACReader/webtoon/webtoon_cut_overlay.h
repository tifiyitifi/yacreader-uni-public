#ifndef WEBTOON_CUT_OVERLAY_H
#define WEBTOON_CUT_OVERLAY_H

#include "webtoon_menu_context.h"
#include "webtoon_region_model.h"

#include <QColor>
#include <QLineF>
#include <QPair>
#include <QPixmap>
#include <QWidget>

// The marks of the webtoon line editor, painted over one file page: the cut
// lines, the regions the reader dropped, and the line being dragged.
//
// The overlay only paints marks; the page itself is drawn by the widget below
// it. Its geometry is the page rectangle grown by `overhang` on each side, so
// a line can stick out of the drawing on both sides, which is how the editor
// shows that a line crosses the whole page.
//
// One overlay is one band of a file page. A joined slice, a gap page and the
// source view show several bands, so one file page can own several overlays,
// each with its own row window.
class WebtoonCutOverlay : public QWidget
{
    Q_OBJECT

public:
    explicit WebtoonCutOverlay(QWidget *parent = nullptr);

    // The file page under the overlay and how many stored rows it has.
    void setPage(qint32 page, qint32 pageHeight);
    qint32 page() const { return currentPage; }
    int pageHeight() const { return pageRows; }

    // The stored row at the top of the widget and the widget pixels per stored
    // row. A row outside the window is not drawn; the caller keeps both in step
    // with the image it laid out.
    void setRowWindow(qint32 firstRow, qreal pixelsPerRow);
    qint32 firstRow() const { return rowWindowFirst; }
    qreal pixelsPerRow() const { return rowScale; }

    // The regions of this page, as `buildPageRegions` returns them. A region
    // that belongs to another page is ignored.
    void setRegions(const QVector<Webtoon::CutRegion> &regions);
    const QVector<Webtoon::CutRegion> &regions() const { return pageRegions; }

    // The blank bands the automatic cut compressed on this page, as the strip
    // knows them. A right click inside one asks for it back; a left click still
    // only adds a line.
    void setCompressedRanges(int page, const QVector<QPair<int, int>> &ranges);

    // The lines of the page, by kind. They are all drawn across the page, with
    // the overhang on both sides: white automatic cuts, grey automatic cuts the
    // reader disabled, and light blue lines of the reader. The regions only
    // colour the rows; they do not decide which rows are lines.
    void setLines(const QVector<int> &automatic, const QVector<int> &disabled, const QVector<int> &user);
    // The frozen page image of the drawing session. While it is set, the overlay
    // paints the page itself, so a line added inside it does not make the reader
    // below reload a smaller page. An empty image leaves the page below visible.
    //
    // `source` is the part of the image this overlay shows. One band of a slice
    // that joins two file pages is one overlay over a part of the same frozen
    // image; a single-band page passes the whole image.
    void setFrozenImage(const QPixmap &image, const QRect &source = QRect());
    void clearFrozenImage();
    bool hasFrozenImage() const { return !frozen.isNull(); }
    QRect frozenSource() const { return frozenArea; }

    // The line the reader selected, or -1. The viewer listens to `lineSelected`
    // and asks the panel to show the actions of that line.
    int selectedLine() const { return selectedRow; }
    // Selects the line at `row` of `page`, or clears the selection when the row
    // is not on this overlay's page or not in its row window. The viewer routes
    // a selection made in one band to every band of that page, and only the band
    // whose rows hold the line keeps it: another band must not pin it to an edge.
    void setSelectedLine(qint32 page, int row);
    void clearSelection();
    // The region the cut session is on, outlined so the reader can tell the
    // current cut region from the others while the whole page is open. A region
    // of another page, or an empty one, clears the mark.
    void setCurrentRegion(qint32 page, int top, int bottom);
    // Whether the context menu offers `Set as the current cut region`. Only the
    // whole page has slices that can be named this way; the sliced page already
    // is the current one.
    void setRegionPickEnabled(bool enabled);
    bool regionPickEnabled() const { return regionPick; }
    qint32 currentRegionPage() const { return currentRegion.page; }
    int currentRegionTop() const { return currentRegion.top; }
    int currentRegionBottom() const { return currentRegion.bottom; }
    // The region under the pointer, for Delete/Backspace with no line selected.
    bool hoveredRegion(int *page, int *top, int *bottom) const;

    // Whether a pointer may draw, remove and toggle here. The reader turns this
    // off for a rotated or mirrored page.
    void setDrawingEnabled(bool enabled);
    bool isDrawingEnabled() const { return drawingEnabled; }

    // Which edges of the editing frame are painted. One joined slice is one
    // frozen page split into bands, so only the first band draws the top edge
    // and only the last one draws the bottom edge; the whole page keeps one
    // frame instead of one frame per band. All four are on by default.
    void setFrameEdges(bool top, bool bottom, bool left, bool right);
    bool frameTop() const { return drawFrameTop; }
    bool frameBottom() const { return drawFrameBottom; }
    bool frameLeft() const { return drawFrameLeft; }
    bool frameRight() const { return drawFrameRight; }

    // The page junction under this band, drawn on the band above it: a line at
    // the bottom edge with a small `above│below` label. Only a slice that joins
    // two file pages has one; an empty label means no seam.
    void setSeam(const QString &label);
    void clearSeam();
    QString seamLabel() const { return seamText; }
    // The y of the seam line inside the widget, or -1 when there is no seam.
    qreal seamY() const;

    // A press that only brings the window back to the front: the first click
    // after the reader returns to the reader window must not leave a line.
    void setFocusClickGuard(bool armed);
    bool focusClickGuard() const { return focusClickArmed; }

    // How far the lines stick out of the page on each side, in pixels. The
    // caller grows the widget by the same amount; the value is kept in
    // `0..200`, the range of the setting.
    void setOverhang(int pixels);
    int overhang() const { return lineOverhang; }

    // The line colour for the reader's lines and the colour of a dropped region
    // (fill and badge). The faint automatic lines are the same colour as the
    // reader's, at a lower alpha.
    void setCutColor(const QColor &color);
    void setRemovalColor(const QColor &color);
    void setAutomaticColor(const QColor &color);
    void setDisabledColor(const QColor &color);
    QColor cutColor() const { return lineColor; }
    QColor removalColor() const { return removal; }

    // The page area inside the widget: the overhang margins are the parts the
    // lines are allowed to use. `lineForRow` is the line the editor paints.
    QRect pageRect() const;
    QLineF lineForRow(int row) const;
    QRectF regionRect(const Webtoon::CutRegion &region) const;

    // The stored row at a widget y, clamped to the page, and the y of a row.
    int rowAt(qreal y) const;
    qreal yForRow(int row) const;

    // The row of the line being dragged, or -1 when nothing is being dragged.
    int pendingRow() const { return pending; }
    void cancelPreview();

    // Asks for the region under `row` to be kept or dropped, the way the right
    // click menu does: a compressed band is asked for, a visible region is
    // marked compressed. Public so the window and the tests can reach it without
    // opening a modal menu.
    void requestRegionToggle(int row);

signals:
    // A click or a drag asked for a line at this row.
    void cutRequested(int page, int row);
    // A click landed on one of the reader's lines.
    void cutRemoved(int page, int row);
    // The reader asked for a region to be kept or dropped.
    void discardToggled(int page, int top, int bottom);
    // The reader asked for a blank band the automatic cut compressed to be
    // shown again.
    void compressedToggled(int page, int top, int bottom);
    // The reader selected a line, or moved it to a new row.
    void lineSelected(int page, int row);
    void lineMoved(int page, int oldRow, int newRow);
    // The focus click guard consumed the press: the viewer clears it from every
    // editing surface.
    void focusGuardUsed();
    // The reader asked for the page menu at this point. The overlay does not
    // build it: the frame that owns the actions does, from the row the pointer
    // is on, so the menu and the tool window offer the same commands.
    void contextMenuRequested(const Webtoon::MenuContext &context, const QPoint &globalPos);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    // A click that did not move adds a line at the pointer; a press on a line
    // moves that line. The threshold is in widget pixels, so it stays a click at
    // any zoom.
    static constexpr int DragThreshold = 4;

    const Webtoon::CutRegion *regionUnder(int row) const;
    int rowTolerance() const;
    int visibleRows() const;
    // Whether `row` is one of the rows this band lays out. A page can own
    // several bands, and a row outside this one has no place on its widget.
    bool rowInWindow(int row) const;
    // Whether a line may be added at `row`: not a page edge, and not within the
    // click tolerance of a line the page already has. A click and the release of
    // a drag share it, so neither can stack a line that changes nothing.
    bool canCutAt(int row) const;
    // -1 when no line is within the click tolerance. `kind` says which list the
    // row came from.
    int lineNear(int row, int *kind) const;
    bool isUserLine(int row) const;
    bool isDisabledLine(int row) const;
    // The casing of the selected line: the opposite of the drawing's tone under
    // its row, sampled from the frozen page. Cached per selection and pixmap.
    QColor contrastAgainstRow(int row) const;
    mutable qint64 toneKey = -1;
    mutable QColor selectedCasing = QColor(0, 0, 0, 235);

    qint32 currentPage = 0;
    int pageRows = 0;
    qint32 rowWindowFirst = 0;
    qreal rowScale = 1.0;

    QVector<Webtoon::CutRegion> pageRegions;
    QVector<QPair<int, int>> compressedRanges;
    qint32 compressedPage = -1;
    QVector<int> automaticLines;
    QVector<int> disabledLines;
    QVector<int> userLines;
    struct CurrentRegion {
        qint32 page = -1;
        int top = 0;
        int bottom = 0;
    };
    CurrentRegion currentRegion;
    bool regionPick = false;
    QPixmap frozen;
    QRect frozenArea;
    int selectedRow = -1;
    bool drawingEnabled = false;
    bool drawFrameTop = true;
    bool drawFrameBottom = true;
    bool drawFrameLeft = true;
    bool drawFrameRight = true;
    QString seamText;
    bool focusClickArmed = false;
    int lineOverhang = 24;
    QColor lineColor = QColor(0x5B, 0x9B, 0xD5);
    QColor removal = QColor(0xC6, 0x28, 0x28);
    QColor automatic = QColor(235, 235, 240);
    QColor disabled = QColor(140, 140, 148);

    bool pressed = false;
    bool dragged = false;
    QPoint pressPosition;
    int pending = -1;
    // A press that starts on a line moves that line; anywhere else draws a new
    // one. `movingRow` is the old row while the drag is in progress.
    bool movingLine = false;
    int movingRow = -1;
    int movingKind = 0;
    int hoveredRow = -1;
};

#endif // WEBTOON_CUT_OVERLAY_H

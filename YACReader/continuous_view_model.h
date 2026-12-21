#ifndef CONTINUOUS_VIEW_MODEL_H
#define CONTINUOUS_VIEW_MODEL_H

#include <QObject>
#include <QSize>
#include <QVector>

class ContinuousViewModel : public QObject
{
    Q_OBJECT
public:
    explicit ContinuousViewModel(int maximumLayoutHeight, QObject *parent = nullptr);

    void reset();

    void setNumPages(int count);
    // How each page is fitted to the viewport before the zoom is applied. The
    // default keeps the reader's continuous scroll at fit width. The original
    // page browsing uses the other three so W / V / A work there as in the
    // paged reader.
    enum class FitMode {
        Width,
        Height,
        Page,
        FullSize,
    };
    void setFitMode(FitMode mode);
    FitMode fitMode() const { return fitModeValue; }
    void setZoomFactor(int zoom);
    void setViewportSize(int width, int height);
    void setScrollYFromUser(int scrollY);
    void setAnchorPage(int page);
    void setCurrentPage(int page);
    void setPageNaturalSize(int pageIndex, const QSize &size);
    // Sets the natural size of many pages at once, for a caller that already
    // knows them (a webtoon's stored page sizes). One recompute instead of one
    // per page, so the layout never jumps while the sizes arrive.
    void setPageNaturalSizes(const QVector<QSize> &sizes);
    // An exact screen-pixels-per-source-pixel scale for a caller that measures
    // the pages itself (the manual cut's whole page fits one original page). A
    // value of 0 restores the reader's fit-width zoom. The zoom percent is an
    // integer, which is too coarse for a strip of very tall pages.
    void setFixedScale(qreal scale);
    qreal fixedScale() const { return fixedScaleValue; }

    // spread-join: pages that start a detected spread. The page after such a
    // start is hidden: the pair occupies one slot and only the composed picture
    // has a size. Passing an empty vector turns joining off. Returns true when
    // the set of pairs changed.
    bool setJoinedPairs(const QVector<bool> &starts);
    // page-edit: pages the preview rule hides. They keep their index but take no
    // height, the same way the second half of a joined spread does. An empty
    // vector (or one with every page true) turns the filter off.
    void setFilteredPages(const QVector<bool> &visible);
    bool hasFilteredPages() const { return !filteredOut.isEmpty(); }
    bool pageIsHidden(int page) const;
    // Source page that owns the slot at `page`: the first half of a pair, or the
    // page itself.
    int slotStartFor(int page) const;

    int numPages() const;
    int totalHeight() const;
    int scrollY() const;
    int viewportHeight() const;
    int zoomFactor() const;

    int centerPage() const;
    int readingProgressPage() const;
    int yPositionForPage(int pageIndex) const;
    int pageAtY(int y) const;
    QSize scaledPageSize(int pageIndex) const;

signals:
    void stateChanged();

private:
    struct LayoutSnapshot {
        QVector<int> yPositions;
        QVector<QSize> scaledSizes;
        int totalHeight = 0;
    };

    struct ViewportAnchor {
        int pageIndex = -1;
        float offsetRatio = 0.0f;
        bool valid = false;
    };

    enum class RecomputePolicy {
        PreserveViewportAnchor,
        PreserveScrollClamped,
        ScrollToPageTop
    };

    void recompute(RecomputePolicy policy, int targetPage = -1);
    LayoutSnapshot buildLayoutSnapshot(int width) const;
    // Maps a hidden page to the first half of its pair, so scrolling and progress
    // never stop on a page that has no slot.
    int visiblePageFor(int page) const;
    ViewportAnchor anchorFromViewport(const LayoutSnapshot &snapshot, int scrollY, int viewportHeight) const;
    int resolveAnchorToScrollY(const LayoutSnapshot &snapshot, const ViewportAnchor &anchor, int viewportHeight) const;
    int pageAtY(const LayoutSnapshot &snapshot, int y) const;
    int maxScrollFor(const LayoutSnapshot &snapshot) const;
    QSize scaledPageSizeForWidth(int pageIndex, int width) const;
    float scaleForPage(int pageIndex, int width) const;

    int numPagesValue = 0;
    QVector<QSize> pageSizes;
    // spread-join: true on the pages that start a joined pair.
    QVector<bool> joinedStarts;
    // page-edit: true on the pages the preview hides.
    QVector<bool> filteredOut;
    QSize defaultPageSize { 800, 1200 };

    int zoomFactorValue = 100;
    FitMode fitModeValue = FitMode::Width;
    // A caller-measured scale; 0 means the fit mode times the zoom.
    qreal fixedScaleValue = 0.0;
    int viewportWidth = 0;
    int viewportHeightValue = 0;
    int scrollYValue = 0;
    int anchorPage = -1;
    int maximumLayoutHeightValue = 0;

    LayoutSnapshot layoutSnapshot;
};

#endif // CONTINUOUS_VIEW_MODEL_H

#ifndef RENDER_H
#define RENDER_H

#include "comic.h"
// spread-join: page grouping and the seam analysis of "join page manga spreads".
#include "spread_join/spread_detector.h"
#include "spread_join/spread_override_store.h"
#include "spread_join/spread_state.h"
// webtoon: cut tall webtoon pages into page-sized virtual pages.
#include "double_page_layout.h"
#include "webtoon/webtoon_detector.h"
#include "webtoon/webtoon_position.h"
#include "webtoon/webtoon_scanner.h"
#include "webtoon/webtoon_sidecar.h"
#include "webtoon/webtoon_slicer.h"
#include "webtoon/webtoon_state.h"
#include "webtoon/webtoon_transform.h"
#include "webtoon/webtoon_wait.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QReadWriteLock>
#include <QRunnable>
#include <QSet>
#include <QSize>
#include <QThread>
#include <QThreadPool>
#include <QTransform>
#include <QVector>

#include <functional>
#include <memory>
//-----------------------------------------------------------------------------
// FILTERS
//-----------------------------------------------------------------------------

#include <QThread>

class Comic;
class ComicDB;
class Render;
class SpreadScanner;
class QTimer;

namespace Webtoon {
class MeasurementLog;
class Scanner;
enum class ScanPriority;
}

class ImageFilter
{
public:
    ImageFilter() { };
    virtual ~ImageFilter() { };
    virtual QImage setFilter(const QImage &image) = 0;
    inline int getLevel() { return level; };
    inline void setLevel(int l) { level = l; };

protected:
    int level;
};

class MeanNoiseReductionFilter : public ImageFilter
{
public:
    enum NeighborghoodSize { SMALL = 9,
                             LARGE = 25 };
    MeanNoiseReductionFilter(enum NeighborghoodSize ns = SMALL);
    QImage setFilter(const QImage &image) override;

private:
    enum NeighborghoodSize neighborghoodSize;
};

class MedianNoiseReductionFilter : public ImageFilter
{
public:
    enum NeighborghoodSize { SMALL = 9,
                             LARGE = 25 };
    MedianNoiseReductionFilter(enum NeighborghoodSize ns = SMALL);
    QImage setFilter(const QImage &image) override;

private:
    enum NeighborghoodSize neighborghoodSize;
};

class BrightnessFilter : public ImageFilter
{
public:
    BrightnessFilter(int l = -1);
    QImage setFilter(const QImage &image) override;
};

class ContrastFilter : public ImageFilter
{
public:
    ContrastFilter(int l = -1);
    QImage setFilter(const QImage &image) override;
};

class GammaFilter : public ImageFilter
{
public:
    GammaFilter(int l = -1);
    QImage setFilter(const QImage &image) override;
};

//-----------------------------------------------------------------------------
// RENDER
//-----------------------------------------------------------------------------

class PageRender : public QThread
{
    Q_OBJECT
public:
    PageRender();
    // `bands` are the pieces of stored pages this virtual page shows, in reading
    // order: one band for a slice inside a page, two when it crosses the seam
    // between joined pages. Empty means the whole of `numPage`. `transform` is
    // the reader's orientation of this one virtual page (see
    // `webtoon_transform.h`): the book rotation and the page transform add up.
    PageRender(Render *render, int numPage, int sliceIndex, const QByteArray &rawData, QImage *page, unsigned int degrees = 0, QVector<ImageFilter *> filters = QVector<ImageFilter *>(), const QVector<Webtoon::Slice> &bands = QVector<Webtoon::Slice>(), quint8 transform = 0);
    int getNumPage() { return numPage; };
    // webtoon: which band of that page this render decodes.
    int getSlice() const { return sliceIndex; };
    void setData(const QByteArray &rawData) { data = rawData; };
    void setPage(QImage *p) { page = p; };
    void setRotation(unsigned int d) { degrees = d; };
    void setFilters(QVector<ImageFilter *> f) { filters = f; };

private:
    int numPage;
    int sliceIndex;
    QByteArray data;
    QImage *page;
    unsigned int degrees;
    QVector<ImageFilter *> filters;
    // webtoon: the page is decoded once and shared by all of its slices; only
    // the rows of the band are copied out.
    QVector<Webtoon::Slice> bands;
    quint8 transform;
    void run() override;
    Render *render;
signals:
    void pageReady(int);
};
//-----------------------------------------------------------------------------
// RENDER
//-----------------------------------------------------------------------------

/*class DoublePageRender : public PageRender
{
        Q_OBJECT
public:
                DoublePageRender(Render * render, int firstPage, const QByteArray & firstPageData,const QByteArray & secondPageData, QImage * page,unsigned int degrees=0, QVector<ImageFilter *> filters = QVector<ImageFilter *>());
private:
        int numPage;
        QByteArray data;
        QByteArray data2;
                QImage * page;
        unsigned int degrees;
        QVector<ImageFilter *> filters;
        void run();
        Render * render;
signals:
        void pageReady(int);

};
*/

class Render : public QObject
{
    Q_OBJECT
public:
    Render();
    ~Render() override;

    // webtoon: what taking the page on screen apart would do. A page is one page
    // either because the reader joined it (`Manual`), because the seam
    // measurement joined two files (`Automatic`), or because the page rule
    // folded two drawings of one file page into it (`Fold`). The kind only says
    // which mark to remove; the reader sees one `Cancel the join` entry and
    // joins the separated pages back with the ordinary join buttons (0053).
    // `pair` is the seam index, the file page above it.
    struct WebtoonUnjoinAction {
        enum class Kind {
            None,
            Manual,
            Automatic,
            Fold,
        };
        Kind kind = Kind::None;
        int pair = -1;
    };
    WebtoonUnjoinAction currentWebtoonUnjoinAction() const;

public slots:
    void render();
    QPixmap *getCurrentPage();
    QPixmap *getCurrentDoublePage(qreal *seamRatio = nullptr, Qt::Orientation *seamOrientation = nullptr);
    QPixmap *getCurrentDoubleMangaPage(qreal *seamRatio = nullptr, Qt::Orientation *seamOrientation = nullptr);
    bool currentPageIsDoublePage();
    // spread-join: true when the pair on screen is one picture split in two, so
    // the viewer must not draw the book fold shadow over it.
    bool currentPairIsJoinedSpread() const;
    // spread-join: single page mode joins too. A detected spread is shown as one
    // picture and a step crosses both pages of it. This is the whole point of the
    // option: the reader wants the artwork whole, not one half at a time.
    void setSpreadJoinEnabled(bool enabled);
    bool isSpreadJoinEnabled() const { return spreadJoinEnabled; }
    // spread-join: a hard view constraint (the comparison panes, the page-mark
    // mode) that takes both automatic and manual spreads off the screen without
    // touching either setting.
    void setSpreadJoinAllowed(bool allowed);
    bool isSpreadJoinAllowed() const { return spreadJoinAllowed; }
    // spread-join: the last page whose shape the background scan has measured,
    // -1 before the first result. The scan stops early on a book with no
    // spreads, so this also tells how far it got before giving up.
    int spreadScannedPage() const { return spreadScannedThrough; }
    bool isSpreadScanAborted() const { return spreadScanAborted; }
    // Whether the background scan is running or still has pages to read.
    bool isSpreadScanActive() const { return spreadScanActive(); }
    // spread-join: the reader's manual verdicts on adjacent pairs. A verdict
    // beats the background scan: `continuous` true joins the pair, false never
    // does. The pair index is the first page of the pair.
    bool hasSpreadOverride(int pair) const;
    // spread-join: the pair the current view edits, or -1 when there is no next page.
    int currentSpreadPair() const;
    // Marks the pair on screen as not a spread; again undoes the mark.
    void markCurrentPairNotSpread();
    // Joins the pair on screen by hand with `side` holding the left half,
    // measuring that side's geometry now. Pressing the side that is already
    // joined by hand drops the verdict and lets the scan decide again.
    void setCurrentPairSide(SpreadJoin::SeamSide side);
    // spread-join: true while a manual double page offset holds the automatic
    // grouping back. The panel has to say so instead of claiming the pair is
    // joined: while it is set, nothing is composed at all.
    bool isSpreadJoinSuspended() const { return spreadJoinSuspended; }
    // Drops every verdict of the open comic.
    bool clearAllSpreadOverrides();
    // spread-join: continuous scroll has its own switch and its own pipeline
    // (see ContinuousPageProvider); Render only supplies the scan results.
    void setSpreadJoinContinuousEnabled(bool enabled);
    bool isSpreadJoinContinuousEnabled() const { return spreadJoinContinuousEnabled; }
    // Re-reads the detector settings and scans the open comic again.
    void refreshSpreadDetection();
    // spread-join: where this comic's scan and manual verdicts are stored. The
    // viewer sets it before the comic is loaded; createComic() fills the path.
    void setSpreadStoreKey(const SpreadJoin::SpreadStoreKey &key);
    // spread-join: forget the stored automatic scan and measure the open comic
    // again. The manual verdicts are kept: they are the reader's, not the scan's.
    void rescanSpreads();
    // True while the viewer shows the continuous scroll pipeline. The page
    // grouping must stay out of the way there: its only client is goTo().
    void setContinuousMode(bool enabled);
    bool isContinuousMode() const { return continuousMode; }
    bool pageStartsJoinedSpread(int page) const;
    bool pageEndsJoinedSpread(int page) const;
    const QVector<SpreadJoin::SpreadAnalysis> &spreadAnalysisList() const { return spreadAnalyses; }
    // The analysis a pair is judged by: the verdict when there is one, the
    // scan result otherwise. Used by the floating panel.
    SpreadJoin::SpreadAnalysis effectiveSpreadAnalysis(int pair) const;
    // Whether the pair is judged at all: a verdict, or a scanned result.
    bool isSpreadPairKnown(int pair) const;
    // The scan results with the reader's verdicts laid over them, for the
    // continuous pipeline which draws through ContinuousPageProvider. The
    // reader's verdicts are always included; the scan results join only while
    // the continuous automatic switch is on.
    QVector<SpreadJoin::SpreadAnalysis> effectiveSpreadAnalysisList() const;
    const QImage *bufferedImage(int absolutePageIndex) const;

    // --- webtoon: read a long vertical strip as page-sized slices -----------
    // The paged reader shows one band of a file page at a time. Continuous
    // scroll already reads a webtoon the way it was drawn, so it keeps whole
    // pages. A page is only shown once its bytes are loaded, and the page header
    // is measured at that moment, so nothing ever has to wait for a measurement:
    // the slices of the page on screen are always known.
    void setWebtoonSlicingEnabled(bool enabled);
    bool isWebtoonSlicingEnabled() const { return webtoonSlicingEnabled; }
    // webtoon: how the drawings of the book are turned into pages. Each setter
    // only changes the cut points, so the measurement stays valid and nothing is
    // read again; the page on screen is kept by its drawing, not its number.
    void setWebtoonMinPanelAspect(qreal aspect);
    qreal getWebtoonMinPanelAspect() const { return webtoonMinPanelAspect; }
    // The largest change of brightness allowed across an empty band. Unlike the
    // other settings of the page rule, this one changes which measured bands are
    // gaps at all, so changing it rebuilds the gaps from the stored measurement.
    void setWebtoonBandDrift(int drift);
    int getWebtoonBandDrift() const { return webtoonBandDrift; }
    void setWebtoonWidthTolerance(int percent);
    int getWebtoonWidthTolerance() const { return webtoonWidthTolerance; }
    void setWebtoonGapMode(Webtoon::GapMode mode);
    Webtoon::GapMode getWebtoonGapMode() const { return webtoonGapMode; }
    // webtoon: how much blank a compressed band keeps on each side of a drawing,
    // in stored pixels or as a share of the page width. Only the margin changes:
    // no page is read again.
    void setWebtoonGapMarginMode(Webtoon::GapMarginMode mode);
    Webtoon::GapMarginMode getWebtoonGapMarginMode() const { return webtoonGapMarginMode; }
    void setWebtoonGapMarginPixels(int pixels);
    int getWebtoonGapMarginPixels() const { return webtoonGapMarginPixels; }
    void setWebtoonGapMarginPercent(qreal percent);
    qreal getWebtoonGapMarginPercent() const { return webtoonGapMarginPercent; }
    // webtoon: the tallest a page may be as a multiple of its width. A page
    // taller than this is cut at an empty band inside it, so a comic exported as
    // very long pages still reads in steps. Zero turns the rule off.
    void setWebtoonPageAspect(qreal aspect);
    qreal getWebtoonPageAspect() const { return webtoonPageAspect; }
    // webtoon: while the formal table has not reached the page on screen, a
    // display-only table cuts the page and up to this many pages below it from
    // their own window. Zero turns it off (the page stays whole until the
    // formal table reaches it).
    void setWebtoonViewWindowPages(int pages);
    int getWebtoonViewWindowPages() const { return webtoonViewWindowPages; }
    // True while the slice on screen comes from that provisional table and the
    // page is not editable or storable yet.
    bool isWebtoonProvisionalView() const;
    // The bands of the slice the reader sees, formal or provisional.
    QVector<Webtoon::Slice> displaySliceBandsOf(int sourcePage, int slice) const;
    // webtoon: every empty band the edge measurement finds is compressed by
    // default. The list below is the exception the reader can add: colours whose
    // bands stay on the page. It never decides where a page ends, only whether
    // the blank rows are dropped.
    QVector<Webtoon::BackgroundCandidate> backgroundCandidateList() const { return webtoonBackgroundCandidates; }
    QVector<Webtoon::BackgroundColor> backgroundKeepList() const { return webtoonBackground; }
    // Applies the exception list: the bands are cut again from the stored
    // measurement, so nothing has to be decoded.
    void setWebtoonBackgroundKeepList(const QVector<Webtoon::BackgroundColor> &keep);
    // webtoon: the reader has seen the window; the note in the panel can say so.
    void markWebtoonBackgroundAsked();
    // Progress of the measurement, for the floating panel. Cheap getters; the
    // panel is told to refresh with `webtoonProgressChanged`.
    // Whether the archive backend reported the open comic as a solid archive,
    // or that it is not one; Unknown until it answers or when it cannot tell.
    ArchiveSolid webtoonArchiveSolid() const { return webtoonArchiveSolidValue; }
    // Where the measurement of this open book came from: a fresh measurement or
    // a state resumed from the database, the cache or the measurement log.
    Webtoon::MeasurementOrigin webtoonMeasurementOrigin() const { return webtoonMeasurementOriginValue; }
    // True while the page on screen has no bytes yet and they can still arrive
    // from the sequential loader or a read on demand.
    bool isCurrentPageWaitingForBytes() const;
    int webtoonMeasuredPages() const { return webtoonShapesMeasured; }
    // How many pages the sequential loader has produced so far. The panel shows
    // it while the file is read; it is not the measurement.
    int webtoonPagesDelivered() const { return webtoonPagesDeliveredValue; }
    int webtoonTotalPages() const { return webtoonShapes.size(); }
    // How many pages the machine has cut since the book was opened. A reader's
    // line must leave it alone: it never re-cuts the book.
    int webtoonCutPasses() const { return webtoonCutsMade; }
    // How many source rows those cuts walked. A pass says how often the slicer
    // was called; this says how much of the book it read, which is what a
    // step that recuts one run from its start costs.
    qint64 webtoonCutRows() const { return webtoonRowsCut; }
    // How many times a run table was rebuilt from the automatic table. A layer
    // step that changes one page rebuilds only that page's run (W131).
    int webtoonRunRebuilds() const { return webtoonRunRebuildsMade; }
    int webtoonMeasuredContentPages() const;
    int webtoonSeamPairsMeasured() const;
    int webtoonSeamPairsTotal() const { return webtoonSeams.size(); }
    // The virtual page that shows `sourcePage`, or -1. Works while the book is
    // still being measured, with the numbering of the moment.
    int virtualPageOfSourcePage(int sourcePage) const;
    // webtoon: the tallest page of the file. The page limit and the yellow mark
    // are both relative to it.
    int webtoonMaxSourceHeight() const { return webtoonMaxSourceHeightValue; }
    // webtoon: the reader wants this page to continue the one above it (or the one
    // below it), even across the boundary between two files. The join is stored as
    // (page, row) of the page below, like a split mark, so a re-cut keeps it on the
    // drawing. False when there is nothing to join (first page of the book, or the
    // widths do not match).
    bool joinCurrentPageWithPrevious();
    bool joinCurrentPageWithNext();
    // Whether those two would be accepted, for the buttons of the panel.
    bool canJoinCurrentPageWithPrevious() const;
    bool canJoinCurrentPageWithNext() const;
    // Takes the page on screen apart where it was joined: the reader's own join
    // is dropped, or the machine's seam join is marked `0` (its answer and the
    // measurement keep their rows). A page the machine cut as one page without
    // joining anything is left alone. False when there is no join to take back.
    bool unjoinCurrentPage();
    bool currentPageHasManualJoin() const;
    // webtoon: the reader's own cutting layer, applied after the automatic table.
    // It is the only place a reader-drawn line or a dropped range lives; the
    // automatic table is never rewritten by it.
    const Webtoon::UserMarks &userMarks() const { return webtoonUserMarks; }
    // Applies one edit to the layer and rebuilds the run of the edited page from
    // the automatic pages it already has. The callback may append, remove or
    // reorder; the layer is normalized after it, and an edit that leaves it
    // unchanged returns false. `page` and `row` name the edit, `anchorRow` keeps
    // the reader on it, and `anchorPage` names the file page of the current cut
    // when the edited band is on another page of a joined slice. The machine's
    // cut is not run again: a reader's mark never changes it.
    bool editWebtoonUserMarks(const std::function<void(Webtoon::UserMarks *)> &edit, int page, int row,
                              int anchorRow = -1, int anchorPage = -1);
    // The layer is a draft until the reader saves, so an edit never writes to
    // disk by itself: the reader sees "Unsaved changes" and `Ctrl+S` (or leaving
    // the book, which saves) is what makes it final.
    bool webtoonUserMarksDirty() const { return webtoonMarksDirty; }
    // Writes the layer now, together with the measurement it belongs to, and
    // clears the dirty flag.
    void saveWebtoonUserMarks();
    // The rest of the user layer the history snapshots: hand joins, seam
    // overrides and the orientation marks.
    const QVector<QPoint> &manualJoins() const { return webtoonManualJoins; }
    const QVector<qint8> &seamOverrides() const { return webtoonSeamOverrides; }
    const QVector<Webtoon::TransformMark> &rotations() const { return webtoonRotations; }
    // Replaces the whole reader's layer with a snapshot from the history and
    // cuts the book again from it. The snapshot was taken from this book, so the
    // rows still name the same drawings.
    void restoreWebtoonLayer(const Webtoon::UserMarks &marks, const QVector<QPoint> &joins,
                             const QVector<qint8> &seams, const QVector<Webtoon::TransformMark> &rotations,
                             bool dirtyAfterRestore = true);
    // The history step of a frozen sliced canvas: only the reader's marks are
    // replaced. The automatic cut, the runs, the numbering, the anchor and the
    // page buffer are left as they are, so a step that changes nothing but the
    // lines costs the marks, not the book (W117, 0062). The caller repaints the
    // surface; no page or slicing change is announced.
    void applyWebtoonLayerOnly(const Webtoon::UserMarks &marks, bool dirtyAfterRestore);
    // The stored size of one file page, or an invalid size when it has not been
    // measured. The line editor needs the page height to build its regions.
    QSize webtoonPageSize(int sourcePage) const;
    // Whether `[top, bottom)` of `page` is nothing but measured blank, with no
    // band the reader asked to keep in it. A slice is a piece of drawing: a band
    // that is all padding is not a page, and drawing it is the white strip a join
    // can leave between two drawings.
    bool webtoonBandIsBlank(qint32 page, int top, int bottom) const;
    // The stored image of one file page, from the shared cache. The source strip
    // paints it; an unmeasured page answers a null image.
    QImage webtoonPageImage(int sourcePage);
    // Reads a page of a webtoon on demand when the sequential loader has not
    // delivered it yet. The continuous strip calls it for the rows in view so
    // jumping far into a long archive does not wait for every page before it.
    void prepareWebtoonPage(int sourcePage);
    // The automatic boundaries of one file page in the current run, for the
    // region model of the line editor. Empty when the page is not in a run.
    QVector<int> webtoonBoundariesForPage(int page) const;
    // The machine's own boundaries of one page, including cuts the reader has
    // disabled. The editor draws them white/grey; they never depend on the user
    // layer.
    QVector<int> webtoonAutomaticBoundariesForPage(int page) const;
    // The blank ranges the automatic cut left between two bands of the same
    // page. They are the ranges a `UserKeep` can bring back.
    QVector<QPair<int, int>> webtoonCompressedRangesForPage(int page) const;
    // Whether the page on screen has rows its cut hides or drops, which is what
    // "Restore hidden bands" brings back. A page that hides nothing has no
    // restore action to offer.
    bool currentPageHidesRows() const;
    // A hidden band shown for a moment, without touching the cut table: the
    // reader asked to see the rows the machine (or their own discard) hides.
    // `getCurrentPage` returns it while it lasts; the turns leave it and go on
    // beside it. A peek is not a step of the book and is never stored.
    bool setWebtoonPeek(int page, int top, int bottom);
    void clearWebtoonPeek();
    bool isWebtoonPeeking() const { return webtoonPeeking; }
    const Webtoon::Slice &webtoonPeekBand() const { return webtoonPeekSlice; }
    // The rows of one file page, composed like a slice: decoded, cropped and
    // oriented as the reader reads that page.
    QImage webtoonBandImage(int page, int top, int bottom);
    // One virtual page, composed and oriented as the reader sees it. Used by the
    // cutter's rail and by the save panel; the writer composes from the archive
    // instead, without touching Render from its worker thread.
    QImage webtoonVirtualPageImage(int virtualPage);
    // The orientation the reader gave that virtual page, as the transform bits
    // `webtoon_transform.h` defines.
    quint8 virtualPageTransform(int virtualPage) const;
    // The automatic cut that starts at `row` on `page`, named the way the user
    // layer stores it (the first row of the page below the cut). False when the
    // line is not a cut between two machine pages, for instance a file seam
    // inside a joined page.
    bool webtoonCutKeyForLine(int page, int row, int *keyPage, int *keyRow) const;
    // The virtual page of the current run that shows `row` of `page`. The editor
    // uses it to treat a joined page as one region.
    bool webtoonSliceAtRow(int page, int row, Webtoon::BandedSlice *slice) const;
    // webtoon: orient the virtual page on screen (or put it back upright). A
    // slice that is much taller than the screen reads better rotated, and a scan
    // may be mirrored; the mark is stored per drawing, not per slice number, so
    // it survives being cut again.
    void transformCurrentPage(Webtoon::PageTransform operation);
    // The orientation of the page on screen: 0 upright, 1..3 clockwise quarter
    // turns, bit 2 mirrored (see `webtoon_transform.h`).
    quint8 currentPageTransform() const;
    bool isCurrentPageRotated() const;
    // The page-level orientation: 0-based file page, 0 upright. It is the mark
    // of a page manga, of a spread and of a webtoon read as whole pages, and the
    // fallback a slice without a mark of its own uses.
    quint8 pageTransformOf(int page) const;
    QHash<int, quint8> pageTransforms() const { return pageTransformValues; }
    // The orientations the reader left with this book. Setting them does not
    // report a change; the window owns the storage.
    void setStoredPageTransforms(const QHash<int, quint8> &transforms);
    // The reader's own turn of the whole view, in degrees, over the page-level
    // orientation. Reported by the note so the header can name both.
    int viewRotation() const { return imageRotation; }
    // The displayed unit is turned, either by the reader's own view rotation or
    // by its page-level orientation.
    bool displayedUnitIsRotated() const;
    // The displayed unit as it was drawn: the page (and its other half) with no
    // page transform and no view rotation. The note's recognizer reads this,
    // never the sideways screen image; a slice is asked for by its bands instead.
    QImage uprightDisplayedUnit();
    // The identity of the displayed unit for the recognition cache: the file
    // pages or the bands, never the rotation.
    QString displayedUnitKey();
    // The transform `PageRender` applied to the displayed unit: the reader's view
    // rotation over the page or slice transform. The capture inverts it to cut
    // from the upright picture.
    QTransform displayedUnitTransform() const;
    // Slicing applies: the option is on, the comic was found to be a webtoon and
    // the reader is not in continuous scroll. The slices of a page that has not
    // been loaded yet are not known, but such a page cannot be shown either.
    bool isWebtoonActive() const;
    // webtoon: whether the picture in the current buffer slot is the band the
    // reader is on. A turn can arrive while the previous band is still being
    // rendered; until the wanted one is done, the slot holds the old band (or
    // nothing), and that picture is not the slice on screen.
    bool currentPageHoldsCurrentSlice() const;
    // The picture of the page on screen is not here, and the book has settled
    // that it cannot be shown: no worker owns it, its bytes are not pending and
    // the cut is not still being measured. False while any of that is still
    // true, so an empty buffer in between reads as a wait (W124).
    bool currentPageIsUnavailable() const;
    // True while the kind of the comic is still being decided.
    bool isWebtoonAnalysing() const;
    // Every page of the file has been measured (size, seams and content), so the
    // virtual page numbers are exact. Those are what the status label, the
    // virtual go-to dialog and the bookmarks use; until then the reader counts
    // file pages.
    bool isWebtoonComplete() const { return webtoonComplete && webtoonJoinsComplete() && webtoonContentComplete(); }
    // Some run still has no table: an open cuts the run on screen first and the
    // rest in time slices (H35). A reader-level test waits on it before it reads
    // the whole table; the reader itself only shows the approximate total.
    bool isWebtoonCutPending() const { return webtoonCutPending; }
    // A number that changes whenever the state the cut file describes changes: a
    // page or a seam measured, the layer edited, the table rebuilt. The window
    // uses it to rewrite the file only when it would say something new.
    quint64 webtoonStateRevision() const { return webtoonStateRevisionValue; }
    // True while the state on screen is what storage already holds and nothing has
    // changed since: an open must not rewrite the file of a finished book (I22).
    bool isWebtoonStateFromStorage() const { return webtoonStateFromStorage; }
    // The sequential loader has produced its last page (or gave up). The sweep
    // consumes pages as they arrive; this flag is what lets it settle a page the
    // loader never produced, and what the panel reads to say whether the file is
    // still being read.
    bool isWebtoonSourceLoaded() const { return webtoonSourceLoadingFinished; }
    // The background sweep is stopped, by the reader's own switch or because the
    // line editor is open. The page on screen and its neighbours are still
    // measured; only the walk over the rest of the book waits.
    bool isWebtoonSweepPaused() const { return webtoonSweepPausedByReader || webtoonSweepSuspendedByEditor; }
    void setWebtoonSweepPaused(bool paused);
    void setWebtoonSweepSuspended(bool suspended);
    // Keeps the book-wide sweep quiet for `ms` while the page on screen and its
    // neighbours are still measured. Leaving the manual cut gives the reader a
    // moment to turn the page they just saved before the rest of the book is
    // measured again (W127).
    void holdWebtoonSweep(int ms);
    bool isWebtoonSweepHeld() const;
    // Appends the pages and seams measured since the last write to the book's
    // measurement log, one record each, instead of rewriting the whole
    // measurement. Returns true when the log holds this book's measurement —
    // written now, or by an earlier store — so the cache does not have to carry
    // the page measurement (I26).
    bool flushWebtoonMeasurementLog(const Webtoon::State *state = nullptr) const;
    // How long the sweep has gone without moving a counter, and its speed in
    // measured units (seams and content pages) a minute. Both are for the panel:
    // "stuck" and "slow" look the same without them.
    qint64 webtoonSweepIdleMs() const;
    qreal webtoonSweepPerMinute() const { return webtoonSweepRate; }
    // The virtual pages known so far. It grows while the book is measured: the
    // pages already cut count their slices, the pages still waiting count one
    // each, so the reader can jump and read before the sweep is over.
    int virtualPageCount() const { return isWebtoonActive() ? webtoonVirtualTotal : 0; }
    // The table is final: every run has a table and nothing will re-cut it,
    // either because the measurement finished or because the book came with a
    // table that was adopted (I27). This is the question the reader's "Ready"
    // line and the writer of the cut data ask; `isWebtoonComplete()` is the
    // measurement's own question and stays false for an adopted table.
    bool isWebtoonCutTableFinal() const;
    // -1 when the page cannot be named: the comic is not a sliced webtoon.
    int virtualPageOf(int sourcePage, int slice) const;
    bool viewForVirtualPage(int virtualPage, int *sourcePage, int *slice) const;
    int currentSlice() const { return currentSliceIndex; }
    int currentSliceCount() const { return sliceCountOf(currentIndex); }
    // The file page the slice on screen opens on, where its first band starts.
    int currentWebtoonSliceSourcePage() const;
    // The slice of this comic that was on screen when it was last closed; kept
    // with the measurement and applied once the open lands on a cut table that
    // can show it (W135).
    void setStoredWebtoonPosition(const Webtoon::ReadingPosition &position);
    int sliceCountOf(int sourcePage) const;
    // How many pages the numbering promises but the tables cannot show: a run
    // whose count is not the table it holds, or one whose slices are missing.
    // Zero is the only answer a reader can be shown, and it is asserted rather
    // than assumed (H40).
    int webtoonNumberingDefects() const;
    // Rows of the stored page that a slice shows, as one band per file page it
    // covers.
    void sliceRangeOf(int sourcePage, int slice, int *top, int *bottom) const;
    // Height of the virtual page in stored pixels, the sum of its bands.
    int virtualPageHeightOf(int sourcePage, int slice) const;
    // Whether the virtual page on screen is taller than any page of the file:
    // the reader joins drawings that tall, and the reader is warned that this
    // page was assembled from more than one file page.
    bool currentVirtualPageExceedsSourceHeight() const;
    // The bands this virtual page is made of. Empty when the page has not been
    // measured, which means "the whole page".
    QVector<Webtoon::Slice> sliceBandsOf(int sourcePage, int slice) const;
    // Where the page on screen comes from: the file page of its first band, the
    // rows it covers there, how many bands it has and the rule that made the
    // boundary above it. False when the comic is not a sliced webtoon or the page
    // has no table yet.
    bool currentWebtoonCut(int *page, int *top, int *bottom, int *bands, Webtoon::CutRule *rule) const;
    // Writes the cut table of the open book next to its measurement, one line per
    // virtual page plus the cuts the page aspect limit refused, and returns the
    // path. Empty when the comic is not a sliced webtoon or the file cannot be
    // written. This is the diagnostic the panel's "export" button produces: a cut
    // the reader did not expect can be explained by the rule that made it.
    QString exportWebtoonCuts() const;
    // Writes the corrections and the measurement of the open book to `path` as
    // one JSON object: the file next to the comic as it would be written now, one
    // object per file page with the machine's empty bands and whether its content
    // was measured, and the reader's layer. It is the data a change to the cutting
    // rule is tuned against, so it is written whether or not the book is complete.
    bool exportWebtoonDataset(const QString &path) const;
    // Where that file goes when the reader does not choose: beside the comic, next
    // to its cut data, with a name that says it is the dataset.
    QString webtoonDatasetPath() const;
    // The cut data of the open book, as the file next to the comic keeps it: the
    // state the reader measured, the cuts that state produced, the settings they
    // were made under and, when asked for, the measurement itself. A book that is
    // still being measured produces a snapshot: the pages, the seams and the
    // layer, with `complete` false and no cuts (0019).
    bool webtoonSliceDocument(Webtoon::Sidecar::Document *document, bool withMeasurement) const;
    // The state and the document a re-measure starts from: the reader's layer
    // with the measurement dropped (see `stateForRescan`). `state` is what the
    // database stores, `document` what the sidecar stores; either may be null.
    bool webtoonRescanDocument(Webtoon::State *state, Webtoon::Sidecar::Document *document) const;
    Webtoon::Sidecar::Settings webtoonSidecarSettings() const;
    // Whether the open comic was found to be a webtoon.
    bool isWebtoonDetected() const { return webtoonDetected; }
    bool isWebtoonDetectionDone() const { return webtoonDetectionDone; }
    // Measures the open comic again, ignoring the stored state.
    void refreshWebtoonSlicing();
    // Forgets every stored slice table.
    void clearWebtoonCache();
    // The measured pages and the decision, so the reader can store them and skip
    // the measurement next time.
    Webtoon::State webtoonState() const;
    // A state read from the database or from the cache before the comic was
    // opened. It is applied as soon as the page count is known.
    void setStoredWebtoonState(const Webtoon::State &state);

    void goTo(int index);
    // webtoon: an exact position, page of the file plus the slice inside it.
    void goToSlice(int sourcePage, int slice);
    // webtoon: the slice that shows a stored row of a file page. The source view
    // uses it to come back to the page the reader was looking at.
    void goToSourceRow(int sourcePage, int row);
    // in double page mode it goes to the last view, so the last pages are paired like when reading to the end
    void goToLastPage();
    void doublePageSwitch();
    void setManga(bool manga);
    void doubleMangaPageSwitch();
    void setRotation(int degrees);
    void setComic(Comic *c);
    void prepareAvailablePage(int page);
    void update();
    void setNumPages(unsigned int numPages);
    // How many pages are kept decoded on each side of the current one. The comparison view
    // lowers it while two comics are open, because the buffer is the largest allocation of
    // the reader.
    void setBufferRadius(int radius);
    void pageRawDataReady(int page);
    void pageFailed(int page);
    void allPagesProcessed();
    // reads the double page settings again (cover as a single page)
    void updateDoublePageSettings();
    //--comic interface
    void nextPage();
    void previousPage();
    void offsetDoublePage(int offset);
    void load(const QString &path, const ComicDB &comic);
    void load(const QString &path, int atPage);
    void createComic(const QString &path);
    void loadComic(const QString &path, const ComicDB &comic);
    void loadComic(const QString &path, int atPage);
    void startLoad();
    void rotateRight();
    void rotateLeft();
    unsigned int getIndex();
    unsigned int numPages();
    // page-edit: the pages the preview rule keeps. An empty vector means no
    // filter and every page is visible. The source numbering never changes:
    // numPages() and getIndex() still speak in file pages.
    void setVisiblePages(const QVector<bool> &visible);
    void clearVisiblePages();
    bool hasVisiblePages() const { return !visiblePages.isEmpty(); }
    bool pageVisible(int page) const;
    int visiblePageCount() const;
    // 0-based position among the visible pages, -1 when the page is filtered out.
    int visiblePageNumber(int page) const;
    // The nearest visible page at or after `page` (direction >= 0) or at or
    // before it; -1 when the whole book is filtered out.
    int snapToVisiblePage(int page, int direction) const;
    QByteArray getRawPage(int page) const;
    // The name of `page` inside the open comic: the archive entry, or the image
    // file of a folder. Empty for a PDF or before a comic is open.
    QString pageFileName(int page) const;
    bool hasLoadedComic();
    // page-edit: the file whose pages the reader is showing. Empty before a comic
    // is opened, and after releaseComic().
    QString currentComicPath() const { return comicPath; }
    void updateBuffer();
    void fillBuffer();
    void invalidate();
    // Lets go of the open comic: the file has to be free before it is deleted.
    void releaseComic();
    QString getCurrentPagesInformation();
    void setBookmark(int page);
    void removeBookmark(int page);
    void save();
    void reset();
    void reload();
    void updateFilters(int brightness, int contrast, int gamma);
    Bookmarks *getBookmarks();
    // sets the firt page to render
    void renderAt(int page);

signals:
    void currentPageReady();
    void processingPage();
    void imagesLoaded();
    void imageLoaded(int index);
    void imageLoaded(int index, const QByteArray &image);
    void pageChanged(int index);
    void numPages(unsigned int numPages);
    void errorOpening();
    void errorOpening(QString);
    void crcError(QString);
    void currentPageIsBookmark(bool);
    void isLast();
    void isCover();

    void pageRendered(int absolutePageIndex);
    void bookmarksUpdated();
    // spread-join: the grouping may have changed, or a pair was found to be one
    // picture. The status label follows it, because a pair changes the page
    // numbers it shows.
    void spreadAnalysisChanged();
    // spread-join: emitted for every page the scan measures, not only for the
    // ones near the page on screen. Continuous scroll lays out the whole comic at
    // once, so it has to hear about pages far ahead.
    void spreadScanAdvanced();
    void spreadScanProgress(int scanned, int total);
    // webtoon: the shown page count changed (slicing applied, dropped or the
    // comic turned out not to be a webtoon). The status label follows it.
    void webtoonSlicingChanged();
    // page-ops: the orientation of a file page changed and has to be written
    // with the book. A slice mark keeps its own route, through the webtoon state.
    void pageTransformsChanged();
    // webtoon: the reader's own layer has edits that are not on disk yet, or the
    // save that just ran wrote them.
    void webtoonUserMarksDirtyChanged(bool dirty);
    // webtoon: the cut table of a completely cut book changed after the state was
    // published, so the data a file next to the comic holds is out of date. The
    // rebuild that finishes the last run of a book comes one event-loop turn after
    // the measurement completes, which is when the state signal has already gone
    // out; this one is the table itself talking.
    void webtoonCutDataChanged();
    // webtoon: the exception list, or the empty bands it is matched against,
    // changed.
    void webtoonBackgroundChanged();
    // webtoon: the measurement made progress (a page or a seam), or the kind of
    // the book was decided. The floating panel reads the getters above.
    void webtoonProgressChanged();

private:
    Comic *comic;
    bool doublePage;
    bool doubleMangaPage;
    int previousIndex;
    int currentIndex;
    // the view of each page is computed from what is known about the pages, see DoublePageLayout
    DoublePageNavigator doublePageNavigator;
    QVector<QSize> pageSizes;
    QVector<bool> failedPages;
    // QPixmap * currentPage;
    int currentPageBufferedIndex;
    int numLeftPages;
    int numRightPages;
    QList<PageRender *> pageRenders;
    QList<QImage *> buffer;
    void loadAll();
    void updateRightPages();
    void updateLeftPages();
    bool loadedComic;
    QList<int> pagesEmited;
    QVector<bool> pagesReady;
    // page-edit: empty when the preview filter is off; otherwise one entry per
    // source page, true for the pages the reader keeps.
    QVector<bool> visiblePages;
    int imageRotation;
    QVector<ImageFilter *> filters;
    void resetDoublePageNavigation();
    DoublePageLayout::View currentDoublePageView() const;
    bool doublePageLayoutIsReady();
    void readPageSize(int page);
    DoublePageLayout::PageShape pageShapeOnScreen(int page) const;
    void updatePageShape(int page);
    void updateAllPageShapes();
    int shownSinglePage() const;
    bool pageCannotBeRendered(int page) const;
    void showDoublePageViewIfRendered(int renderedPage = -1);
    void showDoublePageViewWithFailedPages();
    void refreshDoublePageView(const DoublePageLayout::View &viewBefore);
    void moveToDoublePageView(int page);
    void nextDoublePageView();
    void previousDoublePageView();
    QMutex mutex;

    // spread-join: the grouping of double page mode when the option is on.
    //
    // `spreadShapes` and `spreadPairs` only describe the pages the background scan
    // has reached: `spreadScannedThrough` is the last page whose shape is known,
    // and the pair state is known up to the page before it. `spreadFinalThrough`
    // is the last page whose unit can no longer change, so navigation falls back
    // to the reader's own rule beyond it.
    bool spreadJoinEnabled = false;
    bool spreadJoinContinuousEnabled = false;
    bool spreadJoinAllowed = true;
    bool continuousMode = false;
    bool spreadJoinSuspended = false;
    bool spreadCoverAlone = true;
    QVector<SpreadJoin::PageShape> spreadShapes;
    QVector<SpreadJoin::PairState> spreadPairs;
    QVector<SpreadJoin::SpreadAnalysis> spreadAnalyses;
    int spreadScannedThrough = -1;
    int spreadNextScanPage = 0;
    QVector<QVector<int>> spreadUnits;
    QVector<int> spreadUnitOfPage;
    int spreadFinalThrough = -1;
    SpreadScanner *spreadScanner = nullptr;
    // spread-join: the scan reports only once a page can actually be half of a
    // spread, and gives up after a run of pages that cannot be. A long webtoon
    // or a book of landscape pages has no spreads at all, so decoding them would
    // be pure waste.
    SpreadJoin::DetectorParams spreadDetectorParams;
    bool spreadScanHasCandidate = false;
    bool spreadScanAborted = false;
    int spreadRejectedRun = 0;
    int spreadScanReportedPercent = -1;
    bool spreadScanProgressStarted = false;
    // spread-join: the reader's verdicts, keyed by the first page of the pair.
    // A verdict is never cleared by a rescan: only the reader drops it.
    QHash<int, SpreadJoin::SpreadAnalysis> spreadOverrides;
    // spread-join: where the scan and the verdicts of this comic live.
    SpreadJoin::SpreadStoreKey spreadStoreKey;
    // The automatic scan as it is written: the working copies above plus the
    // fields the reader validates before trusting it. It mirrors the scan as it
    // grows, so a reset inside this session can adopt it again without reading
    // the archive.
    SpreadJoin::ScanState storedSpreadState;
    bool hasStoredSpreadState = false;
    // The page the last throttled write reached. A long scan writes its prefix
    // every few pages, so closing the reader does not lose the whole run.
    int spreadSavedThrough = -1;
    // spread-join: the scan waits for the page being decoded or turned, and its
    // throttled writes run on their own worker so the GUI thread never waits for
    // an encode or a file commit. The forced save still waits for every queued
    // snapshot before it writes.
    QTimer *spreadScanDelayTimer = nullptr;
    bool spreadScanDeferred = false;
    QThreadPool spreadStatePool;

    bool spreadPairingContext() const;
    bool spreadAutomaticJoinActive() const;
    bool hasManualSpreadJoin() const;
    bool spreadJoinActive() const;
    // The automatic switch of the reading mode on screen is the one that asks
    // for the background scan; the other mode's switch only applies there.
    bool spreadAutomaticScanRequested() const;
    bool spreadScanActive() const;
    void applySpreadScanSwitchChange(bool wasRequested);
    bool anyPageRenderRunning() const;
    void resetSpreadData();
    void startSpreadAnalysis();
    void scheduleSpreadScan(int delayMs);
    void requestSpreadScan();
    void loadStoredSpreadState();
    bool saveSpreadScanState(bool force = false);
    void onPageScanned(int page, const SpreadJoin::PageShape &shape, bool hasPair,
                       const SpreadJoin::SpreadAnalysis &analysis);
    void abortSpreadScan();
    void rebuildSpreadUnits();
    void ensureSpreadUnitsCurrent();
    const QVector<int> *unitForPage(int page) const;
    int snapToUnitStart(int page) const;
    void loadSpreadOverrides();
    bool saveSpreadOverrides();
    // The analysis a pair is judged by: the verdict when there is one, the
    // scan result otherwise. `pair` is the first page of the pair.
    SpreadJoin::SpreadAnalysis effectiveAnalysis(int pair) const;
    // The verdicts laid over the scanned pairs.
    QVector<SpreadJoin::PairState> effectiveSpreadPairs() const;
    // Geometry for a forced join, measured synchronously from the raw pages.
    SpreadJoin::SpreadAnalysis forcedAnalysisForPair(int pair, SpreadJoin::SeamSide side) const;
    // geometry lives in spread_join/spread_compose.h so continuous scroll draws
    // the same picture
    QPixmap *composeDoublePage(bool manga, qreal *seamRatio, Qt::Orientation *seamOrientation);
    // Geometry shared by double page mode and a joined spread in single page
    // mode: rotation, equal-height scaling, overlap and seam side.
    QPixmap *composePair(bool manga, qreal *seamRatio, Qt::Orientation *seamOrientation);
    // webtoon: every slice of a page starts from the same full decode. Ten
    // slices of a 10000 pixel page would otherwise decode it ten times, which is
    // most of a page turn. The cache is bounded by bytes, not by pages, because
    // one webtoon page can be tens of megabytes.
    QHash<int, QImage> decodedPages;
    QList<int> decodedPageOrder;
    qint64 decodedPageBytes = 0;
    // The cache is read by the page worker and by the GUI (the source strip
    // shows pages itself), so it has its own lock: the worker already holds
    // `mutex` while it decodes, and the strip must not wait for it. Never taken
    // before `mutex`, so the two can not deadlock.
    mutable QMutex decodedPagesMutex;
    QImage decodedSourcePage(int sourcePage);

    int nextSinglePageViewIndex();
    int previousSinglePageViewIndex();

    // --- webtoon state -------------------------------------------------------
    // The reader's position is (file page, slice of that page), never a global
    // virtual page: a global number cannot be computed while the pages ahead are
    // still unknown.
    QString comicPath;
    bool webtoonSlicingEnabled = false;
    // webtoon: the page rule.
    qreal webtoonMinPanelAspect = 0.5;
    int webtoonBandDrift = 24;
    int webtoonWidthTolerance = 2;
    Webtoon::GapMode webtoonGapMode = Webtoon::GapMode::Compress;
    Webtoon::GapMarginMode webtoonGapMarginMode = Webtoon::GapMarginMode::Fixed;
    int webtoonGapMarginPixels = 5;
    qreal webtoonGapMarginPercent = 2.0;
    qreal webtoonPageAspect = 2.0;
    // Where the dialogue of the book is and whether a drawing continues across a
    // row. Measured with the other profiles, used by every cut rule.
    QVector<QVector<Webtoon::TextRegion>> webtoonBalloons;
    // The lines of type the balloons were merged from: one box per line, no frame.
    QVector<QVector<Webtoon::TextRegion>> webtoonTextLines;
    QVector<QVector<quint8>> webtoonStructure;
    QVector<QVector<quint8>> webtoonPaper;
    // The grey of each band's dominant colour when it is one neutral tone: the
    // tone a blank band is made of when that tone is not the page's paper.
    QVector<QVector<quint8>> webtoonFill;
    int webtoonMaxSourceHeightValue = 0;
    bool webtoonDetected = false;
    bool webtoonDetectionDone = false;
    bool webtoonComplete = false;
    int currentSliceIndex = 0;
    QVector<Webtoon::PageShape> webtoonShapes;
    // -1 unknown, 0 does not continue, 1 continues, 2 a blank side; pair i is
    // (i, i + 1). 1 and 2 are both read as one strip.
    QVector<int> webtoonSeams;
    // The seams as the reader left them: a hand-made join or break wins over the
    // sampled answer. Filled when the runs are built, because that is where both
    // are known.
    QVector<int> webtoonEffectiveSeams;
    // The seams the slicer cuts with. A seam the reader joined is a page boundary
    // on the table, not a new measurement: the file page above it is cut as the
    // machine cut it, and the two pages are joined afterwards, so a page above the
    // seam never moves when the reader joins the one below it.
    QVector<int> webtoonCutSeams;
    // The seams the runs were last built with, so a seam that changes from one
    // known answer to another can be told apart from one that was simply not
    // measured yet. Only the first kind can change a page that was already shown.
    QVector<int> webtoonPublishedSeams;
    // The pairs already handed to the scanner, so a position that is visited
    // again does not queue the same seam twice.
    QVector<bool> webtoonSeamRequested;
    // The pairs and pages queued for the page on screen, for the pre-scan ahead
    // of it, and for the rest of the book. Three workers, so a jump can throw the
    // pre-scan away without touching either the page the reader is waiting for or
    // the sweep that fills in the page numbers.
    QVector<bool> webtoonSeamForeground;
    QVector<bool> webtoonSeamPrescan;
    // The page the scan tiers were built around. When it changes the reader has
    // jumped: the pre-scan of the old position is thrown away and rebuilt from the
    // new one.
    int webtoonScanPage = -1;
    int webtoonShapesMeasured = 0;
    // The pages the sequential loader has handed over, for the status line while
    // the file is still being read: the measurement counters are stored values
    // then, and a still number reads as a stuck window (H37).
    int webtoonPagesDeliveredValue = 0;
    qint64 webtoonLoadProgressEmittedAt = 0;
    int webtoonPairsPending = 0;
    // How many page pairs the one seam sample of the detection asked for. The
    // sample is taken once; if a sampled pair could not be read, the answer is
    // "unknown" until the book completes, not a reason to ask the same pairs
    // again.
    int webtoonSeamsAsked = 0;
    // The content measurement of every page: the bands that carry no artwork,
    // how quiet each strip of rows is, and how much of each strip is one colour
    // (the dialogue-frame test). `webtoonGaps` is derived from the bands and the
    // reader's exception list, so changing that list never needs a measurement.
    // All of it is measured off the GUI thread as the reader reads.
    QVector<QVector<Webtoon::EmptyBand>> webtoonBands;
    // A hidden band the reader asked to see for a moment. It is a look, not a
    // slice of the table, so a turn leaves it and the cut never changes.
    Webtoon::Slice webtoonPeekSlice;
    QImage webtoonPeekImage;
    bool webtoonPeeking = false;
    QVector<QVector<Webtoon::Gap>> webtoonGaps;
    // The second measurement of the same bands: the edge-free ones the reader's
    // drift setting calls a gradient. A page that would be left longer than the
    // limit is searched here before it is left long, so a scanned gutter is still
    // a place a page can end. Never compressed, only cut at.
    QVector<QVector<Webtoon::Gap>> webtoonAuditGaps;
    QVector<QVector<quint8>> webtoonQuiet;
    // The ink of each analysis row of a page, in percent of its columns that carry
    // an edge, and how many stored rows one analysis row covers (see
    // `State::ink`). A page with no entry falls back to the band profile.
    QVector<QVector<quint8>> webtoonInk;
    // Where the ink of each analysis row is, one 16-bit mask per row: two columns
    // of it at either side of a balloon is the balloon's own outline, ink across
    // the middle is a stroke through its white.
    QVector<QVector<quint16>> webtoonInkBins;
    // How much ink lies inside a balloon's fill on each analysis row: the strong
    // steps strictly within a frame's interior columns (see `State::frameInk`).
    // Zero on rows that cross no frame.
    QVector<QVector<quint8>> webtoonFrameInk;
    // The stored rows of a page that carry a thin, full-width panel border.
    QVector<QVector<int>> webtoonBorderRows;
    QVector<qreal> webtoonInkScale;
    QVector<QVector<quint8>> webtoonDominant;
    // The share of the two largest coarse colours of each slice: a burst drawn
    // as black lines around a white balloon is dialogue without being one fill.
    QVector<QVector<quint8>> webtoonDominantPair;
    // The share of paper and ink together in each slice: what a burst leaves when
    // it is neither one fill nor two coarse colours.
    QVector<QVector<quint8>> webtoonNeutral;
    // The page's own tone (`qRgb`, 0 for an unmeasured page) and the share of each
    // slice that is that tone: what the page is made of, so a black or coloured
    // page can be judged by its own colour instead of "close to white".
    QVector<quint32> webtoonTone;
    QVector<QVector<quint8>> webtoonToneShare;
    // The share of the page width that steps in one direction between two rows:
    QVector<bool> webtoonContentMeasured;
    QVector<bool> webtoonContentRequested;
    // The pages queued for the page on screen or the pre-scan ahead of it; see
    // `webtoonSeamForeground`.
    QVector<bool> webtoonContentForeground;
    QVector<bool> webtoonContentPrescan;
    // webtoon: the colours whose empty bands the reader asked to keep, and the
    // colours the last measurement found.
    QVector<Webtoon::BackgroundColor> webtoonBackground;
    QVector<Webtoon::BackgroundCandidate> webtoonBackgroundCandidates;
    // Whether the colours of this book have already been shown to the reader.
    bool webtoonBackgroundAsked = false;
    // The orientation of the slices the reader turned or mirrored, as (page, row,
    // transform) marks.
    QVector<Webtoon::TransformMark> webtoonRotations;
    // The orientation of each file page, 0-based, for every display that is not
    // a slice with a mark of its own.
    QHash<int, quint8> pageTransformValues;
    // The reader's own cuts and dropped ranges (see `webtoon_user_layer.h`).
    // Applied after the slicer; the forced-split blob of an older build is
    // migrated here when the state is adopted.
    Webtoon::UserMarks webtoonUserMarks;
    // Whether the layer has edits that have not been written yet. Every edit
    // marks it; saving clears it; adopting a state or opening another book
    // starts clean.
    bool webtoonMarksDirty = false;
    // Boundaries the reader joined by hand, as (page, row) of the top of the page
    // that should continue the one above it. The slicer makes the cut as usual;
    // the two slices are put back together after it, so a re-cut of the book keeps
    // the join on the drawing instead of on a slice number.
    QVector<QPoint> webtoonManualJoins;
    // Seams the reader joined or broke by hand, one per adjacent pair; -1 means
    // the seam measurement decides. A join merges two runs.
    QVector<qint8> webtoonSeamOverrides;
    // Pages the reader jumped to used to start a cut of their own here. They no
    // longer do: a jump is where the reader looks, not a decision about where a
    // drawing ends, and a run started there cut a page at a file boundary that a
    // later seam showed to be part of the drawing. The field is gone with the
    // behaviour; the encoding of an older measurement still carries it (see
    // `webtoon_state.h`) and it is ignored when the state is adopted.
    // Slices of each file page; 1 for an unknown or unsliced page. Only the first
    // page of a run has a count when the run has been joined: the virtual page
    // numbering starts there.
    QVector<int> webtoonSliceCounts;
    // The run of joined pages each page belongs to. A page that continues into
    // the next one is read as part of that strip, so a slice may show the bottom
    // of one page above the top of the next.
    QVector<int> webtoonRunFirst;
    QVector<int> webtoonRunLast;
    // Slices of each run, keyed by the first page of the run.
    QVector<QVector<Webtoon::BandedSlice>> webtoonRunSlices;
    // webtoon: the automatic pages of each run, before the reader's layer. The
    // slice table above is what the reader sees; this one keeps the machine's
    // cuts so a cut can be disabled, moved or explained later without cutting the
    // book again.
    QVector<QVector<Webtoon::BandedSlice>> webtoonRunAutomatic;
    // webtoon: parallel to `webtoonRunAutomatic`, where each automatic page
    // starts and why. Keeping them is what lets a reader's line be applied to a
    // run again without cutting any page: the cut of the machine does not depend
    // on the layer.
    QVector<QVector<Webtoon::SliceOrigin>> webtoonRunAutomaticOrigins;
    // webtoon: parallel to `webtoonRunSlices`, why each page of a run starts where
    // it does, and the cuts the aspect limit refused in that run (strip rows).
    // Only the diagnostic export reads them.
    QVector<QVector<Webtoon::SliceOrigin>> webtoonRunOrigins;
    QVector<QVector<Webtoon::RejectedCut>> webtoonRunRejections;
    // Display-only slices for the page on screen and its lookahead, with the
    // origins the panel reads. A pseudo-run rooted at `webtoonProvisionalStart`;
    // never stored, never a brushstroke of the reader's and replaced by the
    // formal table as soon as that covers the page.
    QVector<Webtoon::BandedSlice> webtoonProvisionalSlices;
    QVector<Webtoon::SliceOrigin> webtoonProvisionalOrigins;
    int webtoonProvisionalStart = -1;
    int webtoonProvisionalLast = -1;
    int webtoonViewWindowPages = 10;
    // Where the table of a run stands, keyed by the first page of the run: the
    // strip row (from that page) where the last rebuild stopped, and the last
    // file page it reached. The pages above that row are published and are never
    // cut again, so measuring a page only ever adds pages instead of cutting the
    // run again from the top. That is what keeps a long run of joined pages from
    // costing a whole-run cut on every measured page.
    QVector<int> webtoonRunWindowRow;
    QVector<int> webtoonRunTableLast;
    QVector<bool> webtoonRunDirty;
    // Runs whose table has to be cut from its first row, because the rule or the
    // measurement under it changed. A run that is merely dirty is cut again from
    // its published row; a run in this set replaces the whole table. The tables
    // themselves are never dropped before the replacement is ready: a run the
    // budgeted loop has not reached yet keeps the table the reader was shown
    // (H40).
    QSet<int> webtoonRunRecutFromStart;
    // The stored size of every page, as the slicer wants it: one array for the
    // whole book, because the cutting rule reads it by absolute page number.
    QVector<QSize> webtoonSizes;
    bool webtoonAllRunsDirty = false;
    bool webtoonRebuildPending = false;
    // Some run still has no table: an open cuts the run on screen first and the
    // rest in time slices, so the book is readable before every page is cut.
    // While it is set, the stored cut data does not describe the book yet.
    bool webtoonCutPending = false;
    // The table on screen was installed from the document the book came with
    // (I27) instead of being cut. It is final without the measurement being
    // complete, so the panel and the writer ask `isWebtoonCutTableFinal()`.
    bool webtoonTableAdopted = false;
    // The reader edited an adopted table, so the measurement is now asked for
    // explicitly. Automatic sampling stays off until then (I27).
    bool webtoonTableMeasurementAsked = false;
    static constexpr int kWebtoonCutSliceMs = 8;
    // Whether the cut table this book has is already the one storage holds: a
    // book opened from its file or its record is stored, a book this session cut
    // is not.
    bool webtoonCutDataFresh = false;
    // The seam sweep walks the book one pair at a time after the reader has a
    // position, so every seam is eventually known and the virtual numbering
    // becomes exact. Only one pair of the sweep is in flight at a time.
    int webtoonSweepCursor = 0;
    int webtoonSweepPair = -1;
    // The content sweep does the same for the blank bands of every page. The
    // pages around the reader are asked for first, and a few of them are in
    // flight at once: the sweep is independent pages, and one worker made it the
    // slowest part of opening a long strip.
    int webtoonContentCursor = 0;
    QSet<int> webtoonSweepPages;
    static constexpr int kWebtoonSweepJobs = 3;
    // How long the book-wide sweep stays quiet after the manual cut is left:
    // long enough for the page the reader saved to be turned, short enough that
    // the measurement resumes on its own.
    static constexpr int kWebtoonSweepHoldMs = 2000;
    // A pair whose two pages still have no bytes once the loader is done cannot be
    // sampled by any retry. It is settled as "apart" for the completeness check
    // only, so one unreadable page does not keep the whole cut table off the disk;
    // if the page arrives later, the pair goes back to the sweep.
    QSet<int> webtoonSeamGivenUp;
    // The measurement as an append-only log, one record per page or seam: it is
    // what survives the cache's book limit, so a session's pages are resumed
    // rather than measured again (I26). `webtoonUnlogged*` name what was measured
    // since the last append.
    mutable std::unique_ptr<Webtoon::MeasurementLog> webtoonMeasureLog;
    mutable QSet<int> webtoonUnloggedPages;
    mutable QSet<int> webtoonUnloggedSeams;
    ArchiveSolid webtoonArchiveSolidValue = ArchiveSolid::Unknown;
    Webtoon::MeasurementOrigin webtoonMeasurementOriginValue = Webtoon::MeasurementOrigin::Fresh;
    void openWebtoonMeasurementLog(const QString &comicPath, int pageCount);
    // Applies the log to the open book when no stored state was available: the
    // page measurement and the seams are adopted before the first cut. Returns
    // true when the log restored at least one record.
    bool applyWebtoonMeasurementLog();
    // When the seam sweep and the content sweep last answered. They are separate
    // on purpose: a page measured around the reader must not hide a seam pair
    // that stopped answering, and the other way round (H36).
    qint64 webtoonSeamSweepProgressAt = 0;
    qint64 webtoonContentSweepProgressAt = 0;
    // Times the sweep asked for a pair and never heard back. A pair that stalls
    // this often is settled instead of asked forever, so one page no worker can
    // decode cannot keep the book incomplete for the session.
    QHash<int, int> webtoonSeamStalls;
    static constexpr int kWebtoonSeamStalls = 3;
    // Work done by the two sweeps (a seam pair or a content page is one unit) and
    // the rate it is moving at, for the panel.
    int webtoonSweepWorkDone = 0;
    qint64 webtoonSweepRateAt = 0;
    int webtoonSweepRateWorkAt = 0;
    qreal webtoonSweepRate = 0.0;
    bool webtoonSweepPausedByReader = false;
    bool webtoonSweepSuspendedByEditor = false;
    // Until this moment the book-wide part of the sweep queues nothing: the
    // page on screen keeps its foreground measurement, the rest waits (W127).
    qint64 webtoonSweepHoldUntil = 0;
    bool webtoonSweepKickScheduled = false;
    void noteWebtoonSweepAnswer(qint64 *clock);
    QTimer *webtoonSweepWatchdog = nullptr;
    // Bumped whenever the stored snapshot would change; see
    // `webtoonStateRevision()`. Mutable because an edit path may be const.
    mutable quint64 webtoonStateRevisionValue = 0;
    // The state this session is showing came from storage and nothing has changed
    // since: opening a finished book must not rewrite its file (I22).
    mutable bool webtoonStateFromStorage = false;
    // One place that says the snapshot is out of date: it bumps the revision and
    // clears "this is what storage already holds".
    void noteWebtoonStateChanged() const;
    void kickWebtoonSweep();
    void checkWebtoonSweepWatchdog();
    // First virtual page of each file page, filled once every page is measured.
    QVector<int> webtoonVirtualPrefix;
    int webtoonVirtualTotal = 0;
    Webtoon::Scanner *webtoonScanner = nullptr;

    // Pages the reader jumped to, read on their own instead of waiting for the
    // sequential loader. The bytes live here rather than in the comic, because
    // the loader owns the comic's page array on its own thread; `rawDataForPage`
    // asks this cache first. One worker, so two jumps do not open two archives.
    QHash<int, QByteArray> webtoonLoadedPages;
    QSet<int> webtoonPageLoadPending;
    // The sequential loader has finished. A page it never produced and no read
    // on demand is waiting for is a terminal "not available", not a wait.
    bool webtoonSourceLoadingFinished = false;
    // Slices whose render finished with an empty buffer: a corrupt page must not
    // start a worker on every update.
    QSet<qint64> webtoonFailedSlices;
    mutable QReadWriteLock webtoonLoadedLock;
    QThreadPool webtoonLoadPool;

    void requestWebtoonPageBytes(int page);
    void onWebtoonPageBytesLoaded(int page, const QByteArray &data);
    // Whether the page has a stable "not available" state: the loader is done,
    // no read is pending, and no bytes arrived.
    bool webtoonPageUnavailable(int page) const;
    // One key for (file page, slice), used by `webtoonFailedSlices`.
    static qint64 webtoonSliceKey(int page, int slice);

    void resetWebtoonData(bool keepMarks = false);
    // Drops the slice table and the virtual numbering but keeps the
    // classification and everything measured about the pages, so turning the
    // slicing switch off never makes the reader read the book again.
    void resetWebtoonSlicingData();
    void prepareWebtoonSlicingTables();
    void startWebtoonAnalysis();
    void measureWebtoonPage(int sourcePage);
    void sampleWebtoonSeams();
    void sampleWebtoonJoins();
    bool isWebtoonSeamSampleable(int pair) const;
    // Asks the scanner for one seam, at the tier the reader's position deserves.
    void requestWebtoonSeam(int pair, Webtoon::ScanPriority priority);
    // Throws away the pre-scan of the previous position: the background work
    // queued for pages the reader is not about to read, and the flags that say it
    // was requested, so the pages around the new position are asked for again.
    void resetWebtoonPrescan();
    // Notices that the reader is on another page and rebuilds the pre-scan around
    // it. Cheap when the page did not change.
    void updateWebtoonScanPosition();
    void onWebtoonJoinMeasured(int pair, int seam);
    // Asks the scanner for the content of one page: its blank bands, its
    // quietness profile, its dominant-colour profile, the share of its two
    // largest colours, the share of paper and ink together, and the share of the
    // width that steps in one direction (a seam between two glued pictures). The
    // foreground tier is the page on screen; the reader waits for nothing else.
    void requestWebtoonContent(int page, Webtoon::ScanPriority priority);
    void onWebtoonPageMeasured(int page, const Webtoon::PageMeasurement &measurement);
    // Recomputes the gaps of one page (or of all of them) from its empty bands
    // and the exception list. Cheap: no page is decoded.
    void recomputeWebtoonGaps(int page);
    void recomputeAllWebtoonGaps();
    void sampleWebtoonContent();
    void decideWebtoon();
    // Rebuilds the slice table after the page rule changed, keeping the drawing
    // on screen.
    void refreshWebtoonPageRule();
    // Picks the background of the book from what was measured: adopts the
    // strongest candidate when the thresholds allow it, otherwise asks the
    // reader once.
    void evaluateWebtoonBackground();
    // Cuts the pages again with the colours that count as background.
    void applyWebtoonBackground();
    void buildWebtoonRuns();
    // The settings the cut depends on, as the slicer reads them.
    Webtoon::SliceSettings webtoonSliceSettings() const;
    // Installs the cut table a document carried (I27) into the runs, when the
    // slicing version, the settings, the page sizes and the bands agree. Returns
    // false — and changes nothing — when the table cannot be proven to be the one
    // this build would cut, so the caller falls back to the measurement path.
    bool adoptWebtoonCutTable(const Webtoon::State &state);
    void rebuildWebtoonSlices();
    // Cuts the table of the run that holds the page on screen, then the nearest
    // runs, for at most `budgetMs`; returns true while a run is still waiting.
    // This is what an open does instead of cutting the whole book before the
    // first page (H35).
    bool cutPendingWebtoonRuns(int budgetMs);
    // Drops every table: the page rule changed, so nothing that was cut is valid
    // any more. The next rebuild cuts each run from its first page.
    void invalidateWebtoonRuns();
    // Marks every run for a cut again, without touching the tables: `fromStart`
    // cuts each run from its first row (a new page rule), otherwise from the row
    // its table stopped at (the measurement under it is now complete). The old
    // table serves the reader until the new one is cut (H40).
    void markWebtoonRunsDirty(bool fromStart);
    // Cuts one run again from the row where its table stopped. Only the pages
    // measured since then are new, so the cost follows the pages added, not the
    // length of the run.
    void rebuildWebtoonRun(int runStart);
    // Rebuilds the table the reader reads from the automatic pages the run
    // already has, without cutting anything again. The reader's marks never
    // change the machine's cut: a line, a dropped range, a kept band or a
    // disabled cut only changes how those automatic pages are split and joined.
    void rebuildWebtoonRunFromAutomatic(int runStart);
    // One automatic page, turned into the pages of the run: the reader's layer is
    // applied to it and the hand joins are honoured. Shared by the cut and by the
    // rebuild above so both produce the same table.
    void appendWebtoonAutomaticSlice(int runStart, const Webtoon::BandedSlice &automatic,
                                     const Webtoon::SliceOrigin &origin, QVector<Webtoon::BandedSlice> *slices,
                                     QVector<Webtoon::SliceOrigin> *origins) const;
    // Merges the pages of a run whose boundary is a cut the reader turned off.
    // The automatic table keeps the cut; the table the reader reads has the two
    // pages above and below it as one, which may join two pieces of one page or
    // two file pages. Runs after the pieces of the run are built, so a cut that
    // was turned off still joins the pages even though each automatic page is
    // applied on its own.
    void joinDisabledWebtoonCuts(int runStart);
    // Merges the two pages a reader's seam join made one: the page whose last
    // band ends at `pair` and the page whose first band opens `pair + 1`. The
    // automatic table follows, so a later rebuild from it keeps the join. Both
    // pages have to be on the table already; a page not cut yet leaves the join
    // for the rebuild that cuts it. Returns true when a page was merged.
    bool joinReaderSeamPage(int runStart, int pair);
    // Rebuilds the display-only table of the page on screen and its lookahead
    // while the formal table has not reached that page. It is never stored and
    // never edits a run.
    void clearWebtoonProvisional();
    void rebuildWebtoonProvisional();
    bool webtoonProvisionalCoversPage(int page) const;
    bool webtoonProvisionalDisplayFor(int page) const;
    const QVector<Webtoon::BandedSlice> *webtoonDisplayTableFor(int page) const;
    // The page a run's sequential cut stopped at, or -1 once it reached the run
    // end. A content measurement of that page (or of the page below it) has to
    // retry the cut, wherever the reader is.
    int webtoonRunCutFrontier(int runStart) const;
    // Cuts the pages of a run from `startRow` to its end, appending them to the
    // tables it is given, and reports the row it stopped at and the last page it
    // cut. The reader passes the row its published part ends at, so a measured
    // page only adds to the table.
    void cutWebtoonRun(int runStart, int startRow, QVector<Webtoon::BandedSlice> &slices,
                       QVector<Webtoon::BandedSlice> &automatic, QVector<Webtoon::SliceOrigin> &automaticOrigins,
                       QVector<Webtoon::SliceOrigin> &origins, QVector<Webtoon::RejectedCut> &rejections,
                       int *endRow, int *lastPage) const;
    // Rebuilds the table of the runs the measurement touched, once the current
    // event loop turn is over: a burst of measured pages is one rebuild.
    void scheduleWebtoonRebuild();
    void runScheduledWebtoonRebuild();
    // One pending timer for the sweep's return after a hold, however often the
    // hold is extended.
    void scheduleWebtoonSweepKick();
    // Publishes the virtual numbering from the tables as they are, so the reader
    // can jump and count pages while the book is still being measured.
    void rebuildWebtoonNumbering();
    // Rows of a run from its first page to `sourcePage`.
    int webtoonRowOfPage(int runStart, int sourcePage) const;
    // How many times a page has been cut since the book was opened. A line added
    // by the reader must not add to it: the cut of the machine is not theirs.
    mutable int webtoonCutsMade = 0;
    // The rows those cuts covered, for the same reason: a pass over one row and
    // a pass over a whole run are both one call.
    mutable qint64 webtoonRowsCut = 0;
    // How many times a run was rebuilt from the automatic pages, for the step
    // that must leave the other runs alone (W131).
    int webtoonRunRebuildsMade = 0;
    // Where a row of a run sits in the file: the page (0-based) and the row in
    // that page. The rejections are kept as rows of their run; the cut file and
    // the cut table name a file page and a row.
    int webtoonPageAt(int runStart, int runRow, int *row) const;
    int webtoonRunStart(int sourcePage) const;
    int webtoonSliceCoveringPage(int sourcePage) const;
    // Whether the slice table of the page's run has a slice that shows this page.
    bool webtoonPageIsCut(int sourcePage) const;
    // Asks the scan for the pages around one the reader jumped to, so the window
    // of that page is measured first. It does not cut anything: a page is
    // published when its window is measured, and until then it is shown whole.
    void focusWebtoonPage(int sourcePage);
    // Whether every measurement the cut of `page` reads is in: the page itself,
    // the page below it (unless the run ends there), the page above it inside the
    // run, and the seam on each side. A cut made before this is true is a guess,
    // and a page that has been shown cannot be taken back.
    bool webtoonPageWindowReady(int runStart, int runLast, int page) const;
    int webtoonSliceForRow(int sourcePage, int row) const;
    void anchorWebtoonToRow(int page, int row);
    // Rebuilds the tables after a hand-made mark and keeps the reader on the same
    // drawing.
    void applyManualWebtoonEdit(int page, int row);
    // Applies a hand join or unfold to the table the machine already cut. The
    // run is not measured or cut again: the join is a page boundary between two
    // automatic slices, and the unfold is the blank one automatic slice folded.
    void applyManualWebtoonJoinEdit(int page, int row);
    // Drops every hand join whose two joined bands have newly shown rows laid
    // between them, and every dormant join point that lies in a newly shown
    // range. `previous` is the layer before an edit and `current` the one after
    // it. Called by `editWebtoonUserMarks` before the run is rebuilt.
    void dropWebtoonJoinsAcrossShownRows(const Webtoon::UserMarks &previous, const Webtoon::UserMarks &current);
    // Writes one reader answer on the boundary between two shown pages. A line
    // or an unfold that split the boundary goes first; a join mark is stored
    // only when the machine's table still separates the two pages. False when
    // nothing changed, so a join that cannot act is never recorded.
    bool joinWebtoonBoundary(const Webtoon::Slice &upper, const Webtoon::Slice &lower,
                             bool sameAutomaticSlice = false);
    // Rebuilds the tables after a seam the reader joined or broke by hand, and
    // keeps the reader on the same drawing. Which pages are cut again is the seam
    // rule's answer (`WEBTOON_RECUT_ON_SEAM`), not this function's: the pages
    // already shown stay as they are unless that switch says otherwise.
    void applyManualWebtoonSeamEdit(int page, int row);
    // Whether two adjacent file pages may be read as one strip (same width).
    bool webtoonWidthsJoinable(int page) const;
    // Whether this virtual page was turned sideways by the reader.
    quint8 sliceTransform(int sourcePage, int slice) const;
    // Every seam between consecutive pages has been sampled.
    bool webtoonJoinsComplete() const;
    // Every page has been measured for content.
    bool webtoonContentComplete() const;
    void updateWebtoonCompletion();
    void adoptWebtoonState(const Webtoon::State &state);
    void saveWebtoonState() const;
    int totalSourcePages() const;
    QByteArray rawDataForPage(int sourcePage) const;
    bool pageIsReady(int sourcePage) const;
    Webtoon::State pendingWebtoonState;
    bool hasPendingWebtoonState = false;
    // Exact slice of the last close, consumed once after the initial open. The
    // flag is true when no user navigation has moved on and the open has not
    // tried to apply it yet.
    bool applyPendingWebtoonPosition();
    void clearPendingWebtoonPosition() { hasPendingWebtoonPosition = false; }
    Webtoon::ReadingPosition pendingWebtoonPosition;
    bool hasPendingWebtoonPosition = false;
    bool webtoonPositionRestorable = false;
    bool webtoonPositionReady = false;

    friend class PageRender;
};

#endif // RENDER_H

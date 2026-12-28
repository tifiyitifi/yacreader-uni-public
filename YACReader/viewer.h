#ifndef __VIEWER_H
#define __VIEWER_H

#include "mouse_handler.h"
#include "ocr/ocr_block_geometry.h"
#include "ocr/ocr_crop_geometry.h"
#include "page_edit/page_edit_marks.h"
#include "page_edit/page_edit_plan.h"
#include "page_edit/page_edit_plan_history.h"
#include "page_edit/page_edit_plan_store.h"
#include "page_edit/page_edit_segments.h"
#include "page_edit/page_edit_slice.h"
#include "scroll_management.h"
#include "themable.h"
#include "webtoon/webtoon_edit_history.h"
#include "webtoon/webtoon_menu_context.h"
#include "webtoon/webtoon_position.h"
#include "webtoon/webtoon_region_model.h"
#include "webtoon/webtoon_sidecar.h"
#include "webtoon/webtoon_state.h"
#include "webtoon/webtoon_wait.h"

#include <QAction>
#include <QByteArray>
#include <QCloseEvent>
#include <QCursor>
#include <QElapsedTimer>
#include <QFocusEvent>
#include <QGestureEvent>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QList>
#include <QMainWindow>
#include <QMouseEvent>
#include <QParallelAnimationGroup>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QRectF>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSettings>
#include <QSize>
#include <QTimer>
#include <QWheelEvent>

#include <functional>

class ComicPageLabel;
class ComicDB;
class Comic;
class MagnifyingGlass;
class GoToFlow;
class BookmarksDialog;
class Render;
class GoToDialog;
class WebtoonGoToDialog;
namespace Ocr {
class NotePanel;
}
class SpreadScanPanel;
class WebtoonBackgroundDialog;
class WebtoonTools;
namespace YACReader {
namespace Panels {
class ToolPanel;
}
} // namespace YACReader

class WebtoonCutOverlay;
class WebtoonSourceMap;
namespace Webtoon {
class DialogueProvider;
}
class YACReaderTranslator;
class GoToFlowWidget;
class Bookmarks;
class ContinuousPageWidget;
class ContinuousPageProvider;
class ContinuousViewModel;
class PageLabelWidget;
class NotificationsLabelWidget;

namespace Ocr {
class SelectionOverlay;
}

namespace YACReader {
namespace PageEdit {
class MarkBadgeWidget;
}
}

// The window tests, so they can read the render buffer and the parsed page state.
class MainWindowViewerTest;

// Which page set cut mode is editing. The normal comic uses its archive pages; a
// sliced webtoon uses the virtual pages the reader is browsing, because those are
// the pages the copy has to contain.
enum class CutPageSet {
    FilePages,
    SlicedPages,
};

class Viewer : public QScrollArea, public ScrollManagement, protected Themable
{
    Q_OBJECT
public:
    bool fullscreen; // TODO, change by the right use of windowState();
    // webtoon: five displays keep their own fit and zoom, none writes the
    // reader's own. 1 = no slicing (the reader), 2 = slicing on browsing the
    // sliced pages, 3 = slicing on browsing the original pages, 4 = manual cut
    // on the sliced page, 5 = manual cut on the original pages (the whole-page
    // strip). The original/sliced axis is kept when a manual cut opens or
    // closes; switching between them stores the one on screen and loads the
    // next.
    enum class WebtoonDisplayState {
        Reader,
        ReadSliced,
        ReadWhole,
        CutSliced,
        CutWhole,
    };
    WebtoonDisplayState webtoonDisplay() const { return webtoonDisplayState; }
    // The fit of the view on screen: the reader's own when no webtoon view is up.
    // A YACReader::FitMode value, as an int so this header does not need the
    // configuration header for one enum.
    int currentDisplayFit() const;
    // A fit key: the view on screen stores it and returns true, or false when
    // the reader's own fit owns the key. Every webtoon display has its own fit.
    bool applyWebtoonDisplayFit(int fit);
    // Ctrl+0 for the view on screen; false when the reader's own zoom owns it.
    bool resetWebtoonDisplayZoom();
public slots:
    void increaseZoomFactor();
    void decreaseZoomFactor();
    void setZoomFactor(int);
    int getZoomFactor();

    void prepareForOpening();
    void open(QString pathFile, int atPage = -1);
    void open(QString pathFile, const ComicDB &comic);
    void prev();
    void next();
    void left();
    void right();
    void showGoToDialog();
    // webtoon: the same window offers the page of the file and the virtual page.
    void showWebtoonGoToDialog();
    // webtoon: the colours of the comic that count as background. The window is
    // not modal and can be opened again from the menu.
    void showBackgroundDialog();
    // webtoon: show or hide the floating panel of the converted reader. The
    // choice is stored; the panel also hides itself when the open comic is not a
    // sliced webtoon.
    void setWebtoonPanelVisible(bool visible);
    bool isWebtoonPanelVisible() const;
    // page-ops: the orientation of the book's file pages, as the window stored
    // it. The window reads it before opening the comic and writes it again when
    // the reader turns a page.
    void setStoredPageTransforms(const QHash<int, quint8> &transforms);
    QHash<int, quint8> pageTransforms() const;
    bool isDisplayedUnitRotated() const;
    // Re-reads the setting of the dialogue note and shows or hides it at once.
    void refreshOcrNote();
    // True while the card of a turned unit is on screen.
    bool isDialogueNoteVisible() const;
    // Puts that card away for the unit on screen, as Escape does.
    void dismissDialogueNote();
    // The sections of the tool window, as the pane's View menu lists them. A
    // section shown from the menu follows the window that holds it, wherever it
    // was torn to.
    QStringList toolSectionIds() const;
    QString toolSectionTitle(const QString &id) const;
    bool isToolSectionShown(const QString &id) const;
    void setToolSectionShown(const QString &id, bool shown);
    void resetToolPanelLayout();
    void goToVirtualPage(int virtualPage);
    void goToFirstPage();
    void goToLastPage();
    void goTo(unsigned int page);
    void updatePage();
    void onImageOptionsChanged();
    // `preview` renders a cheap stand-in while the window or the history splitter is being
    // dragged, and leaves the configured filter for the final pass (see resizeEvent()).
    void updateContentSize(bool preview = false);
    void updateVerticalScrollBar();
    void updateOptions();
    void scrollDown();
    void scrollUp();
    void scrollForward();
    void scrollBackward();
    void scrollForwardHorizontalFirst();
    void scrollBackwardHorizontalFirst();
    void scrollForwardVerticalFirst();
    void scrollBackwardVerticalFirst();
    void magnifyingGlassSwitch();
    void showMagnifyingGlass();
    void hideMagnifyingGlass();
    // compare: puts the loupe at `point` (viewport coordinates) and shows it there, without
    // announcing the position. The other pane of a comparison uses this one, so moving one
    // loupe does not bounce back and forth between the two.
    void placeMagnifyingGlass(const QPoint &point);
    // compare: same as placeMagnifyingGlass(), but announces where the loupe is looking so
    // the other pane can show the same spot.
    void moveMagnifyingGlassTo(const QPoint &point);
    QPoint magnifyingGlassPoint() const { return magnifierPoint; }
    void informationSwitch();
    void updateInformation();
    void goToFlowSwitch();
    void showGoToFlow();
    void moveCursoToGoToFlow();
    void animateShowGoToFlow();
    void animateHideGoToFlow();
    void rotateLeft();
    void rotateRight();
    bool magnifyingGlassIsVisible() const { return magnifyingGlassShown; }
    bool translatorIsVisible() const;
    bool goToFlowIsVisible() const;
    void setBookmark(bool);
    void save();
    void doublePageSwitch();
    // spread-join: turn "join page manga spreads" on or off and store the choice.
    void setSpreadJoin(bool enabled);
    // spread-join: how far the background scan has got, and whether it gave up
    // because the book has no page spreads at all.
    int spreadScannedPage() const;
    bool isSpreadScanAborted() const;
    // Whether the spread scan is still reading the open comic. Comparison mode keeps it off:
    // nothing joins the pages there, so the scan would only decode the book twice.
    bool isSpreadScanActive() const;
    // spread-join: the floating panel and its corrections.
    void setSpreadPanelVisible(bool visible);
    bool isSpreadPanelVisible() const;
    // The two manual corrections: the panel buttons end here, so they cannot
    // drift apart. `currentPageOnLeft` is what the panel button says.
    void markSpreadPairNotSpread();
    void joinSpreadPairSide(bool currentPageOnLeft);
    // spread-join: the settings dialog changed the switches or the overlap limit.
    void onSpreadOptionsChanged();
    // spread-join: forget the stored automatic scan and measure the open comic
    // again. The manual verdicts are kept.
    void rescanSpreads();
    // spread-join: turn "join spreads in continuous scroll" on or off and store
    // the choice. The panel's switch always writes this setting, whichever
    // reading mode is on screen.
    void setSpreadJoinContinuous(bool enabled);
    // webtoon: turn "slice webtoons into pages" on or off and store the choice.
    void setWebtoonSlicing(bool enabled);
    // webtoon: measure the open comic again, ignoring the cached table.
    void refreshWebtoonSlicing();
    // webtoon: the settings dialog changed the slicing switch or the aspect.
    void onWebtoonOptionsChanged();
    // webtoon: what the reader measured about the open comic, so it can be
    // stored with its library record and applied next time without measuring.
    Webtoon::State webtoonState() const;
    void setStoredWebtoonState(const Webtoon::State &state);
    // webtoon: the exact slice the book was closed on, to be restored once the
    // initial open has a cut table that can show it (W135).
    void setStoredWebtoonPosition(const Webtoon::ReadingPosition &position);
    // The slice on screen when the reader is browsing sliced pages; false in
    // the reader's own view or on the original page strip.
    bool webtoonReadingPosition(Webtoon::ReadingPosition *position) const;
    // Lightweight classification flags for the position writer, without copying
    // the whole measurement state on every turn.
    bool isWebtoonClassificationDecided() const;
    bool isWebtoonDetected() const;
    // webtoon: the cut data of the open book, as the file next to the comic keeps
    // it. False while the book is not completely cut.
    bool webtoonSliceDocument(Webtoon::Sidecar::Document *document, bool withMeasurement) const;
    // webtoon: the state and the document a re-measure starts from, which keep
    // the reader's layer and drop the measurement (see `stateForRescan`).
    bool webtoonRescanDocument(Webtoon::State *state, Webtoon::Sidecar::Document *document) const;
    int currentSliceIndex() const;
    // -1 unless every page of the comic has been measured.
    int currentVirtualPage() const;
    bool isWebtoonSlicingComplete() const;
    // Some run still has no cut table: the open cuts the page on screen first and
    // the rest in time slices (H35). Tests wait on it before reading the table.
    bool isWebtoonCutPending() const;
    // True while the slice on screen comes from the display-only provisional
    // table of the page on screen. The page waits for its formal cut and is not
    // editable or storable in that state.
    bool isWebtoonProvisionalView() const;
    // 0 until every page of the comic has been measured.
    int virtualPageCount() const;
    // The virtual pages the numbering promises but the cut tables cannot show.
    // Zero is the only answer the reader may be given; tests assert it on every
    // event-loop turn of a rebuild (H40).
    int webtoonNumberingDefects() const;
    // Changes whenever the stored snapshot of the open book changes; the window
    // writes the cut file only when it would say something new.
    quint64 webtoonStateRevision() const;
    // True while the state on screen is what storage already holds: opening a
    // finished book does not rewrite its file.
    bool isWebtoonStateFromStorage() const;
    // webtoon: turn the virtual page on screen sideways, or back. A slice much
    // taller than the screen reads better rotated.
    void togglePageRotation();
    // One of WebtoonTools::PageTransformRequest, from the tool window.
    void applyPageTransform(int request);
    bool isCurrentPageRotated() const;
    // webtoon: read the page on screen as the rest of the one above it (or the one
    // below it), even across the boundary between two files.
    bool joinCurrentPageWithPrevious();
    bool joinCurrentPageWithNext();
    // webtoon: take the page on screen apart where it was joined, whoever made
    // the join. The machine's own answer is only marked, never deleted. False on
    // a page that is not joined: a page the machine cut as one page is corrected
    // in the manual cut, by drawing the line.
    bool unjoinCurrentPage();
    // What `unjoinCurrentPage` would do on the page on screen, as one of
    // WebtoonTools::UnjoinAction. The kind is internal; the reader sees one entry.
    int webtoonUnjoinAction() const;
    // Whether the page on screen is held to the one above it by a hand join.
    bool currentPageHasManualJoin() const;
    // Whether the two hand-made joins would be accepted for the page on screen.
    bool canJoinPreviousPage() const;
    bool canJoinNextPage() const;
    // webtoon: write the cut table of the open book to the cache folder and say
    // where it went, or why it could not be written.
    void exportWebtoonCuts();
    // webtoon: write the reader's corrections and the machine's measurement of the
    // open book as one JSON dataset, next to the comic, and say where it went. It
    // is the data a change to the cutting rule is tuned against and it does not
    // wait for the whole book.
    void exportWebtoonDataset();
    // The same, to a path the caller chose: what the tests and a future export
    // window use.
    bool exportWebtoonDatasetTo(const QString &path);
    // True when the page on screen is taller than any page of the file, that is,
    // when it was assembled from more than one file page.
    bool isCurrentPageTallerThanSource() const;
    // Whether slicing is showing pages of a webtoon right now (the switch is on,
    // the comic was recognised and the reader is not in continuous scroll).
    bool isWebtoonSlicingActive() const;
    // webtoon: the line editor over the page on screen. `startWebtoonLineCut`
    // shows the cut lines and lets the reader draw on the page; `finish` hides
    // them again, writing the layer first when `save` is true. A turned page and
    // continuous scroll refuse it, and `webtoonLineCutNotice` says why. A slice
    // that joins two file pages is cut band by band, each band on its own page.
    void startWebtoonLineCut();
    void finishWebtoonLineCut(bool save);
    // Leaving the manual cut through an implicit exit (Escape, the manual-cut
    // switch, closing the reader): a clean session leaves at once, an unsaved one
    // asks save / discard / cancel unless "Do not ask again" answered it before.
    // Returns false only when the reader chose Cancel.
    bool requestLeaveWebtoonLineCut();
    // Leaves the manual cut and puts back the layer as it was when the session
    // started, including the strip edits, without writing anything to disk. The
    // history of the session is dropped with it, so an undo cannot bring a
    // discarded step back.
    void cancelWebtoonLineCut();
    bool isWebtoonLineCutActive() const { return webtoonLineCutActive; }
    // The keys that run the tools of the panel, by the object name of their
    // button, as the reader sees them (`webtoonUndo` -> `Ctrl+Z`). The panel
    // shows them under each tool; the window pushes them again whenever a key is
    // rebound or the save key's setting changes.
    void setWebtoonKeyHints(const QHash<QString, QString> &keys);
    // The page under the frozen picture changed (a strip edit, a turn or a view
    // switch): the old picture stays the canvas until the new slice has been
    // rendered. While the refresh is pending the draft still owns the middle,
    // so no message or background report may take it (W116, 0062).
    void refreshWebtoonCutFreeze();
    // The text the middle shows when it has no page (the loading message or the
    // "Page not available!" one). Read by the window tests; the label is not a
    // named child because it is the scroll area's widget.
    QString viewerMessageText() const { return messageLabel != nullptr ? messageLabel->text() : QString(); }
    // Whether that message is the widget the middle is showing, rather than a
    // text left behind from an earlier loading state.
    bool isViewerMessageShown() const { return messageLabel != nullptr && widget() == messageLabel; }
    QString webtoonLineCutNotice() const;
    // The line editor's line operations. The page and row are in stored pixels
    // of the file page; the viewer turns them into the user layer.
    void selectWebtoonLine(int page, int row);
    void moveWebtoonLine(int page, int oldRow, int newRow);
    void moveWebtoonBox(int page, int oldTop, int oldBottom, int newTop, int newBottom);
    // The strip beside the page edits the same layer through the same
    // transactions, but the page on screen follows the cut as soon as the edge
    // is let go: the frozen page is taken again from the recut slice. While the
    // edge is still under the pointer the middle does not change at all.
    void moveWebtoonLineFromStrip(int page, int oldRow, int newRow);
    void moveWebtoonBoxFromStrip(int page, int oldTop, int oldBottom, int newTop, int newBottom);
    void toggleWebtoonKeepFromStrip(int page, int top, int bottom);
    void toggleWebtoonRegionFromStrip(int page, int top, int bottom);
    void deleteSelectedWebtoonLine();
    void setSelectedWebtoonLineEnabled(bool enabled);
    // Brings back every band the page on screen hides: the reader's dropped
    // ranges and the blank bands the automatic cut compressed.
    void showWholeWebtoonPage();
    // A compressed blank of one page: add a keep to show it, remove the keep to
    // compress it again.
    void toggleWebtoonKeep(int page, int top, int bottom); // webtoon: the processing mode of a webtoon. Entering it keeps the reader on
    // pages, turns slicing on for this book when the setting is off (without
    // writing the setting) and offers the line editor and the source strip;
    // leaving it restores what was there. A webtoon opens in it by itself when
    // `WEBTOON_PROCESSING_AUTO_ENTER` is on.
    void setWebtoonProcessing(bool enabled);
    bool isWebtoonProcessing() const { return webtoonProcessing; }
    // webtoon: the reader's layer has edits that are not on disk yet.
    bool webtoonUserMarksDirty() const;
    void saveWebtoonUserMarks();
    // webtoon: appends what the sweep measured since the last write to the book's
    // measurement log. True when the log holds this book's measurement.
    bool flushWebtoonMeasurementLog();
    // webtoon: what the source strip beside the page shows: the bands of the
    // virtual page on screen, the cuts of one file page, the stored page image
    // (from Render's cache, never a fresh decode) and the reader's layer.
    QVector<Webtoon::Slice> currentWebtoonBands() const;
    // The bands of the slice above the one on screen, in the same run. Empty for
    // the first slice: a top edge cannot move above the start of its run.
    QVector<Webtoon::Slice> webtoonSliceAboveCurrent() const;
    QVector<int> webtoonBoundariesForPage(int page) const;
    QVector<int> webtoonAutomaticBoundariesForPage(int page) const;
    QVector<QPair<int, int>> webtoonCompressedRangesForPage(int page) const;
    QImage webtoonPageImage(int page) const;
    QSize webtoonPageSize(int page) const;
    Webtoon::UserMarks webtoonUserMarks() const;
    // webtoon: the middle view of the processing mode. The source view shows the
    // whole original pages as the reader's own continuous strip, with the cut
    // layer on top; the sliced view is the reader's normal page. The switch keeps
    // the reading row, in both directions, and chooses the page set only: the
    // reader's scrolling/paged mode is never changed by it.
    void setWebtoonViewSource(bool source);
    // The drawing page's whole-page switch. In the manual cut this is the
    // original-page side of the same axis: it opens the reader's continuous strip
    // with editable cut overlays, keeps its own fit and zoom, and turning it off
    // returns to the sliced page the session is on. Entering the manual cut keeps
    // the page set the reader was browsing, so the session starts on the
    // original or sliced cut state it came from.
    void setWebtoonManualWholePage(bool whole);
    // The manual cut's preview of the current cut region: the sliced page with
    // the draft's cuts laid out, read-only, without leaving the session or
    // writing anything. It borrows the cut's sliced page fit and width. Turning
    // it off freezes the slice that was previewed, so the new cut becomes the
    // editing canvas. The whole page and the preview are mutually exclusive.
    void setWebtoonCutPreview(bool preview);
    bool isWebtoonCutPreview() const { return webtoonCutPreview; }
    // Normal browsing of the original pages (state 3). Inside the manual cut
    // the original page is the whole page (`isWebtoonManualWholePage`).
    bool isWebtoonViewSource() const { return webtoonDisplayState == WebtoonDisplayState::ReadWhole; }
    bool isWebtoonCutWholePage() const { return webtoonCutWholePage; }
    // The manual cut's whole page is up: the book's original pages as a strip,
    // not the sliced page.
    bool isWebtoonManualWholePage() const { return webtoonLineCutActive && webtoonCutWholePage; }
    // The whole page's own zoom, relative to its own fit (100 is the fit page),
    // and the step of the zoom keys.
    int webtoonWholePageZoom() const { return webtoonCutWholePageZoom; }
    void setWebtoonWholePageZoom(int percent);
    void stepWebtoonWholePageZoom(int direction);
    // The cut region the session is on, named by the reader in the whole page:
    // the slice that contains that row becomes the current one, with the panel,
    // the strip and the sliced page following it.
    void setWebtoonCurrentRegion(int page, int top);
    // Moves by `step` pages in the unit of the current view: original file pages
    // in the whole-page view, sliced pages in the sliced one. Negative goes back.
    void stepWebtoonPages(int step);
    // The go-to window's page fields: `step` file pages, or `step` sliced pages,
    // whatever the middle is showing. The whole-page view moves to the page, the
    // sliced one lands on the slice that shows it.
    void stepWebtoonFilePages(int step);
    void stepWebtoonVirtualPages(int step);
    // The manual cut keeps its own page: the arrows and the wheel move the
    // sliced page being edited, and the frozen page is taken again from the new
    // slice instead of leaving the middle on the one the session started on.
    void stepWebtoonSlice(int direction);
    // A whole-page view turn: the top of the previous/next original file page.
    void stepWebtoonOriginalPage(int direction);
    // A wheel notch at the end of the page: the manual cut moves its slice, the
    // rest of the reader turns the page.
    void turnPageOrSlice(int direction);
    void goToSourceRow(int page, int row);
    // Browsing: a click on the source strip lands on the slice that shows that
    // row. A row the cut compressed (or the reader dropped) has no slice of its
    // own, so it is shown for a moment instead (`peekWebtoonBand`); the strip
    // stays up and a turn leaves the peek beside it.
    void goToWebtoonStripPosition(int page, int row);
    // A hidden band shown for a moment, without changing the cut table: the
    // middle shows its rows, the strip boxes it, and the next turn goes on
    // beside it. It is a look, not a page of the book and not a step of the
    // history.
    bool peekWebtoonBand(int page, int top, int bottom);
    void clearWebtoonPeek();
    bool isWebtoonPeeking() const;
    // Leaves a peek and lands on the slice after (`direction` > 0) or before it.
    // False when nothing was being peeked.
    bool leaveWebtoonPeek(int direction);
    // Browsing: the strip's right click hides or shows this region and opens the
    // manual cut on it, with the toggle already applied. A compressed band asks
    // for a keep; a visible or dropped region toggles a discard.
    void editWebtoonRegionFromStrip(int page, int top, int bottom, bool compressed);
    // The fit and zoom of the original-page view, reapplied when the window's
    // display settings change elsewhere. Neither writes the reader's own.
    void refreshWebtoonSourceFit();
    void refreshWebtoonSourceZoom();
    // webtoon: the undo history of the surface the reader is on. Browsing has
    // one history per book; a manual cut keeps its own for the session, so an
    // undo there can only walk the steps made in it. Saving the session appends
    // it to the browsing history as one step.
    bool canUndoWebtoonLayer() const { return activeWebtoonHistory().canUndo(); }
    bool canRedoWebtoonLayer() const { return activeWebtoonHistory().canRedo(); }
    void undoWebtoonLayer();
    void redoWebtoonLayer();
    void jumpWebtoonHistory(int step);
    QStringList webtoonHistoryNames() const { return activeWebtoonHistory().names(); }
    int webtoonHistoryIndex() const { return activeWebtoonHistory().currentIndex(); }
    // Whether the render is joining the two halves of a spread right now. Comparison mode
    // forces it off; the setting itself is not written.
    bool isSpreadJoinEnabled() const;
    // Whether the open comic was recognised as a webtoon, whatever the slicing
    // switch says. These books are never grouped into spreads.
    bool isWebtoonComic() const;
    // webtoon: the numbers the floating panel shows. They are copied from Render
    // on every progress signal, so the panel never has to know about it.
    int webtoonMeasuredPages() const;
    int webtoonTotalPages() const;
    // webtoon: how many pages the sequential loader has handed over. The panel
    // shows it while the file is still being read.
    int webtoonPagesDelivered() const;
    // webtoon: how many pages the machine has cut since the book was opened. A
    // reader's line must leave it alone.
    int webtoonCutPasses() const;
    // webtoon: the source rows those cuts walked, the size of the work a pass
    // did rather than its count.
    qint64 webtoonCutRows() const;
    // webtoon: how many times a run was rebuilt from the automatic pages. A
    // discard that changed one page leaves the other runs alone (W131).
    int webtoonRunRebuilds() const;
    // webtoon: how many times the page on screen was laid out again. Ending the
    // manual cut asks for it once, after the restored layer is anchored (W131).
    int webtoonPageUpdates() const;
    // webtoon: the book-wide sweep is waiting a moment after the manual cut.
    bool isWebtoonSweepHeld() const;
    int webtoonMeasuredContentPages() const;
    int webtoonSeamPairsMeasured() const;
    int webtoonSeamPairsTotal() const;
    // webtoon: the OCR workspace plugs in here. The reader asks for the dialogue
    // of a page that is turned sideways *before* rotating it, and shows the
    // answer in a floating panel. Without a provider the panel stays hidden.
    void setDialogueProvider(Webtoon::DialogueProvider *provider);
    // The stored image of a file page, for the OCR provider: it must read the
    // pixels the way they were drawn, before any page transform.
    QImage webtoonSourcePageImage(int sourcePage);
    void setMangaWithoutStoringSetting(bool manga);
    void setContinuousScrollWithoutStoringSetting(bool enabled);
    void doubleMangaPageSwitch();
    void resetContent();
    // Drops the open comic so its file can be deleted, and shows the empty view.
    void releaseCurrentComic();
    void setLoadingMessage();
    void setPageUnavailableMessage();
    void configureContent(QString msg);
    void hideCursor();
    void showCursor();
    void createConnections();
    void translatorSwitch();
    void animateShowTranslator();
    void animateHideTranslator();
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void updateBackgroundColor(const QColor &color);
    void updateConfig(QSettings *settings);
    void showMessageErrorOpening();
    void showMessageErrorOpening(QString);
    void processCRCError(QString message);
    void setBookmarks();
    void offsetDoublePageToTheLeft();
    void offsetDoublePageToTheRight();
    // deprecated
    void updateImageOptions();
    void updateFilters(int brightness, int contrast, int gamma);
    void showIsCoverMessage();
    void showIsLastMessage();
    int getCurrentPageNumber();
    int numPages() const;
    // compare: the text the page shows instead of a comic. The comparison uses it to tell an
    // empty pane ("No comic") from a reader that is waiting for a file.
    QString currentMessageText() const { return messageLabel->text(); }
    // compare: the bookmark state of the page on screen, for the pane that has the keyboard.
    // Not const: render->getBookmarks() is not.
    bool currentPageIsBookmarked();
    // compare: the dual-pane view. It forces single page, no continuous scroll, and no spread
    // joining or webtoon slicing, lowers the decode buffer and keeps the page from taking the
    // focus away from the other pane.
    // Returns false when the request was refused because page marks are on: the caller must
    // not treat the pane as being in comparison mode then.
    bool setComparisonMode(bool enabled);
    bool isInComparisonMode() const { return comparisonMode; }
    // compare: the reading mode the pane goes back to when the two panes close. A comic opened
    // from a library can be continuous or in manga order for that comic alone, without writing
    // the preference, so the pane cannot rebuild its mode from the settings.
    void rememberReadingModeForComparison();
    bool isContinuousScrollEnabled() const { return continuousScroll; }
    // Applies the constraints of comparison mode again, without the restore step: a pane that
    // has just opened another comic has re-read its reading mode.
    void reapplyComparisonMode();
    // ocr: capture mode in the normal reader. The rectangle owns the left button;
    // page turns, zooming and scrolling stay available and carry the rectangle
    // with them, because it is stored as a fraction of the page instead of pixels.
    void setOcrMode(bool enabled);
    bool isOcrMode() const { return ocrMode; }
    // page-edit: mark mode, the normal reader's way of picking the pages that
    // will not be written to an edited copy. It is refused while the
    // comparison, the OCR capture or webtoon slicing is on, and those three
    // refuse to start while it is. Marks are kept per file, so leaving a book and
    // coming back finds them again.
    void setMarkMode(bool enabled);
    bool isMarkMode() const { return markMode; }
    void toggleMarkMode();
    // page-edit: the mark is one page at a time, so the mode owns the paged view
    // while it is on. Entering it turns double page and the render's spread join
    // off for the view only (the settings keep the reader's choice); leaving it
    // puts back what was there.
    bool isDoublePage() const { return doublePage; }
    CutPageSet cutPageSet() const { return markPageSet; }
    bool cutModeUsesSlicedPages() const { return markMode && markPageSet == CutPageSet::SlicedPages; }
    // The page a mark applies to: the reading page in continuous scroll, the
    // first page of a double page otherwise. On a sliced webtoon it is the
    // virtual page on screen.
    int markTargetPage() const;
    // The page set cut mode counts, names and saves by. On file pages it is the
    // archive; on a sliced webtoon it is the virtual numbering.
    int cutPageCount() const;
    int cutPageIndex() const;
    void goToCutPage(int page);
    // The key the plan of the current page set is stored under. The sliced plan
    // is kept apart from the file-page plan of the same book.
    QString cutPathKey() const;
    // The bands and orientation of the listed page set entries, in the order
    // given. Only the sliced set fills more than one band.
    QVector<YACReader::PageEdit::SliceUnit> cutUnitsFor(const QList<int> &pages) const;
    // The picture of one page of the current set, used by the rail and the save
    // panel. A sliced page is composed from its bands.
    QImage cutPageImage(int page) const;
    // page-edit: true when the view shows two source pages at once (double page
    // mode, or one half of a joined spread). A per-page mark has no single target
    // then, so the window refuses it and asks for single-page reading.
    bool currentViewShowsTwoPages() const;
    // `I` and `O` in cut mode. They return the page that took the point, -1 when
    // there is no page on screen or the out point would be before the in point.
    int markInPoint();
    int markOutPoint();
    QList<YACReader::PageEdit::Range> cutRanges() const;
    int openRangeStart() const;
    // Marks or unmarks the page on screen and returns it, -1 when there is none.
    int toggleCurrentPageMark();
    // The page a rail click marks for removal; it does not depend on the page on
    // screen.
    void togglePageRemoval(int page);
    // The pages of the open book that are marked for removal, sorted.
    QList<int> markedPages() const;
    QSet<int> removedPages() const;
    int markedPageCount() const;
    // Clears both kinds of mark and forgets the stored plan of the book.
    void clearMarksForCurrentBook();
    // page-edit: the segment list edits the plan through these. They save the
    // plan and emit the matching change signal, exactly like the mode's keys.
    bool removeCutRange(int first, int last);
    // Several rows removed as one edit: the ranges to keep that go, the runs of
    // removal marks that are cleared. One step in the history, one undo.
    bool removeCutSegments(const QList<YACReader::PageEdit::Range> &ranges,
                           const QList<YACReader::PageEdit::Range> &removalRuns);
    bool splitCutRange(int first, int last, int page);
    void unmarkRemovalRun(int first, int last);
    // page-edit: the undo history of the plan. The seven edits above record a
    // whole plan snapshot each, so the reader can walk back to any of them and
    // forward again, and can jump to any step from the history list.
    bool canUndoCutPlan() const;
    bool canRedoCutPlan() const;
    bool undoCutPlan();
    bool redoCutPlan();
    bool jumpToCutPlanStep(int index);
    const YACReader::PageEdit::PlanHistory &cutPlanHistory() const { return planHistory; }
    // Every marked book of this window, so a save can say what it leaves behind.
    const YACReader::PageEdit::Marks &marks() const { return pageMarks; }
    const YACReader::PageEdit::Segments &segments() const { return cutSegments; }
    // The pages a rule would keep for the open book.
    YACReader::PageEdit::Selection selectionForRule(YACReader::PageEdit::CutRule rule) const;
    // preview: the invented cut the reader browses without writing anything.
    bool isPreviewCutActive() const { return previewCut; }
    void setPreviewCutActive(bool active);
    void setPreviewCutRule(YACReader::PageEdit::CutRule rule);
    YACReader::PageEdit::CutRule previewCutRule() const { return cutRule; }
    int visiblePageCount() const;
    int nearestVisiblePage(int page) const;
    // Saves/loads the plan of the book on screen. Saving is automatic after each
    // change; these are for opening and closing a book.
    bool saveCutPlan();
    void loadCutPlan();
    // page-edit: where the plan of the book being opened belongs. The database of
    // the library is used when the comic is one of its rows; a comic opened on its
    // own keeps its plan in the reader's settings folder. Called by open() right
    // after the outgoing plan has been written.
    void setCutPlanComic(const QString &comicPath, qint64 comicInfoId);
    YACReader::PageEdit::PlanKey cutPlanKey() const;
    // spread-join: where the scan and the manual verdicts of the book being
    // opened belong. Same rule as the cut plan: the library database when the
    // comic is one of its rows, the reader's cache for a comic opened on its own.
    void setSpreadStoreComic(const QString &comicPath, qint64 comicInfoId);
    QString currentComicPath() const;
    // A selection is meaningless without a usable recognizer; the controller
    // turns this off while the model manager reports no model.
    void setOcrSelectionEnabled(bool enabled) { ocrSelectionEnabled = enabled; }
    bool isOcrSelectionEnabled() const { return ocrSelectionEnabled; }
    bool isOcrSelecting() const { return ocrSelecting; }
    void cancelOcrSelection();
    QRect ocrSelection() const { return ocrSelectionRect; }
    // Cursor that matches the part of the crop rectangle under the pointer.
    QCursor ocrCursorAt(const QPoint &viewportPos) const;
    // Crop of the current selection at source resolution. Empty when the
    // selection is missing, too small, or spans two continuous-scroll pages.
    QImage ocrSelectionImage() const;
    // The rectangle of the displayed page picture the selection cuts, in the
    // picture's own pixels. Empty for the same reasons as the image, and in
    // continuous scroll, where the strip has no single page under the rectangle.
    QRect ocrSelectionSourceRect() const;
    // The turn the page picture carries (view rotation over the page transform).
    QTransform ocrDisplayTransform() const;
    // The lines of the last answer, in the upright crop's coordinates, drawn as
    // dashed outlines over the page until the selection changes or the page turns.
    void setOcrRecognizedBlocks(const QVector<Ocr::Block> &blocks, const Ocr::CropMapping &mapping);
    void clearOcrRecognizedBlocks();
    // 0-based pages covered by the selection (one page, or both halves of a
    // spread-join/double page).
    QList<int> ocrSelectionPages() const;
    // compare: the page/time label normally sits on the right; the left pane of a comparison
    // moves it to the left corner so the two panes do not crowd the middle.
    void setInformationOnLeft(bool onLeft);
    bool informationIsOnLeft() const;
    // A short-lived message over the page. `msecs` is how long it stays readable
    // before it fades; a result the reader has to read passes a few seconds.
    void showNotification(const QString &text, int msecs = 500);
    void updateZoomRatio(int ratio);
    bool getIsMangaMode();
    void setContinuousScroll(bool enabled);

private:
    bool information;
    bool doublePage;
    bool doubleMangaPage;
    bool continuousScroll;
    // compare: when false, a page that becomes ready does not take the keyboard focus, so the
    // pane the user is working on keeps it while the other one follows.
    bool autoFocusOnPageUpdate = true;
    bool comparisonMode = false;
    // compare: what the pane showed before the two panes appeared, restored on the way out.
    bool continuousScrollBeforeComparison = false;
    bool doublePageBeforeComparison = false;
    // page-edit: what the view showed before cut mode took it down to one page.
    bool markModeRestoreDoublePage = false;
    bool markModeRestoreSpreadJoin = false;
    // page-edit: the page set cut mode locked when it opened. Turning slicing off
    // while the mode is on would renumber every mark, so the set is fixed.
    CutPageSet markPageSet = CutPageSet::FilePages;
    // The processing mode may have turned slicing on for the visit only; leaving
    // cut mode puts that back, as leaving the processing mode would have.
    bool markModeRestoreSlicing = false;
    // ocr: selection state lives in viewport coordinates.
    bool ocrMode = false;
    // page-edit: the pages picked for removal, per book.
    bool markMode = false;
    YACReader::PageEdit::Marks pageMarks;
    // The in/out ranges, per book.
    YACReader::PageEdit::Segments cutSegments;
    // page-edit: the states walked to get here, and the one the panel shows as
    // current. It is reset when another book opens and never stored.
    YACReader::PageEdit::PlanHistory planHistory;
    YACReader::PageEdit::CutRule cutRule = YACReader::PageEdit::CutRule::KeepRangesMinusRemoved;
    // page-edit: the library and the comic_info row the open book belongs to, so
    // its plan goes to the database of that library. Both stay empty for a book
    // opened on its own, whose plan lives in the reader's settings folder.
    QString cutPlanLibraryRoot;
    qint64 cutPlanComicInfoId = 0;
    // page-edit: the preview filter, and the pages it keeps.
    bool previewCut = false;
    QVector<bool> previewVisible;
    // page-edit: where the removal badge sits and how big it is. The place is a
    // fraction of the reader's viewport, so the badge can be dragged onto the
    // margin instead of covering the drawing; the size is a share of the current
    // page's shorter side. Both are global to the reader and stored with its
    // settings, so moving the badge once uncovers the art on every page.
    qreal markBadgeX = 0.94;
    qreal markBadgeY = 0.06;
    qreal markBadgeScale = 0.5;
    YACReader::PageEdit::MarkBadgeWidget *markBadge = nullptr;
    qreal markBadgePageShortSide() const;
    void updateMarkBadge();
    void loadMarkBadge();
    // page-edit: the whole plan as one value, so the history can compare and
    // restore it. Saving still goes through saveCutPlan(), never through this.
    YACReader::PageEdit::PlanSnapshot planSnapshot() const;
    void recordPlanEdit(YACReader::PageEdit::PlanEditKind kind,
                        const YACReader::PageEdit::PlanSnapshot &after,
                        int page = -1, YACReader::PageEdit::Range range = { },
                        int count = 0);
    void applyPlanSnapshot(const YACReader::PageEdit::PlanSnapshot &snapshot);
    void refreshPlanAfterHistory();
    // Pushes the marks of the pages on screen into the page label and the
    // continuous strip, which draw the big minus.
    void refreshMarkOverlay();
    // Recomputes the preview filter from the plan and hands it to Render, the
    // continuous strip and the page flow. Turns the preview off when the plan
    // has nothing left to skip.
    void refreshPreviewCut();
    void clearPreviewFilter();
    bool ocrSelecting = false;
    bool ocrSelectionEnabled = true;
    // A press on the page announces the capture only once it turns into a drag.
    // A stray click therefore neither starts a selection nor clears the panel.
    bool ocrSelectionAnnounced = false;
    // A press inside an existing rectangle moves it, a press on one of its eight
    // handles resizes it, and a press anywhere else starts a new one.
    enum class OcrDragMode {
        None,
        NewSelection,
        Move,
        Resize
    };
    OcrDragMode ocrDragMode = OcrDragMode::None;
    Ocr::CropHandle ocrDragHandle = Ocr::CropHandle::None;
    QRect ocrDragStartRect;
    QPoint ocrDragStartPos;
    QPoint ocrSelectionOrigin;
    QRect ocrSelectionRect;
    // The rectangle as a fraction of the page it was drawn on. Turning the page,
    // zooming, resizing the window or scrolling a zoomed page remaps it from
    // here, so the same part of every page stays framed without redrawing it.
    // Empty in continuous scroll, where a viewport rectangle has no page to
    // belong to.
    QRectF ocrSelectionFraction;
    Ocr::SelectionOverlay *ocrOverlay = nullptr;
    // The last answer's lines and the crop they were read from, in the upright
    // crop's coordinates. Kept so the outlines can follow a zoom or a scroll;
    // cleared as soon as the rectangle or the page no longer matches them.
    QVector<Ocr::Block> ocrRecognizedBlocks;
    Ocr::CropMapping ocrRecognizedMapping;
    void refreshOcrBlockOutlines();
    void ocrBeginSelection(const QPoint &viewportPos);
    void ocrUpdateSelection(const QPoint &viewportPos);
    void ocrFinishSelection(const QPoint &viewportPos);
    QPoint ocrClampToPage(const QPoint &viewportPos) const;
    // The whole page, even the part scrolled out of view; the selection is
    // measured against this, not against the visible clip.
    QRect ocrContentRectInViewport() const;
    QRect ocrSelectionFromFraction() const;
    void storeOcrSelectionFraction();
    void remapOcrSelection();
    QRect ocrPageRectInViewport() const;
    void syncOcrSelectionToContent();
    // -1 follows the configured scaling filter; comparison mode sets a faster one.
    int scalingOverride = -1;
    bool currentPageHasDoublePageSeam = false;
    qreal doublePageSeamRatio = 0.5;
    Qt::Orientation doublePageSeamOrientation = Qt::Vertical;

    int zoom;

    PageLabelWidget *informationLabel;
    // QTimer * scroller;
    QPropertyAnimation *verticalScroller;
    QPropertyAnimation *horizontalScroller;
    QParallelAnimationGroup *groupScroller;
    int nextPos;
    GoToFlowWidget *goToFlow;
    QPropertyAnimation *showGoToFlowAnimation;
    GoToDialog *goToDialog;
    WebtoonGoToDialog *webtoonGoToDialog = nullptr;
    // webtoon: which colours of the comic are its paper. Created on first use so
    // a book that never asks pays nothing.
    WebtoonBackgroundDialog *backgroundDialog = nullptr;
    // The dialogue note over a turned unit, and the OCR hook behind it.
    Ocr::NotePanel *notePanel = nullptr;
    // webtoon: the floating panel of the converted reader (progress, page rule,
    // manual adjustments).
    YACReader::Panels::ToolPanel *webtoonToolPanel = nullptr;
    // The windows the reader tore sections of the tool panel into. They are
    // siblings of the panel in this view, so they belong to this pane.
    QList<YACReader::Panels::ToolPanel *> toolWindows;
    WebtoonTools *webtoonTools = nullptr;
    // webtoon: the marks of the line editor, children of the viewport so the
    // lines can stick out of the page. One overlay per band of the page on
    // screen: a slice that joins two file pages shows one image made of two, and
    // each band names its own page.
    QVector<WebtoonCutOverlay *> webtoonCutOverlays;
    bool webtoonLineCutActive = false;
    // The page the drawing session started on. While the reader draws, that page
    // is frozen: the label keeps this picture and this size, and the overlay
    // paints the same picture, so an edit cannot make the two drift apart. The
    // picture is Render's slice at its own size, not the label's scaled copy:
    // a display key scales it again without asking the cut layer for a new one.
    struct WebtoonCutFreeze {
        bool valid = false;
        int page = -1;
        int top = 0;
        int bottom = 0;
        int bands = 0;
        QSize pageSize;
        QVector<Webtoon::Slice> bandList;
        QPixmap image;
    };
    WebtoonCutFreeze webtoonCutFreeze;
    // A strip edit changed the page under the frozen image. The old page stays
    // on screen until the new one is ready, then the frozen page is taken again
    // from it, so the two can never show different drawings at once.
    bool webtoonFreezeRefresh = false;
    // Whether the manual cut's sliced page owns the middle: the frozen picture,
    // its size and its scroll are the display layer's, and no message, turn or
    // background report may attach, lay out or scroll it while this is true. A
    // pending refresh does not end that ownership; the old picture is still the
    // canvas until the new slice has been rendered (W116, W117, 0062).
    bool webtoonCanvasOwnedByDraft() const;
    // The only sanctioned attach while the canvas is owned: saves the scroll
    // value, puts `content` back when another widget took the middle, restores
    // the value and repaints the marks.
    void ensureFrozenCanvasActive();
    // The page and top row of the frozen sliced canvas, when the session is
    // editing one. A line drawn, removed or selected there must anchor on this
    // canvas, not on the slice Render happens to name after the draft re-cut
    // the run (W116).
    bool webtoonFrozenCutAnchor(int *page, int *row) const;
    // Takes the page on screen as the frozen page of the session, or does
    // nothing when there is no page to take.
    void captureWebtoonCutFreeze(const QPixmap &page);
    // Lays the frozen page out at the current fit and zoom. A display key uses
    // this: it scales the session's picture and keeps its rows, it does not ask
    // Render for the slice the draft now leaves current (W112, 0058).
    void layoutFrozenWebtoonCutPage();
    WebtoonCutOverlay *webtoonCutOverlayAt(int index);
    void hideWebtoonCutOverlays();
    // The first click after the reader comes back to this window only brings the
    // window forward: it must not leave a line where the pointer happened to be.
    // The flag is armed when the window loses the focus and consumed by the first
    // press on a surface that draws lines.
    bool webtoonFocusClickGuard = false;
    void armWebtoonFocusClickGuard();
    void clearWebtoonFocusClickGuard();
    QVector<Webtoon::Slice> webtoonFrozenBands;
    // The layer as it was when the manual cut started, and the dirty flag of
    // that moment. "Discard changes and exit" puts both back.
    Webtoon::UserLayerSnapshot webtoonSessionSnapshot;
    bool webtoonSessionSnapshotValid = false;
    bool webtoonSessionDirtyAtStart = false;
    // Ending a session with a discard defers the page layout and asks for it
    // once, after the restored layer has been anchored (W131).
    bool webtoonSessionEnding = false;
    bool webtoonDeferredPageUpdate = false;
    int webtoonPageUpdatesMade = 0;
    int webtoonSelectedLine = -1;
    int webtoonSelectedPage = -1;
    // webtoon: the page-set axis (true = original pages, false = sliced pages)
    // and the whole-page side of the manual cut. While no manual cut is open,
    // the axis is state 3 (ReadWhole) or state 2 (ReadSliced). While a manual
    // cut is open, `webtoonCutWholePage` mirrors the axis and chooses state 5
    // (CutWhole) or state 4 (CutSliced). Both original-page states are the same
    // continuous strip behind this flag, with separate fit/zoom and overlays.
    bool webtoonViewSource = false;
    bool webtoonCutWholePage = false;
    void setWebtoonViewSourceInternal(bool source, bool store);
    // The manual cut's read-only look at the draft: the sliced page is live, the
    // overlays are hidden and the pointer does not draw. It is only meaningful
    // while the manual cut is open and the whole page is not.
    bool webtoonCutPreview = false;
    // The strips shown by the original-page views, one overlay per visible file
    // page, children of the continuous widget so they scroll with it.
    QVector<WebtoonCutOverlay *> webtoonWholeOverlays;
    // Whether the original-page strip currently owns the reader's continuous
    // mode for its temporary look, and what entering it has to put back: the
    // continuous scroll the reader had and the rotation of the strip.
    bool webtoonStripOwnsContinuous = false;
    bool webtoonStripContinuousBefore = false;
    int webtoonStripRotationBefore = 0;
    // The manual cut's own fit and zoom. 100 is the fit page of the reference
    // page; the fit defaults to fit page (2), keeping "one original page is
    // whole" for an old profile with no stored value.
    int webtoonCutWholePageFit = 2;
    int webtoonCutWholePageZoom = 100;
    // The view whose fit and width are on screen, and the window's own zoom that
    // is put back when a webtoon view with its own width goes away.
    WebtoonDisplayState webtoonDisplayState = WebtoonDisplayState::Reader;
    int readerZoom = 100;
    void updateWebtoonDisplayState();
    bool slicedWebtoonViewActive() const;
    void saveWebtoonDisplayState(WebtoonDisplayState state);
    void loadWebtoonDisplayState(WebtoonDisplayState state);
    void storeWebtoonDisplayZoom();
    void setCutSliceZoom(int percent);
    void reapplyCutSliceDisplay();
    void setWebtoonSourceZoom(int percent);
    void stepWebtoonSourceZoom(int direction);
    // The common original-page strip: both ReadWhole and CutWhole show the file
    // pages continuously. The two looks differ in their own fit/zoom and in
    // whether the overlays edit the layer.
    bool webtoonOriginalStripShown() const;
    void enterWebtoonOriginalStrip();
    void leaveWebtoonOriginalStrip();
    void applyWebtoonOriginalStripDisplay();
    void applyWebtoonReadWholeDisplay();
    void applyWebtoonStripPageSizes();
    void ensureWebtoonStripPagesInView();
    void positionWebtoonReadWholeOnCurrentBand();
    bool webtoonStripCenterPosition(int *page, int *row) const;
    void updateWebtoonOriginalStrip();
    // The file page the fit and the opening position are measured on.
    int webtoonCutWholeReferencePage = -1;
    void setWebtoonCutWholePageInternal(bool whole, bool store = true);
    void applyWebtoonCutWholePageScale();
    void applyWebtoonCutWholePagePosition();
    void scrollWebtoonWholePageToBand(const Webtoon::Slice &band);
    void updateWebtoonWholePageOverlays();
    WebtoonCutOverlay *webtoonWholeOverlayAt(int index);
    void hideWebtoonWholeOverlays();
    QVector<Webtoon::Slice> webtoonCutWholeBands() const;
    QVector<Webtoon::Slice> webtoonStripBands() const;
    // The layers of the two views edit the same layer; these are the three
    // transactions, shared by the overlay and the source view.
    void requestWebtoonCut(int page, int row);
    void removeWebtoonCut(int page, int row);
    void toggleWebtoonRegion(int page, int top, int bottom);
    // webtoon: the history of the five layers, one snapshot per gesture.
    Webtoon::UserLayerSnapshot webtoonLayerSnapshot() const;
    // The browsing history is the book's. The manual cut has its own, starting
    // at the session, so an undo inside it never reaches a browsing step or a
    // previous session; when the session is saved it becomes one browsing step.
    Webtoon::WebtoonEditHistory &activeWebtoonHistory();
    const Webtoon::WebtoonEditHistory &activeWebtoonHistory() const;
    void ensureActiveWebtoonHistory();
    void resetWebtoonHistory();
    void recordWebtoonHistory(const QString &name);
    void applyWebtoonHistoryState();
    Webtoon::WebtoonEditHistory webtoonHistory;
    bool webtoonHistoryReady = false;
    Webtoon::WebtoonEditHistory webtoonCutHistory;
    bool webtoonCutHistoryReady = false;
    // The processing mode and what it changed to get there: a continuous scroll
    // that has to come back, a slicing switch that was off and is only on for
    // this book, and the reader's "not this time" when the mode was left by hand.
    bool webtoonProcessing = false;
    bool webtoonProcessingRestoreContinuous = false;
    bool webtoonProcessingSlicingWasOff = false;
    bool webtoonProcessingAutoDeclined = false;
    bool webtoonAutoEnterQueued = false;
    void maybeEnterWebtoonProcessing();
    Webtoon::DialogueProvider *dialogueProvider = nullptr;
    int dialogueRequestToken = 0;
    // spread-join: the cross-page panel. A child of the view, not a dock, so
    // it overlaps the page and can be dragged anywhere. It carries the scan
    // progress, the sensitivity and the two manual corrections.
    SpreadScanPanel *spreadScanPanel = nullptr;
    // The cross-page tools are a block of the pane's tool window: once the scan
    // of this book has reported, the block is wanted and the window shows it. The
    // two flags are what the View menu follows, so a block that gave way to the
    // webtoon tools never leaves its entry checked.
    bool spreadToolsSeen = false;
    bool spreadToolsShown = false;
    bool webtoonToolsShown = false;
    // The page the tool window showed last: the title, gear and block follow it,
    // and a change is when the window has to grow to the new content.
    bool toolShowsSpread = false;
    // Whether the current book and settings ask for the cross-page block.
    bool wantsSpreadTools() const;
    void updateNote();
    // What the note's header says: the page or slice and how it was turned.
    QString noteTitle() const;
    // The visible tool windows and page labels, in viewport coordinates: the
    // note keeps clear of them instead of covering the pane or its own header.
    QRect noteAvoidRect() const;
    // Puts the dialogue note back in the gap above the page, or at the place
    // the reader dragged it to. Called whenever the page, the view or the zoom
    // changes, because the gap is measured, not stored.
    void placeNote();
    // webtoon: shows the floating panel when the open comic is a sliced webtoon,
    // hides it otherwise, and refreshes the numbers it carries.
    void updateWebtoonPanel();
    // The sentence for one detected reason of a wait.
    QString waitReasonText(Webtoon::WaitReason reason) const;
    // Whether the open book still has pages or seams to measure. A cut table
    // that is only being rebuilt from a complete measurement has none left, and
    // saying it is measuring is what made a measured book look stuck.
    bool webtoonMeasurementLeft() const;
    // The explanation the panel shows for the open book, from what was detected.
    QString webtoonWaitExplanation() const;
    // Refreshes only the explanation line of the panel, without relaying out
    // the rest of the status block when its text did not change.
    void updateWebtoonExplanation();
    // The loading sentence in the middle; when the panel is hidden it carries
    // the same detected reasons instead of the bare sentence.
    QString loadingMessageText() const;
    void refreshLoadingMessage();
    // webtoon: puts the panel at the place the settings keep, as a fraction of
    // this view. Re-applied when the view is resized, so the panel stays in the
    // same relative corner instead of being clamped into the first half-laid-out
    // size of the window.
    void placeWebtoonPanel();
    // Copies a position stored by an older build (absolute pixels) into the
    // fraction key, once, while the reader has a real size.
    void adoptLegacyWebtoonPanelPosition();
    // The window that holds `id`: the primary tool window or one torn off.
    YACReader::Panels::ToolPanel *toolWindowHolding(const QString &id) const;
    // webtoon: places the line editor over the page on screen and gives it the
    // regions of that page, or hides it when the page cannot be drawn on.
    void updateWebtoonCutOverlay();
    // One reader edit of the layer. It anchors on the page of the current cut,
    // not on the band the pointer landed on, and keeps the view being edited
    // still while the session is a draft (W87, W88, 0041, 0042).
    bool editWebtoonCut(const std::function<void(Webtoon::UserMarks *)> &edit, int page, int row, int anchorRow = -1,
                        int anchorPage = -1);
    // The layout an edit asks for on the surface the reader is on: the frozen
    // page, the whole page's scroll and the source view's scroll stay where they
    // are; the new cut is laid out when the view is switched or the session ends.
    void updateWebtoonCutAfterEdit();
    // Set while a draft edit runs, so a signal it emits cannot make the source
    // view follow the new band.
    bool webtoonDraftEdit = false;
    // The machine cuts that have to be turned off when a top edge moves up: the
    // one at the old edge, and the one at the top of each dropped range the move
    // takes back. Named the way the user layer names them.
    QVector<QPair<int, int>> webtoonTopBoundaryKeys(int page, int oldRow, int newRow,
                                                    const Webtoon::UserMarks &before) const;
    // The "this page cannot be cut here" line the panel is showing because of the
    // editor, so leaving the editor clears it without hiding a message the rest
    // of the panel wrote.
    QString webtoonDrawingNoticeShown;
    // The file page the page flow should be on: the page the sliced page starts
    // on, which is the earlier one when the slice joins two files.
    int flowPageNumber();
    // Tells the flow's bar which sliced page the file page belongs to.
    void updateWebtoonFlowPages();
    //! Image properties
    //!  Comic
    // Comic * comic;
    int index;
    QPixmap *currentPage;
    BookmarksDialog *bd;
    bool wheelStop;
    Render *render;
    QTimer *hideCursorTimer;
    int direction;
    bool drag;

    //! Widgets
    ComicPageLabel *content;
    QLabel *messageLabel;
    ContinuousPageWidget *continuousWidget;
    ContinuousPageProvider *continuousPageProvider;
    ContinuousViewModel *continuousViewModel;
    int lastCenterPage = -1;
    int continuousRotation = 0;
    bool syncingRenderFromContinuousScroll = false;
    bool applyingContinuousModelState = false;
    // spread-join: pairs the continuous pipeline has to draw as one picture.
    // Recomputed from Render's scan and pushed to the model and the provider.
    void updateContinuousSpreads();
    // spread-join: refreshes the floating panel: progress, sensitivity and
    // the state of the pair on screen.
    void updateSpreadPanel();

    YACReaderTranslator *translator;
    int translatorXPos;
    QPropertyAnimation *translatorAnimation;

    NotificationsLabelWidget *notificationsLabel;

    bool shouldOpenNext;
    bool shouldOpenPrevious;

private:
    //! Magnifying glass
    MagnifyingGlass *mglass;
    bool magnifyingGlassShown;
    bool restoreMagnifyingGlass;
    //! The spot the loupe is looking at, in viewport coordinates. A comparison shows the same
    //! spot on both pages.
    QPoint magnifierPoint;
    void setMagnifyingGlassShown(bool shown);
    //! When true, the loupe's sampled-region center is pushed non-linearly toward the
    //! viewport edges so edge content is reachable with less cursor travel.
    //! The push is applied per axis until the page is letterboxed by more than a fraction of
    //! its own size on that axis (a thin margin, an exact fit, or an overflowing page still
    //! ease); past that threshold the background beside the page is wide enough that easing
    //! would mostly reveal it, so the axis is left at 1:1.
    bool magnifierEdgeEase;

    //! Event handlers:
    void resizeEvent(QResizeEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void wheelEventMouse(QWheelEvent *event);
    void wheelEventTrackpad(QWheelEvent *event);
    void wheelEventZoom(QWheelEvent *event);
    void mouseMoveEvent(QMouseEvent *event) override;
    bool event(QEvent *event) override;
    bool gestureEvent(QGestureEvent *event);
    void captureZoomAnchor();
    bool applyZoomAtAnchor(int newZoom);
    void restoreZoomAnchor();
    void cancelZoomPreview();
    void renderFinalZoomImage();
    // The configured-quality pass after a resize preview (the drag stopped).
    void renderFinalResizeImage();
    void positionZoomHud();

    int pinchStartZoom;
    QPoint zoomAnchorViewport;
    double zoomAnchorNormX;
    double zoomAnchorNormY;
    QLabel *zoomHud;
    QTimer *zoomHudHideTimer;
    QTimer *zoomPreviewFinishTimer;
    bool zoomPreviewActive = false;
    bool scaledContentsBeforeZoomPreview = false;
    QSize zoomPreviewBaseSize;
    int zoomPreviewBaseZoom = 100;
    // resize preview: a resize that is still settling gets a cheap render, the last one gets
    // the configured filter
    QTimer *resizePreviewFinishTimer;
    bool resizePreviewActive = false;
    int wheelZoomAccumulator = 0;
    QElapsedTimer wheelZoomTimer;

    int verticalScrollStep() const;
    int horizontalScrollStep() const;

    //! ZigzagScroll
    enum scrollDirection { UP,
                           DOWN,
                           LEFT,
                           RIGHT };
    bool isEdge(scrollDirection d);
    void scrollZigzag(scrollDirection d1, scrollDirection d2, bool forward);
    void scrollTo(int x, int y);

    // Zero when animations are disabled
    int animationDuration() const;
    void animateScroll(QPropertyAnimation &scroller, const QScrollBar &scrollBar, int delta);
    void onContinuousScroll(int value);
    void onContinuousViewModelChanged();
    void onContinuousPageRendered(int absolutePageIndex);
    void probeContinuousBufferedPages();
    void applyContinuousStateToUi();
    void scrollToCurrentContinuousPage();
    void syncRenderToContinuousReadingProgress();
    // Brings Render's current page in line with the continuous-scroll reading
    // position. Continuous mode never calls render->goTo() while scrolling, so
    // this is used lazily (on save / leaving continuous mode) to keep Render
    // state correct. It can block briefly, so it is kept off the scroll path.
    void syncRenderToContinuousPage();
    void onNumPagesReady(unsigned int numPages);
    void onRenderPageChanged(int page);
    void setActiveWidget(QWidget *w);
    void setContinuousScrollImpl(bool enabled, bool persistSettings);
    // The same, with the choice of following it in Render. The manual cut's
    // whole page shows the strip while Render stays sliced, because the cut
    // tables only exist in the paged pipeline.
    void applyContinuousScrollMode(bool enabled, bool persistSettings, bool switchRenderMode);
    void setDoublePageImpl(bool enabled, bool persistSettings);
    // spread-join: the view only, without storing the choice. Cut mode uses it to
    // stop joining pages while it is on.
    void setSpreadJoinForView(bool enabled);
    void setMangaModeImpl(bool manga, bool persistSettings);
    // Applies the two switches that comparison mode has to force off (spread joining and
    // webtoon slicing) from the configuration, or off while the comparison is open. The
    // configuration is never written.
    void applyFeatureSettings();

    //! Mouse handler
    std::unique_ptr<YACReader::MouseHandler> mouseHandler;

protected:
    void applyTheme(const Theme &theme) override;
    bool eventFilter(QObject *obj, QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;

public:
    Viewer(QWidget *parent = nullptr);
    ~Viewer();
    QPixmap pixmap() const;
    QByteArray rawPage(int page) const;
    // compare-dupl: the widget the page is drawn on (ComicPageLabel). Its rectangle is the
    // page on screen, which is what the red boxes of the comparison are drawn over.
    QWidget *pageWidget() const;
    QList<int> currentRenderedPages() const;
    QList<int> currentVisiblePages() const;
    QImage grabMagnifiedRegion(const QPoint &viewerPos, const QSize &glassSize, float zoomLevel) const;
    // compare: the current page (the content widget) in this viewer's coordinates.
    QRect pageContentRect() const;
    // compare: the part of the page inside the viewport, in this viewer's coordinates. Empty
    // when there is no page on screen.
    QRect visiblePageRect() const;
    //! Eases a cursor position (viewport coords) toward the edges to give the loupe's
    //! *content* its sampled-region center, normalized against the viewport. The outward push
    //! is bounded by the loupe's own half-size (per-axis for a rect, radially for a circle),
    //! so the cursor's point stays inside the loupe view and the strength scales with loupe
    //! size; it is skipped on an axis only where the page is letterboxed beyond a fraction of
    //! its own size.
    QPoint easeViewerPos(const QPoint &viewerPos, const QSize &glassSize, bool circular) const;
    // Comic * getComic(){return comic;}
    BookmarksDialog *getBookmarksDialog() { return bd; }
    // returns the current index starting in 1 [1,nPages]
    unsigned int getIndex();
    void updateComic(ComicDB &comic);
    void moveView(Qt::Key directionKey);
    QString renderingSystemInfo() const;

signals:
    void backgroundChanges();
    void pageAvailable(bool);
    void pageIsBookmark(bool);
    void comicLoaded();
    // page-edit: the page count is known (or changed), so the cut rail can size
    // itself.
    void pageCountChanged(int pages);
    // page-edit: a page reached the reader, so the cut rail can decode its
    // thumbnail from the same bytes the page flow uses.
    void pageImageLoaded(int index, const QByteArray &image);
    // webtoon: the bytes of a page are here, from the sequential loader or a
    // read on demand. A surface that showed a placeholder for it can decode it
    // again now (W128).
    void webtoonPageBytesReady(int page);
    void reset();
    void openNextComic();
    void openPreviousComic();
    void zoomUpdated(int);
    void magnifyingGlassVisibilityChanged(bool visible);
    // compare: where the loupe is looking, in viewport coordinates. The other pane of a
    // comparison registers its own loupe on the same spot.
    void magnifyingGlassMoved(const QPoint &point);
    // compare: the page index the render is showing, 0 based. Emitted before the image is
    // decoded, which is what the other pane needs to follow immediately.
    void currentPageChanged(int index);
    // webtoon: the measurement of the open comic changed (decision, a page was
    // measured, or every page is done). The window stores it with the library.
    void webtoonStateChanged();
    // webtoon: the exception list of empty band colours changed and has to be
    // stored with the comic.
    void webtoonBackgroundChanged();
    // webtoon: the cut table of a complete book changed, so the data stored next
    // to the comic is out of date.
    void webtoonCutDataChanged();
    // webtoon: one more page or seam was measured. The pages and the seams are
    // final one at a time, so the window writes the snapshot while the sweep is
    // still running (0019).
    void webtoonMeasurementChanged();
    // webtoon: the reader asked for the cut data of the open book to be written
    // now, from the panel's "save" button. The window owns the storage.
    void webtoonDataSaveRequested();
    // webtoon: the floating panel appeared or went away; the menu follows it.
    void webtoonPanelVisibilityChanged(bool visible);
    // page-ops: the orientation of a file page changed and has to be stored with
    // the book. A webtoon slice keeps its mark in the webtoon state instead.
    void pageTransformsChanged();
    // A section was shown or hidden, in the window or in one torn off. The
    // View -> Panels entry stays in step with the block it names.
    void toolSectionVisibilityChanged(const QString &id, bool visible);
    // The page flow at the bottom of the reader appeared or went away. It covers
    // the bottom of the view, so the processing mode takes its source strip off
    // while the flow is open.
    void goToFlowVisibilityChanged(bool visible);
    // webtoon: the line editor was entered or left; the menu and the panel
    // follow the state of their button.
    void webtoonLineCutChanged(bool active);
    // webtoon: the reader right-clicked the frozen page of the manual cut. The
    // overlay reports the row and what is under it; the window builds the page
    // menu at the pointer, so a line can be drawn, reviewed and saved without
    // crossing to the tool window.
    void webtoonCutContextMenuRequested(const Webtoon::MenuContext &context, const QPoint &globalPos);
    // webtoon: the strip has to scroll to the slice on screen and box it again,
    // even when that slice did not move. A session that is discarded, or saved
    // and left, has to end with the strip on the page the reader is on.
    void webtoonStripFollowRequested();
    // webtoon: the processing mode was entered or left.
    void webtoonProcessingChanged(bool enabled);
    // webtoon: the middle view switched between the whole source page and the
    // sliced page.
    void webtoonViewSourceChanged(bool source);
    // webtoon: the manual cut's whole page (the continuous strip with the cut
    // layer) opened or closed. The strip beside the page and the panel follow it.
    void webtoonCutWholePageChanged(bool whole);
    // webtoon: the manual cut's preview of the current cut region opened or
    // closed. The strip beside the page follows it.
    void webtoonCutPreviewChanged(bool preview);
    // webtoon: a step was added to the history, or the reader walked it.
    void webtoonHistoryChanged();
    // webtoon: the layer has unsaved edits, or the save just cleared them.
    void webtoonUserMarksDirtyChanged(bool dirty);
    // spread-join: the cross-page panel appeared or went away; the menu follows it.
    void spreadPanelVisibilityChanged(bool visible);
    // spread-join: the automatic join setting changed, from the panel or from the
    // options; the View menu and the options dialog follow it.
    void spreadJoinSettingsChanged();
    // webtoon: the panel asked for the stored measurement to be dropped, which
    // also has to clear the library copy.
    void webtoonRescanRequested();
    void focused();
    // compare: the widget that receives the clicks changed (page, loading label, the
    // continuous strip). The comparison controller watches it so a click on the page counts
    // the same as a click on the background.
    void activeWidgetChanged();
    // ocr: mode toggled, the drag rectangle moved, or a usable rectangle was
    // released. The panel reads the crop through ocrSelectionImage().
    void ocrModeChanged(bool enabled);
    // page-edit: mark mode toggled, or a page was marked/unmarked. The window
    // updates the save action and says how many pages are waiting.
    void markModeChanged(bool enabled);
    // The paged view changed between one and two pages, for whatever reason
    // (the reader's action, cut mode taking it down and putting it back, the
    // comparison restoring it). The menu and toolbar follow the view, not the
    // stored preference.
    void doublePageChanged(bool enabled);
    void marksChanged();
    // The in/out ranges changed, or a plan was loaded for another book.
    void cutsChanged();
    // The undo history gained, dropped or walked to another step, so the
    // window's undo/redo actions and the history list follow it.
    void cutPlanHistoryChanged();
    // The rule the book is browsed/saved with changed. The segment list's rule
    // row follows it without rebuilding the list, which would lose a selection.
    void cutRuleChanged();
    // The preview filter was turned on or off.
    void previewCutChanged(bool enabled);
    // One page changed state, which is what the notification reports. Clearing a
    // whole book after a save is not a toggle and does not announce itself.
    void markToggled(int page, bool marked);
    void ocrSelectionStarted();
    void ocrSelectionChanged(const QRect &rect);
    void ocrSelectionFinished();
    // The rectangle moved because the page did (turn, zoom, resize, scroll): the
    // pixels under it changed but the selection did not, so the panel refreshes
    // its thumbnail without recognizing anything.
    void ocrSelectionRefreshed();

    // The following signals are emitted by users of this class and propagated to mglass.
    void magnifyingGlassSizeUp();
    void magnifyingGlassSizeDown();
    void magnifyingGlassZoomIn();
    void magnifyingGlassZoomOut();
    void resetMagnifyingGlass();

    friend class YACReader::MouseHandler;
    friend class ::MainWindowViewerTest;
};

#endif

#ifndef YACREADER_PAGE_EDIT_CUT_FLOW_PANEL_H
#define YACREADER_PAGE_EDIT_CUT_FLOW_PANEL_H

#include "cut_colors.h"
#include "page_edit/page_edit_plan.h"
#include "page_edit/page_edit_segments.h"
#include "themable.h"

#include <QHash>
#include <QIcon>
#include <QImage>
#include <QQueue>
#include <QSet>
#include <QThreadPool>
#include <QVector>
#include <QWidget>

class QLabel;
class QListWidget;
class QListWidgetItem;
class QSettings;
class QToolButton;

namespace YACReader {
namespace PageEdit {

// One cell of the comparison's rail. A step that has no page on this side is a
// placeholder: `extra` says the page exists only in the copy, so the rail can
// name what the other side is holding.
struct RailStep {
    int page = -1;
    bool extra = false;
};

// Cut mode's page rail: the page flow's software path, turned vertical and
// taught two extra marks. The thumbnails, the lazy decode window, the widths
// and the theme come from the bottom page flow, so the two look and behave the
// same; the rail only adds the in/out bands and the removal signs.
class CutFlowPanel : public QWidget, protected Themable, protected CutColorable
{
    Q_OBJECT
public:
    explicit CutFlowPanel(QWidget *parent = nullptr);
    ~CutFlowPanel() override;

    void setSettings(QSettings *store);
    // The same three calls the bottom page flow gets, fed from Render.
    void setNumSlides(int slides);
    void setImageReady(int index, const QByteArray &image);
    // The owner could not produce the bytes it was asked for: drop the request
    // so scrolling the cell back into view asks again.
    void clearThumbnailRequest(int index);
    void setCurrentPage(int page);
    // The page the wheel or a test is moving to: the rail scrolls there and says
    // so, without the goToPage a click emits. The window that owns two rails uses
    // this to keep both on the same pair.
    void scrollToPage(int page);
    // The plan of the book on screen. `path` is the key the segments use.
    void setPlan(const Segments &segments, const QSet<int> &removed, const QString &path, int totalPages);
    void setFollowCurrentPage(bool follow);
    bool followsCurrentPage() const { return followCurrent; }
    // The plan's undo history, for the two entries of the gear menu.
    void setHistoryState(bool canUndo, bool canRedo);
    // The comparison's rail: it shows the pages of one file and asks for the ones
    // it does not have yet, instead of having every page pushed in. The cut marks
    // and the gear menu stay out of it.
    void setBrowseMode(bool browse);
    // The comparison's rail, aligned by step: one cell per step of the walk, with
    // a placeholder on the side that has no page there. Both rails get the same
    // number of cells, so the two columns read as one walk.
    void setRailSteps(const QVector<RailStep> &steps);
    // The bytes of `page`, stored in the cell of the step that holds it.
    void setImageReadyForPage(int page, const QByteArray &image);
    void setCurrentStep(int step);
    bool isStepMode() const { return stepMode; }
    int stepCount() const { return stepMode ? steps.size() : 0; }
    RailStep railStep(int index) const;
    int currentStepNumber() const { return stepMode ? currentStep : -1; }
    // The cell the rail is on: a page in page mode, a step in step mode. The
    // delegate uses it so both kinds of rail mark the current cell the same way.
    int currentRailIndex() const { return stepMode ? currentStep : currentPage; }
    void setTitleText(const QString &title);
    // True keeps the bytes of every page (cut mode, where the reader already owns
    // them). False drops the pages far from the window and asks for them again
    // when they come back, which is what the comparison needs.
    void setRetainImages(bool retain);
    // Re-reads the page flow's thumbnail size: the rail is as wide as that
    // setting, and the setting can change while the mode is open.
    void refreshConfig();
    PageOverlayState stateForPage(int page) const;
    // The icon of the cell that holds `page`, or a null icon while its thumbnail
    // has not been decoded yet. Page mode addresses a page, step mode the step
    // that holds it.
    QIcon railIcon(int page) const;
    int currentPageNumber() const { return currentPage; }
    // The two colours the rail draws its marks with, as the settings hold them.
    const CutColors &cutColors() const { return colors; }

signals:
    void goToPage(int page);
    // The rail moved to this page because the reader scrolled it, not because a
    // page was set on it. The comparison uses it to move the other side too.
    void visiblePageChanged(int page);
    // The step-aligned rail's versions of the pair above: a click on a cell, or
    // the cell the wheel brought into view. A missing cell is a step like any
    // other, so the other side follows it.
    void stepActivated(int step);
    void visibleStepChanged(int step);
    // Ctrl+click on a thumbnail: the page is marked for removal, or taken back.
    void pageRemovalToggled(int page);
    // The rail is showing this page and has no bytes for it. Emitted for the
    // cells of the visible window, whether or not the bytes already decoded are
    // retained, so a rail scrolled past its filled window can be completed.
    void pageThumbnailNeeded(int page);
    void settingsRequested();
    void clearRequested();
    // The gear menu's colour entry: the window opens the small editor, which is
    // not modal so the page stays visible while the colours change.
    void colorsRequested();
    // The gear menu's two history entries: walk the plan back and forward.
    void undoRequested();
    void redoRequested();
    // The reader asked to leave cut mode and browse only the pages the plan
    // keeps. The window owns that transition, because it is the window that
    // knows about preview mode.
    void previewRequested();

protected:
    void applyTheme(const Theme &theme) override;
    void applyCutColors(const CutColors &colors) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void updateHeader();
    void updateMetrics();
    void updateEdgeSpacing();
    void updateThumbnailWindow();
    void enqueueThumbnail(int index);
    void pumpThumbnailQueue();
    void applyThumbnail(int index, quint64 generation, const QImage &image);
    void clearThumbnailQueue();
    void centerSlide(int page);
    void buildGearMenu();
    int itemHeight() const;

    QListWidget *flow = nullptr;
    QLabel *titleLabel = nullptr;
    QLabel *countsLabel = nullptr;
    QToolButton *previewButton = nullptr;
    QToolButton *gearButton = nullptr;
    QAction *undoAction = nullptr;
    QAction *redoAction = nullptr;
    bool historyCanUndo = false;
    bool historyCanRedo = false;
    CutColors colors;
    QSettings *store = nullptr;

    QVector<QByteArray> images;
    QHash<int, PageEdit::PageOverlayState> states;
    QVector<RailStep> steps;
    QHash<int, int> stepForPage;
    QSize imageSize;
    int currentPage = -1;
    int currentStep = -1;
    int thumbnailFirst = -1;
    int thumbnailLast = -1;
    // Decoding runs on the panel's own pool, one thumbnail at a time, so the
    // cells still fill from the page on screen outwards and the window paints
    // while they do. `generation` drops the answer of a book that was replaced
    // while a decode was in flight.
    QThreadPool thumbnailPool;
    quint64 thumbnailGeneration = 0;
    bool decodeInFlight = false;
    bool followCurrent = true;
    bool browseMode = false;
    bool stepMode = false;
    bool retainImages = true;
    QString browseTitle;
    QQueue<int> thumbnailQueue;
    QSet<int> queuedThumbnails;
    QSet<int> requestedThumbnails;
    QSet<int> decodedThumbnails;
    int wheelAccumulator = 0;
    int closedRangeCount = 0;
    int openRangeCount = 0;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_CUT_FLOW_PANEL_H

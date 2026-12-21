#ifndef YACREADER_PAGE_EDIT_CUT_SEGMENT_PANEL_H
#define YACREADER_PAGE_EDIT_CUT_SEGMENT_PANEL_H

#include "cut_colors.h"
#include "page_edit/page_edit_plan.h"
#include "page_edit/page_edit_segments.h"
#include "themable.h"

#include <QList>
#include <QStringList>
#include <QWidget>

class QLabel;
class QListWidget;
class QMenu;
class QSettings;
class QToolButton;

namespace YACReader {
namespace PageEdit {

// The cut plan as a list of segments, beside the page.
//
// A segment is one mark the reader made: an in/out range to keep, or a run of
// consecutive pages marked for removal. Both live in one list, sorted by their
// first page, because the reader reads the plan as one table. A badge numbers
// each row among its own kind and its colour names the kind: light blue for the
// ranges to keep, red for the runs to remove, as LosslessCut numbers its cuts.
//
// The list is also the map of the segment keys: PageUp / PageDown walk it and
// the row of the page on screen is the current one. A click jumps to the first
// page of a row, so the list and the page never point at two different marks.
class CutSegmentPanel : public QWidget, protected Themable, protected CutColorable
{
    Q_OBJECT
public:
    explicit CutSegmentPanel(QWidget *parent = nullptr);

    void setSettings(QSettings *store);
    // The plan of the book on screen. `removedPages` are the pages marked for
    // removal; consecutive pages become one row.
    void setPlan(const QList<Range> &ranges, const QList<int> &removedPages, int totalPages);
    void setCurrentPage(int page);
    int currentPage() const { return currentPageNumber; }

    // The width the panel prefers, and the range the splitter may drag it in.
    // Public because the window restores and stores that width.
    static constexpr int DefaultWidth = 252;
    static constexpr int MinWidth = 220;
    static constexpr int MaxWidth = 520;
    QSize sizeHint() const override;

    // The rows chosen for the remove tile and the row menu, in list order. A
    // plain click chooses one; Ctrl and Shift choose several, as in a Windows
    // list, and do not move the page.
    QList<int> selectedRows() const;
    int selectedCount() const { return selectedRows().size(); }
    void clearSelection();

    // The rule the counts below are computed with, and how many pages it keeps.
    // The line is read-only: the rule is chosen where it is used (preview, save),
    // and this row only names the answer this book last gave.
    void setRuleSummary(YACReader::PageEdit::CutRule rule, int keptPages, int totalPages, bool hasMarks);

    // The keys the buttons and the help name, so the panel never shows a key the
    // reader rebound.
    void setKeyHints(const QString &inKey, const QString &outKey, const QString &markKey,
                     const QString &previousKey, const QString &nextKey,
                     const QString &startKey, const QString &endKey,
                     const QString &splitKey);

    // The rows, for the window's segment keys and for the tests.
    int segmentCount() const { return rows.size(); }
    CutSegment segment(int row) const;
    // The row's place among the rows of its own kind: the first range to keep is
    // 1, the first run to remove is also 1, and each counts separately. 0 for a
    // row that is not there. The number belongs to the view: the plan does not
    // store it.
    int segmentNumber(int row) const;
    int currentRow() const { return currentRowIndex; }
    // The page a segment key lands on: the first page of the row after/before
    // the page, or -1 when there is none.
    int pageAfter(int page) const;
    int pageBefore(int page) const;
    int rowAtOrBefore(int page) const;
    // The row holds the page on screen, so it is the one a removal or a split
    // acts on.
    bool isRowCurrent(int row) const;
    // The Split tile's two calls, exposed so the window's key can run the same
    // operation with the same gate: a closed in/out range with the page on
    // screen after its first page.
    bool canSplitCurrentRow() const;
    void splitCurrentRow();
    // The little minus of a row, in the list's viewport coordinates. The
    // delegate paints it and the click handler hit-tests it with the same rect.
    QRect minusRect(const QRect &itemRect) const;
    // The menu of one row: jump to its first or last page, split it at the page
    // on screen, remove it. Built on demand so a test can inspect and trigger an
    // entry without a popup; the caller owns the menu.
    QMenu *createRowMenu(int row);

    // The plan's history, shown at the bottom of the panel. The labels are built
    // by the window, which translates them; the panel only shows the steps it is
    // given and says which one is current.
    void setHistory(const QStringList &labels, int current);
    // Whether the plan can be walked back or forward, for the two tiles.
    void setHistoryState(bool canUndo, bool canRedo);
    // The two colours the marks are drawn with, as the settings hold them. Read
    // by the delegate and by the tests.
    const CutColors &cutColors() const { return colors; }

signals:
    void goToPage(int page);
    void inPointRequested();
    void outPointRequested();
    void splitRequested(int first, int last, int page);
    // One or more rows to remove, as one edit of the plan: the minus, the tile
    // and the row menu all come through here, so a batch is one undo step.
    void removeRowsRequested(const QList<YACReader::PageEdit::CutSegment> &segments);
    void undoRequested();
    void redoRequested();
    void historyStepRequested(int index);

protected:
    void applyTheme(const Theme &theme) override;
    void applyCutColors(const CutColors &colors) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void rebuildList();
    void refreshCurrentRow(bool force = false);
    void updateHeader();
    void updateButtons();
    void updateHelp();
    void updateEmptyState();
    void updateHistoryHeader();
    void scrollToCurrentRow();
    void removeRow(int row);
    void updateRuleSummary();
    QString ruleName(CutRule rule) const;
    QList<CutSegment> chosenSegments() const;
    void removeChosenRows();
    // A tool of the top grid: the name on top, the key under it, the whole tile
    // one button. `keyLabel` receives the key so setKeyHints can rewrite it, and
    // `nameLabel` the name, so the Remove tile can name how many rows it will
    // remove.
    QToolButton *createToolTile(const QString &name, const QString &objectName, QLabel **keyLabel,
                                QLabel **nameLabel = nullptr);
    QString tooltipFor(const CutSegment &segment) const;
    QString pageLabel(int page) const;

    QListWidget *list = nullptr;
    QWidget *toolsPanel = nullptr;
    QLabel *countsLabel = nullptr;
    QLabel *ruleLabel = nullptr;
    QLabel *totalLabel = nullptr;
    QLabel *emptyLabel = nullptr;
    QLabel *helpLabel = nullptr;
    QToolButton *helpButton = nullptr;
    QToolButton *inButton = nullptr;
    QToolButton *outButton = nullptr;
    QToolButton *splitButton = nullptr;
    QToolButton *removeButton = nullptr;
    QToolButton *undoButton = nullptr;
    QToolButton *redoButton = nullptr;
    QToolButton *historyButton = nullptr;
    QListWidget *historyList = nullptr;
    bool historyOpen = false;
    QLabel *inKeyLabel = nullptr;
    QLabel *outKeyLabel = nullptr;
    QLabel *splitKeyLabel = nullptr;
    QLabel *removeNameLabel = nullptr;
    // The modifiers of the press that started the click, read by itemClicked:
    // Ctrl and Shift choose rows without moving the page.
    Qt::KeyboardModifiers lastClickModifiers = Qt::NoModifier;
    QSettings *store = nullptr;
    CutColors colors;

    QList<CutSegment> rows;
    int totalPages = 0;
    // What setRuleSummary last said. The panel keeps it because the window
    // computes the selection from the plan and the rule, not from the rows.
    CutRule summaryRule = CutRule::KeepRangesMinusRemoved;
    int summaryKeptPages = 0;
    int summaryTotalPages = 0;
    bool summaryHasMarks = false;
    int currentPageNumber = -1;
    int currentRowIndex = -1;
    int lastScrolledRow = -1;

    QString inKeyText;
    QString outKeyText;
    QString markKeyText;
    QString previousKeyText;
    QString nextKeyText;
    QString startKeyText;
    QString endKeyText;
    QString splitKeyText;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_CUT_SEGMENT_PANEL_H

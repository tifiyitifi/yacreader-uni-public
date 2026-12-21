#include "cut_segment_panel.h"

#include <QAbstractItemView>
#include <QAction>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace YACReader {
namespace PageEdit {
namespace {

constexpr int kRowHeight = 46;
constexpr int kMinusSize = 16;

class CutSegmentItemDelegate : public QStyledItemDelegate
{
public:
    explicit CutSegmentItemDelegate(CutSegmentPanel *panel, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), panel(panel)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        Q_UNUSED(option);
        Q_UNUSED(index);
        return QSize(0, kRowHeight);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!(index.flags() & Qt::ItemIsEnabled)) {
            return;
        }

        const int row = index.data(Qt::UserRole).toInt();
        const CutSegment segment = panel->segment(row);
        const QRect rect = option.rect.adjusted(1, 1, -1, -1);
        const bool current = panel->isRowCurrent(row);
        // A chosen row is tinted rather than filled with the theme's highlight:
        // the badge and the two text colours stay readable on every theme, and
        // the current row's outline can still be drawn over it.
        const bool selected = option.state & QStyle::State_Selected;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        painter->setPen(Qt::NoPen);
        painter->setBrush(option.palette.base().color().lighter(current ? 130 : 111));
        painter->drawRoundedRect(rect, 3, 3);
        if (selected) {
            QColor tint = option.palette.text().color();
            tint.setAlphaF(0.20);
            painter->setBrush(tint);
            painter->drawRoundedRect(rect, 3, 3);
        }
        if (current) {
            painter->setPen(QPen(option.palette.text().color(), 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(rect, 3, 3);
        }

        // The number is the first thing a row has to say, and its colour names
        // the kind: the in/out colour counts the ranges to keep, the removal
        // colour counts the runs to remove. The two sequences are independent, as
        // they are in LosslessCut, and both colours come from the settings.
        const QColor accent = segment.removal ? panel->cutColors().removal : panel->cutColors().inOut;
        const QString number = QString::number(panel->segmentNumber(row));
        QFont badgeFont = painter->font();
        badgeFont.setBold(true);
        badgeFont.setPixelSize(10);
        painter->setFont(badgeFont);
        const int badgeWidth = qMax(18, painter->fontMetrics().horizontalAdvance(number) + 8);
        const QRect badge(rect.left() + 6, rect.top() + 6, badgeWidth, 16);
        painter->setPen(Qt::NoPen);
        painter->setBrush(accent);
        painter->drawRoundedRect(badge, 3, 3);
        painter->setPen(cutContrastColor(accent));
        painter->drawText(badge, Qt::AlignCenter, number);

        QFont rangeFont = painter->font();
        rangeFont.setBold(true);
        rangeFont.setPixelSize(12);
        painter->setFont(rangeFont);
        const QString rangeLabel = segment.range.closed()
                ? QStringLiteral("%1–%2").arg(segment.range.first + 1).arg(segment.range.last + 1)
                : QStringLiteral("%1–…").arg(segment.range.first + 1);
        const QRect rangeRect(rect.left() + badgeWidth + 12, rect.top() + 4, rect.width() - badgeWidth - 44, 18);
        painter->setPen(option.palette.text().color());
        painter->drawText(rangeRect, Qt::AlignLeft | Qt::AlignVCenter, rangeLabel);

        QFont detailFont = painter->font();
        detailFont.setBold(false);
        detailFont.setPixelSize(9);
        painter->setFont(detailFont);
        QColor detailColor = option.palette.text().color();
        detailColor.setAlpha(170);
        painter->setPen(detailColor);
        const QString detail = segment.range.closed()
                ? CutSegmentPanel::tr("%1 pages").arg(segment.range.length())
                : CutSegmentPanel::tr("waiting for the out point");
        painter->drawText(QRect(rect.left() + badgeWidth + 12, rect.top() + 23, rect.width() - badgeWidth - 44, 15),
                          Qt::AlignLeft | Qt::AlignVCenter, detail);

        // The minus removes this row, whichever kind it is.
        const QRect minus = panel->minusRect(rect);
        painter->setPen(QPen(accent, 1.2));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(minus);
        painter->drawLine(minus.center() - QPoint(4, 0), minus.center() + QPoint(4, 0));

        painter->restore();
    }

private:
    CutSegmentPanel *panel;
};

} // namespace

CutSegmentPanel::CutSegmentPanel(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("cutSegmentPanel"));
    setAutoFillBackground(true);
    // A column the splitter may drag, between a width where the two counts fit
    // and one that still leaves the page the larger half.
    setMinimumWidth(MinWidth);
    setMaximumWidth(MaxWidth);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new QWidget(this);
    auto *headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(8, 6, 8, 4);
    headerLayout->setSpacing(0);
    auto *titleLabel = new QLabel(tr("Cut segments"), header);
    titleLabel->setObjectName(QStringLiteral("cutSegmentTitle"));
    QFont titleFont = titleLabel->font();
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    countsLabel = new QLabel(header);
    countsLabel->setObjectName(QStringLiteral("cutSegmentCounts"));
    QFont countsFont = countsLabel->font();
    countsFont.setPixelSize(11);
    countsLabel->setFont(countsFont);
    // The counts above say how many rows there are; this line says which rule
    // reads them, and how many pages that rule would keep, because the same plan
    // can mean three different copies.
    ruleLabel = new QLabel(header);
    ruleLabel->setObjectName(QStringLiteral("cutSegmentRule"));
    ruleLabel->setWordWrap(true);
    QFont ruleFont = ruleLabel->font();
    ruleFont.setPixelSize(10);
    ruleLabel->setFont(ruleFont);
    ruleLabel->setToolTip(tr("The rule this book was last previewed or saved with. Preview and save still ask which rule to use."));
    headerLayout->addWidget(titleLabel);
    headerLayout->addWidget(countsLabel);
    headerLayout->addWidget(ruleLabel);
    layout->addWidget(header);

    // The tools sit at the top, as the tiles of the comparison's side column
    // do: the panels of the reader share one way of reading, name on top and key
    // under it, instead of a row of text buttons at the bottom of the column.
    auto *tools = new QWidget(this);
    tools->setObjectName(QStringLiteral("cutSegmentTools"));
    toolsPanel = tools;
    // The frame is painted by the sheet the theme writes (`applyTheme`), so a theme
    // switch recolours it: a `palette(...)` role would be resolved when the sheet is
    // polished and could keep the border of the theme it was built in.
    auto *toolsLayout = new QGridLayout(tools);
    toolsLayout->setContentsMargins(6, 2, 6, 4);
    toolsLayout->setHorizontalSpacing(6);
    toolsLayout->setVerticalSpacing(6);
    toolsLayout->setColumnStretch(0, 1);
    toolsLayout->setColumnStretch(1, 1);

    inButton = createToolTile(tr("In"), QStringLiteral("cutSegmentIn"), &inKeyLabel);
    inButton->setToolTip(tr("Set the in point at the page on screen"));
    outButton = createToolTile(tr("Out"), QStringLiteral("cutSegmentOut"), &outKeyLabel);
    outButton->setToolTip(tr("Set the out point at the page on screen"));
    splitButton = createToolTile(tr("Split"), QStringLiteral("cutSegmentSplit"), &splitKeyLabel);
    splitButton->setToolTip(tr("Split the current segment in two at the page on screen"));
    removeButton = createToolTile(tr("Remove"), QStringLiteral("cutSegmentRemove"), nullptr, &removeNameLabel);
    removeButton->setToolTip(tr("Remove the current segment"));
    undoButton = createToolTile(tr("Undo"), QStringLiteral("cutSegmentUndo"), nullptr);
    undoButton->setToolTip(tr("Walk the cut plan one edit back"));
    redoButton = createToolTile(tr("Redo"), QStringLiteral("cutSegmentRedo"), nullptr);
    redoButton->setToolTip(tr("Walk the cut plan one edit forward"));
    undoButton->setEnabled(false);
    redoButton->setEnabled(false);

    toolsLayout->addWidget(inButton, 0, 0);
    toolsLayout->addWidget(outButton, 0, 1);
    toolsLayout->addWidget(splitButton, 1, 0);
    toolsLayout->addWidget(removeButton, 1, 1);
    toolsLayout->addWidget(undoButton, 2, 0);
    toolsLayout->addWidget(redoButton, 2, 1);
    layout->addWidget(tools);

    // The plan's history sits under the tiles and above the segments, collapsed
    // until the reader asks for it: it is a second way to look at the plan, not
    // a fixed part of it, and the tiles above it are what the mode is for.
    historyButton = new QToolButton(this);
    historyButton->setObjectName(QStringLiteral("cutSegmentHistory"));
    historyButton->setAutoRaise(true);
    historyButton->setCheckable(true);
    historyButton->setFocusPolicy(Qt::NoFocus);
    historyButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    historyButton->setContentsMargins(8, 2, 8, 2);
    layout->addWidget(historyButton);

    historyList = new QListWidget(this);
    historyList->setObjectName(QStringLiteral("cutSegmentHistoryList"));
    historyList->setFocusPolicy(Qt::NoFocus);
    historyList->setSelectionMode(QAbstractItemView::SingleSelection);
    historyList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    historyList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    historyList->setFrameShape(QFrame::NoFrame);
    historyList->setMaximumHeight(150);
    historyList->hide();
    layout->addWidget(historyList);

    list = new QListWidget(this);
    list->setObjectName(QStringLiteral("cutSegmentList"));
    // Windows list selection: a plain click chooses its row, Ctrl toggles rows,
    // Shift takes a run between the last click and this one. The list still has
    // no focus, because the keys belong to the page.
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setSelectionBehavior(QAbstractItemView::SelectRows);
    list->setFocusPolicy(Qt::NoFocus);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setFrameShape(QFrame::NoFrame);
    list->setSpacing(2);
    list->setWordWrap(false);
    list->setItemDelegate(new CutSegmentItemDelegate(this, list));
    list->viewport()->installEventFilter(this);
    layout->addWidget(list, 1);

    emptyLabel = new QLabel(this);
    emptyLabel->setObjectName(QStringLiteral("cutSegmentEmpty"));
    emptyLabel->setWordWrap(true);
    emptyLabel->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    emptyLabel->setContentsMargins(10, 14, 10, 10);
    QFont emptyFont = emptyLabel->font();
    emptyFont.setPixelSize(11);
    emptyLabel->setFont(emptyFont);
    layout->addWidget(emptyLabel, 1);

    helpButton = new QToolButton(this);
    helpButton->setObjectName(QStringLiteral("cutSegmentHelp"));
    helpButton->setAutoRaise(true);
    helpButton->setCheckable(true);
    helpButton->setFocusPolicy(Qt::NoFocus);
    helpButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    helpButton->setText(tr("How the cut segments work"));
    helpButton->setContentsMargins(8, 2, 8, 2);
    layout->addWidget(helpButton);

    helpLabel = new QLabel(this);
    helpLabel->setObjectName(QStringLiteral("cutSegmentHelpText"));
    helpLabel->setWordWrap(true);
    helpLabel->setContentsMargins(8, 0, 8, 6);
    helpLabel->setTextFormat(Qt::RichText);
    QFont helpFont = helpLabel->font();
    helpFont.setPixelSize(10);
    helpLabel->setFont(helpFont);
    helpLabel->hide();
    layout->addWidget(helpLabel);

    totalLabel = new QLabel(this);
    totalLabel->setObjectName(QStringLiteral("cutSegmentTotal"));
    totalLabel->setContentsMargins(8, 0, 8, 8);
    QFont totalFont = totalLabel->font();
    totalFont.setPixelSize(10);
    totalLabel->setFont(totalFont);
    layout->addWidget(totalLabel);

    connect(historyButton, &QToolButton::toggled, this, [this](bool open) {
        historyOpen = open;
        historyList->setVisible(open);
        if (store != nullptr) {
            store->setValue(QStringLiteral("cutHistoryOpen"), open);
        }
        updateHistoryHeader();
    });
    connect(historyList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (item != nullptr) {
            emit historyStepRequested(historyList->row(item));
        }
    });
    updateHistoryHeader();

    connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        const Qt::KeyboardModifiers modifiers = lastClickModifiers;
        lastClickModifiers = Qt::NoModifier;
        const int row = list->row(item);
        if (row < 0 || row >= rows.size()) {
            return;
        }
        // Ctrl and Shift are choosing rows, not reading: the page stays where it
        // is so the reader can pick several segments and check the page in
        // front before removing them.
        if (modifiers & (Qt::ControlModifier | Qt::ShiftModifier)) {
            updateButtons();
            list->viewport()->update();
            return;
        }
        currentRowIndex = row;
        lastScrolledRow = row;
        emit goToPage(rows.at(row).range.first);
        updateButtons();
        list->viewport()->update();
    });
    connect(list, &QListWidget::itemSelectionChanged, this, [this] {
        // The tile names how many rows it would remove, so it follows the
        // selection. The list is not rebuilt and the page does not move.
        updateButtons();
        list->viewport()->update();
    });
    connect(inButton, &QToolButton::clicked, this, &CutSegmentPanel::inPointRequested);
    connect(outButton, &QToolButton::clicked, this, &CutSegmentPanel::outPointRequested);
    connect(undoButton, &QToolButton::clicked, this, &CutSegmentPanel::undoRequested);
    connect(redoButton, &QToolButton::clicked, this, &CutSegmentPanel::redoRequested);
    connect(splitButton, &QToolButton::clicked, this, &CutSegmentPanel::splitCurrentRow);
    connect(removeButton, &QToolButton::clicked, this, &CutSegmentPanel::removeChosenRows);
    connect(helpButton, &QToolButton::toggled, this, [this](bool open) {
        helpLabel->setVisible(open);
        helpButton->setText((open ? QStringLiteral("\u25be ") : QStringLiteral("\u25b8 ")) + tr("How the cut segments work"));
        if (store != nullptr) {
            store->setValue(QStringLiteral("cutSegmentHelpOpen"), open);
        }
    });

    // Every row offers the same actions as a menu, so the reader does not have to
    // put the page inside a row first: the menu acts on the row it was opened on.
    // The split still cuts at the page on screen, and says so when the page is
    // not inside the row.
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        // QAbstractScrollArea reports the position in viewport coordinates.
        QListWidgetItem *item = list->itemAt(pos);
        if (item == nullptr) {
            return;
        }
        QMenu *menu = createRowMenu(list->row(item));
        if (menu == nullptr) {
            return;
        }
        menu->exec(list->viewport()->mapToGlobal(pos));
        menu->deleteLater();
    });

    updateHeader();
    updateRuleSummary();
    updateButtons();
    updateHelp();
    updateEmptyState();
    initTheme(this);
    initCutColors(this);
}

QSize CutSegmentPanel::sizeHint() const
{
    // The splitter asks for the preferred width; the labels wrap inside it
    // instead of widening the column as the text grows.
    return QSize(DefaultWidth, QWidget::sizeHint().height());
}

void CutSegmentPanel::setSettings(QSettings *settings)
{
    store = settings;
    const bool open = store != nullptr ? store->value(QStringLiteral("cutSegmentHelpOpen"), true).toBool() : true;
    helpButton->setChecked(open);
    helpLabel->setVisible(open);
    helpButton->setText((open ? QStringLiteral("\u25be ") : QStringLiteral("\u25b8 ")) + tr("How the cut segments work"));

    // The history starts folded, whatever the help section does: the plan is
    // what the mode is for, and the steps are a way back from it.
    const bool history = store != nullptr ? store->value(QStringLiteral("cutHistoryOpen"), false).toBool() : false;
    const QSignalBlocker blocker(historyButton);
    historyButton->setChecked(history);
    historyOpen = history;
    historyList->setVisible(history);
    updateHistoryHeader();
}

void CutSegmentPanel::setKeyHints(const QString &inKey, const QString &outKey, const QString &markKey,
                                  const QString &previousKey, const QString &nextKey,
                                  const QString &startKey, const QString &endKey,
                                  const QString &splitKey)
{
    inKeyText = inKey;
    outKeyText = outKey;
    markKeyText = markKey;
    previousKeyText = previousKey;
    nextKeyText = nextKey;
    startKeyText = startKey;
    endKeyText = endKey;
    splitKeyText = splitKey;
    // The tiles name the keys that run them; a tool with no key keeps its line
    // empty instead of saying "unbound", because the label is a hint, not a
    // state.
    inKeyLabel->setText(inKey);
    outKeyLabel->setText(outKey);
    splitKeyLabel->setText(splitKey);
    updateHelp();
    updateEmptyState();
}

void CutSegmentPanel::setPlan(const QList<Range> &ranges, const QList<int> &removedPages, int pages)
{
    rows = buildCutSegments(ranges, removedPages);
    totalPages = qMax(0, pages);
    lastScrolledRow = -1;
    rebuildList();
    updateHeader();
    updateEmptyState();
    refreshCurrentRow(true);
    updateHelp();
}

void CutSegmentPanel::setHistory(const QStringList &labels, int current)
{
    if (historyList == nullptr) {
        return;
    }
    // Rebuilding the list must not look like a click on a row: the blocker keeps
    // setCurrentRow from telling the window to jump where it already is.
    const QSignalBlocker blocker(historyList);
    historyList->clear();
    for (const QString &label : labels) {
        historyList->addItem(label);
    }
    if (current >= 0 && current < historyList->count()) {
        historyList->setCurrentRow(current);
        historyList->scrollToItem(historyList->item(current), QAbstractItemView::PositionAtCenter);
    } else {
        historyList->setCurrentRow(-1);
    }
    updateHistoryHeader();
}

void CutSegmentPanel::setHistoryState(bool canUndo, bool canRedo)
{
    undoButton->setEnabled(canUndo);
    redoButton->setEnabled(canRedo);
}

void CutSegmentPanel::updateHistoryHeader()
{
    if (historyButton == nullptr) {
        return;
    }
    const QString arrow = historyOpen ? QStringLiteral("\u25be ") : QStringLiteral("\u25b8 ");
    const int steps = historyList != nullptr ? historyList->count() : 0;
    historyButton->setText(steps > 0
                                   ? arrow + tr("History (%1 steps)").arg(steps)
                                   : arrow + tr("History"));
}

void CutSegmentPanel::setCurrentPage(int page)
{
    currentPageNumber = page;
    refreshCurrentRow();
}

void CutSegmentPanel::refreshCurrentRow(bool force)
{
    const int previous = currentRowIndex;
    currentRowIndex = currentPageNumber >= 0 ? rowAtOrBefore(currentPageNumber) : -1;
    // The page can move inside one row without changing the row, and the split
    // button depends on where in the row it is, so the buttons are always
    // recomputed.
    updateButtons();
    if (force || currentRowIndex != previous) {
        list->viewport()->update();
    }
    scrollToCurrentRow();
}

void CutSegmentPanel::rebuildList()
{
    list->clear();
    lastClickModifiers = Qt::NoModifier;
    for (int row = 0; row < rows.size(); ++row) {
        auto *item = new QListWidgetItem(list);
        item->setData(Qt::UserRole, row);
        item->setSizeHint(QSize(0, kRowHeight));
        item->setToolTip(tooltipFor(rows.at(row)));
    }
}

void CutSegmentPanel::updateHeader()
{
    int ranges = 0;
    int removalRuns = 0;
    int keptPages = 0;
    int removedPages = 0;
    for (const CutSegment &segment : std::as_const(rows)) {
        if (segment.removal) {
            ++removalRuns;
            removedPages += segment.range.length();
        } else {
            ++ranges;
            if (segment.range.closed()) {
                keptPages += segment.range.length();
            }
        }
    }
    countsLabel->setText(tr("%1 to keep · %2 to remove").arg(ranges).arg(removalRuns));
    totalLabel->setText(tr("Keep %1 pages · remove %2 · %3 in the book")
                                .arg(keptPages)
                                .arg(removedPages)
                                .arg(totalPages));
}

void CutSegmentPanel::setRuleSummary(CutRule rule, int keptPages, int totalPages, bool hasMarks)
{
    summaryRule = rule;
    summaryKeptPages = qMax(0, keptPages);
    summaryTotalPages = qMax(0, totalPages);
    summaryHasMarks = hasMarks;
    updateRuleSummary();
}

QString CutSegmentPanel::ruleName(CutRule rule) const
{
    switch (rule) {
    case CutRule::KeepRanges:
        return tr("Ranges only");
    case CutRule::KeepRangesMinusRemoved:
        return tr("Ranges minus removed");
    case CutRule::RemoveOnly:
        return tr("Removed pages only");
    }
    return QString();
}

void CutSegmentPanel::updateRuleSummary()
{
    if (ruleLabel == nullptr) {
        return;
    }
    if (!summaryHasMarks) {
        ruleLabel->setText(tr("No marks yet · %1 pages").arg(summaryTotalPages));
        return;
    }
    ruleLabel->setText(tr("%1 · %2 of %3 pages")
                               .arg(ruleName(summaryRule))
                               .arg(summaryKeptPages)
                               .arg(summaryTotalPages));
}

void CutSegmentPanel::updateButtons()
{
    const bool loaded = totalPages > 0;
    inButton->setEnabled(loaded);
    outButton->setEnabled(loaded);

    const bool hasCurrent = currentRowIndex >= 0 && currentRowIndex < rows.size() && isRowCurrent(currentRowIndex);
    const int selected = selectedCount();
    // The tile removes what the selection names, and the current row when
    // nothing is selected: one entry point, and its name says what it will do.
    removeButton->setEnabled(hasCurrent || selected > 0);
    if (selected > 1) {
        removeNameLabel->setText(tr("Remove %1").arg(selected));
        removeButton->setToolTip(tr("Remove the %1 selected segments").arg(selected));
    } else if (selected == 1) {
        removeNameLabel->setText(tr("Remove 1"));
        removeButton->setToolTip(tr("Remove the selected segment"));
    } else {
        removeNameLabel->setText(tr("Remove"));
        removeButton->setToolTip(tr("Remove the current segment"));
    }
    splitButton->setEnabled(canSplitCurrentRow());
}

void CutSegmentPanel::updateHelp()
{
    const auto keyOrUnbound = [this](const QString &key) { return key.isEmpty() ? tr("unbound") : key; };
    helpLabel->setText(tr("The number of a row names its kind: the ranges to keep and the runs to remove each count from 1, and the two colours are the cut mode colours of the options.<br/>"
                          "%1 / %2: previous / next segment<br/>"
                          "%3 / %4: start / end of the current segment<br/>"
                          "%5 / %6: set the in and out points<br/>"
                          "%7: mark the page for removal<br/>"
                          "%8: split the current segment at the page on screen, which then starts the second half; the first page of a segment cannot be split.<br/>"
                          "Click a segment to jump to its first page; Ctrl-click or Shift-click chooses several, and Remove removes the chosen ones. The minus removes its row; right-click a row for the rest.")
                               .arg(keyOrUnbound(previousKeyText).toHtmlEscaped(),
                                    keyOrUnbound(nextKeyText).toHtmlEscaped(),
                                    keyOrUnbound(startKeyText).toHtmlEscaped(),
                                    keyOrUnbound(endKeyText).toHtmlEscaped(),
                                    keyOrUnbound(inKeyText).toHtmlEscaped(),
                                    keyOrUnbound(outKeyText).toHtmlEscaped(),
                                    keyOrUnbound(markKeyText).toHtmlEscaped(),
                                    keyOrUnbound(splitKeyText).toHtmlEscaped()));
}

void CutSegmentPanel::updateEmptyState()
{
    const bool empty = rows.isEmpty();
    emptyLabel->setVisible(empty);
    list->setVisible(!empty);
    if (!empty) {
        return;
    }
    const auto keyOrUnbound = [this](const QString &key) { return key.isEmpty() ? tr("unbound") : key; };
    emptyLabel->setText(tr("No cut segments yet.\n%1 / %2 set the in and out points, %3 marks a page for removal.")
                                .arg(keyOrUnbound(inKeyText), keyOrUnbound(outKeyText), keyOrUnbound(markKeyText)));
}

void CutSegmentPanel::scrollToCurrentRow()
{
    if (currentRowIndex < 0 || currentRowIndex >= rows.size() || !isRowCurrent(currentRowIndex)) {
        return;
    }
    if (currentRowIndex == lastScrolledRow) {
        return;
    }
    if (QListWidgetItem *item = list->item(currentRowIndex)) {
        list->scrollToItem(item, QAbstractItemView::EnsureVisible);
        lastScrolledRow = currentRowIndex;
    }
}

CutSegment CutSegmentPanel::segment(int row) const
{
    if (row < 0 || row >= rows.size()) {
        return CutSegment { };
    }
    return rows.at(row);
}

int CutSegmentPanel::segmentNumber(int row) const
{
    if (row < 0 || row >= rows.size()) {
        return 0;
    }
    // The two kinds are numbered apart: the third row can be "the second range
    // to keep" or "the first run to remove", and the badge says which.
    const bool removal = rows.at(row).removal;
    int number = 0;
    for (int index = 0; index <= row; ++index) {
        if (rows.at(index).removal == removal) {
            ++number;
        }
    }
    return number;
}

int CutSegmentPanel::rowAtOrBefore(int page) const
{
    int found = -1;
    for (int row = 0; row < rows.size(); ++row) {
        if (rows.at(row).range.first <= page) {
            found = row;
        } else {
            break;
        }
    }
    return found;
}

int CutSegmentPanel::pageAfter(int page) const
{
    const int row = rowAtOrBefore(page) + 1;
    return row >= 0 && row < rows.size() ? rows.at(row).range.first : -1;
}

int CutSegmentPanel::pageBefore(int page) const
{
    const int row = rowAtOrBefore(page) - 1;
    return row >= 0 ? rows.at(row).range.first : -1;
}

bool CutSegmentPanel::isRowCurrent(int row) const
{
    if (row < 0 || row >= rows.size() || row != currentRowIndex) {
        return false;
    }
    const CutSegment &segment = rows.at(row);
    if (currentPageNumber < segment.range.first) {
        return false;
    }
    if (!segment.range.closed()) {
        return currentPageNumber == segment.range.first;
    }
    return currentPageNumber <= segment.range.last;
}

bool CutSegmentPanel::canSplitCurrentRow() const
{
    if (currentRowIndex < 0 || currentRowIndex >= rows.size() || !isRowCurrent(currentRowIndex)) {
        return false;
    }
    const CutSegment &segment = rows.at(currentRowIndex);
    // page-edit: the last page is a split point, so a two-page range can be cut;
    // the first page stays refused, because the head before it would be empty.
    return !segment.removal && segment.range.closed() && currentPageNumber > segment.range.first && currentPageNumber <= segment.range.last;
}

void CutSegmentPanel::splitCurrentRow()
{
    if (!canSplitCurrentRow()) {
        return;
    }
    const CutSegment &segment = rows.at(currentRowIndex);
    emit splitRequested(segment.range.first, segment.range.last, currentPageNumber);
}

QRect CutSegmentPanel::minusRect(const QRect &itemRect) const
{
    return QRect(itemRect.right() - kMinusSize - 6, itemRect.center().y() - kMinusSize / 2, kMinusSize, kMinusSize);
}

QString CutSegmentPanel::pageLabel(int page) const
{
    return tr("page %1").arg(page + 1);
}

QString CutSegmentPanel::tooltipFor(const CutSegment &segment) const
{
    if (segment.removal) {
        return tr("Marked for removal: %1").arg(segment.range.closed() ? tr("pages %1–%2").arg(segment.range.first + 1).arg(segment.range.last + 1) : pageLabel(segment.range.first));
    }
    if (!segment.range.closed()) {
        return tr("In point at %1; set the out point to close the range").arg(pageLabel(segment.range.first));
    }
    return tr("Kept range: pages %1–%2").arg(segment.range.first + 1).arg(segment.range.last + 1);
}

void CutSegmentPanel::removeRow(int row)
{
    if (row < 0 || row >= rows.size()) {
        return;
    }
    // The minus acts on its own row even when other rows are chosen: it is the
    // pointer's answer about this one row, not a batch.
    emit removeRowsRequested(QList<CutSegment> { rows.at(row) });
}

QList<int> CutSegmentPanel::selectedRows() const
{
    QList<int> selected;
    if (list == nullptr) {
        return selected;
    }
    const QList<QListWidgetItem *> items = list->selectedItems();
    selected.reserve(items.size());
    for (QListWidgetItem *item : items) {
        const int row = list->row(item);
        if (row >= 0 && row < rows.size()) {
            selected.append(row);
        }
    }
    std::sort(selected.begin(), selected.end());
    return selected;
}

void CutSegmentPanel::clearSelection()
{
    if (list != nullptr) {
        list->clearSelection();
    }
}

QList<CutSegment> CutSegmentPanel::chosenSegments() const
{
    const QList<int> selected = selectedRows();
    if (!selected.isEmpty()) {
        QList<CutSegment> chosen;
        chosen.reserve(selected.size());
        for (const int row : selected) {
            chosen.append(rows.at(row));
        }
        return chosen;
    }
    if (currentRowIndex >= 0 && currentRowIndex < rows.size() && isRowCurrent(currentRowIndex)) {
        return QList<CutSegment> { rows.at(currentRowIndex) };
    }
    return { };
}

void CutSegmentPanel::removeChosenRows()
{
    const QList<CutSegment> chosen = chosenSegments();
    if (!chosen.isEmpty()) {
        emit removeRowsRequested(chosen);
    }
}

QMenu *CutSegmentPanel::createRowMenu(int row)
{
    if (row < 0 || row >= rows.size()) {
        return nullptr;
    }
    const CutSegment segment = rows.at(row);
    const bool closed = segment.range.closed();
    // page-edit: a split needs a closed range to keep, with the page on screen
    // after its first page and no later than its last one: the page becomes the
    // first page of the second half, so a range of two pages can be split, but
    // its first page cannot (the head before it would be empty). A removal run
    // is rebuilt from the marked pages instead of being cut.
    const bool canSplit = !segment.removal && closed && isRowCurrent(row) && currentPageNumber > segment.range.first && currentPageNumber <= segment.range.last;

    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("cutSegmentRowMenu"));

    QAction *jumpStart = menu->addAction(tr("Jump to the first page"));
    jumpStart->setObjectName(QStringLiteral("cutSegmentMenuJumpStart"));
    connect(jumpStart, &QAction::triggered, this, [this, segment] {
        emit goToPage(segment.range.first);
    });

    QAction *jumpEnd = menu->addAction(tr("Jump to the last page"));
    jumpEnd->setObjectName(QStringLiteral("cutSegmentMenuJumpEnd"));
    jumpEnd->setEnabled(closed);
    connect(jumpEnd, &QAction::triggered, this, [this, segment] {
        emit goToPage(segment.range.last);
    });

    QAction *split = menu->addAction(tr("Split at the page on screen"));
    split->setObjectName(QStringLiteral("cutSegmentMenuSplit"));
    split->setEnabled(canSplit);
    connect(split, &QAction::triggered, this, [this, segment] {
        emit splitRequested(segment.range.first, segment.range.last, currentPageNumber);
    });

    menu->addSeparator();

    // When the row is part of a group, the menu offers the group, not one row of
    // it: removing half of what is highlighted would be a surprise.
    const int selected = selectedCount();
    QListWidgetItem *clicked = list->item(row);
    if (selected > 1 && clicked != nullptr && clicked->isSelected()) {
        QAction *removeSelected = menu->addAction(tr("Remove selected segments (%1)").arg(selected));
        removeSelected->setObjectName(QStringLiteral("cutSegmentMenuRemoveSelected"));
        connect(removeSelected, &QAction::triggered, this, &CutSegmentPanel::removeChosenRows);
    } else {
        QAction *remove = menu->addAction(segment.removal ? tr("Clear these removal marks") : tr("Remove this segment"));
        remove->setObjectName(QStringLiteral("cutSegmentMenuRemove"));
        connect(remove, &QAction::triggered, this, [this, row] { removeRow(row); });
    }

    // The list has no focus, so Ctrl+A cannot reach it: the whole-list
    // selection lives in this menu instead.
    QAction *selectAll = menu->addAction(tr("Select all"));
    selectAll->setObjectName(QStringLiteral("cutSegmentMenuSelectAll"));
    selectAll->setEnabled(!rows.isEmpty());
    connect(selectAll, &QAction::triggered, this, [this] {
        if (list != nullptr) {
            list->selectAll();
        }
    });

    return menu;
}

QToolButton *CutSegmentPanel::createToolTile(const QString &name, const QString &objectName, QLabel **keyLabel,
                                             QLabel **nameLabel)
{
    auto *button = new QToolButton(this);
    button->setObjectName(objectName);
    // One tile of the keypad: half the panel wide, one height for all four, so
    // the grid reads as one control.
    button->setMinimumSize(56, 46);
    button->setFixedHeight(46);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // The panel is not a keyboard place: clicking a tool leaves the keys on the page.
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::PointingHandCursor);

    auto *content = new QVBoxLayout(button);
    content->setContentsMargins(4, 4, 4, 4);
    content->setSpacing(0);
    content->addStretch(1);

    // The name first and larger: what the tool does is what the eye looks for.
    // The key that runs it sits under it in a smaller, quieter line.
    auto *titleLabel = new QLabel(name, button);
    titleLabel->setObjectName(objectName + QStringLiteral("Name"));
    titleLabel->setForegroundRole(QPalette::WindowText);
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    titleLabel->setFocusPolicy(Qt::NoFocus);
    QFont nameFont = titleLabel->font();
    nameFont.setPixelSize(12);
    titleLabel->setFont(nameFont);

    auto *hintLabel = new QLabel(button);
    hintLabel->setObjectName(objectName + QStringLiteral("Key"));
    hintLabel->setForegroundRole(QPalette::WindowText);
    hintLabel->setAlignment(Qt::AlignCenter);
    hintLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hintLabel->setFocusPolicy(Qt::NoFocus);
    QFont keyFont = hintLabel->font();
    keyFont.setPixelSize(10);
    hintLabel->setFont(keyFont);
    // A tool with no key keeps an empty line of the same height, so the tiles of
    // a row stay level.
    hintLabel->setMinimumHeight(hintLabel->fontMetrics().height());

    content->addWidget(titleLabel);
    content->addWidget(hintLabel);
    content->addStretch(1);

    if (keyLabel != nullptr) {
        *keyLabel = hintLabel;
    }
    if (nameLabel != nullptr) {
        *nameLabel = titleLabel;
    }
    return button;
}

bool CutSegmentPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == list->viewport() && event->type() == QEvent::MouseButtonPress) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            // The click's modifiers are read here, before the list handles the
            // press: itemClicked runs on release, when the keyboard state may
            // already be different (and cannot be faked by a test).
            lastClickModifiers = mouseEvent->modifiers();
            if (QListWidgetItem *item = list->itemAt(mouseEvent->position().toPoint())) {
                if (minusRect(list->visualItemRect(item)).contains(mouseEvent->position().toPoint())) {
                    lastClickModifiers = Qt::NoModifier;
                    removeRow(list->row(item));
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void CutSegmentPanel::applyCutColors(const CutColors &colors)
{
    this->colors = colors;
    // The badge's two colours are read by the delegate, and the minus of a row
    // with them, so a repaint is the whole change.
    if (list != nullptr) {
        list->viewport()->update();
    }
}

void CutSegmentPanel::applyTheme(const Theme &theme)
{
    const QColor background = theme.goToFlowWidget.flowBackgroundColor;
    const QColor text = theme.goToFlowWidget.flowTextColor;

    QPalette palette = this->palette();
    palette.setColor(QPalette::Window, background);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::Text, text);
    setPalette(palette);

    QPalette listPalette = list->palette();
    listPalette.setColor(QPalette::Base, background);
    listPalette.setColor(QPalette::Window, background);
    listPalette.setColor(QPalette::Text, text);
    list->setPalette(listPalette);
    list->viewport()->setPalette(listPalette);

    // The frame of the tool tiles is written with the colours of the theme, so it is
    // rebuilt here instead of being resolved once from a palette role.
    if (toolsPanel != nullptr) {
        QColor border = text;
        border.setAlphaF(0.35);
        QColor hover = text;
        hover.setAlphaF(0.7);
        QColor pressed = text;
        pressed.setAlphaF(0.18);
        toolsPanel->setStyleSheet(QStringLiteral(
                                          "#cutSegmentTools QToolButton {"
                                          "  border: 1px solid %1;"
                                          "  border-radius: 4px;"
                                          "  padding: 0;"
                                          "}"
                                          "#cutSegmentTools QToolButton:hover { border-color: %2; }"
                                          "#cutSegmentTools QToolButton:pressed { background: %3; }")
                                          .arg(border.name(QColor::HexArgb), hover.name(QColor::HexArgb), pressed.name(QColor::HexArgb)));
    }

    for (QLabel *label : findChildren<QLabel *>()) {
        label->setPalette(palette);
    }
    for (QToolButton *button : findChildren<QToolButton *>()) {
        button->setPalette(palette);
    }
}

} // namespace PageEdit
} // namespace YACReader

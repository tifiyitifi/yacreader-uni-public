#include "dupl_results_view.h"

#include "dupl_results_model.h"
#include "dupl_session.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QTableView>
#include <QToolButton>
#include <QVBoxLayout>

namespace YACReader {
namespace Compare {
namespace Dupl {

ResultsView::ResultsView(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("duplResultsView"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The way back from every pair the table moves the panes to: the own page is not a row any
    // more, it is this button.
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("duplResultsBar"));
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(4, 2, 4, 2);
    barLayout->setSpacing(8);

    backToOwn = new QToolButton(bar);
    backToOwn->setObjectName(QStringLiteral("duplBackToOwn"));
    backToOwn->setAutoRaise(true);
    backToOwn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    backToOwn->setFocusPolicy(Qt::NoFocus);
    backToOwn->hide();

    hint = new QLabel(tr("Click a row to show its pair"), bar);
    hint->setObjectName(QStringLiteral("duplResultsHint"));
    // The panel's own text colour: the disabled role is the faintest grey of the theme, and on
    // a light one the hint all but disappears.
    hint->setForegroundRole(QPalette::WindowText);
    // The hint is a convenience: it gives way to the panel instead of deciding how wide the
    // panel has to be.
    hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    hint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    barLayout->addWidget(backToOwn);
    barLayout->addWidget(hint, 1);

    results = new ResultsModel(this);

    table = new QTableView(this);
    table->setObjectName(QStringLiteral("duplResultsTable"));
    table->setModel(results);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setShowGrid(false);
    table->setWordWrap(false);
    // A column that is too narrow cuts its text instead of writing an ellipsis over the pages
    // of a group: what is hidden is a drag away, not a guess.
    table->setTextElideMode(Qt::ElideNone);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    // The whole panel scrolls, not the table: the rows are all on screen and the scroll bar of
    // the table would be a second, nested one inside it.
    table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    table->setAlternatingRowColors(false);
    // The reading keys belong to the pages: a click must not take them away.
    table->setFocusPolicy(Qt::NoFocus);
    table->setMinimumHeight(24);

    QHeaderView *header = table->horizontalHeader();
    header->setSectionResizeMode(ResultsModel::GroupColumn, QHeaderView::Fixed);
    header->setSectionResizeMode(ResultsModel::LeftColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(ResultsModel::RightColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(ResultsModel::DifferenceColumn, QHeaderView::Fixed);
    header->setMinimumSectionSize(32);
    header->setHighlightSections(false);
    // The titles sort the list: a click asks for an order, the arrow says which one is on. The
    // pair number is not an order to sort by, and applyHeaderSort() puts the arrow back when
    // that title is clicked.
    header->setSectionsClickable(true);
    header->setSortIndicatorShown(true);
    // The indicator is drawn beside the title and needs a line of its own above it in the
    // default style; the 19 px header of a narrow table would clip it.
    header->setMinimumHeight(26);
    table->setColumnWidth(ResultsModel::GroupColumn, 36);
    // Wide enough for the arrow of the sort indicator beside the number.
    table->setColumnWidth(ResultsModel::DifferenceColumn, 76);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(22);
    connect(header, &QHeaderView::sortIndicatorChanged, this, &ResultsView::applyHeaderSort);

    empty = new QLabel(this);
    empty->setObjectName(QStringLiteral("duplResultsEmpty"));
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    empty->setMinimumHeight(56);
    empty->hide();

    layout->addWidget(bar);
    layout->addWidget(table, 1);
    layout->addWidget(empty, 1);

    connect(table, &QTableView::clicked, this, &ResultsView::choose);
    connect(table, &QTableView::activated, this, &ResultsView::choose);
    connect(table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this](const QItemSelection &, const QItemSelection &) { emitSelection(); });
    connect(backToOwn, &QToolButton::clicked, this, &ResultsView::chooseOwnPage);
    connect(results, &QAbstractItemModel::modelReset, this, &ResultsView::updateEmptyState);

    updateOwnPage();
    updateSortIndicator();
    updateEmptyState();
}

void ResultsView::setSession(const Session &session, bool leftIsA, ViewMode viewMode)
{
    results->setSession(session, leftIsA, viewMode);
    // No row starts selected: with nothing selected, a mark acts on the own page.
    table->clearSelection();
    updateEmptyState();
}

void ResultsView::clear()
{
    results->clear();
    table->clearSelection();
    updateSortIndicator();
    updateEmptyState();
}

void ResultsView::setOwnPage(int leftPage, int rightPage, bool leftDeleted, bool rightDeleted,
                             bool leftSaved, bool rightSaved)
{
    ownLeft = leftPage;
    ownRight = rightPage;
    ownLeftDeleted = leftDeleted;
    ownRightDeleted = rightDeleted;
    ownLeftSaved = leftSaved;
    ownRightSaved = rightSaved;
    updateOwnPage();
}

void ResultsView::setEmptyText(const QString &text)
{
    empty->setText(text);
    updateEmptyState();
}

void ResultsView::selectRow(int row)
{
    if (row < 0 || row >= results->rowCount()) {
        table->clearSelection();
        return;
    }

    table->selectRow(row);
}

void ResultsView::chooseRow(int row)
{
    if (row < 0 || row >= results->rowCount())
        return;

    table->selectRow(row);
    const QPair<int, int> pair = results->pairForRow(row);
    if (pair.first >= 0 && pair.second >= 0)
        emit pairChosen(pair.first, pair.second);
}

void ResultsView::clearSelection()
{
    table->clearSelection();
}

int ResultsView::currentRow() const
{
    const QModelIndexList selected = table->selectionModel()->selectedRows();
    return selected.isEmpty() ? -1 : selected.first().row();
}

void ResultsView::moveSelection(int delta)
{
    const int count = results->rowCount();
    if (count <= 0)
        return;

    const int row = currentRow();
    int target = row < 0 ? (delta < 0 ? count - 1 : 0) : qBound(0, row + delta, count - 1);
    if (target == row) {
        // Already at the end of the list: the panes are at that pair, nothing to move.
        return;
    }

    table->selectRow(target);
    const QPair<int, int> pair = results->pairForRow(target);
    if (pair.first >= 0 && pair.second >= 0)
        emit pairChosen(pair.first, pair.second);
}

void ResultsView::emitSelection()
{
    emit selectionChanged(currentRow());
}

void ResultsView::choose(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QPair<int, int> pair = results->pairForRow(index.row());
    if (pair.first >= 0 && pair.second >= 0)
        emit pairChosen(pair.first, pair.second);
}

void ResultsView::chooseOwnPage()
{
    if (ownLeft < 0 || ownRight < 0)
        return;

    table->clearSelection();
    emit ownPageChosen(ownLeft, ownRight);
}

void ResultsView::updateOwnPage()
{
    if (backToOwn == nullptr)
        return;

    // Without two pages there is nowhere to go back to.
    if (ownLeft < 0 || ownRight < 0) {
        backToOwn->hide();
        return;
    }

    const auto page = [](int number, bool deleted, bool saved) {
        const QString text = QString::number(number + 1);
        if (deleted)
            return QStringLiteral("\u2715 ") + text;
        if (saved)
            return QStringLiteral("\u2713 ") + text;
        return text;
    };
    backToOwn->setText(tr("\u21a9 %1 \u2194 %2")
                               .arg(page(ownLeft, ownLeftDeleted, ownLeftSaved),
                                    page(ownRight, ownRightDeleted, ownRightSaved)));
    backToOwn->show();
}

void ResultsView::applyHeaderSort(int section, Qt::SortOrder order)
{
    if (sortGuard)
        return;

    if (section == ResultsModel::GroupColumn) {
        // The number of a pair is its name, not an order to put the list in: the arrow goes
        // back to the column that is in use, and the rows do not move.
        updateSortIndicator();
        return;
    }

    // A column that is not the one in use starts at its own end: the pages at the first page,
    // the difference at the pair that differs most. The header itself would start ascending.
    if (section != results->sortColumn())
        order = section == ResultsModel::DifferenceColumn ? Qt::DescendingOrder : Qt::AscendingOrder;

    results->sort(section, order);
    updateSortIndicator();
}

void ResultsView::updateSortIndicator()
{
    QHeaderView *header = table->horizontalHeader();
    // Before the user chooses an order the arrow stands on the order the list is in: the left
    // book's pages, first page first. It is the way back to that order from any other.
    const int column = results->sortColumn() >= 0 ? results->sortColumn()
                                                  : ResultsModel::LeftColumn;
    const Qt::SortOrder order = results->sortColumn() >= 0 ? results->sortOrder()
                                                           : Qt::AscendingOrder;
    sortGuard = true;
    header->setSortIndicator(column, order);
    sortGuard = false;
}

void ResultsView::updateEmptyState()
{
    if (empty == nullptr || table == nullptr)
        return;

    const bool hasRows = results->rowCount() > 0;
    table->setVisible(hasRows);
    empty->setVisible(!hasRows);

    // The table shows every row and never scrolls itself, so its height follows the model:
    // the scroll bar of the side panel is the only one. The header keeps its minimum height,
    // which is taller than its hint since the title carries the arrow of the order.
    const int header = qMax(table->horizontalHeader()->sizeHint().height(),
                            table->horizontalHeader()->minimumHeight());
    const int rowHeight = table->verticalHeader()->defaultSectionSize();
    table->setFixedHeight(qMax(24, header + results->rowCount() * rowHeight + 2 * table->frameWidth()));
    updateGeometry();
}

}
}
}

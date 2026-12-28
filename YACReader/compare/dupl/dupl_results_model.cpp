#include "dupl_results_model.h"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QHash>

#include <algorithm>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

// Pages are shown the way the reader numbers them, from 1. A page the user marked for deletion
// carries a cross in front of its number: the mark is a property of the page, so it is shown
// wherever that page appears.
QString pageText(int page, bool deleted, bool saved)
{
    const QString number = QString::number(page + 1);
    if (deleted)
        return QStringLiteral("\u2715 ") + number;
    if (saved)
        return QStringLiteral("\u2713 ") + number;
    return number;
}

}

ResultsModel::ResultsModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

void ResultsModel::setSession(const Session &session, bool leftIsA, ViewMode viewMode)
{
    beginResetModel();
    rows.clear();

    // A pair the greedy view does not keep is left out: that view shows one page once, so a
    // page that another page owns is not a row there. The numbering is the one of the rows on
    // screen, so it stays 1, 2, 3 whatever the view hides.
    const auto isVisible = [viewMode](const MatchRow &row) {
        return viewMode != ViewMode::Greedy || row.locked;
    };

    const Book leftBook = leftIsA ? Book::A : Book::B;
    const Book rightBook = leftIsA ? Book::B : Book::A;

    for (const MatchRow &row : session.rows()) {
        if (!isVisible(row))
            continue;

        const PageRef leftPage { leftBook, leftIsA ? row.pageA : row.pageB };
        const PageRef rightPage { rightBook, leftIsA ? row.pageB : row.pageA };

        Row line;
        line.leftPages = pageText(leftPage.page, session.isDeleted(leftPage), session.isSaved(leftPage));
        line.rightPages = pageText(rightPage.page, session.isDeleted(rightPage), session.isSaved(rightPage));
        line.difference = row.difference;
        line.mistake = session.isMistake(row.pageA, row.pageB);
        line.leftPage = leftPage.page;
        line.rightPage = rightPage.page;
        rows.append(line);
    }

    // A comparison is read the way the left book is read: from its first page. The list is a
    // walk through that book, not the order in which the run happened to find the pairs, so
    // the order of the run never shows unless a title is clicked. A left page with several
    // rows against the other book keeps the order of the run among them, closest first.
    std::stable_sort(rows.begin(), rows.end(), [](const Row &first, const Row &second) {
        return first.leftPage < second.leftPage;
    });

    // The number of a pair is its place in that walk: it does not move when the list is sorted
    // later, and the first row is always 1.
    for (int index = 0; index < rows.size(); ++index)
        rows[index].group = index + 1;

    // The order the user chose survives the rebuild: a mark deletes the model and fills it
    // again, and the list must not jump back to the order of the run under the cursor.
    if (sortedColumn >= 0)
        applySort();

    endResetModel();
}

void ResultsModel::sort(int column, Qt::SortOrder order)
{
    if (column < 0 || column >= ColumnCount)
        return;

    sortedColumn = column;
    sortedOrder = order;
    if (rows.size() < 2)
        return;

    // The reordering carries the selection: the chosen row is a pair, not a line number, so
    // its persistent index is moved to wherever that pair went.
    emit layoutAboutToBeChanged();
    const QModelIndexList oldIndexes = persistentIndexList();
    QVector<int> groupsByOldRow;
    groupsByOldRow.reserve(rows.size());
    for (const Row &row : rows)
        groupsByOldRow.append(row.group);

    applySort();

    QHash<int, int> rowOfGroup;
    rowOfGroup.reserve(rows.size());
    for (int row = 0; row < rows.size(); ++row)
        rowOfGroup.insert(rows.at(row).group, row);

    QModelIndexList newIndexes;
    newIndexes.reserve(oldIndexes.size());
    for (const QModelIndex &index : oldIndexes) {
        const int row = rowOfGroup.value(groupsByOldRow.at(index.row()), index.row());
        newIndexes.append(createIndex(row, index.column()));
    }
    changePersistentIndexList(oldIndexes, newIndexes);
    emit layoutChanged();
}

bool ResultsModel::rowIsBefore(const Row &first, const Row &second) const
{
    // The keys are numbers: the page a row shows carries the cross of a mark, which is not a
    // sort key, and the difference is the value and not the two decimals it is written with.
    const bool ascending = sortedOrder == Qt::AscendingOrder;
    switch (sortedColumn) {
    case GroupColumn:
        return ascending ? first.group < second.group : second.group < first.group;
    case LeftColumn:
        return ascending ? first.leftPage < second.leftPage : second.leftPage < first.leftPage;
    case RightColumn:
        return ascending ? first.rightPage < second.rightPage : second.rightPage < first.rightPage;
    case DifferenceColumn:
        return ascending ? first.difference < second.difference : second.difference < first.difference;
    default:
        return false;
    }
}

void ResultsModel::applySort()
{
    if (sortedColumn < 0 || sortedColumn >= ColumnCount)
        return;

    // Stable: two pairs with the same difference keep the order the run found them in.
    std::stable_sort(rows.begin(), rows.end(),
                     [this](const Row &first, const Row &second) { return rowIsBefore(first, second); });
}

void ResultsModel::clear()
{
    beginResetModel();
    rows.clear();
    sortedColumn = -1;
    sortedOrder = Qt::AscendingOrder;
    endResetModel();
}

int ResultsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(rows.size());
}

int ResultsModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant ResultsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows.size())
        return { };

    const Row &row = rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case GroupColumn:
            return row.group;
        case LeftColumn:
            return row.leftPages;
        case RightColumn:
            return row.rightPages;
        case DifferenceColumn:
            return QStringLiteral("\u2713 ") + QString::number(row.difference, 'f', 2);
        default:
            return { };
        }

    case Qt::TextAlignmentRole:
        // Numbers on the right, pages on the left, the group number in its own small column.
        if (index.column() == DifferenceColumn)
            return int(Qt::AlignRight | Qt::AlignVCenter);
        if (index.column() == GroupColumn)
            return int(Qt::AlignHCenter | Qt::AlignVCenter);
        return int(Qt::AlignLeft | Qt::AlignVCenter);

    case Qt::FontRole: {
        QFont font;
        // A pair the user called not a duplicate stays as the way to check it, struck out.
        font.setStrikeOut(row.mistake);
        return font;
    }

    case Qt::ForegroundRole:
        if (row.mistake)
            return QBrush(QColor(150, 150, 150));
        return { };

    case Qt::ToolTipRole: {
        QString text = tr("Pair %1: pages %2 and %3. Click to show them.")
                               .arg(row.group)
                               .arg(row.leftPage + 1)
                               .arg(row.rightPage + 1);
        if (row.mistake)
            text += QStringLiteral(" ") + tr("Not a duplicate.");
        return text;
    }

    default:
        return { };
    }
}

QVariant ResultsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
        return { };

    if (role == Qt::ToolTipRole) {
        // The pair number is not an order to sort by: it is the name of the pair.
        if (section == GroupColumn)
            return tr("The number of the pair: it stays with its pair when the list is sorted");
        return tr("Click to sort by this column; click again to reverse the order");
    }

    if (role != Qt::DisplayRole)
        return { };

    switch (section) {
    case GroupColumn:
        return tr("Group");
    case LeftColumn:
        return tr("Left page");
    case RightColumn:
        return tr("Right page");
    case DifferenceColumn:
        return tr("Difference");
    default:
        return { };
    }
}

QPair<int, int> ResultsModel::pairForRow(int row) const
{
    if (row < 0 || row >= rows.size())
        return { -1, -1 };

    return { rows.at(row).leftPage, rows.at(row).rightPage };
}

int ResultsModel::groupForRow(int row) const
{
    if (row < 0 || row >= rows.size())
        return -1;

    return rows.at(row).group;
}

}
}
}

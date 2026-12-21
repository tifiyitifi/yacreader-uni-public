#ifndef YACREADER_COMPARE_DUPL_RESULTS_MODEL_H
#define YACREADER_COMPARE_DUPL_RESULTS_MODEL_H

#include "dupl_session.h"

#include <QAbstractTableModel>
#include <QVector>

namespace YACReader {
namespace Compare {
namespace Dupl {

// The pairs of one comparison, as the table under the pages shows them.
//
// One row per pair, numbered from 1: one page of each book, never a list. A page that is close
// to several pages of the other book is a row with each of them, so two pages against three
// are six rows, each of which can be looked at and marked on its own. Groups of rows are the
// reader's own way of walking the list; the table shows what the run accepted.
//
// The pages the user is reading are not a row: they are where the panes go back to, and the
// view under the table offers that as a button. The columns follow the panes, not the books, so
// a swap turns the two page columns around without touching the session.
//
// The rows are a copy of what the session held when setSession() was called: the model never
// reads a session that may be replaced under it.
class ResultsModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        GroupColumn = 0,
        LeftColumn,
        RightColumn,
        DifferenceColumn,
        ColumnCount
    };

    explicit ResultsModel(QObject *parent = nullptr);

    void setSession(const Session &session, bool leftIsA, ViewMode viewMode);
    void clear();

    // The order of the rows, by column. The pair number, the two pages and the difference are
    // the keys; the number of a pair travels with it, so a sorted list shows 12, 3, 21 and not
    // a new 1, 2, 3. Until the user asks for an order the rows are the reading order of the
    // left book, first page first, which is what sortColumn() == -1 means.
    void sort(int column, Qt::SortOrder order) override;
    int sortColumn() const { return sortedColumn; }
    Qt::SortOrder sortOrder() const { return sortedOrder; }

    // The pair a row jumps to, in pane pages: the two pages of the row. {-1, -1} for a row
    // that is no longer there.
    QPair<int, int> pairForRow(int row) const;
    // The number a row shows, from 1. -1 for a row that is no longer there.
    int groupForRow(int row) const;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

private:
    struct Row {
        int group = 0;
        QString leftPages;
        QString rightPages;
        double difference = 0.0;
        // The pair is one the user called not a duplicate: the row stays (it is still the way
        // to check it) but is shown as struck out.
        bool mistake = false;
        int leftPage = -1;
        int rightPage = -1;
    };

    // The order of the rows as they are now, from the key in sortedColumn. Called by setSession
    // after the rows are rebuilt, so a mark does not put the list back in the order of the run.
    void applySort();
    bool rowIsBefore(const Row &first, const Row &second) const;

    QVector<Row> rows;
    int sortedColumn = -1;
    Qt::SortOrder sortedOrder = Qt::AscendingOrder;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_RESULTS_MODEL_H

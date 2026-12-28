#ifndef YACREADER_COMPARE_DUPL_RESULTS_VIEW_H
#define YACREADER_COMPARE_DUPL_RESULTS_VIEW_H

#include "dupl_settings.h"

#include <QWidget>

class QLabel;
class QTableView;
class QToolButton;

namespace YACReader {
namespace Compare {
namespace Dupl {

class ResultsModel;
class Session;

// The results of the comparison, in the table at the bottom of the panel: one row per pair of
// pages, one page of each book, and a button above the table that takes the panes back to the
// pages the user was reading.
//
// Like the panel, it is a view: the window gives it the session, the own page and an empty-state
// text, and gets back the pair a row asks for. It takes no keyboard focus, so clicking a row
// leaves the reading keys where they were. The page columns share the width of the table and
// the difference is a narrow column on the right.
class ResultsView : public QWidget
{
    Q_OBJECT
public:
    explicit ResultsView(QWidget *parent = nullptr);

    // The session is read into the model at this point: a later change of the session is
    // another call, not a pointer the table keeps.
    void setSession(const Session &session, bool leftIsA, ViewMode viewMode);
    void clear();
    // The own pages are the way back from a pair: the button above the table follows them.
    void setOwnPage(int leftPage, int rightPage, bool leftDeleted, bool rightDeleted,
                    bool leftSaved = false, bool rightSaved = false);
    void setEmptyText(const QString &text);
    void selectRow(int row);
    // The same selection, and the panes move to the pair it shows. Used by Up/Down and by the
    // window when a run started from the library lands on the first pair.
    void chooseRow(int row);
    void clearSelection();
    int currentRow() const;
    // Up/Down: the previous or the next row, which is a pair here. With no row chosen, Down
    // takes the first one and Up the last; the ends do not wrap. The pair is shown the same
    // way a click shows it.
    void moveSelection(int delta);

    ResultsModel *model() const { return results; }

signals:
    // A row was chosen: the panes have to show its pair.
    void pairChosen(int leftPage, int rightPage);
    // The button back to the reader's own pages was chosen: the panes move there,
    // but this is the way out of a pair, not another pair.
    void ownPageChosen(int leftPage, int rightPage);
    // The chosen row changed, including to -1 when the table lost its selection.
    void selectionChanged(int row);

private:
    void choose(const QModelIndex &index);
    void chooseOwnPage();
    void updateOwnPage();
    void updateEmptyState();
    void emitSelection();
    // A click on a column title: the pair number is not an order, the other three are, and the
    // difference starts at the pairs that differ most.
    void applyHeaderSort(int section, Qt::SortOrder order);
    // The arrow of the header follows the model, and the run's own order (closest pair first)
    // when the user has not chosen one.
    void updateSortIndicator();

    ResultsModel *results = nullptr;
    QTableView *table = nullptr;
    QToolButton *backToOwn = nullptr;
    QLabel *hint = nullptr;
    QLabel *empty = nullptr;

    int ownLeft = -1;
    int ownRight = -1;
    bool ownLeftDeleted = false;
    bool ownRightDeleted = false;
    bool ownLeftSaved = false;
    bool ownRightSaved = false;
    // Set while the arrow of the header is moved from here, so its own signal does not start a
    // second sort of the same click.
    bool sortGuard = false;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_RESULTS_VIEW_H

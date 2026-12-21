#ifndef SEARCH_HISTORY_POPUP_H
#define SEARCH_HISTORY_POPUP_H

#include <QFrame>
#include <QPointer>
#include <QString>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSettings;
class QStyledItemDelegate;

namespace SearchHistory {

class Store;

// The dropdown of the library search field: the history, its per-row delete and its clear
// button, then the quick filters the plain menu has always offered.
//
// It is a top-level window on purpose, but not a Qt::Popup: a popup window takes the keyboard
// away from the line edit, and the whole point here is to keep typing while the list filters
// itself. The popup never accepts focus, proxies it to the editor and only watches the keys
// that move inside the list (arrows, Enter, Escape).
class Popup : public QFrame
{
    Q_OBJECT

public:
    Popup(QLineEdit *editor, Store *store, QSettings *settings, QWidget *parent = nullptr);
    ~Popup() override;

    // Positions the popup under \a anchor, filters it with what the editor holds and shows it.
    void showUnder(QWidget *anchor);
    // Rebuilds the rows after the history or its cap changed.
    void refresh();

    // For the window test, which counts the rows that survived a filter.
    QListWidget *historyList() const;

public slots:
    void filterBy(const QString &text);

signals:
    void queryChosen(const QString &query);
    void syntaxHelpRequested();
    void saveAsSmartListRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void buildLayout();
    void rebuildActions(bool withFilters);
    void updateHeights(int maxHeight);
    void moveActive(int delta);
    void selectActiveRow();
    int historyRows() const;
    int actionRows() const;
    int totalRows() const;
    void chooseHistoryRow(int row);
    void chooseActionRow(int row);
    void hidePopup();

    QPointer<QLineEdit> editor;
    Store *store;
    QSettings *settings;

    QLabel *title = nullptr;
    QListWidget *list = nullptr;
    QPushButton *clearButton = nullptr;
    QFrame *separator = nullptr;
    QListWidget *actionsList = nullptr;
    QStyledItemDelegate *historyDelegate = nullptr;

    int activeRow = -1;
};

}

#endif

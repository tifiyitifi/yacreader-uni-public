#ifndef HISTORY_PANEL_H
#define HISTORY_PANEL_H

#include "yacreader_local_client.h"

#include <QHash>
#include <QList>
#include <QPixmap>
#include <QSharedPointer>
#include <QWidget>

class QLabel;
class QLineEdit;
class QListView;
class QListWidget;
class QListWidgetItem;
class QTabBar;
class QToolButton;

// What the delegate draws and what the panel fills in.
struct HistoryPanelData {
    QList<HistoryComic> rows;
    // the cover of a row, read from disk the first time the row is painted: a page holds a
    // thousand of them and only the visible ones are ever needed
    QHash<QString, QPixmap> covers;
    qulonglong currentLibraryId = 0;
    qint64 currentComicId = 0;
};

// The reading history as a playlist beside the page: every comic that was read, the most
// recently opened first, in the order the previous and next keys walk.
//
// The reader keeps no database, so the library answers one page at a time. The panel shows the
// history of the library the comic on screen came from and the history of every library
// together; the second is the only one when the reader was started from the unified list,
// which has no library of its own.
//
// The rows are loaded when the panel opens and when it changes page, not after every comic:
// a comic that is opened from here moves to the top of the history in the database, and the
// list on screen keeps the order it had, like a playlist.
class HistoryPanel : public QWidget
{
    Q_OBJECT
public:
    explicit HistoryPanel(QWidget *parent = nullptr);

    // The comic on screen: it decides the library of the first tab and is highlighted.
    // A `libraryId` of 0 means the comic has no library, which is the case of the unified list.
    void setCurrentComic(qulonglong libraryId, qint64 comicId);
    // Fills the panel with the page of the selected scope.
    void reload();

signals:
    // A row was activated: the reader opens that comic, with the page of the history it was
    // shown so that its previous and next keys walk that same page.
    void comicActivated(quint64 libraryId, qint64 comicId, const QString &root, int offset, bool everyLibrary);
    void closed();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void selectScope(int index);
    void showPage(int page);
    void fillList();
    void updateFooter();
    void activateItem(QListWidgetItem *item);
    void setMessage(const QString &message);

    QSharedPointer<HistoryPanelData> data;

    QTabBar *scopes = nullptr;
    QLineEdit *filter = nullptr;
    QListWidget *list = nullptr;
    QLabel *message = nullptr;
    QLabel *pageLabel = nullptr;
    QToolButton *previousButton = nullptr;
    QToolButton *nextButton = nullptr;
    QToolButton *closeButton = nullptr;

    int page = 0;
    bool hasNextPage = false;
};

#endif // HISTORY_PANEL_H

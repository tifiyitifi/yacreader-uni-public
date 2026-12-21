#ifndef YACREADER_LIBRARY_LIST_WIDGET_H
#define YACREADER_LIBRARY_LIST_WIDGET_H

#include <QWidget>

class YACReaderLibraryItemWidget;
class QAction;
class QMenu;
class QMouseEvent;

class YACReaderLibraryListWidget : public QWidget
{
    Q_OBJECT
public:
    // The pinned entries are not libraries: they have no path and cannot be renamed or
    // removed.
    enum class EntryKind {
        Library,
        AllLibraries,
        Trash
    };

    // Where a pinned entry goes. All libraries sits above the libraries and the trash below
    // them, so adding or removing a library never moves either of the two.
    enum class PinnedPosition {
        Front,
        Back
    };

    explicit YACReaderLibraryListWidget(QWidget *parent = 0);

signals:
    void currentIndexChanged(QString text);
    // Emitted before the context menu of the entry at \a index is built, so an action whose
    // visibility depends on the page (the type menu of the pinned entry) can be shaped for
    // the entry that was opened.
    void contextMenuAboutToShow(int index);

public slots:
    QString currentText();
    int findText(QString text);
    void setCurrentIndex(int index);
    void addItem(QString name, QString path);
    // an entry that is not a library: it is never sorted, renamed or removed
    void addPinnedItem(QString name, EntryKind kind, PinnedPosition position = PinnedPosition::Front);
    EntryKind entryKind(int index) const;
    bool isPinnedIndex(int index) const;
    // the first entry that is a library, the end of the pinned entries above the libraries
    int firstLibraryIndex() const;
    // the pinned trash entry, -1 when it was not added
    int trashIndex() const;
    int currentIndex();
    void removeItem(int index);
    void showContextMenu();
    // The context menu of the entry under the pointer. A pinned entry is not selected by
    // opening its menu: only its own actions are shown and the page stays where it is.
    void showContextMenuAt(const QPoint &position);
    // The actions the entry at \a index offers: a pinned entry has its own list, a library
    // row uses the commands the window added to this widget.
    QList<QAction *> contextActions(int index) const;
    // The menu those actions make. The caller shows it and deletes it.
    QMenu *createContextMenu(int index);
    // the actions the pinned entry offers: they apply to every library, not to one
    void setPinnedActions(const QList<QAction *> &entries);
    // the actions of the Trash entry: manage what waits in `trash`
    void setTrashActions(const QList<QAction *> &entries);
    void renameCurrentLibrary(QString newName);

protected:
    void mousePressEvent(QMouseEvent *event);

private:
    int currentLibraryIndex;
    QList<YACReaderLibraryItemWidget *> librariesList;
    // one kind per entry of librariesList, Library for the libraries themselves
    QList<EntryKind> entryKinds;
    QList<QAction *> pinnedActions;
    QList<QAction *> trashActions;
    // one past the last library: where the trash starts
    int libraryEndIndex() const;
    void deselectAllBut(int index);
};

#endif // YACREADER_LIBRARY_LIST_WIDGET_H

#ifndef TRASH_DIALOG_H
#define TRASH_DIALOG_H

#include <QDialog>
#include <QList>
#include <QString>

class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

// Manages the comics waiting in the `trash` folder of every library: restores them,
// moves their files to the recycle bin, or deletes them for good.
class TrashDialog : public QDialog
{
    Q_OBJECT
public:
    explicit TrashDialog(QWidget *parent = nullptr);

signals:
    // Something was restored or deleted: the Trash page and the folder panel have to reload.
    void changed();

private slots:
    void refresh();
    void restoreSelected();
    void recycleSelected();
    void deleteSelectedPermanently();
    void updateActions();

private:
    struct Entry {
        QString libraryPath;
        QString absolutePath;
        qulonglong trashId = 0;
    };

    QList<Entry> selectedEntries() const;
    void addLibrary(const QString &name, const QString &libraryPath);

    QTreeWidget *tree;
    QPushButton *restoreButton;
    QPushButton *recycleButton;
    QPushButton *deleteButton;
};

#endif // TRASH_DIALOG_H

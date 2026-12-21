#ifndef __BOOKMARKS_DIALOG_H
#define __BOOKMARKS_DIALOG_H

#include "bookmarks.h"

#include <QDialog>
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QWidget>

#include <functional>

class BookmarksDialog : public QDialog
{
    Q_OBJECT

protected:
    QList<QLabel *> pages;
    QList<QLabel *> images;
    // The file page each label stands for; the label itself may show a virtual
    // page number, which cannot be parsed back.
    QList<int> pageNumbers;
    std::function<QString(int page)> pageLabelProvider;

    int lastPage;

    QPushButton *accept;
    QPushButton *cancel;

    QSize coverSize;

    bool eventFilter(QObject *obj, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    // QPropertyAnimation * animation;

public:
    BookmarksDialog(QWidget *parent = nullptr);

    // webtoon: how a bookmark is named in the window. While the comic is sliced
    // but not measured to the end the reader counts file pages; once it is, the
    // same bookmark is named by its virtual page.
    void setPageLabelProvider(std::function<QString(int page)> provider);

public slots:
    void setBookmarks(const Bookmarks &bookmarks);
    // void show();
    // void hide();

signals:
    void goToPage(unsigned int page);
};

#endif // BOOKMARKS_DIALOG_H

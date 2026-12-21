#ifndef WEBTOON_GOTO_DIALOG_H
#define WEBTOON_GOTO_DIALOG_H

#include <QDialog>

class QLabel;
class QPushButton;
class QShowEvent;
class QSpinBox;

// webtoon: the go-to window of a sliced comic. It offers the page of the file and
// the page after slicing side by side; the second one only exists once every
// page has been measured, and is greyed out until then.
class WebtoonGoToDialog : public QDialog
{
    Q_OBJECT
public:
    explicit WebtoonGoToDialog(QWidget *parent = nullptr);

    void setPageCount(int pages);
    // 0 means the virtual page numbers are not known yet.
    void setVirtualPageCount(int pages);
    void setCurrentPage(int page);
    void setCurrentVirtualPage(int page);

signals:
    void goToPage(int page);
    void goToVirtualPage(int virtualPage);
    // A relative jump of `step` pages in the middle view's unit.
    void jumpBy(int step);
    // A relative jump of `step` pages in the unit of the field the reader used:
    // the page of the file or the sliced page, even when the middle is showing
    // the other one.
    void jumpPagesBy(int step);
    void jumpVirtualPagesBy(int step);

protected:
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // The unit the reader last navigated in, written so the next opening puts
    // the keyboard on the same field.
    void rememberUnit(int unit);

    QSpinBox *pageSpinBox;
    QSpinBox *virtualSpinBox;
    QSpinBox *jumpSpinBox;
    QLabel *pageCountLabel;
    QLabel *virtualCountLabel;
    QLabel *virtualHint;
    QPushButton *goToPageButton;
    QPushButton *goToVirtualButton;
    QPushButton *jumpSmallerButton;
    QPushButton *jumpLargerButton;
    // Whether the reader typed into the field since it opened. A field nobody
    // typed in is a keyboard for relative jumps; a typed one is the page to go
    // to. `QSpinBox::setValue` never sets these, so the page the window opened on
    // still counts as "no number".
    bool pageTyped = false;
    bool virtualTyped = false;
};

#endif // WEBTOON_GOTO_DIALOG_H

#ifndef YACREADER_SEARCH_LINE_EDIT_H
#define YACREADER_SEARCH_LINE_EDIT_H

#include "themable.h"

#include <QCompleter>
#include <QLineEdit>

class QFocusEvent;
class QMouseEvent;
class QToolButton;
class QLabel;
class QMenu;

class YACReaderSearchLineEdit : public QLineEdit, protected Themable
{
    Q_OBJECT

public:
    YACReaderSearchLineEdit(QWidget *parent = 0);
    void clearText(); // no signal emited;
    const QString text();
    // The dropdown of the chevron: a QMenu keeps its old behavior, any other widget is asked
    // for through dropdownRequested(), because only the owner can give it the right anchor.
    void setDropdown(QWidget *dropdown);
    void setSearchMenu(QMenu *menu);
    void showDropdown();

protected:
    void resizeEvent(QResizeEvent *) override;
    void applyTheme(const Theme &theme) override;
    void focusInEvent(QFocusEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

signals:
    void filterChanged(QString);
    void dropdownRequested();

private slots:
    void updateCloseButton(const QString &text);
    void processText(const QString &text);

private:
    QToolButton *clearButton;
    QToolButton *menuButton;
    QLabel *searchLabel;
    QWidget *dropdown;

    void positionButtons();

    int paddingLeft;
    int paddingRight;
    int basePaddingRight;
};

#endif // YACREADER_SEARCH_LINE_EDIT_H

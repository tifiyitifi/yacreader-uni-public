#ifndef __GOTODIALOG_H
#define __GOTODIALOG_H

#include "themable.h"

#include <QDialog>

class QCheckBox;
class QIntValidator;
class QLabel;
class QLineEdit;
class QPushButton;
class QShowEvent;
class QSpinBox;
class QToolButton;

// The reader's go-to window (`G`). It offers the page number, a relative jump
// and two remembered choices: staying open after a jump, and opening on the
// field the reader used last. Its help block folds away, and the fold is kept.
class GoToDialog : public QDialog, protected Themable
{
    Q_OBJECT
public:
    GoToDialog(QWidget *parent = nullptr);

protected:
    void applyTheme(const Theme &theme) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    // The two fields the window can open on, in the order the settings store
    // them.
    enum Field {
        PageField = 0,
        RelativeField = 1
    };

    void setupUI();
    int openingField() const;
    void saveFocus();
    // Emits the relative jump and either keeps the window ready for the next
    // one or closes it. `field` is where the jump was asked from, so a kept
    // window goes back to it even before its focus event is delivered.
    void jumpRelative(int step, Field field);

    QLabel *numPagesLabel;
    QLabel *textLabel;
    QLabel *imgLabel;
    QLineEdit *pageNumber;
    QIntValidator *v;
    QPushButton *goToButton;
    QPushButton *closeButton;
    QSpinBox *jumpSpinBox;
    QPushButton *jumpBack;
    QPushButton *jumpForward;
    QToolButton *helpToggle;
    QLabel *helpLabel;
    QCheckBox *keepOpenCheckBox;
    QCheckBox *rememberFocusCheckBox;
    // The field the keyboard was last in. A button click does not change it:
    // the jump goes back to the field it was asked from.
    int focusedField = PageField;

public slots:
    void goTo();
    void setNumPages(unsigned int numPages);
    void open() override;
signals:
    void goToPage(unsigned int page);
    // A relative jump of `step` pages, positive to higher page numbers. The
    // reader clamps it.
    void jumpBy(int step);
};

#endif

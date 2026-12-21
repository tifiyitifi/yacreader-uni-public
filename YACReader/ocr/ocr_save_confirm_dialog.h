#ifndef OCR_SAVE_CONFIRM_DIALOG_H
#define OCR_SAVE_CONFIRM_DIALOG_H

#include <QDialog>

class QLabel;
class QPushButton;

namespace Ocr {

// One question, one decision: a capture needs an answer either because the page
// had not been recognized when the save was asked for, or because the file is
// about to be overwritten.
//
// The keyboard is part of the contract, so a capture can be saved without
// leaving the page: the confirm button starts with the focus, the arrows move the
// focus between the two buttons, Enter runs the focused one, and Ctrl+S always
// confirms (pressing it twice in a row saves).
class SaveConfirmDialog : public QDialog
{
    Q_OBJECT

public:
    SaveConfirmDialog(const QString &message, const QString &confirmText,
                      QWidget *parent = nullptr);

    QPushButton *confirmButton() const { return confirm; }
    QPushButton *cancelButton() const { return cancel; }

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    QLabel *messageLabel = nullptr;
    QPushButton *confirm = nullptr;
    QPushButton *cancel = nullptr;
};

} // namespace Ocr

#endif // OCR_SAVE_CONFIRM_DIALOG_H

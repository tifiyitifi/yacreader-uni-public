#ifndef OCR_SAVE_RESULT_POPUP_H
#define OCR_SAVE_RESULT_POPUP_H

#include <QFrame>
#include <QList>

class QLabel;
class QPushButton;

namespace Ocr {

// The card shown after a capture is written, or after a save was refused. It
// names the file and its folder and offers the next step: open it, show it in
// the file manager, or leave the capture mode.
//
// It is a child of the reader window, not a dialog: the page stays visible
// behind it and no nested event loop is started. The panel owns the keyboard
// rules (the application event filter); this class only knows which button is
// focused and which one Enter should run by default.
class SaveResultPopup : public QFrame
{
    Q_OBJECT

public:
    explicit SaveResultPopup(QWidget *parent = nullptr);

    // Fills the card. `path` is empty for a failure; `message` is the reason
    // then, and the note about a renamed file otherwise.
    void showResult(const QString &message, bool success, const QString &path);

    // The button Enter runs when the focus is not on one of the visible
    // buttons: the way out after a save, Close after a failure.
    QPushButton *defaultButton() const;
    QList<QPushButton *> actionButtons() const;

    // Arrow-key focus movement, wrapping around the visible buttons.
    void focusNextButton();
    void focusPreviousButton();
    // Runs the focused button, or the default one when the focus is elsewhere.
    void activateFocusedButton();

signals:
    void openRequested(const QString &path);
    void revealRequested(const QString &path);
    void exitRequested();
    void closeRequested();

private:
    void moveFocus(int step);

    QLabel *badgeLabel = nullptr;
    QLabel *titleLabel = nullptr;
    QLabel *nameLabel = nullptr;
    QLabel *folderLabel = nullptr;
    QLabel *messageLabel = nullptr;
    QLabel *hintLabel = nullptr;
    QPushButton *openButton = nullptr;
    QPushButton *revealButton = nullptr;
    QPushButton *exitButton = nullptr;
    QPushButton *closeButton = nullptr;

    QString currentPath;
    bool success = true;
};

} // namespace Ocr

#endif // OCR_SAVE_RESULT_POPUP_H

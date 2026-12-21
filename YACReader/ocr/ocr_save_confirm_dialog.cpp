#include "ocr_save_confirm_dialog.h"

#include "shortcuts_manager.h"

#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace Ocr {

SaveConfirmDialog::SaveConfirmDialog(const QString &message, const QString &confirmText, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("ocrSaveConfirmDialog"));
    setWindowTitle(tr("Save capture"));
    // Window-modal rather than application-modal: the reader is unusable while
    // the question is open, but nothing has to spin a nested event loop.
    setWindowModality(Qt::WindowModal);
    setMinimumWidth(420);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 12);
    root->setSpacing(12);

    messageLabel = new QLabel(message, this);
    messageLabel->setObjectName(QStringLiteral("ocrSaveConfirmMessage"));
    messageLabel->setWordWrap(true);
    messageLabel->setTextFormat(Qt::PlainText);
    messageLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(messageLabel);

    auto *buttons = new QDialogButtonBox(this);
    confirm = buttons->addButton(confirmText, QDialogButtonBox::AcceptRole);
    confirm->setObjectName(QStringLiteral("ocrSaveConfirmAccept"));
    confirm->setDefault(true);
    cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setObjectName(QStringLiteral("ocrSaveConfirmCancel"));
    cancel->setText(tr("Cancel"));
    root->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    confirm->setFocus(Qt::OtherFocusReason);
}

void SaveConfirmDialog::keyPressEvent(QKeyEvent *event)
{
    // The save shortcut belongs to the reader window, which cannot own it
    // while the dialog has the keyboard. Handling the current binding here
    // keeps the gesture the same on both sides of the question.
    const QString saveText = ShortcutsManager::getShortcutsManager()
                                     .getShortcut(QStringLiteral(SAVE_ACTION_Y));
    if (!saveText.isEmpty() && QKeySequence(event->modifiers() | event->key()) == QKeySequence(saveText)) {
        accept();
        return;
    }

    switch (event->key()) {
    case Qt::Key_Left:
    case Qt::Key_Up:
        cancel->setFocus(Qt::ShortcutFocusReason);
        event->accept();
        return;
    case Qt::Key_Right:
    case Qt::Key_Down:
        confirm->setFocus(Qt::ShortcutFocusReason);
        event->accept();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter: {
        // Enter runs whatever has the focus, which is the confirm button unless
        // the arrows moved it.
        auto *focused = qobject_cast<QPushButton *>(focusWidget());
        (focused != nullptr ? focused : confirm)->click();
        event->accept();
        return;
    }
    default:
        break;
    }

    QDialog::keyPressEvent(event);
}

} // namespace Ocr

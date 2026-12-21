#include "ocr_save_result_popup.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace Ocr {

namespace {

QFont scaledFont(const QFont &base, double factor, bool bold)
{
    QFont font = base;
    font.setBold(bold);
    if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * factor);
    } else if (font.pixelSize() > 0) {
        font.setPixelSize(qMax(1, qRound(font.pixelSize() * factor)));
    }
    return font;
}

} // namespace

SaveResultPopup::SaveResultPopup(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("ocrSaveResult"));
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QStringLiteral(
            "#ocrSaveResult { background: palette(window); border: 1px solid palette(mid); border-radius: 8px; }"
            "#ocrSaveResult QLabel { background: transparent; }"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(6);

    auto *header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);

    badgeLabel = new QLabel(this);
    badgeLabel->setObjectName(QStringLiteral("ocrSaveResultBadge"));
    badgeLabel->setAlignment(Qt::AlignCenter);
    badgeLabel->setFixedSize(22, 22);
    header->addWidget(badgeLabel, 0, Qt::AlignTop);

    titleLabel = new QLabel(this);
    titleLabel->setObjectName(QStringLiteral("ocrSaveResultTitle"));
    titleLabel->setFont(scaledFont(titleLabel->font(), 1.18, true));
    titleLabel->setWordWrap(true);
    header->addWidget(titleLabel, 1);
    root->addLayout(header);

    nameLabel = new QLabel(this);
    nameLabel->setObjectName(QStringLiteral("ocrSaveResultName"));
    nameLabel->setFont(scaledFont(nameLabel->font(), 1.0, true));
    nameLabel->setWordWrap(true);
    root->addWidget(nameLabel);

    folderLabel = new QLabel(this);
    folderLabel->setObjectName(QStringLiteral("ocrSaveResultFolder"));
    folderLabel->setFont(scaledFont(folderLabel->font(), 0.9, false));
    folderLabel->setStyleSheet(QStringLiteral("color: palette(dark);"));
    folderLabel->setWordWrap(true);
    root->addWidget(folderLabel);

    messageLabel = new QLabel(this);
    messageLabel->setObjectName(QStringLiteral("ocrSaveResultNote"));
    messageLabel->setWordWrap(true);
    root->addWidget(messageLabel);

    hintLabel = new QLabel(this);
    hintLabel->setObjectName(QStringLiteral("ocrSaveResultHint"));
    hintLabel->setFont(scaledFont(hintLabel->font(), 0.88, false));
    hintLabel->setStyleSheet(QStringLiteral("color: palette(dark);"));
    hintLabel->setWordWrap(true);
    hintLabel->setText(tr("Arrows switch buttons \u00b7 Enter confirms \u00b7 Esc closes.\n"
                          "Click anywhere else or press any other key to dismiss."));
    root->addWidget(hintLabel);

    auto *buttons = new QHBoxLayout();
    buttons->setContentsMargins(0, 2, 0, 0);
    buttons->setSpacing(8);
    buttons->addStretch();

    openButton = new QPushButton(tr("Open file"), this);
    openButton->setObjectName(QStringLiteral("ocrSaveResultOpen"));
    openButton->setToolTip(tr("Open the saved image with the default application"));
    openButton->setAutoDefault(false);
    openButton->setDefault(false);
    buttons->addWidget(openButton);

    revealButton = new QPushButton(tr("Show in folder"), this);
    revealButton->setObjectName(QStringLiteral("ocrSaveResultReveal"));
    revealButton->setToolTip(tr("Select the saved image in the file manager"));
    revealButton->setAutoDefault(false);
    revealButton->setDefault(false);
    buttons->addWidget(revealButton);

    closeButton = new QPushButton(tr("Close"), this);
    closeButton->setObjectName(QStringLiteral("ocrSaveResultClose"));
    closeButton->setToolTip(tr("Close this card"));
    closeButton->setAutoDefault(false);
    closeButton->setDefault(false);
    buttons->addWidget(closeButton);

    exitButton = new QPushButton(tr("Exit OCR capture"), this);
    exitButton->setObjectName(QStringLiteral("ocrSaveResultExit"));
    exitButton->setToolTip(tr("Close the capture workspace and leave OCR mode"));
    exitButton->setAutoDefault(false);
    exitButton->setDefault(false);
    buttons->addWidget(exitButton);

    root->addLayout(buttons);

    connect(openButton, &QPushButton::clicked, this, [this] {
        emit openRequested(currentPath);
    });
    connect(revealButton, &QPushButton::clicked, this, [this] {
        emit revealRequested(currentPath);
    });
    connect(exitButton, &QPushButton::clicked, this, &SaveResultPopup::exitRequested);
    connect(closeButton, &QPushButton::clicked, this, &SaveResultPopup::closeRequested);
}

void SaveResultPopup::showResult(const QString &message, bool ok, const QString &path)
{
    success = ok;
    currentPath = path;
    const QFileInfo file(path);
    const bool hasPath = !path.isEmpty();

    const QString accent = ok ? QStringLiteral("#2ecc71") : QStringLiteral("#e74c3c");
    badgeLabel->setStyleSheet(QStringLiteral("QLabel#ocrSaveResultBadge { background: %1; color: white; "
                                             "border-radius: 11px; font-weight: bold; }")
                                      .arg(accent));
    badgeLabel->setText(ok ? QStringLiteral("\u2713") : QStringLiteral("!"));

    titleLabel->setText(ok ? tr("Capture saved") : tr("The capture was not saved"));

    nameLabel->setText(hasPath ? file.fileName() : QString());
    nameLabel->setVisible(hasPath);
    nameLabel->setToolTip(hasPath ? QDir::toNativeSeparators(file.absoluteFilePath()) : QString());

    folderLabel->setText(hasPath ? tr("Folder: %1").arg(QDir::toNativeSeparators(file.absolutePath())) : QString());
    folderLabel->setVisible(hasPath);

    messageLabel->setText(message);
    messageLabel->setVisible(!message.isEmpty());

    openButton->setVisible(ok && hasPath);
    revealButton->setVisible(ok && hasPath);
    closeButton->setVisible(!ok);
    exitButton->setVisible(true);

    // The way out is the default after a save; a failure keeps the reader in
    // the capture mode, where the reason can be fixed and the save retried.
    exitButton->setFont(scaledFont(exitButton->font(), 1.0, ok));
    closeButton->setFont(scaledFont(closeButton->font(), 1.0, !ok));
    openButton->setDefault(false);
    revealButton->setDefault(false);
    exitButton->setDefault(ok);
    closeButton->setDefault(!ok);

    adjustSize();
}

QList<QPushButton *> SaveResultPopup::actionButtons() const
{
    QList<QPushButton *> buttons;
    for (auto *button : { openButton, revealButton, closeButton, exitButton }) {
        if (button != nullptr && !button->isHidden() && button->isEnabled()) {
            buttons.append(button);
        }
    }
    return buttons;
}

QPushButton *SaveResultPopup::defaultButton() const
{
    return success ? exitButton : closeButton;
}

void SaveResultPopup::focusNextButton()
{
    moveFocus(1);
}

void SaveResultPopup::focusPreviousButton()
{
    moveFocus(-1);
}

void SaveResultPopup::moveFocus(int step)
{
    const QList<QPushButton *> buttons = actionButtons();
    if (buttons.isEmpty() || step == 0) {
        return;
    }

    int index = buttons.indexOf(qobject_cast<QPushButton *>(QApplication::focusWidget()));
    if (index < 0) {
        // The focus is somewhere else: the first step lands on the neighbour of
        // the default button instead of skipping past it.
        index = buttons.indexOf(defaultButton());
        if (index < 0) {
            index = 0;
        }
        index = (index + step + buttons.size()) % buttons.size();
    } else {
        index = (index + step + buttons.size()) % buttons.size();
    }
    buttons.at(index)->setFocus(Qt::ShortcutFocusReason);
}

void SaveResultPopup::activateFocusedButton()
{
    auto *button = qobject_cast<QPushButton *>(QApplication::focusWidget());
    if (button == nullptr || !actionButtons().contains(button)) {
        button = defaultButton();
    }
    if (button != nullptr) {
        button->click();
    }
}

} // namespace Ocr

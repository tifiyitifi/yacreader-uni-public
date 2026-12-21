#include "missing_comic_dialog.h"

#include <QCoreApplication>
#include <QDir>
#include <QMessageBox>
#include <QPushButton>
#include <QWidget>

namespace YACReader::MissingFiles {

Action ask(QWidget *parent, const QString &absolutePath, const QString &libraryRoot, PathState state)
{
    if (state == PathState::Present)
        return defaultAction();

    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QCoreApplication::translate("MissingComicDialog", "Comic file not found"));
    box.setTextFormat(Qt::PlainText);
    box.setTextInteractionFlags(Qt::TextSelectableByMouse);
    box.setText(QCoreApplication::translate("MissingComicDialog", "The comic could not be opened."));

    QString status;
    QString advice;
    switch (state) {
    case PathState::FileMissingFolderPresent:
        status = QCoreApplication::translate("MissingComicDialog", "The file is missing, but its folder still exists.");
        advice = QCoreApplication::translate("MissingComicDialog", "Updating this folder removes the missing entries and adds the files that are there now.");
        break;
    case PathState::FolderMissing:
        status = QCoreApplication::translate("MissingComicDialog", "The file and its folder are both missing.");
        advice = QCoreApplication::translate("MissingComicDialog", "If an external drive or network location is only disconnected, leave it and try again later. Updating the library removes every entry it cannot see.");
        break;
    case PathState::LibraryUnavailable:
        status = QCoreApplication::translate("MissingComicDialog", "The library folder is not available. An external drive or network location may be disconnected.");
        advice = QCoreApplication::translate("MissingComicDialog", "Reconnect the library location and click the comic again. Nothing has been changed.");
        break;
    case PathState::LibraryEmpty:
        status = QCoreApplication::translate("MissingComicDialog", "The library folder is empty: it holds no comics or folders besides its own metadata.");
        advice = QCoreApplication::translate("MissingComicDialog", "Restore the library files (an external drive or network location may be disconnected) and click the comic again. Nothing has been changed.");
        break;
    case PathState::Present:
        return defaultAction();
    }

    advice += QLatin1Char('\n') + QCoreApplication::translate("MissingComicDialog", "Leaving it keeps this entry in the library. If the file comes back, it opens normally.");

    QString locations = QCoreApplication::translate("MissingComicDialog", "File:\n%1").arg(QDir::toNativeSeparators(absolutePath));
    if (state == PathState::LibraryUnavailable || state == PathState::LibraryEmpty)
        locations += QStringLiteral("\n\n") + QCoreApplication::translate("MissingComicDialog", "Library:\n%1").arg(QDir::toNativeSeparators(libraryRoot));

    box.setInformativeText(locations + QStringLiteral("\n\n") + status + QStringLiteral("\n\n") + advice);

    const auto choices = choicesFor(state);
    QPushButton *updateFolder = nullptr;
    QPushButton *updateLibrary = nullptr;
    if (choices.updateFolder)
        updateFolder = box.addButton(QCoreApplication::translate("MissingComicDialog", "Update this folder"), QMessageBox::AcceptRole);
    if (choices.updateLibrary)
        updateLibrary = box.addButton(QCoreApplication::translate("MissingComicDialog", "Update library"), QMessageBox::ActionRole);

    auto *leave = box.addButton(QCoreApplication::translate("MissingComicDialog", "Leave it"), QMessageBox::RejectRole);
    box.setDefaultButton(leave);
    box.setEscapeButton(leave);

    box.exec();

    if (updateFolder != nullptr && box.clickedButton() == updateFolder)
        return Action::UpdateFolder;
    if (updateLibrary != nullptr && box.clickedButton() == updateLibrary)
        return Action::UpdateLibrary;

    return defaultAction();
}

} // namespace YACReader::MissingFiles

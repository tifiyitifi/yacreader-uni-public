#include "delete_warning.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QHash>
#include <QKeyEvent>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QWidget>

#include <algorithm>
#include <utility>

#ifdef Q_OS_WIN
#include <qt_windows.h>

#include <shellapi.h>
#endif

namespace YACReader {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("YACReader", text);
}

// The paths to show in a confirmation, deduplicated and collapsed to five lines
// so that a long selection does not push the dialog off the screen.
QString formatLocations(const QStringList &paths)
{
    QSet<QString> seen;
    QStringList unique;
    for (const auto &path : std::as_const(paths)) {
        if (path.isEmpty())
            continue;

        const QString cleaned = QDir::cleanPath(path);
        if (seen.contains(cleaned))
            continue;

        seen.insert(cleaned);
        unique.append(cleaned);
    }

    if (unique.isEmpty())
        return QString();

    constexpr int Shown = 5;
    QString text = tr("Location:") + QLatin1Char('\n');

    const int count = std::min<int>(unique.size(), Shown);
    QStringList lines;
    lines.reserve(count);
    for (int i = 0; i < count; ++i)
        lines.append(unique.at(i));
    text += lines.join(QLatin1Char('\n'));

    if (unique.size() > Shown)
        text += QLatin1Char('\n') + tr("... and %1 more").arg(unique.size() - Shown);

    return text;
}

// The confirmation is a speed bump, not a form: pressing Delete again answers it with Yes,
// so a reader can delete twice without reaching for the mouse. A held key does not answer,
// otherwise the auto-repeat of the press that opened the dialog would confirm it. Enter and
// the arrow keys are left to QDialog: the focused button is the default, so Enter presses it.
class ConfirmOnDelete : public QObject
{
public:
    explicit ConfirmOnDelete(QMessageBox &box)
        : QObject(&box), box(box)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        Q_UNUSED(watched);
        if (event->type() != QEvent::KeyPress)
            return false;

        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() != Qt::Key_Delete || key->isAutoRepeat())
            return false;

        if (auto *yes = box.button(QMessageBox::Yes))
            yes->click();
        return true;
    }

private:
    QMessageBox &box;
};

} // namespace

bool revealInFileManager(const QString &filePath)
{
    if (filePath.isEmpty())
        return false;

    const QFileInfo file(filePath);
    const QString absolute = file.absoluteFilePath();

#if defined Q_OS_UNIX && !defined Q_OS_MACOS
    // The Linux file manager opens a folder; the file cannot be selected.
    QDesktopServices::openUrl(QUrl::fromLocalFile(file.absolutePath()));
    return true;
#elif defined Q_OS_MACOS
    // `open -R` reveals and selects the file in Finder. A file that is gone only
    // has its folder to open.
    if (file.exists())
        QProcess::startDetached("open", { "-R", absolute });
    else
        QProcess::startDetached("open", { file.absolutePath() });
    return true;
#elif defined Q_OS_WIN
    if (file.exists()) {
        const auto cmdArgs = QString("/select,\"") + QDir::toNativeSeparators(absolute) + QStringLiteral("\"");
        ShellExecuteW(0, L"open", L"explorer.exe", reinterpret_cast<LPCWSTR>(cmdArgs.utf16()), 0, SW_NORMAL);
    } else {
        // The file is already gone: the folder is what is left to show.
        ShellExecuteW(0, L"open", L"explorer.exe", reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(file.absolutePath()).utf16()), 0, SW_NORMAL);
    }
    return true;
#else
    return false;
#endif
}

QStringList fileManagerRevealTargets(const QStringList &filePaths)
{
    QSet<QString> seen;
    QStringList folders;
    QHash<QString, QString> chosen;
    for (const auto &path : std::as_const(filePaths)) {
        if (path.isEmpty())
            continue;

        const QString cleaned = QDir::cleanPath(path);
        if (seen.contains(cleaned))
            continue;
        seen.insert(cleaned);

        const QString folder = QFileInfo(cleaned).absolutePath();
        const auto existing = chosen.constFind(folder);
        if (existing == chosen.cend()) {
            folders.append(folder);
            chosen.insert(folder, cleaned);
        } else if (!QFileInfo::exists(existing.value()) && QFileInfo::exists(cleaned)) {
            chosen.insert(folder, cleaned);
        }
    }

    QStringList targets;
    targets.reserve(folders.size());
    for (const QString &folder : std::as_const(folders))
        targets.append(chosen.value(folder));
    return targets;
}

bool revealInFileManagerList(const QStringList &filePaths)
{
    bool opened = false;
    for (const auto &path : fileManagerRevealTargets(filePaths))
        opened = revealInFileManager(path) || opened;
    return opened;
}

namespace {

bool confirmTrashPageAction(QWidget *parent, QMessageBox::Icon icon, const QString &title, const QString &text, const QStringList &comicPaths)
{
    QMessageBox box(parent);
    box.setIcon(icon);
    box.setWindowTitle(title);
    box.setText(text);
    if (const QString locations = formatLocations(comicPaths); !locations.isEmpty())
        box.setInformativeText(locations);
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    box.setDefaultButton(QMessageBox::No);

    auto *openButton = box.addButton(tr("Open containing folder"), QMessageBox::ActionRole);
    ConfirmOnDelete confirmOnDelete(box);
    box.installEventFilter(&confirmOnDelete);

    while (true) {
        const int result = box.exec();
        if (box.clickedButton() == openButton) {
            revealInFileManagerList(comicPaths);
            continue;
        }

        return result == QMessageBox::Yes;
    }
}

} // namespace

bool confirmRecycleTrashComic(QWidget *parent, const QStringList &comicPaths)
{
    return confirmTrashPageAction(parent,
                                  QMessageBox::Question,
                                  tr("Delete to the computer recycle bin"),
                                  tr("The selected comics will be moved to the computer recycle bin and removed from the Trash."),
                                  comicPaths);
}

bool confirmPermanentTrashComic(QWidget *parent, const QStringList &comicPaths)
{
    return confirmTrashPageAction(parent,
                                  QMessageBox::Warning,
                                  tr("Delete permanently (cannot be recovered)"),
                                  tr("The selected comics will be permanently deleted from your disk. This cannot be recovered."),
                                  comicPaths);
}

bool confirmComicDeletion(QWidget *parent, const DeletePreferences &preferences)
{
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Information);
    box.setWindowTitle(tr("Delete comic"));
    if (preferences.policy == DeletePolicy::Trash) {
        box.setText(tr("The comic will be moved to the trash of its library."));
        box.setInformativeText(tr("It can still be read, restored, or deleted permanently from the Trash. The file stays in the library folder until you delete it for good."));
    } else {
        box.setText(tr("The comic will be moved to the recycle bin."));
        box.setInformativeText(tr("The library will forget it, so it will not appear in the Trash. Restoring it is up to the recycle bin of your system."));
    }
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    box.setDefaultButton(QMessageBox::Yes);

    ConfirmOnDelete confirmOnDelete(box);
    box.installEventFilter(&confirmOnDelete);

    return box.exec() == QMessageBox::Yes;
}

bool confirmPermanentComicDeletion(QWidget *parent, const QStringList &comicPaths)
{
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Delete comic permanently"));
    box.setText(tr("The comic will be permanently deleted from your disk."));
    QString informative = tr("This cannot be undone.");
    if (const QString locations = formatLocations(comicPaths); !locations.isEmpty())
        informative += QLatin1String("\n\n") + locations;
    box.setInformativeText(informative);
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    box.setDefaultButton(QMessageBox::No);

    auto *openButton = box.addButton(tr("Open containing folder"), QMessageBox::ActionRole);

    // One answer for every pass: opening the folder reopens the same box.
    ConfirmOnDelete confirmOnDelete(box);
    box.installEventFilter(&confirmOnDelete);

    while (true) {
        const int result = box.exec();
        if (box.clickedButton() == openButton) {
            revealInFileManagerList(comicPaths);
            continue;
        }

        return result == QMessageBox::Yes;
    }
}

void showTrashComicWarning(QWidget *parent, const QStringList &comicPaths)
{
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Information);
    box.setWindowTitle(tr("Comic already in the Trash"));
    box.setText(tr("This comic is already in the Trash and only waits for a permanent deletion. Use Shift+Delete to delete it for good."));
    box.setInformativeText(formatLocations(comicPaths));
    box.setStandardButtons(QMessageBox::Close);

    auto *openButton = box.addButton(tr("Open containing folder"), QMessageBox::ActionRole);

    while (true) {
        box.exec();
        if (box.clickedButton() != openButton)
            break;

        revealInFileManagerList(comicPaths);
    }
}

} // namespace YACReader

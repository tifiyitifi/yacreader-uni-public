#include "trash_dialog.h"

#include "comic_deletion.h"
#include "db_helper.h"
#include "delete_warning.h"
#include "yacreader_global.h"
#include "yacreader_libraries.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <utility>

namespace {

constexpr int NameColumn = 0;
constexpr int FolderColumn = 1;
constexpr int DateColumn = 2;
constexpr int SizeColumn = 3;
constexpr int ActionColumn = 4;

constexpr int TrashIdRole = Qt::UserRole + 1;
constexpr int LibraryPathRole = Qt::UserRole + 2;
constexpr int AbsolutePathRole = Qt::UserRole + 3;

// The paths to show in a confirmation, deduplicated and collapsed to five
// lines so that a long selection does not push the dialog off the screen.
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
    QString text = QCoreApplication::translate("TrashDialog", "Location:") + QLatin1Char('\n');

    const int count = std::min<int>(unique.size(), Shown);
    QStringList lines;
    lines.reserve(count);
    for (int i = 0; i < count; ++i)
        lines.append(unique.at(i));
    text += lines.join(QLatin1Char('\n'));

    if (unique.size() > Shown)
        text += QLatin1Char('\n') + QCoreApplication::translate("TrashDialog", "... and %1 more").arg(unique.size() - Shown);

    return text;
}

bool confirmWithLocations(QWidget *parent, QMessageBox::Icon icon, const QString &title, const QString &text, const QStringList &paths)
{
    QMessageBox box(parent);
    box.setIcon(icon);
    box.setWindowTitle(title);
    box.setText(text);
    box.setInformativeText(formatLocations(paths));
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    box.setDefaultButton(QMessageBox::No);

    auto *openButton = box.addButton(QCoreApplication::translate("TrashDialog", "Open containing folder"), QMessageBox::ActionRole);

    while (true) {
        const int result = box.exec();
        if (box.clickedButton() == openButton) {
            YACReader::revealInFileManagerList(paths);
            continue;
        }

        return result == QMessageBox::Yes;
    }
}

QString formatSize(qint64 bytes)
{
    const QLocale locale;
    const double kilobytes = static_cast<double>(bytes) / 1024.0;
    if (kilobytes >= 1024.0 * 1024.0)
        return QStringLiteral("%1 GB").arg(locale.toString(kilobytes / (1024.0 * 1024.0), 'f', 1));
    if (kilobytes >= 1024.0)
        return QStringLiteral("%1 MB").arg(locale.toString(kilobytes / 1024.0, 'f', 1));
    return QStringLiteral("%1 KB").arg(locale.toString(kilobytes, 'f', 0));
}

bool isTrashComicItem(const QTreeWidgetItem *item)
{
    return item != nullptr && item->data(NameColumn, TrashIdRole).isValid();
}

}

TrashDialog::TrashDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Trash"));
    resize(860, 520);

    tree = new QTreeWidget(this);
    tree->setColumnCount(5);
    tree->setHeaderLabels({ tr("Comic"), tr("Original folder"), tr("Trashed"), tr("Size"), QString() });
    tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree->setRootIsDecorated(true);
    tree->setUniformRowHeights(true);
    tree->header()->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(FolderColumn, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(DateColumn, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(SizeColumn, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(ActionColumn, QHeaderView::ResizeToContents);
    connect(tree, &QTreeWidget::itemSelectionChanged, this, &TrashDialog::updateActions);

    restoreButton = new QPushButton(tr("Restore"), this);
    recycleButton = new QPushButton(tr("Move to the recycle bin"), this);
    deleteButton = new QPushButton(tr("Delete permanently"), this);
    auto refreshButton = new QPushButton(tr("Refresh"), this);
    auto closeButton = new QPushButton(tr("Close"), this);

    connect(restoreButton, &QPushButton::clicked, this, &TrashDialog::restoreSelected);
    connect(recycleButton, &QPushButton::clicked, this, &TrashDialog::recycleSelected);
    connect(deleteButton, &QPushButton::clicked, this, &TrashDialog::deleteSelectedPermanently);
    connect(refreshButton, &QPushButton::clicked, this, &TrashDialog::refresh);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);

    auto buttons = new QHBoxLayout;
    buttons->addWidget(restoreButton);
    buttons->addWidget(recycleButton);
    buttons->addWidget(deleteButton);
    buttons->addStretch();
    buttons->addWidget(refreshButton);
    buttons->addWidget(closeButton);

    auto layout = new QVBoxLayout(this);
    layout->addWidget(tree);
    layout->addLayout(buttons);
    setLayout(layout);

    refresh();
}

void TrashDialog::refresh()
{
    tree->clear();

    const auto libraries = DBHelper::getLibraries().sortedLibraries();
    for (const auto &library : libraries)
        addLibrary(library.getName(), library.getPath());

    updateActions();
}

void TrashDialog::addLibrary(const QString &name, const QString &libraryPath)
{
    const auto removed = YACReader::trashedComics(libraryPath);
    if (removed.isEmpty())
        return;

    qint64 totalSize = 0;
    for (const auto &comic : removed)
        totalSize += comic.size;

    auto *libraryItem = new QTreeWidgetItem(tree);
    libraryItem->setText(NameColumn, name);
    libraryItem->setText(SizeColumn, tr("%1 item(s)").arg(removed.size()) + QStringLiteral(" — ") + formatSize(totalSize));
    libraryItem->setFlags(libraryItem->flags() & ~Qt::ItemIsSelectable);

    auto *openButton = new QPushButton(tr("Open trash folder"), tree);
    openButton->setAutoDefault(false);
    connect(openButton, &QPushButton::clicked, this, [libraryPath] {
        const auto folder = YACReader::LibraryPaths::libraryTrashFolderPath(libraryPath);
        QDir().mkpath(folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    });
    tree->setItemWidget(libraryItem, ActionColumn, openButton);

    for (const auto &comic : removed) {
        auto *item = new QTreeWidgetItem(libraryItem);
        item->setText(NameColumn, comic.originalName);
        item->setText(FolderColumn, QFileInfo(comic.originalPath).path());
        item->setText(DateColumn, QLocale().toString(QDateTime::fromSecsSinceEpoch(comic.trashedAt), QLocale::ShortFormat));
        item->setText(SizeColumn, formatSize(comic.size));
        item->setData(NameColumn, TrashIdRole, comic.id);
        item->setData(NameColumn, LibraryPathRole, libraryPath);
        item->setData(NameColumn, AbsolutePathRole, QDir::cleanPath(libraryPath + comic.storedPath));

        if (!QFile::exists(QDir::cleanPath(libraryPath + comic.storedPath)))
            item->setText(FolderColumn, tr("Missing file"));
    }

    libraryItem->setExpanded(true);
}

QList<TrashDialog::Entry> TrashDialog::selectedEntries() const
{
    QList<Entry> entries;
    for (const auto *item : tree->selectedItems()) {
        if (!isTrashComicItem(item))
            continue;

        Entry entry;
        entry.libraryPath = item->data(NameColumn, LibraryPathRole).toString();
        entry.absolutePath = item->data(NameColumn, AbsolutePathRole).toString();
        entry.trashId = item->data(NameColumn, TrashIdRole).toULongLong();
        entries.append(entry);
    }
    return entries;
}

void TrashDialog::updateActions()
{
    const bool hasSelection = !selectedEntries().isEmpty();
    restoreButton->setEnabled(hasSelection);
    recycleButton->setEnabled(hasSelection);
    deleteButton->setEnabled(hasSelection);
}

void TrashDialog::restoreSelected()
{
    const auto entries = selectedEntries();
    if (entries.isEmpty())
        return;

    QStringList errors;
    bool changedSomething = false;
    for (const auto &entry : entries) {
        QString error;
        if (YACReader::restoreTrashComic(entry.libraryPath, entry.trashId, &error))
            changedSomething = true;
        else
            errors.append(error);
    }

    refresh();
    if (changedSomething)
        emit changed();

    if (!errors.isEmpty())
        QMessageBox::warning(this, tr("Unable to restore"), errors.join('\n'));
}

void TrashDialog::recycleSelected()
{
    const auto entries = selectedEntries();
    if (entries.isEmpty())
        return;

    QStringList paths;
    paths.reserve(entries.size());
    for (const auto &entry : std::as_const(entries))
        paths.append(entry.absolutePath);

    if (!confirmWithLocations(this,
                              QMessageBox::Question,
                              tr("Move to the recycle bin"),
                              tr("The selected comics will be moved to the recycle bin and removed from the trash. Are you sure?"),
                              paths))
        return;

    QStringList errors;
    bool changedSomething = false;
    for (const auto &entry : entries) {
        QString error;
        if (YACReader::recycleTrashComicFromLibrary(entry.libraryPath, entry.trashId, &error))
            changedSomething = true;
        else
            errors.append(error);
    }

    refresh();
    if (changedSomething)
        emit changed();

    if (!errors.isEmpty())
        QMessageBox::warning(this, tr("Unable to move to the recycle bin"), errors.join('\n'));
}

void TrashDialog::deleteSelectedPermanently()
{
    const auto entries = selectedEntries();
    if (entries.isEmpty())
        return;

    QString text = tr("The selected comics will be permanently deleted from your disk. This cannot be undone.");

    QStringList paths;
    paths.reserve(entries.size());
    for (const auto &entry : std::as_const(entries))
        paths.append(entry.absolutePath);

    if (!confirmWithLocations(this, QMessageBox::Warning, tr("Delete comics permanently"), text, paths))
        return;

    QStringList errors;
    bool changedSomething = false;
    for (const auto &entry : entries) {
        QString error;
        if (YACReader::deleteTrashComicFromLibrary(entry.libraryPath, entry.trashId, YACReader::DeleteMode::Permanent, &error))
            changedSomething = true;
        else
            errors.append(error);
    }

    refresh();
    if (changedSomething)
        emit changed();

    if (!errors.isEmpty())
        QMessageBox::warning(this, tr("Unable to delete"), errors.join('\n'));
}

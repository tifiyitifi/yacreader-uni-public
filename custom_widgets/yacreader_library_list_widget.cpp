#include "yacreader_library_list_widget.h"

#include "qnaturalsorting.h"
#include "yacreader_library_item_widget.h"

#include <QMenu>
#include <QMouseEvent>
#include <QVBoxLayout>

YACReaderLibraryListWidget::YACReaderLibraryListWidget(QWidget *parent)
    : QWidget(parent), currentLibraryIndex(-1)
{
    QVBoxLayout *mainLayout = new QVBoxLayout;
    mainLayout->setSpacing(0);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    this->setLayout(mainLayout);

    // The menu belongs to the entry under the pointer, not to the widget: a pinned entry
    // shows its own actions and a library row shows the library commands.
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, &YACReaderLibraryListWidget::showContextMenuAt);
}

void YACReaderLibraryListWidget::addItem(QString name, QString path)
{
    QVBoxLayout *mainLayout = dynamic_cast<QVBoxLayout *>(layout());

    YACReaderLibraryItemWidget *library = new YACReaderLibraryItemWidget(name, path, this);
    connect(library, &YACReaderLibraryItemWidget::showOptions, this, &YACReaderLibraryListWidget::showContextMenu);

    // A library is inserted among the libraries: never above All libraries, never below the
    // trash, whatever order the pinned entries were added in.
    int i = firstLibraryIndex();
    const int end = libraryEndIndex();
    for (; i < end && !naturalSortLessThanCI(name, librariesList.at(i)->name); i++)
        ;

    librariesList.insert(i, library);
    entryKinds.insert(i, EntryKind::Library);

    // connect(library,SIGNAL(selected(QString,QString)),this,SIGNAL(librarySelected(QString,QString)));
    // connect(library,SIGNAL(selected(QString,QString)),this,SLOT(updateLibraries(QString,QString)));

    mainLayout->insertWidget(i, library);
}

QString YACReaderLibraryListWidget::currentText()
{
    return librariesList.at(currentLibraryIndex)->name;
}

void YACReaderLibraryListWidget::addPinnedItem(QString name, EntryKind kind, PinnedPosition position)
{
    auto *item = new YACReaderLibraryItemWidget(name, QString(), this);
    item->setPinned(true);
    // The trash is not a library: the entry names `trash`, so it keeps the recycle bin
    // instead of the library icon.
    item->setTrashIcon(kind == EntryKind::Trash);
    connect(item, &YACReaderLibraryItemWidget::showOptions, this, &YACReaderLibraryListWidget::showContextMenu);

    const int index = position == PinnedPosition::Front ? 0 : librariesList.size();
    librariesList.insert(index, item);
    entryKinds.insert(index, kind);

    QVBoxLayout *mainLayout = dynamic_cast<QVBoxLayout *>(layout());
    mainLayout->insertWidget(index, item);
}

YACReaderLibraryListWidget::EntryKind YACReaderLibraryListWidget::entryKind(int index) const
{
    if (index < 0 || index >= entryKinds.count())
        return EntryKind::Library;

    return entryKinds.at(index);
}

bool YACReaderLibraryListWidget::isPinnedIndex(int index) const
{
    return entryKind(index) != EntryKind::Library;
}

int YACReaderLibraryListWidget::firstLibraryIndex() const
{
    // All libraries is the only entry above the libraries, and it is added first.
    int first = 0;
    while (first < entryKinds.count() && entryKinds.at(first) == EntryKind::AllLibraries)
        ++first;
    return first;
}

int YACReaderLibraryListWidget::libraryEndIndex() const
{
    // The trash is the only entry below the libraries: the libraries end where it starts.
    int end = entryKinds.count();
    while (end > 0 && entryKinds.at(end - 1) == EntryKind::Trash)
        --end;
    return end;
}

int YACReaderLibraryListWidget::trashIndex() const
{
    return entryKinds.indexOf(EntryKind::Trash);
}

int YACReaderLibraryListWidget::findText(QString text)
{
    for (int i = 0; i < librariesList.count(); i++) {
        if (librariesList.at(i)->name == text)
            return i;
    }
    return -1;
}

void YACReaderLibraryListWidget::setCurrentIndex(int index)
{
    if (index >= 0 && index < librariesList.count()) {
        librariesList.at(index)->select();
        currentLibraryIndex = index;
        deselectAllBut(index);
        emit currentIndexChanged(librariesList.at(currentLibraryIndex)->name);
    }
}

int YACReaderLibraryListWidget::currentIndex()
{
    return currentLibraryIndex;
}

void YACReaderLibraryListWidget::removeItem(int index)
{
    if (index < 0 || index >= librariesList.count() || isPinnedIndex(index))
        return;

    YACReaderLibraryItemWidget *itemWidget = librariesList.at(index);
    this->layout()->removeWidget(itemWidget);
    librariesList.removeAt(index);
    entryKinds.removeAt(index);
    if (librariesList.count() > 0) {
        currentLibraryIndex = -1;
        setCurrentIndex(0);
    }
    delete itemWidget;
}

void YACReaderLibraryListWidget::mousePressEvent(QMouseEvent *event)
{
    // Only a left click opens an entry: a right click asks for its menu, and a pinned entry
    // has a menu without changing the page.
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    if (librariesList.count() > 0) {
        QWidget *child = childAt(event->pos());
        while (child && child->parentWidget() != this) {
            child = child->parentWidget();
        }
        int item = librariesList.indexOf(qobject_cast<YACReaderLibraryItemWidget *>(child));
        if (item != -1) {
            // Clicking the entry that is already selected still counts: it is the way back to
            // "every library" after the folder panel narrowed the scope to one library.
            setCurrentIndex(item);
        }
    }
}

void YACReaderLibraryListWidget::deselectAllBut(int index)
{
    for (int i = 0; i < librariesList.count(); i++) {
        if (i != index)
            librariesList.at(i)->deselect();
    }
}

void YACReaderLibraryListWidget::setPinnedActions(const QList<QAction *> &entries)
{
    pinnedActions = entries;
}

void YACReaderLibraryListWidget::setTrashActions(const QList<QAction *> &entries)
{
    trashActions = entries;
}

void YACReaderLibraryListWidget::showContextMenu()
{
    if (currentLibraryIndex < 0 || currentLibraryIndex >= librariesList.size())
        return;

    QMenu *menu = createContextMenu(currentLibraryIndex);
    if (menu == nullptr)
        return;

    auto *itemWidget = librariesList.at(currentLibraryIndex);
    menu->exec(itemWidget->mapToGlobal(QPoint(itemWidget->width() - 8, itemWidget->height() / 2)));
    delete menu;
}

QList<QAction *> YACReaderLibraryListWidget::contextActions(int index) const
{
    if (index < 0 || index >= entryKinds.size())
        return { };

    if (!isPinnedIndex(index))
        return actions();

    return entryKind(index) == EntryKind::Trash ? trashActions : pinnedActions;
}

QMenu *YACReaderLibraryListWidget::createContextMenu(int index)
{
    if (index < 0 || index >= librariesList.size())
        return nullptr;

    emit contextMenuAboutToShow(index);

    const auto entries = contextActions(index);
    if (entries.isEmpty())
        return nullptr;

    auto *menu = new QMenu(this);
    menu->addActions(entries);
    return menu;
}

void YACReaderLibraryListWidget::showContextMenuAt(const QPoint &position)
{
    QWidget *child = childAt(position);
    while (child && child->parentWidget() != this)
        child = child->parentWidget();

    auto *itemWidget = qobject_cast<YACReaderLibraryItemWidget *>(child);
    const int index = librariesList.indexOf(itemWidget);
    if (index < 0)
        return;

    // A library row's commands read the window's current library, so the row becomes the one
    // the window shows, the same way a left click does. A pinned entry has actions of its own
    // and must not change what is on screen.
    if (!isPinnedIndex(index))
        setCurrentIndex(index);

    QMenu *menu = createContextMenu(index);
    if (menu == nullptr)
        return;

    menu->exec(mapToGlobal(position));
    delete menu;
}

void YACReaderLibraryListWidget::renameCurrentLibrary(QString newName)
{
    if (isPinnedIndex(currentLibraryIndex))
        return;

    YACReaderLibraryItemWidget *itemWidget = librariesList.at(currentLibraryIndex);

    this->layout()->removeWidget(itemWidget);
    librariesList.removeAt(currentLibraryIndex);
    entryKinds.removeAt(currentLibraryIndex);

    itemWidget->setName(newName);

    // The renamed library keeps its place among the libraries, which the trash closes.
    int i = firstLibraryIndex();
    const int end = libraryEndIndex();
    for (; i < end && !naturalSortLessThanCI(newName, librariesList.at(i)->name); i++)
        ;

    librariesList.insert(i, itemWidget);
    entryKinds.insert(i, EntryKind::Library);

    QVBoxLayout *mainLayout = dynamic_cast<QVBoxLayout *>(layout());
    mainLayout->insertWidget(i, itemWidget);

    currentLibraryIndex = i;
}

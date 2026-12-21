#include "unified_directory_model.h"

#include "QsLog.h"
#include "comic_deletion.h"
#include "data_base_management.h"
#include "qnaturalsorting.h"
#include "unified_library_sources.h"

#include <QHash>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>
#include <functional>
#include <utility>

namespace UnifiedLibrary {

DirectoryModel::DirectoryModel(QObject *parent)
    : QAbstractItemModel(parent)
{
    // The window hands over the theme icons before the list is shown; until then a row has
    // no icon, which is better than one that argues with the theme.
}

void DirectoryModel::setRows(const QList<DirectoryRow> &rows)
{
    beginResetModel();
    nodes.clear();
    roots.clear();

    for (const auto &row : rows)
        appendNode(row, -1);

    ++rowRevision;
    endResetModel();
}

int DirectoryModel::appendNode(const DirectoryRow &row, int parent)
{
    const int node = static_cast<int>(nodes.size());

    Node entry;
    // The subtree is stored in the indexes of the children, not in the row. Copying it into
    // the node would hold every subtree again at every level, and copying a row out of the
    // model (rowAt) would copy it whole. A new field of DirectoryRow has to be copied here.
    entry.row.libraryIndex = row.libraryIndex;
    entry.row.folderId = row.folderId;
    entry.row.libraryPath = row.libraryPath;
    entry.row.libraryName = row.libraryName;
    entry.row.name = row.name;
    entry.row.relativePath = row.relativePath;
    entry.row.comicCount = row.comicCount;
    entry.row.coverHash = row.coverHash;
    entry.row.isLibraryRoot = row.isLibraryRoot;
    entry.row.isAllItems = row.isAllItems;
    entry.row.isTrash = row.isTrash;
    entry.row.isTrashDirectory = row.isTrashDirectory;
    entry.row.trashDirectory = row.trashDirectory;
    entry.row.isAllLibrariesTrash = row.isAllLibrariesTrash;
    entry.parent = parent;
    entry.rowInParent = parent < 0 ? static_cast<int>(roots.size()) : static_cast<int>(nodes.at(parent).children.size());
    nodes.append(entry);

    if (parent < 0)
        roots.append(node);
    else
        nodes[parent].children.append(node);

    // The children are appended right after their parent, but each one brings its own
    // subtree with it: the list of the children is what makes them findable again.
    for (const auto &child : row.children)
        appendNode(child, node);

    return node;
}

void DirectoryModel::clear()
{
    setRows({ });
}

void DirectoryModel::setIcons(const QIcon &folder, const QIcon &library, const QIcon &allItems, const QIcon &trash)
{
    const bool changed = folder.cacheKey() != folderIcon.cacheKey() || library.cacheKey() != libraryIcon.cacheKey() || allItems.cacheKey() != allItemsIcon.cacheKey() || trash.cacheKey() != trashIcon.cacheKey();

    folderIcon = folder;
    libraryIcon = library;
    allItemsIcon = allItems;
    trashIcon = trash;

    if (!changed || nodes.isEmpty())
        return;

    // A decoration change is announced row by row: a dataChanged range cannot span two
    // parents, and the tree is not one range. The window sets the icons before `setRows`,
    // which repaints everything, so this only runs when the theme changes under a full list.
    for (int node = 0; node < nodes.size(); ++node) {
        const auto row = indexOfNode(node);
        emit dataChanged(row, row, { Qt::DecorationRole });
    }
}

const DirectoryModel::Node *DirectoryModel::nodeAt(const QModelIndex &sourceIndex) const
{
    if (!sourceIndex.isValid())
        return nullptr;

    const int node = static_cast<int>(sourceIndex.internalId());
    if (node < 0 || node >= nodes.size())
        return nullptr;

    return &nodes.at(node);
}

DirectoryRow DirectoryModel::rowAt(const QModelIndex &sourceIndex) const
{
    const auto *node = nodeAt(sourceIndex);
    return node == nullptr ? DirectoryRow() : node->row;
}

void DirectoryModel::forEachRow(const std::function<void(const DirectoryRow &)> &visitor) const
{
    // The nodes are stored in the order the panel shows them: a library, its folders, and the
    // folders under each one, each group in the order of its parent.
    for (const auto &node : nodes)
        visitor(node.row);
}

QModelIndex DirectoryModel::indexOfNode(int node) const
{
    const auto &entry = nodes.at(node);
    if (entry.parent < 0)
        return index(entry.rowInParent, 0);

    return index(entry.rowInParent, 0, indexOfNode(entry.parent));
}

QModelIndex DirectoryModel::indexOfLibrary(quint32 libraryIndex) const
{
    for (int node = 0; node < nodes.size(); ++node) {
        const auto &row = nodes.at(node).row;
        if (row.isLibraryRoot && row.libraryIndex == libraryIndex)
            return indexOfNode(node);
    }

    return { };
}

QModelIndex DirectoryModel::indexOf(const QString &libraryName, qulonglong folderId) const
{
    for (int node = 0; node < nodes.size(); ++node) {
        const auto &row = nodes.at(node).row;
        if (row.libraryName == libraryName && row.folderId == folderId)
            return indexOfNode(node);
    }

    return { };
}

QModelIndex DirectoryModel::indexOfPath(const QString &libraryPath, qulonglong folderId) const
{
    for (int node = 0; node < nodes.size(); ++node) {
        const auto &row = nodes.at(node).row;
        if (row.libraryPath == libraryPath && row.folderId == folderId)
            return indexOfNode(node);
    }

    return { };
}

QModelIndex DirectoryModel::indexOfTrashDirectory(const QString &libraryPath, const QString &directory) const
{
    for (int node = 0; node < nodes.size(); ++node) {
        const auto &row = nodes.at(node).row;
        if (row.isTrashDirectory && row.libraryPath == libraryPath && row.trashDirectory == directory)
            return indexOfNode(node);
    }

    return { };
}

Qt::ItemFlags DirectoryModel::flags(const QModelIndex &sourceIndex) const
{
    if (!sourceIndex.isValid())
        return Qt::NoItemFlags;

    const auto *node = nodeAt(sourceIndex);
    if (node == nullptr)
        return Qt::NoItemFlags;

    // The all-items row names the page that is already on screen: it is not a folder to open,
    // so selecting it would only highlight a place that does not exist.
    if (node->row.isAllItems)
        return Qt::ItemIsEnabled;

    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant DirectoryModel::data(const QModelIndex &sourceIndex, int role) const
{
    const auto *node = nodeAt(sourceIndex);
    if (node == nullptr)
        return { };

    const auto &row = node->row;

    switch (role) {
    case Qt::DisplayRole:
    case FolderNameRole:
        return row.name;
    case Qt::DecorationRole:
        if (row.isAllItems)
            return allItemsIcon;
        if (row.isAllLibrariesTrash)
            return libraryIcon;
        if (row.isTrash)
            return trashIcon;
        return row.isLibraryRoot ? libraryIcon : folderIcon;
    case Qt::ToolTipRole: {
        // The all-items row is not a folder: a path or a count would name something it is not.
        if (row.isAllItems)
            return { };

        QStringList parts;
        if (row.isLibraryRoot)
            parts.append(row.libraryName);
        else if (!row.relativePath.isEmpty())
            parts.append(row.relativePath);
        if (row.comicCount > 0)
            parts.append(tr("%n comic(s)", "", row.comicCount));
        return parts.join('\n');
    }
    case LibraryIndexRole:
        return row.libraryIndex;
    case LibraryPathRole:
        return row.libraryPath;
    case LibraryNameRole:
        return row.libraryName;
    case RelativePathRole:
        return row.relativePath;
    case IsLibraryRootRole:
        return row.isLibraryRoot;
    case ComicCountRole:
        return row.comicCount;
    case FolderIdRole:
        return row.folderId;
    // The folder tree draws a bar on a folder that has comics left unread, and a dot on a
    // folder that changed recently. Neither is known here, and the list has no covers: no
    // bar, no dot.
    case CompletedRole:
        return true;
    case ShowRecentRole:
        return false;
    case AddedRole:
    case UpdatedRole:
    case RecentRangeRole:
        return 0;
    default:
        return { };
    }
}

QHash<int, QByteArray> DirectoryModel::roleNames() const
{
    auto names = QAbstractItemModel::roleNames();
    names.insert(LibraryIndexRole, "libraryIndex");
    names.insert(LibraryPathRole, "libraryPath");
    names.insert(LibraryNameRole, "libraryName");
    names.insert(RelativePathRole, "relativePath");
    names.insert(IsLibraryRootRole, "isLibraryRoot");
    names.insert(ComicCountRole, "comicCount");
    return names;
}

QModelIndex DirectoryModel::index(int row, int column, const QModelIndex &parent) const
{
    if (column != 0 || row < 0)
        return { };

    if (!parent.isValid()) {
        if (row >= roots.size())
            return { };

        return createIndex(row, column, quintptr(roots.at(row)));
    }

    // A row can only be a child of a row that holds children.
    const auto *node = nodeAt(parent);
    if (node == nullptr || row >= node->children.size())
        return { };

    return createIndex(row, column, quintptr(node->children.at(row)));
}

QModelIndex DirectoryModel::parent(const QModelIndex &sourceIndex) const
{
    const auto *node = nodeAt(sourceIndex);
    if (node == nullptr || node->parent < 0)
        return { };

    // The row of an index is its row inside its own parent, so the parent index takes the row
    // the parent has in the grandparent, not the row of the child.
    const auto &parent = nodes.at(node->parent);
    return createIndex(parent.rowInParent, 0, quintptr(node->parent));
}

int DirectoryModel::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid())
        return static_cast<int>(roots.size());

    const auto *node = nodeAt(parent);
    return node == nullptr ? 0 : static_cast<int>(node->children.size());
}

int DirectoryModel::columnCount(const QModelIndex &) const
{
    return 1;
}

namespace {

struct FolderEntry {
    qulonglong id = 0;
    qulonglong parentId = 1;
    QString name;
    QString path;
    QString firstChildHash;
};

DirectoryRow folderRow(const LibraryRef &library, quint32 libraryIndex, const FolderEntry &folder, int comicCount)
{
    DirectoryRow row;
    row.libraryIndex = libraryIndex;
    row.folderId = folder.id;
    row.libraryPath = library.path;
    row.libraryName = library.name;
    row.name = folder.name;
    row.relativePath = folder.path;
    row.comicCount = comicCount;
    row.coverHash = folder.firstChildHash;
    return row;
}

// The row of one virtual directory of the Trash page. `directoryCounts` holds every
// directory a waiting comic is restored into, with the comics of its subdirectories
// included.
DirectoryRow trashDirectoryRow(const LibraryRef &library, quint32 libraryIndex,
                               const QString &directory, int comicCount)
{
    DirectoryRow row;
    row.libraryIndex = libraryIndex;
    // No `folder` row: the directory is a place of the restore, not a folder to open.
    row.folderId = 0;
    row.libraryPath = library.path;
    row.libraryName = library.name;
    row.name = directory.section(QLatin1Char('/'), -1);
    row.relativePath = directory;
    row.trashDirectory = directory;
    row.comicCount = comicCount;
    row.isTrash = true;
    row.isTrashDirectory = true;
    return row;
}

// Reads a library of comics waiting in `trash`. The folder panel is built from where each
// one will be restored: the folder it points at, or the path recorded at deletion time when
// that folder no longer exists. Their folders may be gone from the library, so the rows are
// virtual directories rather than `folder` rows.
bool readTrashLibrary(const LibraryRef &library, quint32 libraryIndex, const DirectoryModel::LoadOptions &options, QList<DirectoryRow> &rows)
{
    int total = 0;
    QHash<QString, int> directoryCounts;
    QString connectionName;
    bool readable = false;

    {
        auto database = openLibraryDatabase(library);
        connectionName = database.connectionName();

        if (database.isOpen()) {
            QSqlQuery query(database);
            query.setForwardOnly(true);
            // The row is counted only while its file still waits in `trash`, so the panel
            // and the page agree on how many trashed comics there are.
            if (query.exec(QStringLiteral("SELECT rc.storedPath, rc.originalPath, f.path "
                                          "FROM trash_comic rc "
                                          "LEFT JOIN folder f ON (f.id = rc.originalFolderId)"))) {
                while (query.next()) {
                    if (!trashComicExists(library, query.value(0).toString()))
                        continue;

                    ++total;
                    const auto directory = YACReader::trashRestoreDirectory(query.value(2).toString(),
                                                                            query.value(1).toString());
                    // A directory row counts the comics restored under it, so a folder that
                    // only holds subfolders is still reachable and shows what it contains.
                    QString prefix = directory;
                    while (!prefix.isEmpty()) {
                        ++directoryCounts[prefix];
                        const auto slash = prefix.lastIndexOf(QLatin1Char('/'));
                        prefix = slash <= 0 ? QString() : prefix.left(slash);
                    }
                }
                readable = true;
            } else {
                QLOG_WARN() << "directory panel: could not count the trashed comics of" << library.name << query.lastError().text();
            }

            database.close();
        }
    }

    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);

    if (!readable)
        return false;

    DirectoryRow root;
    root.libraryIndex = libraryIndex;
    root.folderId = 1;
    root.libraryPath = library.path;
    root.libraryName = library.name;
    root.name = library.name;
    root.comicCount = total;
    root.isLibraryRoot = true;
    root.isTrash = true;

    if (options.onlyFoldersHoldingComics) {
        // Flat list: the library row, then every directory that holds a waiting comic.
        rows.append(root);

        auto directories = directoryCounts.keys();
        std::sort(directories.begin(), directories.end(), naturalSortLessThanCI);
        for (const auto &directory : std::as_const(directories))
            rows.append(trashDirectoryRow(library, libraryIndex, directory, directoryCounts.value(directory)));

        return true;
    }

    // Path tree: the directories hang under the library row, each one under its parent.
    QHash<QString, QList<QString>> byParent;
    for (auto it = directoryCounts.cbegin(); it != directoryCounts.cend(); ++it) {
        const auto slash = it.key().lastIndexOf(QLatin1Char('/'));
        byParent[slash <= 0 ? QString() : it.key().left(slash)].append(it.key());
    }
    for (auto it = byParent.begin(); it != byParent.end(); ++it) {
        std::sort(it->begin(), it->end(), naturalSortLessThanCI);
    }

    std::function<QList<DirectoryRow>(const QString &)> childrenOf = [&](const QString &parent) {
        QList<DirectoryRow> nested;
        for (const auto &directory : byParent.value(parent)) {
            auto row = trashDirectoryRow(library, libraryIndex, directory, directoryCounts.value(directory));
            row.children = childrenOf(directory);
            nested.append(row);
        }
        return nested;
    };

    root.children = childrenOf(QString());
    rows.append(root);

    return true;
}

// Reads one library: the root row, then the folders of the library under it. Nothing when
// the database cannot be read, so one broken library does not empty the list.
bool readLibrary(const LibraryRef &library, quint32 libraryIndex, const DirectoryModel::LoadOptions &options, QList<DirectoryRow> &rows)
{
    if (library.content == Content::Trash)
        return readTrashLibrary(library, libraryIndex, options, rows);
    QHash<qulonglong, int> comicsPerFolder;
    QList<FolderEntry> folders;
    QString connectionName;
    bool readable = false;

    {
        auto database = openLibraryDatabase(library);
        connectionName = database.connectionName();

        if (database.isOpen()) {
            readable = true;

            if (options.readComicCounts) {
                QSqlQuery counts(database);
                if (counts.exec(QStringLiteral("SELECT parentId, COUNT(*) FROM comic GROUP BY parentId"))) {
                    while (counts.next())
                        comicsPerFolder.insert(counts.value(0).toULongLong(), counts.value(1).toInt());
                } else {
                    QLOG_WARN() << "directory panel: could not count the comics of" << library.name << counts.lastError().text();
                    readable = false;
                }
            }

            if (readable) {
                // `firstChildHash` names the cover the folder shows, which the library already
                // keeps up to date: a page of cards needs no query of its own for it. A
                // library whose schema predates the column still lists its folders, without a
                // cover, instead of disappearing from the panel.
                const auto readFolders = [&folders, &database](const QString &statement, bool withCover) {
                    QSqlQuery query(database);
                    if (!query.exec(statement))
                        return false;

                    while (query.next()) {
                        FolderEntry folder;
                        folder.id = query.value(0).toULongLong();
                        folder.parentId = query.value(1).toULongLong();
                        folder.name = query.value(2).toString();
                        folder.path = query.value(3).toString();
                        if (withCover)
                            folder.firstChildHash = query.value(4).toString();
                        folders.append(folder);
                    }
                    return true;
                };

                if (!readFolders(QStringLiteral("SELECT id, parentId, name, path, firstChildHash FROM folder"), true) &&
                    !readFolders(QStringLiteral("SELECT id, parentId, name, path FROM folder"), false)) {
                    QLOG_WARN() << "directory panel: could not read the folders of" << library.name;
                    readable = false;
                }
            }

            database.close();
        }
    }

    if (!connectionName.isEmpty()) {
        QSqlDatabase::removeDatabase(connectionName);
    }

    if (!readable) {
        return false;
    }

    // The library root is a row too: its cover is the first folder or comic of the library,
    // which is the hash the root's own row of the folder table holds.
    QString rootCoverHash;
    for (const auto &folder : std::as_const(folders)) {
        if (folder.id == 1) {
            rootCoverHash = folder.firstChildHash;
            break;
        }
    }

    QHash<qulonglong, QList<FolderEntry>> byParent;
    for (const auto &folder : std::as_const(folders)) {
        if (folder.id == 1)
            continue;
        byParent[folder.parentId].append(folder);
    }
    for (auto it = byParent.begin(); it != byParent.end(); ++it) {
        std::sort(it->begin(), it->end(), [](const FolderEntry &left, const FolderEntry &right) {
            return naturalSortLessThanCI(left.name, right.name);
        });
    }

    QList<DirectoryRow> children;

    if (options.onlyFoldersHoldingComics) {
        // Every folder that holds a comic is a row of its own, whatever its depth: a folder
        // that holds nothing is only the way to a folder that does, and the list has no tree
        // to walk. They are ordered by their path, so a folder stays next to its subfolders.
        QList<FolderEntry> holding;
        for (const auto &folder : std::as_const(folders)) {
            if (folder.id == 1 || comicsPerFolder.value(folder.id, 0) == 0)
                continue;
            holding.append(folder);
        }
        std::sort(holding.begin(), holding.end(), [](const FolderEntry &left, const FolderEntry &right) {
            return naturalSortLessThanCI(left.path, right.path);
        });

        for (const auto &folder : std::as_const(holding))
            children.append(folderRow(library, libraryIndex, folder, comicsPerFolder.value(folder.id, 0)));
    } else {
        // The library is a folder: its children are the folders of its root, and each folder
        // holds its own subfolders, exactly like the path tree of that library.
        std::function<QList<DirectoryRow>(qulonglong)> childrenOf = [&](qulonglong parentId) {
            QList<DirectoryRow> nested;
            for (const auto &folder : byParent.value(parentId)) {
                auto row = folderRow(library, libraryIndex, folder, comicsPerFolder.value(folder.id, 0));
                row.children = childrenOf(folder.id);
                nested.append(row);
            }
            return nested;
        };

        children = childrenOf(1);
    }

    if (!options.includeLibraryRoot) {
        // The scope already names the library, so its folders are the top rows. The flat list
        // is the only view that can hold the root as a row of its own: a folder row there is
        // not nested under anything, so the root only earns a row when it holds comics and
        // can be opened like the folders below it.
        if (options.onlyFoldersHoldingComics && comicsPerFolder.value(1, 0) > 0) {
            DirectoryRow root;
            root.libraryIndex = libraryIndex;
            root.folderId = 1;
            root.libraryPath = library.path;
            root.libraryName = library.name;
            root.name = library.name;
            root.comicCount = comicsPerFolder.value(1, 0);
            root.coverHash = rootCoverHash;
            root.isLibraryRoot = true;
            rows.append(root);
        }

        rows.append(children);
        return true;
    }

    DirectoryRow root;
    root.libraryIndex = libraryIndex;
    root.folderId = 1;
    root.libraryPath = library.path;
    root.libraryName = library.name;
    root.name = library.name;
    root.comicCount = comicsPerFolder.value(1, 0);
    root.coverHash = rootCoverHash;
    root.isLibraryRoot = true;
    root.children = children;
    rows.append(root);

    return true;
}

}

bool DirectoryModel::loadLibrary(const LibraryRef &library, quint32 libraryIndex,
                                 const LoadOptions &options, QList<DirectoryRow> &rows)
{
    return readLibrary(library, libraryIndex, options, rows);
}

QList<DirectoryRow> DirectoryModel::loadDirectories(const QList<LibraryRef> &libraries, const LoadOptions &options, QStringList *failed)
{
    QList<DirectoryRow> rows;
    const quint32 first = options.onlyLibrary.value_or(0);
    const quint32 end = options.onlyLibrary.has_value()
            ? std::min(*options.onlyLibrary + 1, static_cast<quint32>(libraries.size()))
            : static_cast<quint32>(libraries.size());

    for (quint32 index = first; index < end; ++index) {
        if (!readLibrary(libraries.at(index), index, options, rows)) {
            if (failed != nullptr)
                failed->append(libraries.at(index).name);
        }
    }

    return rows;
}

}

#ifndef UNIFIED_DIRECTORY_MODEL_H
#define UNIFIED_DIRECTORY_MODEL_H

#include "unified_library_order.h"

#include <QAbstractItemModel>
#include <QIcon>
#include <QList>
#include <QStringList>

#include <functional>
#include <optional>

namespace UnifiedLibrary {

// One row of the folder panel of the all-libraries views.
//
// A library is a folder too: every library starts with a row named after it, and that row is
// also a content row (it opens the comics of the library root). Its children are the
// subfolders of the library, so a library expands like any other folder; only its icon says
// that it is a library.
struct DirectoryRow {
    quint32 libraryIndex = 0;
    qulonglong folderId = 0;
    QString libraryPath;
    QString libraryName;
    QString name;
    QString relativePath;
    int comicCount = 0;
    // The hash of the cover the folder shows: the first folder or comic it holds, read from
    // `folder.firstChildHash`, which the library already keeps up to date. Empty when the
    // library has never computed it; the card then shows the empty folder shape.
    QString coverHash;
    bool isLibraryRoot = false;
    // A row that names a page instead of a folder on disk: the all-items list of the folder
    // panel. It opens nothing and holds no comics, so it is shown with the collection icon and
    // cannot be selected like a folder.
    bool isAllItems = false;
    // The row of a library on the Trash page: it stands for the comics waiting in its
    // `trash` folder, not for the library itself, so it carries the recycle bin icon.
    bool isTrash = false;
    // A virtual directory of the Trash page: the place a group of waiting comics will be
    // restored into. It has no `folder` row and no `folderId`, so it is not a folder to open;
    // choosing it only narrows the page to that directory.
    bool isTrashDirectory = false;
    // The directory a Trash directory row stands for, relative to the library root with a
    // leading slash. Empty for every other row and for comics waiting at the root.
    QString trashDirectory;
    // The row of the Trash page that names every library's trash. It is not a library: it
    // brings the page back to every library, and it carries the library icon.
    bool isAllLibrariesTrash = false;
    QList<DirectoryRow> children;
};

// The folder panel as a tree: the libraries in the order they are shown, each one holding
// its folders. The path tree shows every folder, the way the folder tree of a library does;
// All directories shows only the folders that hold comics themselves. Both are the same
// model with a different LoadOptions.
//
// The rows are read once per library, the same way the folder tree is built: the `folder`
// table for the names and the parentage, and the `comic` table for what each folder holds.
class DirectoryModel : public QAbstractItemModel
{
    Q_OBJECT
public:
    enum Roles {
        LibraryIndexRole = Qt::UserRole + 100,
        LibraryPathRole,
        LibraryNameRole,
        RelativePathRole,
        IsLibraryRootRole,
        ComicCountRole,
        // YACReaderFoldersViewItemDeletegate paints a FolderModel, so it asks the index for
        // these roles. The values are the ones FolderModel uses (db/folder_model.h); they are
        // spelled out here because that header pulls the application theme in, and this
        // library is also linked by the headless server. library_window.cpp asserts that the
        // two agree.
        CompletedRole = Qt::UserRole + 2,
        FolderIdRole = Qt::UserRole + 3,
        FolderNameRole = Qt::UserRole + 5,
        AddedRole = Qt::UserRole + 8,
        UpdatedRole = Qt::UserRole + 9,
        ShowRecentRole = Qt::UserRole + 10,
        RecentRangeRole = Qt::UserRole + 11
    };

    // What the list is for. A library is always a row; these only say which folders hang
    // under it, and which libraries are read at all.
    struct LoadOptions {
        // Read the comics of the library, or the comics waiting in its `trash` folder.
        Content content = Content::Comics;
        // All directories: only the folders that hold comics themselves, listed flat under
        // their library instead of nested, so a folder is never hidden behind one that has
        // no comic of its own.
        bool onlyFoldersHoldingComics = false;
        // The library the panel is scoped to, as its index in the full list of libraries.
        // The other libraries are not read.
        std::optional<quint32> onlyLibrary;
        // False when the scope already names the library: its folders are the top rows.
        bool includeLibraryRoot = true;
        // Read how many comics each folder holds. The flat list needs the counts to pick its
        // rows and to order them; the path tree only shows them in a tooltip and can skip a
        // scan of every comic of the library.
        bool readComicCounts = true;
    };

    explicit DirectoryModel(QObject *parent = nullptr);

    // Replaces the rows. Every row carries the library it belongs to, so the list of
    // libraries is not needed here.
    void setRows(const QList<DirectoryRow> &rows);
    void clear();

    // The row of a model index, or a default row when the index is not one. The row has no
    // children: the tree lives in the indexes, and copying the subtree into the row would hold
    // the whole tree again at every depth of it.
    DirectoryRow rowAt(const QModelIndex &index) const;

    // Every row in the order the panel shows them, without building model indexes. The
    // directory pages read the rows this way: walking a tree of indexes costs more than the
    // list they produce.
    void forEachRow(const std::function<void(const DirectoryRow &)> &visitor) const;

    // A number that changes when the rows are replaced. A page built from them can keep the
    // cards it has while this is the number it read them at.
    int revision() const { return rowRevision; }

    // The root row of a library, and the row of one of its folders. Invalid when the row is
    // not in the list.
    QModelIndex indexOfLibrary(quint32 libraryIndex) const;
    QModelIndex indexOf(const QString &libraryName, qulonglong folderId) const;
    // The row of a folder of one library. The path is the identity: two libraries can have
    // folders with the same id, and two libraries can even share a name.
    QModelIndex indexOfPath(const QString &libraryPath, qulonglong folderId) const;

    // The virtual directory row of a Trash page: a directory of one library, not a folder.
    QModelIndex indexOfTrashDirectory(const QString &libraryPath, const QString &directory) const;

    // The icons come from the window, because the theme lives in the application and this
    // library holds no theme of its own.
    void setIcons(const QIcon &folderIcon, const QIcon &libraryIcon, const QIcon &allItemsIcon, const QIcon &trashIcon);

    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;
    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent) const override;

    // Reads the libraries the options ask for: a library root with its folders under it, in
    // natural order of their names. Libraries that cannot be read are named in `failed` and
    // left out of the list.
    static QList<DirectoryRow> loadDirectories(const QList<LibraryRef> &libraries,
                                               const LoadOptions &options = LoadOptions(),
                                               QStringList *failed = nullptr);

    // Reads the rows of one library and appends them to `rows`. False when the database
    // cannot be read. The window caches the rows of each library with this, so that a change
    // in one library does not read every library again.
    static bool loadLibrary(const LibraryRef &library, quint32 libraryIndex,
                            const LoadOptions &options, QList<DirectoryRow> &rows);

private:
    // The tree is a flat list of nodes in pre-order, but a subtree sits between one child and
    // the next, so the children of a node are NOT a range of the list: the indexes are kept
    // explicitly.
    struct Node {
        DirectoryRow row;
        int parent = -1;
        QList<int> children;
        int rowInParent = 0;
    };

    const Node *nodeAt(const QModelIndex &index) const;
    int appendNode(const DirectoryRow &row, int parent);
    QModelIndex indexOfNode(int node) const;

    QList<Node> nodes;
    QList<int> roots;
    QIcon folderIcon;
    QIcon libraryIcon;
    QIcon allItemsIcon;
    QIcon trashIcon;
    int rowRevision = 0;
};

}

#endif // UNIFIED_DIRECTORY_MODEL_H

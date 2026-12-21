#ifndef UNIFIED_COMIC_MODEL_H
#define UNIFIED_COMIC_MODEL_H

#include "comic_model.h"
#include "unified_library_sources.h"

#include <QHash>
#include <QList>
#include <QModelIndex>
#include <QString>
#include <QUrl>

#include <optional>

namespace UnifiedLibrary {

// The comics of the current page, in a ComicModel so that every existing view and QML
// delegate keeps working unchanged.
//
// The model holds one page, not the whole order: a million rows in a model is what the
// pager exists to avoid. Each row remembers the library it came from, because a page
// mixes libraries and the covers and file paths are per library.
class UnifiedComicModel : public ComicModel
{
    Q_OBJECT
public:
    // What the rows on screen are. A page of the order is read with the siblings of the
    // order; a page of the reading history is read with the history of its library.
    enum class RowsKind : quint8 {
        Page = 0,
        History = 1,
        // the comics waiting in the `trash` folder of every library
        Trash = 2
    };

    explicit UnifiedComicModel(QObject *parent = nullptr);

    // Replaces the page, keeping the order of `rows`.
    void setRows(const QList<LibraryRef> &libraries, const QList<ComicRow> &rows, RowsKind kind = RowsKind::Page);
    // Back to a single-library model: the same object is the one the window uses for a
    // folder and for the unified page, so it has to forget the page.
    void clearUnifiedPage();
    bool isUnifiedPage() const { return unifiedPage; }
    bool isTrashPage() const override { return trashPage; }

    // unified-library: the type the page is being read with, when the user set one. It is
    // a property of the session only: no library is written, so the rows keep their own
    // type and this only changes what the page and the reader show.
    void setTypeOverride(std::optional<YACReader::FileType> type);

    QVariant data(const QModelIndex &index, int role) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    bool showsLibraryColumn() const override { return unifiedPage; }
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QUrl getCoverUrlPathForComicHash(const QString &hash) const override;
    // The classic flow takes file paths, not URLs: a row of another library has to take
    // the path of its own covers folder, so the source of the loaded library is ignored.
    QStringList getPaths(const QString &_source) override;
    bool supports(const QModelIndex &index, ComicAction action) const override;
    YACReader::OpenComicSource::Source comicSource() const override;
    std::optional<ComicDB> getComic(const QModelIndex &mi) override;
    // A page mixes databases, so an edit goes to the one of its own row and only the rows
    // of that database are refreshed in memory.
    QString databasePathForRow(int row) const override;
    bool holdsRowsOfSeveralDatabases() const override { return unifiedPage; }
    // A row of the page also owns the library, the folder and the original path that are
    // kept next to it, so dropping the row has to drop them too.
    void removeRowFromModel(int row) override;
    void deleteComicsFromModel(const QList<QModelIndex> &comicsList) override;

    // The library a row came from, and the absolute path of the file of a row.
    QString libraryPathForRow(int row) const;
    // the legacy numeric id of that library, the one the reader protocol takes
    qulonglong libraryIdForRow(int row) const;
    // the configured name of that library, for the Library column and the grid tooltip
    QString libraryNameForRow(int row) const;
    // the folder a row belongs to, also for a placeholder, which has no file to read it from
    quint64 folderIdForRow(int row) const;
    QString comicPath(const QModelIndex &index);

private:
    // the library, the folder and the original path work by row, so a dropped row takes its
    // own with it; the rows below it would otherwise name another library
    void forgetRow(int row);

    bool unifiedPage = false;
    bool trashPage = false;
    RowsKind rowsKind = RowsKind::Page;
    std::optional<YACReader::FileType> typeOverride;
    QList<QString> rowLibraryPaths;
    QList<qulonglong> rowLibraryIds;
    QList<QString> rowLibraryNames;
    QList<quint64> rowFolderIds;
    // where a deleted comic lived before it was moved to `trash`; empty on a normal page
    QList<QString> rowOriginalPaths;
    // hash -> data path of a library that has that comic, so a cover can be found without
    // knowing the row
    QHash<QString, QString> coverDataPaths;
};

}

#endif // UNIFIED_COMIC_MODEL_H

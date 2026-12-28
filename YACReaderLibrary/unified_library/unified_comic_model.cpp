#include "unified_comic_model.h"

#include "yacreader_global.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace UnifiedLibrary {

UnifiedComicModel::UnifiedComicModel(QObject *parent)
    : ComicModel(parent)
{
}

void UnifiedComicModel::setRows(const QList<LibraryRef> &libraries, const QList<ComicRow> &rows, RowsKind kind)
{
    rowsKind = kind;
    trashPage = kind == RowsKind::Trash;

    QList<ComicItem> items;
    items.reserve(rows.size());

    rowLibraryPaths.clear();
    rowLibraryPaths.reserve(rows.size());
    rowLibraryIds.clear();
    rowLibraryIds.reserve(rows.size());
    rowLibraryNames.clear();
    rowLibraryNames.reserve(rows.size());
    rowFolderIds.clear();
    rowFolderIds.reserve(rows.size());
    rowOriginalPaths.clear();
    rowOriginalPaths.reserve(rows.size());
    coverDataPaths.clear();

    for (const auto &row : rows) {
        if (row.row.libraryIndex >= static_cast<quint32>(libraries.size()))
            continue;

        const auto &library = libraries.at(row.row.libraryIndex);
        if (row.placeholder) {
            items.append(ComicItemCase::PlaceholderInFolder { *row.placeholder, FolderId(row.row.folderId) });
            rowFolderIds.append(row.row.folderId);
        } else {
            items.append(ComicItemCase::Comic { row.comic });
            rowFolderIds.append(row.comic.file.folderId.value());
        }
        rowLibraryPaths.append(library.path);
        rowLibraryIds.append(library.legacyId);
        rowLibraryNames.append(library.name);
        rowOriginalPaths.append(row.originalPath);

        // The same hash means the same file, so one library that has it is enough. The
        // first one wins, which keeps the cover stable across rebuilds — unless that
        // library lost the cover file and another one still has it.
        if (!row.placeholder) {
            const auto hash = row.comic.info.hash;
            if (!hash.isEmpty()) {
                const auto dataPath = YACReader::LibraryPaths::libraryDataPath(library.path);
                const auto known = coverDataPaths.constFind(hash);
                if (known == coverDataPaths.cend()) {
                    coverDataPaths.insert(hash, dataPath);
                } else if (!QFileInfo::exists(YACReader::LibraryPaths::coverPathFromLibraryDataPath(*known, hash)) && QFileInfo::exists(YACReader::LibraryPaths::coverPathFromLibraryDataPath(dataPath, hash))) {
                    coverDataPaths[hash] = dataPath;
                }
            }
        }
    }

    // setModelData() resets the model and sets the mode, but it also wants the database of
    // a single library: there is none here, so covers are answered per row instead.
    // The flag goes first: the reset it emits has to be seen with the columns of a page
    // that mixes libraries, not with the ones of a folder.
    unifiedPage = true;
    setModelData(new QList<ComicItem>(items), QString());
}

void UnifiedComicModel::clearUnifiedPage()
{
    unifiedPage = false;
    trashPage = false;
    rowsKind = RowsKind::Page;
    rowLibraryPaths.clear();
    rowLibraryIds.clear();
    rowLibraryNames.clear();
    rowFolderIds.clear();
    rowOriginalPaths.clear();
    coverDataPaths.clear();
}

void UnifiedComicModel::forgetRow(int row)
{
    rowLibraryPaths.removeAt(row);
    rowLibraryIds.removeAt(row);
    rowLibraryNames.removeAt(row);
    rowFolderIds.removeAt(row);
    rowOriginalPaths.removeAt(row);
}

void UnifiedComicModel::removeRowFromModel(int row)
{
    if (!unifiedPage) {
        ComicModel::removeRowFromModel(row);
        return;
    }

    if (row < 0 || row >= rowCount())
        return;

    forgetRow(row);
    ComicModel::removeRowFromModel(row);
}

void UnifiedComicModel::deleteComicsFromModel(const QList<QModelIndex> &comicsList)
{
    if (!unifiedPage) {
        ComicModel::deleteComicsFromModel(comicsList);
        return;
    }

    QList<int> rows;
    rows.reserve(comicsList.size());
    for (const auto &index : comicsList) {
        if (index.isValid())
            rows.append(index.row());
    }
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());

    // from the last row to the first, so the rows still to be dropped keep their index
    for (auto row = rows.crbegin(); row != rows.crend(); ++row)
        forgetRow(*row);

    ComicModel::deleteComicsFromModel(comicsList);
}

void UnifiedComicModel::setTypeOverride(std::optional<YACReader::FileType> type)
{
    if (typeOverride == type)
        return;

    typeOverride = type;

    if (!unifiedPage || rowCount() == 0)
        return;

    emit dataChanged(index(0, ComicModel::Type), index(rowCount() - 1, ComicModel::Type), { TypeRole, Qt::DisplayRole });
}

QVariant UnifiedComicModel::data(const QModelIndex &index, int role) const
{
    if (!unifiedPage || !index.isValid())
        return ComicModel::data(index, role);

    if (role == LibraryNameRole)
        return libraryNameForRow(index.row());

    // A deleted comic shows where it lived, not the `trash` copy it is read from.
    if (trashPage && index.column() == ComicModel::Path && (role == Qt::DisplayRole || role == PathRole))
        return rowOriginalPaths.value(index.row());

    // The type of the page wins over the type of the row while an override is set; the
    // rows themselves and their libraries are left alone.
    if (typeOverride && (role == TypeRole || (role == Qt::DisplayRole && index.column() == ComicModel::Type)))
        return QVariant::fromValue(*typeOverride);

    // The Library column only exists on this page; the base model has no value for it.
    if (index.column() == ComicModel::Library) {
        if (role == Qt::DisplayRole)
            return libraryNameForRow(index.row());
        if (role == Qt::TextAlignmentRole)
            return QVariant(Qt::AlignLeft | Qt::AlignVCenter);
        return QVariant();
    }

    if (role != CoverPathRole)
        return ComicModel::data(index, role);

    // A placeholder has a cover of its own, stored next to the covers of the library it is
    // expected in.
    const auto row = record(index);
    if (const auto *placeholder = std::get_if<ComicRecordCase::Placeholder>(&row)) {
        const auto cover = placeholder->placeholder.coverKey
                ? YACReader::LibraryPaths::placeholderCoverPathFromDataPath(
                          YACReader::LibraryPaths::libraryDataPath(libraryPathForRow(index.row())),
                          *placeholder->placeholder.coverKey)
                : QString();
        if (cover.isEmpty() || !QFileInfo::exists(cover))
            return QUrl(QStringLiteral("qrc:/images/unavailableCover.png"));
        return QUrl::fromLocalFile(cover);
    }

    // No cover revisions here: a page is rebuilt from scratch when a cover changes, which
    // reloads the URL as well.
    const auto hash = ComicModel::data(index, HashRole).toString();
    const auto cover = getCoverUrlPathForComicHash(hash);
    if (cover.isEmpty() || !QFileInfo::exists(cover.toLocalFile()))
        return QUrl(QStringLiteral("qrc:/images/unavailableCover.png"));
    return cover;
}

int UnifiedComicModel::columnCount(const QModelIndex &parent) const
{
    const auto columns = ComicModel::columnCount(parent);
    // An empty page has no columns, like an empty folder.
    if (!unifiedPage || columns == 0)
        return columns;
    return ComicModel::Library + 1;
}

Qt::ItemFlags UnifiedComicModel::flags(const QModelIndex &index) const
{
    if (!unifiedPage)
        return ComicModel::flags(index);

    if (!index.isValid())
        return { };

    // The rating column stays editable, like in a folder. Dragging stays off: a row id means
    // something only in its own library, and the lists it could be dropped on belong to the
    // loaded one.
    return ComicModel::flags(index) & ~Qt::ItemIsDragEnabled;
}

bool UnifiedComicModel::supports(const QModelIndex &index, ComicAction action) const
{
    if (!unifiedPage)
        return ComicModel::supports(index, action);

    if (!index.isValid())
        return false;

    // A placeholder has no comic_info, so nothing of it can be edited. It can be removed
    // from the folder it is missing from, which is a write to its own library.
    if (const auto row = record(index); std::holds_alternative<ComicRecordCase::Placeholder>(row))
        return action == ComicAction::ShowInLibrary || action == ComicAction::RemoveFromFolder;

    // A trashed comic can be opened, read and acted on by the Trash page, but it is not a
    // row of the library any more: no metadata edit, no cover, no list, no favorite.
    if (trashPage) {
        switch (action) {
        case ComicAction::Open:
        case ComicAction::OpenContainingFolder:
        case ComicAction::SetReadState:
        case ComicAction::Restore:
        case ComicAction::DeletePermanently:
        case ComicAction::Recycle:
            return true;
        default:
            return false;
        }
    }

    switch (action) {
    // The file of a row is deleted in the library of that row, through the same service a
    // folder uses; renaming and organizing are gated by the window, which sees that the page
    // mixes libraries.
    case ComicAction::Open:
    case ComicAction::OpenContainingFolder:
    case ComicAction::ShowInLibrary:
    case ComicAction::SetReadState:
    case ComicAction::DeleteMetadata:
    case ComicAction::AddToFavorites:
    case ComicAction::ChangeFile:
    // The type is written to the library of the row, like its read state: `setComicsType`
    // groups the rows by database, so a page that mixes libraries writes each row in its
    // own. The type of the page as a whole stays a view override of the window, which is
    // not this action.
    case ComicAction::SetType:
        return true;
    // Reading lists, labels, metadata, Comic Vine and covers all work on the database or the
    // folder of the loaded library, which is not the library of every row; the row ids they
    // would use are only unique inside one library.
    case ComicAction::SaveCover:
    case ComicAction::AddToList:
    case ComicAction::RemoveFromList:
    case ComicAction::EditMetadata:
    case ComicAction::SearchComicVine:
    case ComicAction::AssignNumbers:
    case ComicAction::SetCustomCover:
    case ComicAction::RemoveFromFolder:
    case ComicAction::MatchToLibraryComic:
    case ComicAction::Restore:
    case ComicAction::DeletePermanently:
    case ComicAction::Recycle:
        return false;
    }
    return false;
}

YACReader::OpenComicSource::Source UnifiedComicModel::comicSource() const
{
    // A row of the page is read with the order of every library, not with the folder it
    // happens to be in. The rows of the history are read with the history of their library
    // instead, so that the reader walks what the page is showing.
    if (!unifiedPage)
        return ComicModel::comicSource();

    if (trashPage)
        return YACReader::OpenComicSource::Trash;

    return rowsKind == RowsKind::History ? YACReader::OpenComicSource::History
                                         : YACReader::OpenComicSource::Unified;
}

std::optional<ComicDB> UnifiedComicModel::getComic(const QModelIndex &mi)
{
    if (!unifiedPage)
        return ComicModel::getComic(mi);

    // The page already loaded the comic, so there is nothing to read again and no single
    // database to read it from.
    const auto row = record(mi);
    if (const auto *comic = std::get_if<ComicRecordCase::Comic>(&row))
        return comic->comic;

    return std::nullopt;
}

QUrl UnifiedComicModel::getCoverUrlPathForComicHash(const QString &hash) const
{
    if (!unifiedPage)
        return ComicModel::getCoverUrlPathForComicHash(hash);

    const auto dataPath = coverDataPaths.constFind(hash);
    if (dataPath == coverDataPaths.cend())
        return ComicModel::getCoverUrlPathForComicHash(hash);

    return QUrl::fromLocalFile(YACReader::LibraryPaths::coverPathFromLibraryDataPath(*dataPath, hash));
}

QStringList UnifiedComicModel::getPaths(const QString &_source)
{
    if (!unifiedPage)
        return ComicModel::getPaths(_source);

    QStringList paths;
    paths.reserve(rowCount());

    for (int row = 0; row < rowCount(); ++row) {
        const auto cover = data(index(row, 0), CoverPathRole).toUrl();
        // the flow loads files and resources, not URLs
        paths << (cover.scheme() == QStringLiteral("qrc") ? QStringLiteral(":") + cover.path() : cover.toLocalFile());
    }

    return paths;
}

QString UnifiedComicModel::libraryPathForRow(int row) const
{
    return rowLibraryPaths.value(row);
}

qulonglong UnifiedComicModel::libraryIdForRow(int row) const
{
    return rowLibraryIds.value(row);
}

QString UnifiedComicModel::databasePathForRow(int row) const
{
    if (!unifiedPage)
        return ComicModel::databasePathForRow(row);

    const auto path = libraryPathForRow(row);
    return path.isEmpty() ? QString() : YACReader::LibraryPaths::libraryDataPath(path);
}

QString UnifiedComicModel::libraryNameForRow(int row) const
{
    return rowLibraryNames.value(row);
}

quint64 UnifiedComicModel::folderIdForRow(int row) const
{
    return rowFolderIds.value(row);
}

QString UnifiedComicModel::comicPath(const QModelIndex &index)
{
    if (!unifiedPage)
        return ComicModel::getComicPath(index);

    if (!index.isValid())
        return { };

    const auto relative = ComicModel::getComicPath(index);
    if (relative.isEmpty())
        return { };

    return QDir::cleanPath(libraryPathForRow(index.row()) + relative);
}

}

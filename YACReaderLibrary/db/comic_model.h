#ifndef TABLEMODEL_H
#define TABLEMODEL_H

#include "comic_item.h"
#include "comic_record.h"
#include "yacreader_global.h"

#include <QAbstractItemModel>
#include <QHash>
#include <QModelIndex>
#include <QPair>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUrl>
#include <QVariant>

#include <optional>

using namespace YACReader;

class ComicModel : public QAbstractItemModel
{
    Q_OBJECT

public:
    enum Columns {
        Number = 0,
        Title,
        FileName,
        NumPages,
        Id,
        Parent_Id,
        Path,
        Hash,
        ReadColumn,
        CurrentPage,
        Rating,
        HasBeenOpened,
        PublicationDate,
        Added,
        Type,
        LastTimeOpened,
        Series,
        Volume,
        StoryArc,
    };

    enum CalculatedColumns {
        Size = Columns::StoryArc + 1,
        State,
        // unified-library: the library of the row, shown only by the unified page
        Library,
    };

    enum Roles {
        NumberRole = Qt::UserRole + 1,
        ShortTitleWithoutNumberOrFileNameRole,
        FileNameRole,
        NumPagesRole,
        IdRole,
        Parent_IdRole,
        PathRole,
        HashRole,
        ReadColumnRole,
        CurrentPageRole,
        RatingRole,
        HasBeenOpenedRole,
        CoverPathRole,
        PublicationDateRole,
        FullTitleOrFileNameRole,
        AddedRole,
        TypeRole,
        ShowRecentRole,
        RecentRangeRole,
        SizeRole,
        SeriesRole,
        VolumeRole,
        StoryArcRole,
        KindRole,
        AvailableRole,
        LastKnownNameRole,
        ListItemIdRole,
        ListIdRole,
        FullTitleWithoutNumberOrFileNameRole,
        // unified-library: the name of the library the row came from
        LibraryNameRole,
    };

    enum Mode {
        Folder,
        Favorites,
        Reading,
        Recent,
        Label,
        ReadingList,
        SearchResult,
        SmartList,
        // history: the comics that were read, the most recently opened first
        History
    };

public:
    explicit ComicModel(QObject *parent = nullptr);
    ~ComicModel() override;

    QVariant data(const QModelIndex &index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    QModelIndex index(int row, int column,
                      const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    // unified-library: true when the model has the Library column after the calculated ones
    virtual bool showsLibraryColumn() const { return false; }
    // unified-library: the data path of the database a row is stored in, which is what every
    // write uses to pick the database. A model that mixes libraries answers per row; a
    // single-library model answers the same path for every row.
    virtual QString databasePathForRow(int row) const;
    // unified-library: true when the rows come from more than one database, so an edit
    // refreshes the written rows instead of reloading one source
    virtual bool holdsRowsOfSeveralDatabases() const { return false; }
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column, const QModelIndex &parent) const override;
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column, const QModelIndex &parent) override;
    bool canBeResorted();
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    QStringList mimeTypes() const override;

    void setupFolderModelData(unsigned long long int parentFolder, const QString &databasePath);
    void setupLabelModelData(unsigned long long int parentLabel, const QString &databasePath);
    void setupReadingListModelData(unsigned long long int parentReadingList, const QString &databasePath);
    // a search text that cannot be read gives no rows
    void setupSmartListModelData(unsigned long long int smartListId, const QString &databasePath);
    void setupFavoritesModelData(const QString &databasePath);
    void setupReadingModelData(const QString &databasePath);
    void setupRecentModelData(const QString &databasePath);
    // The history of a library, one page of it: `offset` rows in, `limit` rows shown. The
    // pages are the only thing on screen, so a page never depends on the ones before it.
    void setupHistoryModelData(const QString &databasePath, int limit, int offset);

    // Métodos de conveniencia
    // unified-library: virtual so a model that holds the rows of several libraries can
    // resolve each cover in the library of its own row
    virtual QStringList getPaths(const QString &_source);
    QList<bool> getUnavailableList() const;
    QString getComicPath(QModelIndex mi); // empty for a row without a file
    QString getCurrentPath() { return LibraryPaths::libraryRootFromPath(_databasePath); }
    // the comic of a row with a file, loaded again; nothing for a deleted comic
    // unified-library: virtual so a model that holds the rows of several libraries can
    // answer from the row instead of loading it again from one database
    virtual std::optional<ComicDB> getComic(const QModelIndex &mi);
    // from the row, without a query
    ComicRecord record(const QModelIndex &index) const;
    // nothing for a row that is not in a list
    std::optional<ListEntry> listEntry(const QModelIndex &index) const;
    QVector<YACReaderComicReadStatus> getReadList();
    // the comics of the rows that have a file, loaded again; rows without a file are skipped
    QList<ComicDB> getComics(QList<QModelIndex> list);
    // unified-library: virtual so the unified page can be browsed but not edited
    virtual bool supports(const QModelIndex &index, ComicAction action) const;
    // unified-library: the rows are the comics waiting in `trash`
    virtual bool isTrashPage() const { return false; }
    // unified-library: which sibling list the reader asks the library for
    virtual YACReader::OpenComicSource::Source comicSource() const;
    bool hasUnavailableRows() const;
    QModelIndexList supportedIndexes(const QModelIndexList &indexes, ComicAction action) const;
    // each comic_info of the rows once, loaded again, in row order
    void deleteMetadata(const QModelIndexList &indexes);
    // from the rows, without a query: the rows are as fresh as the last load
    std::optional<ComicDB> firstUnreadComic() const;
    QModelIndex getIndexFromId(quint64 id); // the first row with that file
    ComicRowId rowId(const QModelIndex &index) const;
    // an invalid index when the row is not in the model
    QModelIndex indexOf(const ComicRowId &rowId) const;
    QModelIndexList indexesOf(const QList<ComicRowId> &rowIds) const;
    QList<QModelIndex> getIndexesFromIds(const QList<qulonglong> &comicIds);
    QVector<YACReaderComicReadStatus> setComicsRead(QList<QModelIndex> list, YACReaderComicReadStatus read);
    void setComicsType(QList<QModelIndex> list, FileType type);
    ComicRowId asignNumbers(QList<QModelIndex> list, int startingNumber);
    // void remove(ComicDB * comic, int row);
    void removeInTransaction(int row);
    void reloadContinueReading();
    void reload();
    void reload(const ComicDB &comic);
    // unified-library: puts the row of `id` of `databasePath` back in sync with the database
    // after a change that does not move it, such as the reading progress the reader sends.
    // False when the rows on screen do not hold it, which is no work at all: the next load
    // of that page reads it from the database anyway.
    bool refreshRowFromDatabase(const QString &databasePath, ComicInfoId id);
    void resetComicRating(const QModelIndex &mi);
    void notifyCoverChange(const QList<ComicInfoId> &ids);
    // the rows of each placeholder show its new cover
    void notifyPlaceholderCoverChange(const QHash<PlaceholderId, std::optional<QString>> &coverKeys);

    // unified-library: virtual so a model that mixes libraries can resolve the cover per row
    Q_INVOKABLE virtual QUrl getCoverUrlPathForComicHash(const QString &hash) const;

    void addComicsToFavorites(const QList<QModelIndex> &comicsList);
    void addComicsToLabel(const QList<QModelIndex> &comicsList, qulonglong labelId);
    void addComicsToReadingList(const QList<QModelIndex> &comicsList, qulonglong readingListId);

    void deleteComicsFromFavorites(const QList<QModelIndex> &comicsList);
    void deleteComicsFromReading(const QList<QModelIndex> &comicsList);
    void deleteComicsFromSpecialList(const QList<QModelIndex> &comicsList, qulonglong specialListId);
    void deleteComicsFromLists(const QList<QModelIndex> &comicsList);
    // the missing comics of the folder; the others are skipped
    void removeMissingComicsFromFolder(const QList<QModelIndex> &comicsList);

    // unified-library: virtual so a model that mixes libraries can keep its per-row data in
    // step with the rows it drops
    virtual void deleteComicsFromModel(const QList<QModelIndex> &comicsList);

    bool isFavorite(const QModelIndex &index);

    ComicModel::Mode getMode() { return mode; }
    unsigned long long int getSourceId() { return sourceId; }

    void setShowRecent(bool visible);
    void setRecentRange(int days);

    QHash<int, QByteArray> roleNames() const override;

public slots:
    void remove(int row);
    // Drops the row from the view without touching the database: the deletion service has
    // already removed the `comic` row.
    virtual void removeRowFromModel(int row);
    void startTransaction();
    void finishTransaction();
    void updateRating(int rating, QModelIndex mi);

    void addComicsToFavorites(const QList<qulonglong> &comicIds);
    void addComicsToLabel(const QList<ComicRowId> &rows, qulonglong labelId);
    void addComicsToReadingList(const QList<ComicRowId> &rows, qulonglong readingListId);

    void setModelData(QList<ComicItem> *data, const QString &databasePath);

protected:
private:
    QHash<quint64, quint64> coverRevisions; // by comic_info id
    // the cover of a row without a file may be gone; checked once per path, cleared when the rows or a cover change
    bool coverFileExists(const QString &path) const;
    mutable QHash<QString, bool> coverFileExistence;

    QList<ComicItem> createFolderModelData(unsigned long long parentLabel, const QString &databasePath) const;
    QList<ComicItem> createLabelModelData(unsigned long long parentLabel, const QString &databasePath) const;
    QList<ComicItem> createReadingListData(unsigned long long parentReadingList, const QString &databasePath, bool &enableResorting) const;
    QList<ComicItem> createFavoritesModelData(const QString &databasePath) const;
    QList<ComicItem> createReadingModelData(const QString &databasePath) const;
    QList<ComicItem> createRecentModelData(const QString &databasePath) const;
    QList<ComicItem> createHistoryModelData(const QString &databasePath) const;
    QList<ComicItem> createSmartListModelData(unsigned long long smartListId, const QString &databasePath) const;

    void takeData(const QList<ComicItem> &data);
    void takeUpdatedData(const QList<ComicItem> &updatedData, std::function<bool(const ComicItem &, const ComicItem &)> comparator);
    // unified-library: the rows of `indexes` grouped by the database they belong to, in the
    // order their databases first appear. A single-library model always gets one group.
    QList<QPair<QString, QList<QModelIndex>>> groupByDatabase(const QList<QModelIndex> &indexes) const;
    void updateRowsOf(const QSet<ComicInfoId> &ids, const std::function<void(ComicInfo &)> &change, int firstColumn, int lastColumn, const QList<int> &roles);
    // unified-library: `databasePath` is the database of the rows that were written
    void updateRowsOf(const QSet<ComicInfoId> &ids, const QString &databasePath, const std::function<void(ComicInfo &)> &change, int firstColumn, int lastColumn, const QList<int> &roles);
    // unified-library: the rows of `ids` that belong to `databasePath` are read again and
    // replaced in memory, which is how a model that mixes libraries refreshes an edited row
    void refreshRowsFromDatabase(const QString &databasePath, const QSet<ComicInfoId> &ids);
    // one dataChanged for each run of consecutive rows; `rows` is ascending
    void emitRowRuns(const QList<int> &rows, int firstColumn, int lastColumn, const QList<int> &roles);
    QList<ComicItem> _data;

    QString _databasePath;
    QString _databaseConnection;

    bool enableResorting;
    Mode mode;
    qulonglong sourceId;
    QString localizedDate(const QString &dbDate) const;

    bool showRecent;
    qlonglong recentDays;
    // history: the page on screen, which reload() loads again
    int historyLimit = 1;
    int historyOffset = 0;

signals:
    void isEmpty();
    void favoritesChanged(const QList<qulonglong> &comicIds);
    void resortedIndexes(QList<int>);
    void newSelectedIndex(const QModelIndex &);
};

#endif

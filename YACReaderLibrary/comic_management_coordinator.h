#ifndef COMIC_MANAGEMENT_COORDINATOR_H
#define COMIC_MANAGEMENT_COORDINATOR_H

#include "comic_model.h"
#include "yacreader_global.h"

#include <QList>
#include <QModelIndex>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

class ComicFilesManager;
class ComicDB;
class ComicVineDialog;
class FolderModel;
class FolderModelProxy;
class PropertiesDialog;
class QImage;
class QProgressDialog;
class QSettings;
class QWidget;

class ComicManagementCoordinator : public QObject
{
    Q_OBJECT

public:
    using SelectionProvider = std::function<QModelIndexList()>;
    using CurrentListProvider = std::function<QModelIndex()>;
    using CurrentFolderProvider = std::function<QModelIndex()>;
    using CurrentComicProvider = std::function<QModelIndex()>;
    using ComicOpeningAllowedProvider = std::function<bool()>;
    using LibraryIdProvider = std::function<qulonglong()>;
    using LibraryPathProvider = std::function<QString()>;
    // The page of the reading history on screen: the offset of its first row and whether it
    // mixes every library. The reader is opened on the page the row was shown on, so its
    // previous and next keys walk that page.
    struct HistoryPageScope {
        int offset = 0;
        bool everyLibrary = false;
    };
    using HistoryPageProvider = std::function<std::optional<HistoryPageScope>()>;

    explicit ComicManagementCoordinator(QWidget *window,
                                        QSettings *settings,
                                        ComicModel *comicsModel,
                                        FolderModel *foldersModel,
                                        FolderModelProxy *foldersModelProxy,
                                        PropertiesDialog *propertiesDialog,
                                        ComicVineDialog *comicVineDialog,
                                        SelectionProvider selectionProvider,
                                        CurrentListProvider currentListProvider,
                                        CurrentFolderProvider currentFolderProvider,
                                        CurrentComicProvider currentComicProvider,
                                        ComicOpeningAllowedProvider comicOpeningAllowedProvider,
                                        LibraryIdProvider libraryIdProvider,
                                        LibraryPathProvider libraryPathProvider);

    bool hasCustomCoverInSelection() const;
    // one missing entry or trashed comic, or several entries of a list
    bool canMatchSelectionToLibraryComic() const;
    // the folder the comics view shows, if it shows one
    std::optional<qulonglong> shownFolderId() const;
    // unified-library: the page of every library is on screen, and maybe its search results
    bool isUnifiedPage() const;
    bool isUnifiedSearch() const;
    // the Trash page of the unified list is on screen
    bool isTrashPage() const;
    // the current Trash selection can be moved to the computer's recycle bin
    bool canRecycleSelectedComics() const;
    void setUnifiedSearchActiveProvider(std::function<bool()> provider);
    void setHistoryPageProvider(HistoryPageProvider provider);
    std::optional<qulonglong> shownReadingListId() const;

public slots:
    void copyAndImportComicsToCurrentFolder(const QList<QPair<QString, QString>> &comics);
    void moveAndImportComicsToCurrentFolder(const QList<QPair<QString, QString>> &comics);
    void copyAndImportComicsToFolder(const QList<QPair<QString, QString>> &comics, const QModelIndex &folder);
    void moveAndImportComicsToFolder(const QList<QPair<QString, QString>> &comics, const QModelIndex &folder);
    void addSelectedComicsToFavorites();
    void addSelectedComicsToLabel(qulonglong labelId);
    void openCurrentComic();
    void openComic(const ComicDB &comic, ComicModel::Mode mode);
    // compare: the two selected comics, side by side in one reader window
    void compareSelectedComics();
    // page-edit: the same two-file check, but the reader opens the pair window
    // that walks a copy against its original instead of the generic comparison.
    void compareSelectedCutCopies();
    // unified-library: the same comic, with the order of its own library or of the search
    void openCurrentComicWithinLibrary();
    void openCurrentComicWithinSearch();
    void showCurrentComicInLibrary();
    void openContainingFolderOfCurrentComic();
    void showComicVineScraper();
    void trackMissingIssues(qulonglong folderId);
    void trackMissingIssuesInReadingList(qulonglong readingListId);
    void showProperties();
    void setSelectedComicsRead();
    void setSelectedComicsUnread();
    void setSelectedComicsType(YACReader::FileType type);
    void resetSelectedComicRatings();
    void assignNumbers();
    void deleteMetadataFromSelectedComics();
    void deleteSelectedComics();
    // Trash page: the comics waiting in `trash` can be restored, sent to the computer's
    // recycle bin, or erased for good
    void restoreSelectedComics();
    void recycleSelectedComics();
    void permanentlyDeleteSelectedComics();
    void saveSelectedCoversTo();
    void setCustomCover(const ComicRowId &row, const QString &imagePath);
    void resetSelectedCustomCovers();
    void matchSelectedToLibraryComic();

    void setComicRead(qulonglong libraryId, const ComicDB &comic);
    void setComicUnread(qulonglong libraryId, const ComicDB &comic);

signals:
    void importRequested(qulonglong destinationFolderId);
    // unified-library: the opened mark was written, so the unified order is older than the
    // library without any of its sort keys having changed
    void comicMarkedAsOpened(quint64 libraryId);
    // unified-library: the window leaves the unified list and shows this folder
    void showInLibraryRequested(const QString &libraryPath, qulonglong folderId);
    void currentComicViewUpdateRequested();
    void currentSourceRefreshStarted();
    void currentSourceRefreshAccepted();
    void currentSourceRefreshCancelled();
    void comicNumbersAssigned(const ComicRowId &firstRow);
    void comicDeletionFinished();
    // the comics waiting in `trash` changed: the Trash page has to be read again
    void trashChanged();
    // A comic whose file is not on disk asked for a repair. The window owns the
    // scan, as it owns every other update; this coordinator only names the target.
    void repairFolderRequested(const QString &libraryPath, qulonglong folderId);
    void repairLibraryRequested(const QString &libraryPath);
    void rootContinueReadingReloadRequested();

private:
    struct SourceContext {
        QString libraryPath;
        int mode;
        qulonglong sourceId;
    };

    // entryId: the reading list entry of the opened row, 0 if none
    void startReader(const ComicDB &comic, ComicModel::Mode mode, qulonglong entryId,
                     std::optional<YACReader::OpenComicSource::Source> sourceOverride = std::nullopt);
    void openCurrentComicWithSource(YACReader::OpenComicSource::Source source);
    // on success, adds the new cover key of the placeholder to `changedCovers`
    bool changePlaceholderCover(const Placeholder &placeholder, const QImage &cover, QHash<PlaceholderId, std::optional<QString>> &changedCovers);
    void matchSelectedEntriesToLibraryComics(const QModelIndexList &selection);
    QProgressDialog *newProgressDialog(const QString &label, int maximum);
    void copyAndImportComics(const QList<QPair<QString, QString>> &comics,
                             const QModelIndex &destinationFolder,
                             const QString &libraryPath);
    void moveAndImportComics(const QList<QPair<QString, QString>> &comics,
                             const QModelIndex &destinationFolder,
                             const QString &libraryPath);
    void processComicFiles(ComicFilesManager *comicFilesManager, QProgressDialog *progressDialog);
    // the selected rows that support the action
    QList<ComicRowId> selectedRowIds(ComicAction action) const;
    SourceContext currentSource() const;
    // empty when the source changed or a row is no longer in the model
    QModelIndexList indexesForRows(const QList<ComicRowId> &rowIds, const SourceContext &source) const;
    bool isCurrentSource(const SourceContext &source) const;
    // the library root of a row: a unified page mixes libraries, a folder has only one
    QString libraryPathForIndex(const QModelIndex &index) const;
    // the absolute paths of the files of `indexes`, each in its own library: a
    // Trash page row's `file.path` is its `storedPath`, relative to its library root
    QStringList trashComicPathsForIndexes(const QModelIndexList &indexes) const;
    // the files of `rowIds` are deleted from the disk; the missing comics of `missingRowIds` are removed from the folder
    void deleteComicsFromDisk(const QList<ComicRowId> &rowIds, const QList<ComicRowId> &missingRowIds, const SourceContext &source);
    // unified-library: the same deletion, each row in the library it came from
    void deleteSelectedComicsOnUnifiedPage();
    // the question a deletion of missing comics asks, once for a folder and once for the page
    bool confirmMissingComicsRemoval() const;
    void deleteComicsFromList(const QList<ComicRowId> &rowIds, const SourceContext &source, int listType, qulonglong listId);
    void finishComicDeletion();

    QWidget *window;
    QSettings *settings;
    ComicModel *comicsModel;
    FolderModel *foldersModel;
    FolderModelProxy *foldersModelProxy;
    PropertiesDialog *propertiesDialog;
    ComicVineDialog *comicVineDialog;
    SelectionProvider selectionProvider;
    CurrentListProvider currentListProvider;
    CurrentFolderProvider currentFolderProvider;
    CurrentComicProvider currentComicProvider;
    ComicOpeningAllowedProvider comicOpeningAllowedProvider;
    LibraryIdProvider libraryIdProvider;
    LibraryPathProvider libraryPathProvider;
    std::function<bool()> unifiedSearchActiveProvider;
    HistoryPageProvider historyPageProvider;
    bool comicDeletionFailed { false };
};

#endif // COMIC_MANAGEMENT_COORDINATOR_H

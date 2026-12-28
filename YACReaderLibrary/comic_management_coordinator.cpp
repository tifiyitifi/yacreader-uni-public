#include "comic_management_coordinator.h"

#include "api_key_dialog.h"
#include "cbl_import_dialog.h"
#include "cbl_match_comic_dialog.h"
#include "comic_files_manager.h"
#include "comic_vine_dialog.h"
#include "comics_remover.h"
#include "cover_utils.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "delete_warning.h"
#include "folder.h"
#include "folder_model.h"
#include "initial_comic_info_extractor.h"
#include "library_comic_match.h"
#include "library_comic_opener.h"
#include "missing_comic_dialog.h"
#include "missing_comic_state.h"
#include "placeholder_cover.h"
#include "properties_dialog.h"
#include "reading_list.h"
#include "reading_list_model.h"
#include "staged_cover.h"
#include "tracked_issues.h"
#include "unified_comic_model.h"
#include "yacreader_global_gui.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHash>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QSettings>
#include <QStandardPaths>
#include <QTextEdit>
#include <QThread>
#include <QWidget>
#include <QsLog.h>

#include <algorithm>
#include <utility>

namespace {
bool focusIsTextInput()
{
    const auto *focus = QApplication::focusWidget();
    return qobject_cast<const QLineEdit *>(focus) != nullptr || qobject_cast<const QTextEdit *>(focus) != nullptr || qobject_cast<const QPlainTextEdit *>(focus) != nullptr;
}

// The path the reader or the third-party reader is given. A comic path in the
// database starts with '/', but a row written by hand or by an import may not.
QString absoluteComicPath(const QString &libraryPath, const QString &relativePath)
{
    const QString path = QDir::fromNativeSeparators(relativePath);
    if (libraryPath.isEmpty())
        return QDir::cleanPath(path);

    return QDir::cleanPath(libraryPath + (path.startsWith(QLatin1Char('/')) ? path : QLatin1Char('/') + path));
}

template<class Remover>
void moveAndConnectRemoverToThread(Remover *remover, QThread *thread)
{
    Q_ASSERT(remover);
    Q_ASSERT(thread);
    remover->moveToThread(thread);
    QObject::connect(thread, &QThread::started, remover, &Remover::process);
    QObject::connect(remover, &Remover::finished, remover, &QObject::deleteLater);
    QObject::connect(remover, &Remover::finished, thread, &QThread::quit);
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
}
}

ComicManagementCoordinator::ComicManagementCoordinator(QWidget *window,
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
                                                       LibraryPathProvider libraryPathProvider)
    : QObject(window), window(window), settings(settings), comicsModel(comicsModel), foldersModel(foldersModel), foldersModelProxy(foldersModelProxy), propertiesDialog(propertiesDialog), comicVineDialog(comicVineDialog), selectionProvider(std::move(selectionProvider)), currentListProvider(std::move(currentListProvider)), currentFolderProvider(std::move(currentFolderProvider)), currentComicProvider(std::move(currentComicProvider)), comicOpeningAllowedProvider(std::move(comicOpeningAllowedProvider)), libraryIdProvider(std::move(libraryIdProvider)), libraryPathProvider(std::move(libraryPathProvider))
{
    connect(propertiesDialog, &PropertiesDialog::coverChangedSignal, comicsModel, &ComicModel::notifyCoverChange);
    connect(propertiesDialog, &PropertiesDialog::placeholderCoverChanged, comicsModel, &ComicModel::notifyPlaceholderCoverChange);
    connect(propertiesDialog, &QDialog::accepted, this, &ComicManagementCoordinator::currentSourceRefreshAccepted);
    connect(propertiesDialog, &QDialog::rejected, this, &ComicManagementCoordinator::currentSourceRefreshCancelled);
    connect(comicVineDialog, &QDialog::accepted, this, &ComicManagementCoordinator::currentSourceRefreshAccepted, Qt::QueuedConnection);
    connect(comicVineDialog, &QDialog::rejected, this, &ComicManagementCoordinator::currentSourceRefreshCancelled);
}

void ComicManagementCoordinator::copyAndImportComicsToCurrentFolder(const QList<QPair<QString, QString>> &comics)
{
    copyAndImportComics(comics, currentFolderProvider(), libraryPathProvider());
}

void ComicManagementCoordinator::moveAndImportComicsToCurrentFolder(const QList<QPair<QString, QString>> &comics)
{
    moveAndImportComics(comics, currentFolderProvider(), libraryPathProvider());
}

void ComicManagementCoordinator::copyAndImportComicsToFolder(const QList<QPair<QString, QString>> &comics, const QModelIndex &folder)
{
    const auto destinationFolder = foldersModelProxy->mapToSource(folder);
    if (destinationFolder.isValid())
        copyAndImportComics(comics, destinationFolder, libraryPathProvider());
}

void ComicManagementCoordinator::moveAndImportComicsToFolder(const QList<QPair<QString, QString>> &comics, const QModelIndex &folder)
{
    const auto destinationFolder = foldersModelProxy->mapToSource(folder);
    if (destinationFolder.isValid())
        moveAndImportComics(comics, destinationFolder, libraryPathProvider());
}

void ComicManagementCoordinator::addSelectedComicsToFavorites()
{
    comicsModel->addComicsToFavorites(comicsModel->supportedIndexes(selectionProvider(), ComicAction::AddToFavorites));
}

void ComicManagementCoordinator::addSelectedComicsToLabel(qulonglong labelId)
{
    comicsModel->addComicsToLabel(comicsModel->supportedIndexes(selectionProvider(), ComicAction::AddToList), labelId);
}

void ComicManagementCoordinator::openCurrentComic()
{
    if (!comicOpeningAllowedProvider())
        return;

    const auto currentComic = currentComicProvider();
    if (!comicsModel->supports(currentComic, ComicAction::Open))
        return;

    const auto comic = comicsModel->getComic(currentComic);
    if (!comic)
        return;

    const auto rowId = comicsModel->rowId(currentComic);
    const auto entry = std::get_if<ListItemId>(&rowId);
    startReader(*comic, comicsModel->getMode(), entry != nullptr && entry->listKind == ListKind::ReadingList ? entry->id : 0);
}

void ComicManagementCoordinator::openComic(const ComicDB &comic, ComicModel::Mode mode)
{
    startReader(comic, mode, 0);
}

void ComicManagementCoordinator::compareSelectedComics()
{
    // compare: exactly two comics, opened side by side by the reader. The window only enables
    // the action with that selection, and the check is repeated here because the selection
    // can change between the menu being built and the entry being clicked.
    const auto selection = selectionProvider();
    if (selection.size() != 2)
        return;

    const auto left = comicsModel->getComic(selection.at(0));
    const auto right = comicsModel->getComic(selection.at(1));
    if (!left || !right)
        return;

    // The two comics are launched with the library of their own row: a unified page mixes
    // libraries, and a comic path is relative to the root it came from. Outside that page
    // both rows belong to the one library the view shows.
    QString leftRoot = libraryPathProvider();
    QString rightRoot = leftRoot;
    qulonglong leftId = libraryIdProvider();
    qulonglong rightId = leftId;

    if (const auto *unified = qobject_cast<const UnifiedLibrary::UnifiedComicModel *>(comicsModel);
        unified != nullptr && unified->isUnifiedPage()) {
        leftRoot = unified->libraryPathForRow(selection.at(0).row());
        rightRoot = unified->libraryPathForRow(selection.at(1).row());
        leftId = unified->libraryIdForRow(selection.at(0).row());
        rightId = unified->libraryIdForRow(selection.at(1).row());
    }

    if (leftRoot.isEmpty() || rightRoot.isEmpty())
        return;

    if (!YACReader::openComicPair(*left, leftId, leftRoot, *right, rightId, rightRoot)) {
#ifdef Q_OS_WIN
        QMessageBox::critical(window, tr("YACReader not found"), tr("YACReader not found. YACReader should be installed in the same folder as YACReaderLibrary."));
#else
        QMessageBox::critical(window, tr("YACReader not found"), tr("YACReader not found. There might be a problem with your YACReader installation."));
#endif
    }
}

void ComicManagementCoordinator::compareSelectedCutCopies()
{
    const auto selection = selectionProvider();
    if (selection.size() != 2)
        return;

    const auto left = comicsModel->getComic(selection.at(0));
    const auto right = comicsModel->getComic(selection.at(1));
    if (!left || !right || left->file.path.isEmpty() || right->file.path.isEmpty())
        return;

    QString leftRoot = libraryPathProvider();
    QString rightRoot = leftRoot;
    qulonglong leftId = libraryIdProvider();

    if (const auto *unified = qobject_cast<const UnifiedLibrary::UnifiedComicModel *>(comicsModel);
        unified != nullptr && unified->isUnifiedPage()) {
        leftRoot = unified->libraryPathForRow(selection.at(0).row());
        rightRoot = unified->libraryPathForRow(selection.at(1).row());
        leftId = unified->libraryIdForRow(selection.at(0).row());
    }

    if (leftRoot.isEmpty() || rightRoot.isEmpty())
        return;

    const auto absolutePath = [](const QString &root, const ComicDB &comic) {
        const QString path = comic.file.path;
        return QDir::cleanPath(root + (path.startsWith(QLatin1Char('/')) ? path : QLatin1String("/") + path));
    };

    if (!YACReader::openCutComparePair(*left, leftId, leftRoot, absolutePath(rightRoot, *right))) {
#ifdef Q_OS_WIN
        QMessageBox::critical(window, tr("YACReader not found"), tr("YACReader not found. YACReader should be installed in the same folder as YACReaderLibrary."));
#else
        QMessageBox::critical(window, tr("YACReader not found"), tr("YACReader not found. There might be a problem with your YACReader installation."));
#endif
    }
}

void ComicManagementCoordinator::openCurrentComicWithinLibrary()
{
    openCurrentComicWithSource(YACReader::OpenComicSource::Folder);
}

void ComicManagementCoordinator::openCurrentComicWithinSearch()
{
    openCurrentComicWithSource(YACReader::OpenComicSource::UnifiedSearch);
}

void ComicManagementCoordinator::openCurrentComicWithSource(YACReader::OpenComicSource::Source source)
{
    if (!comicOpeningAllowedProvider())
        return;

    const auto currentComic = currentComicProvider();
    if (!comicsModel->supports(currentComic, ComicAction::Open))
        return;

    const auto comic = comicsModel->getComic(currentComic);
    if (!comic)
        return;

    const auto rowId = comicsModel->rowId(currentComic);
    const auto entry = std::get_if<ListItemId>(&rowId);
    startReader(*comic, comicsModel->getMode(), entry != nullptr && entry->listKind == ListKind::ReadingList ? entry->id : 0, source);
}

void ComicManagementCoordinator::showCurrentComicInLibrary()
{
    const auto currentComic = currentComicProvider();
    if (!comicsModel->supports(currentComic, ComicAction::ShowInLibrary))
        return;

    qulonglong folderId = 0;
    if (const auto comic = comicsModel->getComic(currentComic)) {
        folderId = comic->file.folderId.value();
    } else if (const auto *unified = qobject_cast<const UnifiedLibrary::UnifiedComicModel *>(comicsModel)) {
        // A placeholder has no file, but the page still knows the folder it is expected in.
        folderId = unified->folderIdForRow(currentComic.row());
    }

    if (folderId == 0)
        return;

    // The path provider answers with the library of the row while the unified page is on
    // screen, so this is the library the comic belongs to.
    emit showInLibraryRequested(libraryPathProvider(), folderId);
}

bool ComicManagementCoordinator::isUnifiedPage() const
{
    const auto *unified = qobject_cast<const UnifiedLibrary::UnifiedComicModel *>(comicsModel);
    return unified != nullptr && unified->isUnifiedPage();
}

bool ComicManagementCoordinator::isUnifiedSearch() const
{
    return unifiedSearchActiveProvider && unifiedSearchActiveProvider();
}

bool ComicManagementCoordinator::isTrashPage() const
{
    return comicsModel != nullptr && comicsModel->isTrashPage();
}

bool ComicManagementCoordinator::canRecycleSelectedComics() const
{
    return isTrashPage() && !comicsModel->supportedIndexes(selectionProvider(), ComicAction::Recycle).isEmpty();
}

QString ComicManagementCoordinator::libraryPathForIndex(const QModelIndex &index) const
{
    if (const auto *unified = qobject_cast<const UnifiedLibrary::UnifiedComicModel *>(comicsModel))
        return unified->libraryPathForRow(index.row());

    return libraryPathProvider();
}

QStringList ComicManagementCoordinator::trashComicPathsForIndexes(const QModelIndexList &indexes) const
{
    QStringList paths;
    paths.reserve(indexes.size());
    for (const auto &index : std::as_const(indexes)) {
        const auto comic = comicsModel->getComic(index);
        if (!comic || comic->file.path.isEmpty())
            continue;

        const auto libraryPath = libraryPathForIndex(index);
        if (libraryPath.isEmpty())
            continue;

        paths.append(absoluteComicPath(libraryPath, comic->file.path));
    }
    return paths;
}

void ComicManagementCoordinator::setUnifiedSearchActiveProvider(std::function<bool()> provider)
{
    unifiedSearchActiveProvider = std::move(provider);
}

void ComicManagementCoordinator::setHistoryPageProvider(HistoryPageProvider provider)
{
    historyPageProvider = std::move(provider);
}

void ComicManagementCoordinator::startReader(const ComicDB &comic, ComicModel::Mode mode, qulonglong entryId,
                                             std::optional<YACReader::OpenComicSource::Source> sourceOverride)
{
    const auto source = sourceOverride.value_or(comicsModel->comicSource());
    const auto libraryId = libraryIdProvider();
    const auto libraryPath = libraryPathProvider();
    const auto thirdPartyReaderCommand = settings->value(THIRD_PARTY_READER_COMMAND, "").toString();
    const auto absolutePath = absoluteComicPath(libraryPath, comic.file.path);

    // The database is a cache of the disk. A row whose file is gone is not opened: the reader
    // would show an empty window, and marking it opened would move the reading history for a
    // book nobody read. The check is read-only and repeats on every click, so a file that only
    // went away for a while opens again when it comes back.
    if (!libraryPath.isEmpty() && !comic.file.path.isEmpty()) {
        const auto state = MissingFiles::classifyPath(libraryPath, comic.file.path);
        if (state != MissingFiles::PathState::Present) {
            switch (MissingFiles::ask(window, absolutePath, libraryPath, state)) {
            case MissingFiles::Action::UpdateFolder:
                emit repairFolderRequested(libraryPath, comic.file.folderId.value());
                break;
            case MissingFiles::Action::UpdateLibrary:
                emit repairLibraryRequested(libraryPath);
                break;
            case MissingFiles::Action::None:
                break;
            }
            return;
        }
    }

    // Opening a comic is what puts it in the reading history. The reader reports its progress
    // when it closes or moves on, but that is not enough: it can crash, and a third-party
    // reader never reports anything, so the history would be missing those comics entirely.
    // The row on screen is refreshed in place to show the "opened" mark without reloading.
    const auto databasePath = libraryPath.isEmpty() ? QString() : YACReader::LibraryPaths::libraryDataPath(libraryPath);
    const auto markAsOpened = [this, &databasePath, &comic, libraryId] {
        if (databasePath.isEmpty() || comic.info.id.value() == 0)
            return;
        DBHelper::markComicAsOpened(databasePath, comic.file.id);
        if (comicsModel != nullptr)
            comicsModel->refreshRowFromDatabase(databasePath, comic.info.id);
        // The page is now older than the file. The write only touched the opened mark, which
        // is not a sort key, so the window can accept it instead of rebuilding the order.
        emit comicMarkedAsOpened(libraryId);
    };

    if (thirdPartyReaderCommand.isEmpty()) {
        auto openSource = OpenComicSource { source, comicsModel->getSourceId(), mode == ComicModel::ReadingList ? entryId : 0 };
        // A comic opened from a page of the history is read with that page, not with the first
        // one: the reader's previous and next keys move through the rows it was shown.
        if (openSource.source == OpenComicSource::History && historyPageProvider) {
            if (const auto scope = historyPageProvider()) {
                openSource.historyOffset = scope->offset;
                openSource.historyEveryLibrary = scope->everyLibrary;
            }
        }
        const auto yacreaderFound = YACReader::openComic(comic, libraryId, libraryPath, openSource);
        if (!yacreaderFound) {
#ifdef Q_OS_WIN
            QMessageBox::critical(window, tr("YACReader not found"), tr("YACReader not found. YACReader should be installed in the same folder as YACReaderLibrary."));
#else
            QMessageBox::critical(window, tr("YACReader not found"), tr("YACReader not found. There might be a problem with your YACReader installation."));
#endif
            return;
        }

        markAsOpened();
        return;
    }

    if (YACReader::openComicInThirdPartyApp(thirdPartyReaderCommand, absolutePath)) {
        markAsOpened();
        return;
    }

    QMessageBox::critical(window, tr("Error"), tr("Error opening comic with third party reader."));
}

void ComicManagementCoordinator::openContainingFolderOfCurrentComic()
{
    const auto currentComic = currentComicProvider();
    if (!comicsModel->supports(currentComic, ComicAction::OpenContainingFolder))
        return;

    const auto paths = trashComicPathsForIndexes({ currentComic });
    if (!paths.isEmpty())
        YACReader::revealInFileManager(paths.constFirst());
    else
        YACReader::revealInFileManager(QDir::cleanPath(libraryPathProvider() + comicsModel->getComicPath(currentComic)));
}

void ComicManagementCoordinator::showComicVineScraper()
{
    QSettings comicVineSettings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat); // TODO unificar la creación del fichero de config con el servidor
    comicVineSettings.beginGroup("ComicVine");

    if (!comicVineSettings.contains(COMIC_VINE_API_KEY)) {
        ApiKeyDialog dialog;
        dialog.exec();
    }

    if (!comicVineSettings.contains(COMIC_VINE_API_KEY))
        return;

    QList<ComicRecord> comics;
    for (const auto &index : comicsModel->supportedIndexes(selectionProvider(), ComicAction::SearchComicVine))
        comics.append(comicsModel->record(index));
    if (comics.isEmpty())
        return;

    comicVineDialog->databasePath = foldersModel->getDatabase();
    comicVineDialog->basePath = libraryPathProvider();
    comicVineDialog->folderId = comicsModel->getMode() == ComicModel::Folder ? std::optional(FolderId(comicsModel->getSourceId())) : std::nullopt;
    comicVineDialog->setComics(comics);

    emit currentSourceRefreshStarted();
    comicVineDialog->show();
}

void ComicManagementCoordinator::copyAndImportComics(const QList<QPair<QString, QString>> &comics,
                                                     const QModelIndex &destinationFolder,
                                                     const QString &libraryPath)
{
    if (comics.isEmpty())
        return;

    const auto destinationPath = QDir::cleanPath(libraryPath + foldersModel->getFolderPath(destinationFolder));
    const auto destinationFolderId = destinationFolder.data(FolderModel::IdRole).toULongLong();
    QLOG_DEBUG() << "Copying comics to" << destinationPath;
    auto progressDialog = newProgressDialog(QCoreApplication::translate("LibraryWindow", "Copying comics..."), comics.size());
    auto comicFilesManager = new ComicFilesManager;
    comicFilesManager->copyComicsTo(comics, destinationPath, destinationFolderId);
    processComicFiles(comicFilesManager, progressDialog);
}

void ComicManagementCoordinator::moveAndImportComics(const QList<QPair<QString, QString>> &comics,
                                                     const QModelIndex &destinationFolder,
                                                     const QString &libraryPath)
{
    if (comics.isEmpty())
        return;

    const auto destinationPath = QDir::cleanPath(libraryPath + foldersModel->getFolderPath(destinationFolder));
    const auto destinationFolderId = destinationFolder.data(FolderModel::IdRole).toULongLong();
    QLOG_DEBUG() << "Moving comics to" << destinationPath;
    auto progressDialog = newProgressDialog(QCoreApplication::translate("LibraryWindow", "Moving comics..."), comics.size());
    auto comicFilesManager = new ComicFilesManager;
    comicFilesManager->moveComicsTo(comics, destinationPath, destinationFolderId);
    processComicFiles(comicFilesManager, progressDialog);
}

void ComicManagementCoordinator::showProperties()
{
    const auto indexList = comicsModel->supportedIndexes(selectionProvider(), ComicAction::EditMetadata);
    if (indexList.isEmpty())
        return;

    propertiesDialog->databasePath = foldersModel->getDatabase();
    propertiesDialog->basePath = libraryPathProvider();

    if (indexList.length() > 1) {
        QList<ComicRecord> records;
        for (const auto &index : indexList)
            records.append(comicsModel->record(index));
        propertiesDialog->setComics(records);
    } else {
        // sequential editing goes through the rows that can be edited, in view order
        QList<ComicRecord> records;
        int start = 0;
        for (int row = 0; row < comicsModel->rowCount(); row++) {
            const auto index = comicsModel->index(row, 0);
            if (!comicsModel->supports(index, ComicAction::EditMetadata))
                continue;
            if (row == indexList.constFirst().row())
                start = records.size();
            records.append(comicsModel->record(index));
        }
        if (!propertiesDialog->setComicsForSequentialEditing(start, records))
            return;
    }

    emit currentSourceRefreshStarted();
    propertiesDialog->show();
}

std::optional<qulonglong> ComicManagementCoordinator::shownFolderId() const
{
    if (comicsModel->getMode() != ComicModel::Folder)
        return std::nullopt;
    return comicsModel->getSourceId();
}

void ComicManagementCoordinator::trackMissingIssues(qulonglong folderId)
{
    const auto dataPath = foldersModel->getDatabase();
    std::optional<Folder> folder;
    std::optional<QStringList> numbers;
    DescriptiveComicMetadata run;
    QString connectionName = "";
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        folder = DBHelper::loadFolder(folderId, db);
        numbers = folderIssueNumbers(FolderId(folderId), db);
        run = folderRunMetadata(FolderId(folderId), db);
        connectionName = db.connectionName();
    }
    QSqlDatabase::removeDatabase(connectionName);
    if (!folder || !numbers)
        return;

    propertiesDialog->databasePath = dataPath;
    propertiesDialog->basePath = libraryPathProvider();
    propertiesDialog->setTrackMissingIssues(FolderId(folderId), folder->name, run, *numbers);

    emit currentSourceRefreshStarted();
    propertiesDialog->show();
}

std::optional<qulonglong> ComicManagementCoordinator::shownReadingListId() const
{
    if (comicsModel->getMode() != ComicModel::ReadingList)
        return std::nullopt;
    return comicsModel->getSourceId();
}

void ComicManagementCoordinator::trackMissingIssuesInReadingList(qulonglong readingListId)
{
    const auto dataPath = foldersModel->getDatabase();
    std::optional<ReadingList> list;
    QString connectionName = "";
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        list = DBHelper::loadReadingList(ReadingListId(readingListId), db);
        connectionName = db.connectionName();
    }
    QSqlDatabase::removeDatabase(connectionName);
    if (!list)
        return;

    propertiesDialog->databasePath = dataPath;
    propertiesDialog->basePath = libraryPathProvider();
    propertiesDialog->setTrackMissingIssues(list->id, list->name);

    emit currentSourceRefreshStarted();
    propertiesDialog->show();
}

void ComicManagementCoordinator::setSelectedComicsRead()
{
    comicsModel->setComicsRead(comicsModel->supportedIndexes(selectionProvider(), ComicAction::SetReadState), YACReader::Read);
    emit currentComicViewUpdateRequested();
}

void ComicManagementCoordinator::setSelectedComicsUnread()
{
    comicsModel->setComicsRead(comicsModel->supportedIndexes(selectionProvider(), ComicAction::SetReadState), YACReader::Unread);
    emit currentComicViewUpdateRequested();
}

void ComicManagementCoordinator::setComicRead(qulonglong libraryId, const ComicDB &comic)
{
    auto info = comic.info;
    info.read = true;
    DBHelper::update(libraryId, info);
    emit rootContinueReadingReloadRequested();
}

void ComicManagementCoordinator::setComicUnread(qulonglong libraryId, const ComicDB &comic)
{
    auto info = comic.info;
    info.read = false;
    info.currentPage = 1;
    info.hasBeenOpened = false;
    info.lastTimeOpened = QVariant();
    DBHelper::update(libraryId, info);
    emit rootContinueReadingReloadRequested();
}

void ComicManagementCoordinator::setSelectedComicsType(YACReader::FileType type)
{
    comicsModel->setComicsType(comicsModel->supportedIndexes(selectionProvider(), ComicAction::SetType), type);
}

void ComicManagementCoordinator::resetSelectedComicRatings()
{
    const auto indexList = comicsModel->supportedIndexes(selectionProvider(), ComicAction::SetReadState);
    comicsModel->startTransaction();
    for (const auto &index : indexList)
        comicsModel->resetComicRating(index);
    comicsModel->finishTransaction();
}

void ComicManagementCoordinator::assignNumbers()
{
    const auto selectedIds = selectedRowIds(ComicAction::AssignNumbers);
    if (selectedIds.isEmpty())
        return;

    const auto source = currentSource();
    const auto initialIndexes = indexesForRows(selectedIds, source);
    if (initialIndexes.isEmpty())
        return;

    int startingNumber = initialIndexes.constFirst().row() + 1;
    if (initialIndexes.count() > 1) {
        bool accepted;
        startingNumber = QInputDialog::getInt(window,
                                              QCoreApplication::translate("LibraryWindow", "Assign comics numbers"),
                                              QCoreApplication::translate("LibraryWindow", "Assign numbers starting at:"),
                                              startingNumber,
                                              0,
                                              2147483647,
                                              1,
                                              &accepted);
        if (!accepted)
            return;
    }

    const auto indexList = indexesForRows(selectedIds, source);
    if (indexList.isEmpty())
        return;

    emit comicNumbersAssigned(comicsModel->asignNumbers(indexList, startingNumber));
}

void ComicManagementCoordinator::deleteMetadataFromSelectedComics()
{
    const auto indexes = comicsModel->supportedIndexes(selectionProvider(), ComicAction::DeleteMetadata);
    if (indexes.isEmpty())
        return;

    comicsModel->deleteMetadata(indexes);
}

void ComicManagementCoordinator::deleteSelectedComics()
{
    // `Delete` also erases text. The shortcut belongs to the window, so the focused line edit
    // has to keep it.
    if (focusIsTextInput())
        return;

    // A deleted comic is only waiting: the only deletion left is the permanent one.
    if (isTrashPage()) {
        YACReader::showTrashComicWarning(window, trashComicPathsForIndexes(selectionProvider()));
        return;
    }

    // unified-library: a row of the page belongs to the library it came from, and the page
    // mixes them, so the files and the missing entries are not the ones of a single folder
    if (isUnifiedPage()) {
        deleteSelectedComicsOnUnifiedPage();
        return;
    }

    // a smart list has no entries, so its comics are deleted from the disk like the comics of a folder
    const auto listIndex = currentListProvider();
    const auto listType = listIndex.data(ReadingListModel::TypeListsRole).toInt();
    // a folder of lists shows no comics
    if (listIndex.isValid() && (listType == ReadingListModel::ReadingListFolder || listType == ReadingListModel::SmartListFolder))
        return;
    const bool fromList = listIndex.isValid() && listType != ReadingListModel::SmartList;
    const auto source = currentSource();
    if (fromList) {
        const auto rowIds = selectedRowIds(ComicAction::RemoveFromList);
        if (!rowIds.isEmpty())
            deleteComicsFromList(rowIds,
                                 source,
                                 listIndex.data(ReadingListModel::TypeListsRole).toInt(),
                                 listIndex.data(ReadingListModel::IDRole).toULongLong());
        return;
    }

    const auto fileRowIds = selectedRowIds(ComicAction::ChangeFile);
    const auto missingRowIds = selectedRowIds(ComicAction::RemoveFromFolder);
    if (!fileRowIds.isEmpty() || !missingRowIds.isEmpty())
        deleteComicsFromDisk(fileRowIds, missingRowIds, source);
}

// unified-library: the page lists the comics of every library, so a row is deleted in the
// library of its own row: its file goes to the trash of that library (or to the recycle bin)
// and its missing entries are removed from the folder they belong to.
void ComicManagementCoordinator::deleteSelectedComicsOnUnifiedPage()
{
    const auto selection = selectionProvider();
    const auto fileIndexes = comicsModel->supportedIndexes(selection, ComicAction::ChangeFile);
    const auto missingIndexes = comicsModel->supportedIndexes(selection, ComicAction::RemoveFromFolder);
    if (fileIndexes.isEmpty() && missingIndexes.isEmpty())
        return;

    auto preferences = YACReader::deletePreferences();

    // Only missing comics: the same question a folder asks, and nothing is moved.
    if (fileIndexes.isEmpty()) {
        if (!confirmMissingComicsRemoval())
            return;

        comicsModel->removeMissingComicsFromFolder(missingIndexes);
        emit comicDeletionFinished();
        return;
    }

    if (!YACReader::confirmComicDeletion(window, preferences))
        return;

    // The rows of the files are remembered before the placeholders go: removing those rows
    // moves the ones below them, and a row id only means something inside its own library.
    // A comic can also be listed in more than one folder, so each id is used once.
    QHash<QString, QList<ComicRowId>> wantedFiles;
    for (const auto &index : std::as_const(fileIndexes))
        wantedFiles[libraryPathForIndex(index)].append(comicsModel->rowId(index));

    if (!missingIndexes.isEmpty())
        comicsModel->removeMissingComicsFromFolder(missingIndexes);

    QModelIndexList rows;
    QList<qulonglong> comicIds;
    QList<QString> libraryPaths;
    rows.reserve(fileIndexes.size());
    for (int row = 0; row < comicsModel->rowCount(); ++row) {
        const auto index = comicsModel->index(row, 0);
        const auto libraryPath = libraryPathForIndex(index);
        const auto wanted = wantedFiles.find(libraryPath);
        if (libraryPath.isEmpty() || wanted == wantedFiles.end() || !wanted->removeOne(comicsModel->rowId(index)))
            continue;

        const auto comic = comicsModel->getComic(index);
        if (!comic)
            continue;

        rows.append(index);
        comicIds.append(comic->file.id.value());
        libraryPaths.append(libraryPath);
    }

    if (rows.isEmpty()) {
        emit comicDeletionFinished();
        return;
    }

    auto remover = new ComicsRemover(rows, comicIds, libraryPaths, 0, preferences.policy);
    auto thread = new QThread(this);
    moveAndConnectRemoverToThread(remover, thread);

    comicDeletionFailed = false;

    connect(remover, &ComicsRemover::remove, comicsModel, &ComicModel::removeRowFromModel);
    connect(remover, &ComicsRemover::removeError, this, [this] { comicDeletionFailed = true; });
    connect(remover, &ComicsRemover::finished, this, &ComicManagementCoordinator::finishComicDeletion);

    thread->start();
}

bool ComicManagementCoordinator::confirmMissingComicsRemoval() const
{
    const auto question = QCoreApplication::translate("LibraryWindow", "The selected missing comics will be removed from this folder. Are you sure?");
    const auto answer = QMessageBox::question(window,
                                              QCoreApplication::translate("LibraryWindow", "Delete comics"),
                                              question,
                                              QMessageBox::Yes,
                                              QMessageBox::No);
    return answer == QMessageBox::Yes;
}

void ComicManagementCoordinator::restoreSelectedComics()
{
    if (!isTrashPage())
        return;

    const auto selection = comicsModel->supportedIndexes(selectionProvider(), ComicAction::Restore);
    if (selection.isEmpty())
        return;

    QHash<QString, QList<qulonglong>> idsByLibrary;
    for (const auto &index : selection) {
        const auto comic = comicsModel->getComic(index);
        if (!comic)
            continue;
        const QString libraryPath = libraryPathForIndex(index);
        if (!libraryPath.isEmpty())
            idsByLibrary[libraryPath].append(comic->file.id.value());
    }

    QStringList errors;
    bool changed = false;
    for (auto it = idsByLibrary.cbegin(); it != idsByLibrary.cend(); ++it) {
        if (YACReader::restoreTrashComics(it.key(), it.value(), &errors))
            changed = true;
    }

    if (changed)
        emit trashChanged();

    if (!errors.isEmpty())
        QMessageBox::critical(window,
                              QCoreApplication::translate("LibraryWindow", "Unable to restore"),
                              errors.join('\n'));
}

void ComicManagementCoordinator::recycleSelectedComics()
{
    if (focusIsTextInput())
        return;

    if (!isTrashPage())
        return;

    const auto selection = comicsModel->supportedIndexes(selectionProvider(), ComicAction::Recycle);
    if (selection.isEmpty())
        return;

    if (!YACReader::confirmRecycleTrashComic(window, trashComicPathsForIndexes(selection)))
        return;

    QHash<QString, QList<qulonglong>> idsByLibrary;
    for (const auto &index : selection) {
        const auto comic = comicsModel->getComic(index);
        if (!comic)
            continue;
        const QString libraryPath = libraryPathForIndex(index);
        if (!libraryPath.isEmpty())
            idsByLibrary[libraryPath].append(comic->file.id.value());
    }

    QStringList errors;
    bool changed = false;
    for (auto it = idsByLibrary.cbegin(); it != idsByLibrary.cend(); ++it) {
        if (YACReader::recycleTrashComicsFromLibrary(it.key(), it.value(), &errors))
            changed = true;
    }

    if (changed)
        emit trashChanged();

    if (!errors.isEmpty())
        QMessageBox::critical(window,
                              QCoreApplication::translate("LibraryWindow", "Unable to move to the computer recycle bin"),
                              errors.join('\n'));
}

void ComicManagementCoordinator::permanentlyDeleteSelectedComics()
{
    if (focusIsTextInput())
        return;

    // A permanent deletion only exists inside the Trash: a comic of the library
    // cannot be erased straight away.
    if (!isTrashPage())
        return;

    const auto selection = comicsModel->supportedIndexes(selectionProvider(), ComicAction::DeletePermanently);
    if (selection.isEmpty())
        return;

    if (!YACReader::confirmPermanentTrashComic(window, trashComicPathsForIndexes(selection)))
        return;

    QHash<QString, QList<qulonglong>> idsByLibrary;
    for (const auto &index : selection) {
        const auto comic = comicsModel->getComic(index);
        if (!comic)
            continue;
        const QString libraryPath = libraryPathForIndex(index);
        if (!libraryPath.isEmpty())
            idsByLibrary[libraryPath].append(comic->file.id.value());
    }

    QStringList errors;
    bool changed = false;
    for (auto it = idsByLibrary.cbegin(); it != idsByLibrary.cend(); ++it) {
        if (YACReader::deleteTrashComicsFromLibrary(it.key(), it.value(), &errors))
            changed = true;
    }

    if (changed) {
        emit trashChanged();
        emit comicDeletionFinished();
    }

    if (!errors.isEmpty())
        QMessageBox::critical(window,
                              QCoreApplication::translate("LibraryWindow", "Unable to delete"),
                              errors.join('\n'));
}

void ComicManagementCoordinator::saveSelectedCoversTo()
{
    const auto rowIds = selectedRowIds(ComicAction::SaveCover);
    if (rowIds.isEmpty())
        return;

    const auto source = currentSource();
    const auto destinationFolder = QFileDialog::getExistingDirectory(window,
                                                                     QCoreApplication::translate("LibraryWindow", "Save covers"),
                                                                     QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    if (destinationFolder.isEmpty())
        return;

    const auto indexList = indexesForRows(rowIds, source);
    for (const auto &comic : indexList) {
        QString origin = comic.data(ComicModel::CoverPathRole).toString().remove("file:///").remove("file:");
        auto name = comic.data(ComicModel::FileNameRole).toString();
        if (name.isEmpty())
            name = comic.data(ComicModel::LastKnownNameRole).toString();
        if (name.isEmpty())
            name = comic.data(ComicModel::FullTitleOrFileNameRole).toString();
        const auto destination = QDir(destinationFolder).filePath(name + ".jpg");

        QLOG_DEBUG() << "From : " << origin;
        QLOG_DEBUG() << "To : " << destination;

        QFile::copy(origin, destination);
    }
}

void ComicManagementCoordinator::setCustomCover(const ComicRowId &row, const QString &imagePath)
{
    if (!comicOpeningAllowedProvider())
        return;

    const auto index = comicsModel->indexOf(row);
    if (!comicsModel->supports(index, ComicAction::SetCustomCover))
        return;

    const QImage cover(imagePath);
    if (cover.isNull()) {
        QMessageBox::warning(window,
                             QCoreApplication::translate("LibraryWindow", "Invalid image"),
                             QCoreApplication::translate("LibraryWindow", "The selected file is not a valid image."));
        return;
    }

    const auto libraryPath = libraryPathProvider();
    auto record = comicsModel->record(index);
    if (const auto *placeholder = recordPlaceholder(record)) {
        QHash<PlaceholderId, std::optional<QString>> changedCovers;
        if (changePlaceholderCover(*placeholder, cover, changedCovers))
            comicsModel->notifyPlaceholderCoverChange(changedCovers);
        else
            QMessageBox::warning(window,
                                 QCoreApplication::translate("LibraryWindow", "Error saving cover"),
                                 QCoreApplication::translate("LibraryWindow", "There was an error saving the cover image."));
        return;
    }
    auto &info = *recordInfo(record);
    info.coverPage = QVariant();
    info.originalCoverSize = QStringLiteral("%1x%2").arg(cover.width()).arg(cover.height());
    info.coverSizeRatio = static_cast<double>(cover.width()) / cover.height();
    info.lastTimeCoverSet = QDateTime::currentSecsSinceEpoch();
    info.usesExternalCover = true;

    // the previous cover stays when any step fails
    StagedCover staged(YACReader::LibraryPaths::coverPath(libraryPath, info.hash));
    bool saved = staged.stage(cover);
    if (saved) {
        QString connectionName = "";
        {
            QSqlDatabase db = DataBaseManagement::loadDatabase(YACReader::LibraryPaths::libraryDataPath(libraryPath));
            db.transaction();
            saved = DBHelper::loadRecord(record, db) && DBHelper::updateComicInfoCover(info, db) && staged.install() && db.commit();
            if (saved) {
                staged.finish();
            } else {
                db.rollback();
                staged.restore();
            }
            connectionName = db.connectionName();
        }
        QSqlDatabase::removeDatabase(connectionName);
    }

    if (!saved) {
        QMessageBox::warning(window,
                             QCoreApplication::translate("LibraryWindow", "Error saving cover"),
                             QCoreApplication::translate("LibraryWindow", "There was an error saving the cover image."));
        return;
    }

    comicsModel->notifyCoverChange({ info.id });
}

// a placeholder's cover is always its own image
bool ComicManagementCoordinator::hasCustomCoverInSelection() const
{
    const auto indexes = comicsModel->supportedIndexes(selectionProvider(), ComicAction::SetCustomCover);
    const auto hasPlaceholderCover = std::any_of(indexes.cbegin(), indexes.cend(), [this](const QModelIndex &index) {
        const auto record = comicsModel->record(index);
        const auto *placeholder = recordPlaceholder(record);
        return placeholder != nullptr && placeholder->coverKey.has_value();
    });
    if (hasPlaceholderCover)
        return true;

    const auto comics = comicsModel->getComics(indexes);
    return std::any_of(comics.cbegin(), comics.cend(), [](const ComicDB &comic) {
        return comic.info.usesExternalCover.toBool();
    });
}

bool ComicManagementCoordinator::canMatchSelectionToLibraryComic() const
{
    const auto selection = selectionProvider();
    if (selection.size() == 1)
        return comicsModel->supports(selection.constFirst(), ComicAction::MatchToLibraryComic);
    return selection.size() > 1 && std::all_of(selection.cbegin(), selection.cend(), [this](const QModelIndex &index) { return comicsModel->listEntry(index).has_value(); });
}

// the comic is given to the entries of the missing comic in every list
void ComicManagementCoordinator::matchSelectedToLibraryComic()
{
    if (!comicOpeningAllowedProvider() || !canMatchSelectionToLibraryComic())
        return;

    const auto selection = selectionProvider();
    if (selection.size() > 1) {
        matchSelectedEntriesToLibraryComics(selection);
        return;
    }

    const auto index = selection.constFirst();
    const auto record = comicsModel->record(index);
    const auto entry = comicsModel->listEntry(index);
    // a missing comic of a folder is matched to a comic of that folder
    const auto rowId = comicsModel->rowId(index);
    const auto folderId = std::holds_alternative<PlaceholderId>(rowId) ? std::optional(comicsModel->getSourceId()) : std::nullopt;
    if (!entry && !folderId)
        return;
    MissingComic missing;
    if (const auto *placeholder = recordPlaceholder(record))
        missing = placeholder->id;
    else if (const auto *info = recordInfo(record))
        missing = info->id;
    const auto source = currentSource();
    const auto dataPath = YACReader::LibraryPaths::libraryDataPath(source.libraryPath);

    emit currentSourceRefreshStarted();
    CblMatchComicDialog dialog(recordMetadata(record), source.libraryPath, folderId, window);
    if (dialog.exec() != QDialog::Accepted || !dialog.chosenComic() || !isCurrentSource(source)) {
        emit currentSourceRefreshCancelled();
        return;
    }
    const auto comicInfoId = dialog.chosenComic()->id;

    std::optional<QStringList> otherLists;
    QString connectionName = "";
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        otherLists = entry ? otherListsWithEntriesOf({ missing }, entry->id.listKind, { entry->listId }, db)
                           : otherListsWithEntriesOf({ missing }, ListKind::ReadingList, { }, db);
        connectionName = db.connectionName();
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (otherLists && !otherLists->isEmpty()) {
        const auto answer = QMessageBox::question(window,
                                                  QCoreApplication::translate("LibraryWindow", "Match to library comic"),
                                                  QCoreApplication::translate("LibraryWindow", "This also gives the comic to entries in %n other list(s): %1", "", otherLists->size()).arg(otherLists->join(QStringLiteral(", "))),
                                                  QMessageBox::Apply | QMessageBox::Cancel,
                                                  QMessageBox::Apply);
        if (answer != QMessageBox::Apply) {
            emit currentSourceRefreshCancelled();
            return;
        }
    }

    bool matched = false;
    ComicMatchFiles files;
    if (otherLists) {
        {
            QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
            db.transaction();
            matched = std::visit(overloaded {
                                         [&](PlaceholderId id) { return matchPlaceholderToComic(id, comicInfoId, dataPath, db, files); },
                                         [&](ComicInfoId id) { return matchDeletedComicToComic(id, comicInfoId, db, files); },
                                 },
                                 missing) &&
                    db.commit();
            if (!matched)
                db.rollback();
            connectionName = db.connectionName();
        }
        QSqlDatabase::removeDatabase(connectionName);
        finishComicMatchFiles(dataPath, files, matched);
    }

    if (!matched) {
        emit currentSourceRefreshCancelled();
        QMessageBox::warning(window,
                             QCoreApplication::translate("LibraryWindow", "Match to library comic"),
                             QCoreApplication::translate("LibraryWindow", "The comic could not be matched. Nothing was changed."));
        return;
    }
    emit currentSourceRefreshAccepted();
}

void ComicManagementCoordinator::matchSelectedEntriesToLibraryComics(const QModelIndexList &selection)
{
    QList<CblListEntry> entries;
    for (const auto &index : selection) {
        if (const auto entry = comicsModel->listEntry(index))
            entries.append(cblListEntry(comicsModel->record(index), *entry));
    }
    const auto source = currentSource();

    emit currentSourceRefreshStarted();
    CblImportDialog dialog(currentListProvider().data().toString(), entries, source.libraryPath, window);
    bool changed = false;
    connect(&dialog, &CblImportDialog::listEntriesChanged, this, [&changed] { changed = true; });
    dialog.exec();
    if (changed)
        emit currentSourceRefreshAccepted();
    else
        emit currentSourceRefreshCancelled();
}

// a new image gets a new file; the old file is removed after the commit, the new one on a failure.
// A null `cover` clears the cover of the placeholder.
bool ComicManagementCoordinator::changePlaceholderCover(const Placeholder &placeholder, const QImage &cover, QHash<PlaceholderId, std::optional<QString>> &changedCovers)
{
    const auto dataPath = YACReader::LibraryPaths::libraryDataPath(libraryPathProvider());
    std::optional<QString> newKey;
    if (!cover.isNull()) {
        newKey = savePlaceholderCover(dataPath, cover);
        if (!newKey)
            return false;
    }

    std::optional<QString> oldKey;
    bool saved = false;
    QString connectionName = "";
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(dataPath);
        db.transaction();
        const auto stored = DBHelper::loadRecord(ComicRecordCase::Placeholder { placeholder }, db);
        if (stored)
            oldKey = recordPlaceholder(*stored)->coverKey;
        saved = stored && DBHelper::updatePlaceholderCover(placeholder.id, newKey, db) && db.commit();
        if (!saved)
            db.rollback();
        connectionName = db.connectionName();
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (!saved) {
        if (newKey)
            DBHelper::removePlaceholderCovers(dataPath, { *newKey });
        return false;
    }
    if (oldKey)
        DBHelper::removePlaceholderCovers(dataPath, { *oldKey });
    changedCovers.insert(placeholder.id, newKey);
    return true;
}

// a deleted comic keeps its custom cover: the original cannot be extracted without the file
void ComicManagementCoordinator::resetSelectedCustomCovers()
{
    if (!comicOpeningAllowedProvider())
        return;

    const auto libraryPath = libraryPathProvider();
    const auto libraryId = libraryIdProvider();
    const auto indexes = comicsModel->supportedIndexes(selectionProvider(), ComicAction::SetCustomCover);
    QSet<PlaceholderId> clearedPlaceholders;
    QHash<PlaceholderId, std::optional<QString>> changedPlaceholderCovers;
    QList<ComicInfoId> changedCovers;
    for (const auto &index : indexes) {
        // a placeholder goes back to no cover, which shows the default image
        const auto record = comicsModel->record(index);
        if (const auto *placeholder = recordPlaceholder(record)) {
            if (placeholder->coverKey && !clearedPlaceholders.contains(placeholder->id)) {
                clearedPlaceholders.insert(placeholder->id);
                changePlaceholderCover(*placeholder, QImage(), changedPlaceholderCovers);
            }
            continue;
        }

        auto loaded = comicsModel->getComic(index);
        if (!loaded || !loaded->info.usesExternalCover.toBool())
            continue;
        auto &comic = *loaded;

        YACReader::InitialComicInfoExtractor extractor(QDir::cleanPath(libraryPath + comic.file.path), QString(), 1);
        extractor.extract();
        if (!extractor.hasValidCover())
            continue;

        const auto cover = extractor.getCoverImage();
        const auto coverPath = YACReader::LibraryPaths::coverPath(libraryPath, comic.info.hash);
        if (!YACReader::saveCover(coverPath, cover))
            continue;

        const auto originalCoverSize = extractor.getOriginalCoverSize();
        comic.info.coverPage = QVariant();
        comic.info.originalCoverSize = QStringLiteral("%1x%2").arg(originalCoverSize.first).arg(originalCoverSize.second);
        comic.info.coverSizeRatio = static_cast<double>(originalCoverSize.first) / originalCoverSize.second;
        comic.info.lastTimeCoverSet = QDateTime::currentSecsSinceEpoch();
        comic.info.usesExternalCover = false;
        DBHelper::update(libraryId, comic.info);
        changedCovers.append(comic.info.id);
    }
    comicsModel->notifyCoverChange(changedCovers);
    comicsModel->notifyPlaceholderCoverChange(changedPlaceholderCovers);
}

QProgressDialog *ComicManagementCoordinator::newProgressDialog(const QString &label, int maximum)
{
    auto progressDialog = new QProgressDialog(label, QStringLiteral("Cancel"), 0, maximum, window);
    progressDialog->setWindowModality(Qt::WindowModal);
    progressDialog->setMinimumWidth(350);
    progressDialog->show();
    return progressDialog;
}

void ComicManagementCoordinator::processComicFiles(ComicFilesManager *comicFilesManager, QProgressDialog *progressDialog)
{
    connect(comicFilesManager, &ComicFilesManager::progress, progressDialog, &QProgressDialog::setValue);

    auto thread = new QThread;
    comicFilesManager->moveToThread(thread);

    connect(progressDialog, &QProgressDialog::canceled, comicFilesManager, &ComicFilesManager::cancel, Qt::DirectConnection);
    connect(thread, &QThread::started, comicFilesManager, &ComicFilesManager::process);
    connect(comicFilesManager, &ComicFilesManager::success, this, &ComicManagementCoordinator::importRequested);
    connect(comicFilesManager, &ComicFilesManager::finished, thread, &QThread::quit);
    connect(comicFilesManager, &ComicFilesManager::finished, comicFilesManager, &QObject::deleteLater);
    connect(comicFilesManager, &ComicFilesManager::finished, progressDialog, &QWidget::close);
    connect(comicFilesManager, &ComicFilesManager::finished, progressDialog, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);

    thread->start();
}

QList<ComicRowId> ComicManagementCoordinator::selectedRowIds(ComicAction action) const
{
    QList<ComicRowId> rowIds;
    const auto selection = comicsModel->supportedIndexes(selectionProvider(), action);
    rowIds.reserve(selection.size());
    for (const auto &index : selection)
        rowIds.append(comicsModel->rowId(index));
    return rowIds;
}

ComicManagementCoordinator::SourceContext ComicManagementCoordinator::currentSource() const
{
    return { libraryPathProvider(), static_cast<int>(comicsModel->getMode()), comicsModel->getSourceId() };
}

QModelIndexList ComicManagementCoordinator::indexesForRows(const QList<ComicRowId> &rowIds, const SourceContext &source) const
{
    if (!isCurrentSource(source))
        return { };

    auto indexes = comicsModel->indexesOf(rowIds);
    if (std::any_of(indexes.cbegin(), indexes.cend(), [](const QModelIndex &index) { return !index.isValid(); }))
        return { };

    std::sort(indexes.begin(), indexes.end(), [](const QModelIndex &left, const QModelIndex &right) {
        return left.row() < right.row();
    });
    return indexes;
}

bool ComicManagementCoordinator::isCurrentSource(const SourceContext &source) const
{
    return QDir::cleanPath(foldersModel->getDatabase()) == QDir::cleanPath(YACReader::LibraryPaths::libraryDataPath(source.libraryPath)) && static_cast<int>(comicsModel->getMode()) == source.mode && comicsModel->getSourceId() == source.sourceId;
}

void ComicManagementCoordinator::deleteComicsFromDisk(const QList<ComicRowId> &rowIds, const QList<ComicRowId> &missingRowIds, const SourceContext &source)
{
    if (rowIds.isEmpty()) {
        if (!confirmMissingComicsRemoval())
            return;

        const auto missingIndexes = indexesForRows(missingRowIds, source);
        if (!missingIndexes.isEmpty())
            comicsModel->removeMissingComicsFromFolder(missingIndexes);
        return;
    }

    auto preferences = YACReader::deletePreferences();
    if (!YACReader::confirmComicDeletion(window, preferences))
        return;

    if (!missingRowIds.isEmpty()) {
        const auto missingIndexes = indexesForRows(missingRowIds, source);
        if (!missingIndexes.isEmpty())
            comicsModel->removeMissingComicsFromFolder(missingIndexes);
    }

    auto indexList = indexesForRows(rowIds, source);
    auto comics = comicsModel->getComics(indexList);
    if (comics.isEmpty())
        return;

    QList<qulonglong> comicIds;
    comicIds.reserve(comics.size());
    for (const auto &comic : std::as_const(comics))
        comicIds.append(comic.file.id.value());

    auto remover = new ComicsRemover(indexList, comicIds, QList<QString>(comicIds.size(), source.libraryPath), comics.constFirst().file.folderId.value(), preferences.policy);
    auto thread = new QThread(this);
    moveAndConnectRemoverToThread(remover, thread);

    comicDeletionFailed = false;

    connect(remover, &ComicsRemover::remove, comicsModel, &ComicModel::removeRowFromModel);
    connect(remover, &ComicsRemover::removeError, this, [this] { comicDeletionFailed = true; });
    connect(remover, &ComicsRemover::removedItemsFromFolder, foldersModel, &FolderModel::updateFolderChildrenInfo);
    connect(remover, &ComicsRemover::finished, this, &ComicManagementCoordinator::finishComicDeletion);

    thread->start();
}

void ComicManagementCoordinator::deleteComicsFromList(const QList<ComicRowId> &rowIds, const SourceContext &source, int listType, qulonglong listId)
{
    auto question = QCoreApplication::translate("LibraryWindow", "Comics will only be deleted from the current label/list. Are you sure?");
    if (listType == ReadingListModel::SpecialList) {
        switch (static_cast<ReadingListModel::TypeSpecialList>(listId)) {
        case ReadingListModel::TypeSpecialList::Reading:
            question = QCoreApplication::translate("LibraryWindow", "Remove the comics from Reading? Their reading progress will be reset.");
            break;
        case ReadingListModel::TypeSpecialList::Favorites:
            question = QCoreApplication::translate("LibraryWindow", "The comics will be removed from Favorites. Are you sure?");
            break;
        case ReadingListModel::TypeSpecialList::Recent:
            break;
        }
    }
    const auto answer = QMessageBox::question(window,
                                              QCoreApplication::translate("LibraryWindow", "Remove comics"),
                                              question,
                                              QMessageBox::Yes,
                                              QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    const auto currentList = currentListProvider();
    if (!currentList.isValid() || currentList.data(ReadingListModel::TypeListsRole).toInt() != listType || currentList.data(ReadingListModel::IDRole).toULongLong() != listId)
        return;

    const auto indexList = indexesForRows(rowIds, source);
    if (indexList.isEmpty())
        return;

    switch (static_cast<ReadingListModel::TypeList>(listType)) {
    case ReadingListModel::SpecialList:
        comicsModel->deleteComicsFromSpecialList(indexList, listId);
        break;
    case ReadingListModel::Label:
    case ReadingListModel::ReadingList:
        comicsModel->deleteComicsFromLists(indexList);
        break;
    case ReadingListModel::Separator:
    case ReadingListModel::SmartList:
    case ReadingListModel::ReadingListFolder:
    case ReadingListModel::SmartListFolder:
        break;
    }
}

void ComicManagementCoordinator::finishComicDeletion()
{
    emit comicDeletionFinished();
    if (comicDeletionFailed) {
        QMessageBox::critical(window,
                              QCoreApplication::translate("LibraryWindow", "Unable to delete"),
                              QCoreApplication::translate("LibraryWindow", "There was an issue trying to delete the selected comics. Please check for write permissions in the selected files or containing folder."));
    }
    comicDeletionFailed = false;
}

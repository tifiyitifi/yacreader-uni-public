#include "library_management_coordinator.h"

#include "add_library_dialog.h"
#include "comic_deletion.h"
#include "create_library_dialog.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "export_library_dialog.h"
#include "folder_model.h"
#include "import_library_dialog.h"
#include "library_creator.h"
#include "library_maintenance_dialog.h"
#include "package_manager.h"
#include "xml_info_library_scanner.h"
#include "yacreader_global.h"
#include "yacreader_libraries.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpacerItem>
#include <QSqlError>
#include <QUrl>
#include <QWidget>
#include <QsLog.h>

#include <utility>

using namespace YACReader;

LibraryManagementCoordinator::LibraryManagementCoordinator(QSettings *settings,
                                                           YACReaderLibraries &libraries,
                                                           QWidget *dialogParent,
                                                           CreateLibraryDialog *createLibraryDialog,
                                                           AddLibraryDialog *addLibraryDialog,
                                                           ExportLibraryDialog *exportLibraryDialog,
                                                           ImportLibraryDialog *importLibraryDialog,
                                                           FolderModel *foldersModel,
                                                           CurrentLibraryNameProvider currentLibraryNameProvider,
                                                           CurrentFolderProvider currentFolderProvider,
                                                           CurrentFolderUpdateProvider currentFolderUpdateProvider,
                                                           QString libraryInfoDialogTitle)
    : QObject(dialogParent), libraries(libraries), dialogParent(dialogParent), createLibraryDialog(createLibraryDialog), addLibraryDialog(addLibraryDialog), exportLibraryDialog(exportLibraryDialog), importLibraryDialog(importLibraryDialog), foldersModel(foldersModel), currentLibraryNameProvider(std::move(currentLibraryNameProvider)), currentFolderProvider(std::move(currentFolderProvider)), currentFolderUpdateProvider(std::move(currentFolderUpdateProvider)), libraryInfoDialogTitle(std::move(libraryInfoDialogTitle)), libraryCreator(new LibraryCreator(settings)), packageManager(new PackageManager()), xmlInfoLibraryScanner(new XMLInfoLibraryScanner())
{
    libraryCreator->setParent(this);
    packageManager->setParent(this);
    xmlInfoLibraryScanner->setParent(this);

    connect(this, &LibraryManagementCoordinator::upgradeFailed, this, [this](const QString &libraryDataPath) { QMessageBox::critical(this->dialogParent,
                                                                                                                                     QCoreApplication::translate("LibraryWindow", "Upgrade failed"),
                                                                                                                                     QCoreApplication::translate("LibraryWindow", "There were errors during library upgrade in: ") + libraryDataPath + "/library.ydb"); }, Qt::QueuedConnection);

    connect(libraryCreator, &QThread::finished, this, &LibraryManagementCoordinator::operationFinished);
    connect(libraryCreator, &LibraryCreator::updated, this, &LibraryManagementCoordinator::currentLibraryReloadRequested);
    connect(libraryCreator, &LibraryCreator::created, this, &LibraryManagementCoordinator::finishAddingLibrary);
    connect(libraryCreator, &LibraryCreator::updatedCurrentFolder, this, [this](qulonglong folderId) {
        // the page that asked for the update has to know which library it belongs to: a folder
        // id alone is only unique inside one library
        emit folderUpdateFinished(LibraryPaths::libraryDataPath(operationLibraryPath), folderId);
    });
    connect(libraryCreator, &LibraryCreator::comicAdded, this, &LibraryManagementCoordinator::comicAdded);
    connect(libraryCreator, &LibraryCreator::failedCreatingDB, this, [this](const QString &error) {
        if (!retryCreatorAfterLockFailure()) {
            emit creationFailed(error);
            emit operationAborted();
        }
    });
    connect(libraryCreator, &LibraryCreator::failedOpeningDB, this, &LibraryManagementCoordinator::handleCreatorOpeningFailure);

    connect(this, &LibraryManagementCoordinator::libraryReloadRequested, this, &LibraryManagementCoordinator::loadLibrary);
    connect(this, &LibraryManagementCoordinator::libraryRecreationRequested, createLibraryDialog, &CreateLibraryDialog::setDataAndStart);
    connect(this, &LibraryManagementCoordinator::openingError, this, [this](const QString &error) {
        QMessageBox::critical(this->dialogParent, tr("Error opening the library"), error);
    });
    connect(this, &LibraryManagementCoordinator::creationFailed, this, [this](const QString &error) {
        QMessageBox::critical(this->dialogParent, tr("Error creating the library"), error);
    });
    connect(this, &LibraryManagementCoordinator::updateFailed, this, [this](const QString &error) {
        QMessageBox::critical(this->dialogParent, tr("Error updating the library"), error);
    });

    connect(createLibraryDialog, &CreateLibraryDialog::createLibrary, this, &LibraryManagementCoordinator::createLibrary);
    connect(createLibraryDialog, &CreateLibraryDialog::libraryExists, this, &LibraryManagementCoordinator::showLibraryAlreadyExists);
    connect(createLibraryDialog, &CreateLibraryDialog::cancelCreate, this, &LibraryManagementCoordinator::stop);
    connect(addLibraryDialog, &AddLibraryDialog::addLibrary, this, &LibraryManagementCoordinator::addExistingLibrary);

    connect(exportLibraryDialog, &ExportLibraryDialog::exportPath, this, &LibraryManagementCoordinator::exportCurrentLibrary);
    connect(exportLibraryDialog, &QDialog::rejected, packageManager, &PackageManager::cancel);
    connect(packageManager, &PackageManager::exported, exportLibraryDialog, &ExportLibraryDialog::close);
    connect(importLibraryDialog, &ImportLibraryDialog::unpackCLC, this, &LibraryManagementCoordinator::importLibraryPackage);
    connect(importLibraryDialog, &QDialog::rejected, packageManager, &PackageManager::cancel);
    connect(importLibraryDialog, &QDialog::rejected, this, [this] { deleteCurrentLibrary(true); });
    connect(importLibraryDialog, &ImportLibraryDialog::libraryExists, this, &LibraryManagementCoordinator::showLibraryAlreadyExists);
    connect(packageManager, &PackageManager::imported, importLibraryDialog, &QWidget::hide);
    connect(packageManager, &PackageManager::imported, this, &LibraryManagementCoordinator::finishAddingLibrary);
    connect(packageManager, &PackageManager::failed, this, &LibraryManagementCoordinator::packageFailed);

    connect(xmlInfoLibraryScanner, &QThread::finished, this, [this] {
        xmlInfoLibraryScanner->wait();
        emit xmlScanFinished();
        const auto error = xmlInfoLibraryScanner->errorString();
        if (error.isEmpty())
            return;
        if (!xmlRecoveryAttempted && xmlInfoLibraryScanner->maintenanceFailure().error == QLockFile::LockFailedError) {
            xmlRecoveryAttempted = true;
            if (recoverLibraryMaintenance(this->dialogParent, xmlOperationLibraryPath, tr("XML information rescan"))) {
                emit xmlScanStarted();
                xmlInfoLibraryScanner->start();
            }
        } else {
            QMessageBox::critical(this->dialogParent, tr("XML information rescan"), error);
        }
    });
    connect(xmlInfoLibraryScanner, &XMLInfoLibraryScanner::comicScanned, this, &LibraryManagementCoordinator::xmlComicScanned);
}

void LibraryManagementCoordinator::loadLibrary(const QString &libraryName)
{
    if (libraries.isEmpty()) {
        emit noLibrariesRequested();
        return;
    }

    loadLibraryAtPath(libraryName, libraries.getPath(libraryName));
}

void LibraryManagementCoordinator::loadLibraryAtPath(const QString &libraryName, const QString &libraryPath, bool recoveryAttempted)
{
    emit loadStarted();

    QString recoveryError;
    QLockFile::LockError lockError;
    if (!DataBaseManagement::recoverInterruptedRestore(libraryPath, &recoveryError, false, &lockError)) {
        if (lockError == QLockFile::LockFailedError && !recoveryAttempted) {
            if (recoverLibraryMaintenance(dialogParent, libraryPath, tr("Restore recovery"))) {
                loadLibraryAtPath(libraryName, libraryPath, true);
                return;
            }
        } else {
            QMessageBox::critical(dialogParent, QCoreApplication::translate("LibraryWindow", "Restore recovery failed"), recoveryError);
        }
        emit libraryManagementOnlyRequested();
        return;
    }

    const auto libraryDataPath = LibraryPaths::libraryDataPath(libraryPath);
    const auto customFolderCoversPath = LibraryPaths::libraryCustomFoldersCoverPath(libraryPath);
    const auto databasePath = LibraryPaths::libraryDatabasePath(libraryPath);
    QDir directory;
    QString databaseVersion;

    if (directory.exists(libraryDataPath) && directory.exists(databasePath) && !(databaseVersion = DataBaseManagement::checkValidDB(databasePath)).isEmpty()) {
        directory.mkdir(customFolderCoversPath);

        const auto versionComparison = DataBaseManagement::compareVersions(databaseVersion, DB_VERSION);
        if (versionComparison < 0) {
            if (!DataBaseManagement::isLibraryDatabaseValid(libraryPath)) {
                emit libraryManagementOnlyRequested();
                emit databaseRecoveryRequested(libraryName);
                return;
            }

            const auto answer = QMessageBox::question(dialogParent,
                                                      QCoreApplication::translate("LibraryWindow", "Update needed"),
                                                      QCoreApplication::translate("LibraryWindow", "This library was created with a previous version of YACReaderLibrary. It needs to be updated. Update now?"),
                                                      QMessageBox::Yes,
                                                      QMessageBox::No);
            if (answer == QMessageBox::Yes) {
                startUpgrade(libraryName, libraryPath, libraryDataPath);
                return;
            }

            emit libraryManagementOnlyRequested();
            return;
        }

        if (versionComparison == 0) {
            // A root that holds nothing but its own metadata folder is read-only: the
            // files may be on a drive or share that is away, and a scan would remove
            // every row it cannot see. The window rechecks this when its menu opens (U9).
            emit libraryReady(libraryDataPath, !LibraryPaths::libraryRootHasContent(libraryPath));
            return;
        }

        const auto answer = QMessageBox::question(dialogParent,
                                                  QCoreApplication::translate("LibraryWindow", "Download new version"),
                                                  QCoreApplication::translate("LibraryWindow", "This library was created with a newer version of YACReaderLibrary. Download the new version now?"),
                                                  QMessageBox::Yes,
                                                  QMessageBox::No);
        if (answer == QMessageBox::Yes)
            QDesktopServices::openUrl(QUrl("http://www.yacreader.com"));
        emit libraryManagementOnlyRequested();
        return;
    }

    emit libraryManagementOnlyRequested();

    if (!directory.exists(libraryDataPath)) {
        const auto libraryDescription = libraryName + " -> " + libraryPath;
        if (QMessageBox::question(dialogParent,
                                  QCoreApplication::translate("LibraryWindow", "Library not available"),
                                  QCoreApplication::translate("LibraryWindow", "Library '%1' is no longer available. Do you want to remove it?").arg(libraryDescription),
                                  QMessageBox::Yes,
                                  QMessageBox::No) == QMessageBox::Yes) {
            deleteLibrary(libraryName, true);
        }
        return;
    }

    if (directory.exists(databasePath)) {
        const auto database = DataBaseManagement::loadDatabase(libraryDataPath);
        emit openingError(database.lastError().databaseText() + "-" + database.lastError().driverText());
        return;
    }

    if (QMessageBox::question(dialogParent,
                              QCoreApplication::translate("LibraryWindow", "Old library"),
                              QCoreApplication::translate("LibraryWindow", "Library '%1' has been created with an older version of YACReaderLibrary. It must be created again. Do you want to create the library now?").arg(libraryName),
                              QMessageBox::Yes,
                              QMessageBox::No) == QMessageBox::Yes) {
        emit libraryRecreationRequested(libraryName, libraryPath);
    }
}

QList<QPair<QString, QString>> LibraryManagementCoordinator::loadLibraries()
{
    libraries.load();
    QList<QPair<QString, QString>> result;
    const auto libraryNames = libraries.getNames();
    result.reserve(libraryNames.size());
    for (const auto &libraryName : libraryNames)
        result.append({ libraryName, libraries.getPath(libraryName) });
    return result;
}

void LibraryManagementCoordinator::showCreateLibraryDialog()
{
    warnIfLibraryCountIsHigh();
    createLibraryDialog->open(libraries);
}

void LibraryManagementCoordinator::showAddLibraryDialog()
{
    warnIfLibraryCountIsHigh();
    addLibraryDialog->open();
}

void LibraryManagementCoordinator::showExportLibraryDialog()
{
    exportLibraryDialog->open();
}

void LibraryManagementCoordinator::showImportLibraryDialog()
{
    importLibraryDialog->open(libraries);
}

void LibraryManagementCoordinator::createLibrary(const QString &source, const QString &destination, const QString &name)
{
    QLOG_INFO() << QString("About to create a library from '%1' to '%2' with name '%3'").arg(source, destination, name);
    pendingLibraryName = name;
    pendingLibraryPath = source;
    operationLibraryName = name;
    operationLibraryPath = source;
    creatorRecoveryAttempted = false;
    creatorIsCreation = true;
    emit creationStarted();
    libraryCreator->createLibrary(source, destination);
    libraryCreator->start();
}

void LibraryManagementCoordinator::updateCurrentLibrary()
{
    const auto libraryName = currentLibraryNameProvider();
    const auto libraryPath = libraries.getPath(libraryName);
    // The all-libraries list has no single library: an empty path would start an update of
    // nothing (or of the working directory).
    if (libraryPath.isEmpty())
        return;

    updateLibrary(libraryName, libraryPath);
}

void LibraryManagementCoordinator::emptyCurrentLibrary()
{
    const auto libraryName = currentLibraryNameProvider();
    const auto libraryPath = libraries.getPath(libraryName);
    if (libraryName.isEmpty() || libraryPath.isEmpty())
        return;

    // One scan at a time: the creator is a thread, and a second start() while one runs
    // would lose the request.
    if (libraryCreator->isRunning()) {
        QMessageBox::information(dialogParent, tr("Clear library contents"),
                                 tr("A library scan is already running. Wait for it to finish and try again."));
        return;
    }

    // The menu was built from an earlier answer: ask the disk again before the
    // dialog, so a drive that came back is not cleared by a stale action.
    if (!QFileInfo(libraryPath).isDir()) {
        QMessageBox::information(dialogParent, tr("Clear library contents"),
                                 tr("The library folder is not available: %1. Reconnect it and try again.").arg(libraryPath));
        return;
    }
    if (LibraryPaths::libraryRootHasContent(libraryPath)) {
        QMessageBox::information(dialogParent, tr("Clear library contents"),
                                 tr("The library folder has content again: %1. Use Update library to scan it.").arg(libraryPath));
        return;
    }

    QMessageBox box(QMessageBox::Warning,
                    tr("Clear library contents"),
                    tr("Clear the contents of \"%1\"?").arg(libraryName),
                    QMessageBox::NoButton,
                    dialogParent);
    auto *purgeMetadata = new QCheckBox(tr("Also delete the metadata of the removed comics (rating, reading progress, cut plans and covers)"), &box);
    box.setCheckBox(purgeMetadata);
    box.setInformativeText(tr("Every comic and folder is removed from the library database, and so are the reading list and label entries that point at them. The comic files are not touched, and the lists and labels themselves stay. The database is backed up first.\n\n"
                              "Without the metadata, ratings, progress, cut plans and covers stay: the library info still counts them, and the files find them when they come back. With it, the library is left completely empty."));
    auto *clear = box.addButton(tr("Clear the Library"), QMessageBox::DestructiveRole);
    auto *keep = box.addButton(tr("Keep It"), QMessageBox::RejectRole);
    box.setDefaultButton(keep);
    box.exec();
    const bool purge = purgeMetadata->isChecked();
    if (box.clickedButton() != clear)
        return;

    creatorRecoveryAttempted = false;
    creatorIsCreation = false;
    operationLibraryName = libraryName;
    operationLibraryPath = libraryPath;
    emit updateStarted();
    libraryCreator->emptyLibrary(libraryPath, LibraryPaths::libraryDataPath(libraryPath), purge);
    libraryCreator->start();
}

void LibraryManagementCoordinator::updateCurrentFolder()
{
    const auto target = currentFolderUpdateProvider();
    if (!target || target->libraryPath.isEmpty() || target->folderId == 0)
        return;

    // A comic directly in the library root: the folder to update is the library itself, which
    // is also what the old page did before the folder id was dropped from the scan.
    if (target->folderId == FolderModel::RootFolderId) {
        updateLibrary(target->libraryName, target->libraryPath);
        return;
    }

    startFolderUpdate(target->libraryName, target->libraryPath, target->folderId);
}

void LibraryManagementCoordinator::updateFolder(const QModelIndex &folderIndex)
{
    const auto libraryName = currentLibraryNameProvider();
    const auto libraryPath = libraries.getPath(libraryName);
    // The all-libraries list has no library of its own, and the folder tree it would read
    // belongs to the library that was loaded before it.
    if (libraryPath.isEmpty())
        return;

    if (!folderIndex.isValid())
        return;

    // A folder id only means something inside the library it was read from, and the panel can
    // be listing the folders of another library.
    if (QDir::cleanPath(foldersModel->getDatabase()) != QDir::cleanPath(LibraryPaths::libraryDataPath(libraryPath)))
        return;

    startFolderUpdate(libraryName, libraryPath, folderIndex.data(FolderModel::IdRole).toULongLong());
}

void LibraryManagementCoordinator::updateLibrary(const QString &libraryName, const QString &libraryPath)
{
    creatorRecoveryAttempted = false;
    creatorIsCreation = false;
    operationLibraryName = libraryName;
    operationLibraryPath = libraryPath;
    emit updateStarted();
    libraryCreator->updateLibrary(libraryPath, LibraryPaths::libraryDataPath(libraryPath));
    libraryCreator->start();
}

bool LibraryManagementCoordinator::startFolderUpdate(const QString &libraryName, const QString &libraryPath, qulonglong folderId,
                                                     const CopyInheritance &inherit)
{
    creatorRecoveryAttempted = false;
    creatorIsCreation = false;
    operationLibraryName = libraryName;
    operationLibraryPath = QDir::cleanPath(libraryPath);
    // the folder is resolved again against the library database: the caller cannot name one
    // that is not there, and a failed resolution must not start the thread. The import widget
    // is shown only once the scan is really going to run.
    if (!libraryCreator->updateFolder(operationLibraryPath, LibraryPaths::libraryDataPath(operationLibraryPath), folderId, inherit))
        return false;
    emit updateStarted();
    libraryCreator->start();
    return true;
}

bool LibraryManagementCoordinator::updateFolderOfLibrary(const QString &libraryName, const QString &libraryPath, qulonglong folderId,
                                                         const CopyInheritance &inherit)
{
    if (libraryName.isEmpty() || libraryPath.isEmpty() || folderId == 0)
        return false;
    // One scan at a time: the creator is a QThread, and a second start() while one
    // is running would lose the request or the thread.
    if (libraryCreator->isRunning())
        return false;
    return startFolderUpdate(libraryName, libraryPath, folderId, inherit);
}

bool LibraryManagementCoordinator::updateLibraryOf(const QString &libraryName, const QString &libraryPath)
{
    if (libraryName.isEmpty() || libraryPath.isEmpty())
        return false;
    if (libraryCreator->isRunning())
        return false;
    updateLibrary(libraryName, libraryPath);
    return true;
}
void LibraryManagementCoordinator::rescanCurrentLibraryForXMLInfo()
{
    const auto libraryPath = libraries.getPath(currentLibraryNameProvider());
    if (libraryPath.isEmpty())
        return;

    xmlOperationLibraryPath = libraryPath;
    xmlRecoveryAttempted = false;
    emit xmlScanStarted();
    xmlInfoLibraryScanner->scanLibrary(libraryPath, LibraryPaths::libraryDataPath(libraryPath));
}

void LibraryManagementCoordinator::rescanCurrentFolderForXMLInfo()
{
    rescanFolderForXMLInfo(currentFolderProvider());
}

void LibraryManagementCoordinator::rescanFolderForXMLInfo(const QModelIndex &folderIndex)
{
    if (!folderIndex.isValid())
        return;

    const auto libraryPath = libraries.getPath(currentLibraryNameProvider());
    xmlOperationLibraryPath = libraryPath;
    xmlRecoveryAttempted = false;
    emit xmlScanStarted();
    xmlInfoLibraryScanner->scanFolder(
            libraryPath,
            LibraryPaths::libraryDataPath(libraryPath),
            QDir::cleanPath(libraryPath + foldersModel->getFolderPath(folderIndex)),
            folderIndex);
}

void LibraryManagementCoordinator::exportCurrentLibrary(const QString &destinationPath)
{
    const auto libraryName = currentLibraryNameProvider();
    const auto libraryPath = libraries.getPath(libraryName);
    if (libraryPath.isEmpty())
        return;

    packageManager->createPackage(LibraryPaths::libraryDataPath(libraryPath), destinationPath + "/" + libraryName);
}

void LibraryManagementCoordinator::importLibraryPackage(const QString &packagePath, const QString &destinationPath, const QString &libraryName)
{
    const auto libraryPath = destinationPath + "/" + libraryName;
    packageManager->extractPackage(packagePath, libraryPath);
    prepareImportedLibrary(libraryName, libraryPath);
}

void LibraryManagementCoordinator::addExistingLibrary(QString libraryPath, const QString &libraryName)
{
    if (libraries.contains(libraryName)) {
        showLibraryAlreadyExists(libraryName);
        return;
    }

    libraryPath = LibraryPaths::libraryRootFromPath(libraryPath);

    if (QDir(LibraryPaths::libraryDataPath(libraryPath)).exists()) {
        prepareImportedLibrary(libraryName, libraryPath);
        finishAddingLibrary();
        return;
    }

    if (QDir(LibraryPaths::foreignLibraryDataPath(libraryPath)).exists()) {
        QMessageBox box(dialogParent);
        box.setIcon(QMessageBox::Question);
        box.setWindowTitle(QCoreApplication::translate("LibraryWindow", "Library from another version"));
        box.setText(QCoreApplication::translate("LibraryWindow", "This folder already contains a library created by another version of YACReaderLibrary. Do you want to copy it into YACReader Uni's own database?"));
        box.setInformativeText(QCoreApplication::translate("LibraryWindow", "The copy is yours and the original is left untouched, so the other version can keep using it."));
        auto *copyButton = box.addButton(QCoreApplication::translate("LibraryWindow", "Copy to YACReader Uni"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(copyButton);
        box.exec();
        if (box.clickedButton() != copyButton)
            return;

        QString error;
        if (!DataBaseManagement::copyLibraryToOwnDataFolder(libraryPath, &error)) {
            QMessageBox::critical(dialogParent, QCoreApplication::translate("LibraryWindow", "Copy failed"), error);
            return;
        }

        prepareImportedLibrary(libraryName, libraryPath);
        finishAddingLibrary();
        return;
    }

    QMessageBox::warning(dialogParent,
                         QCoreApplication::translate("LibraryWindow", "Library not found"),
                         QCoreApplication::translate("LibraryWindow", "The selected folder doesn't contain any library."));
}

void LibraryManagementCoordinator::prepareImportedLibrary(const QString &libraryName, const QString &libraryPath)
{
    pendingLibraryName = libraryName;
    pendingLibraryPath = libraryPath;
}

void LibraryManagementCoordinator::finishAddingLibrary()
{
    if (pendingLibraryName.isEmpty() || pendingLibraryPath.isEmpty())
        return;

    libraries.addLibrary(pendingLibraryName, pendingLibraryPath);
    libraries.save();
    emit libraryAdded(pendingLibraryName, pendingLibraryPath);
    pendingLibraryName.clear();
    pendingLibraryPath.clear();
}

void LibraryManagementCoordinator::askToRemoveCurrentLibrary()
{
    // A pinned sidebar entry has no library of its own: an empty name would only open a
    // confirmation for a library that does not exist.
    const auto libraryName = currentLibraryNameProvider();
    if (libraries.getPath(libraryName).isEmpty())
        return;

    askToRemoveLibrary(libraryName);
}

void LibraryManagementCoordinator::deleteCurrentLibrary(bool deleteMetadata)
{
    const auto libraryName = currentLibraryNameProvider();
    // An empty name is the all-libraries list, not a library to delete.
    if (libraries.getPath(libraryName).isEmpty())
        return;

    deleteLibrary(libraryName, deleteMetadata);
}

void LibraryManagementCoordinator::renameCurrentLibrary(const QString &newName)
{
    const auto currentName = currentLibraryNameProvider();
    if (libraries.getPath(currentName).isEmpty())
        return;

    if (!renameLibrary(currentName, newName))
        return;

    emit libraryRenamed(currentName, newName);
}

void LibraryManagementCoordinator::openCurrentLibraryFolder()
{
    const auto path = libraries.getPath(currentLibraryNameProvider());
    if (!path.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(QDir::cleanPath(path)));
}

void LibraryManagementCoordinator::showCurrentLibraryInfo()
{
    const auto id = libraries.getUuid(currentLibraryNameProvider());
    if (id.isNull())
        return;

    const auto info = DBHelper::getLibraryInfo(id);

    QMessageBox messageBox(dialogParent);
    messageBox.setWindowTitle(libraryInfoDialogTitle);
    messageBox.setText(info);
    auto horizontalSpacer = new QSpacerItem(420, 0, QSizePolicy::Minimum, QSizePolicy::Expanding);
    auto layout = qobject_cast<QGridLayout *>(messageBox.layout());
    layout->addItem(horizontalSpacer, layout->rowCount(), 0, 1, layout->columnCount());
    messageBox.setStandardButtons(QMessageBox::Close);
    messageBox.setDefaultButton(QMessageBox::Close);
    messageBox.exec();
}

void LibraryManagementCoordinator::askToRemoveLibrary(const QString &libraryName)
{
    QMessageBox messageBox(QMessageBox::Question,
                           QCoreApplication::translate("LibraryWindow", "Are you sure?"),
                           QCoreApplication::translate("LibraryWindow", "Do you want to remove the library '%1'?").arg(libraryName),
                           QMessageBox::Yes | QMessageBox::YesToAll | QMessageBox::No,
                           dialogParent);
    messageBox.button(QMessageBox::YesToAll)->setText(QCoreApplication::translate("LibraryWindow", "Remove and delete metadata and backups"));
    messageBox.setWindowModality(Qt::WindowModal);

    const auto answer = messageBox.exec();
    if (answer == QMessageBox::Yes)
        deleteLibrary(libraryName, false);
    else if (answer == QMessageBox::YesToAll)
        deleteLibrary(libraryName, true);
}

void LibraryManagementCoordinator::deleteLibrary(const QString &libraryName, bool deleteMetadata)
{
    const auto libraryPath = libraries.getPath(libraryName);
    // An empty path is not a library: without this, the data folder of a name that does not
    // resolve would be removed recursively from the root of the drive.
    if (libraryPath.isEmpty())
        return;

    libraries.remove(libraryName);

    if (deleteMetadata) {
        // The waiting comics live inside the data folder, so this erases them for good.
        const auto removed = YACReader::trashedComics(libraryPath);
        if (!removed.isEmpty()) {
            const auto answer = QMessageBox::warning(dialogParent,
                                                     QCoreApplication::translate("LibraryWindow", "Empty the trash too?"),
                                                     QCoreApplication::translate("LibraryWindow",
                                                                                 "This library still has %1 comic(s) waiting in its trash. "
                                                                                 "Deleting the library metadata erases them permanently. Continue?")
                                                             .arg(removed.size()),
                                                     QMessageBox::Yes | QMessageBox::No,
                                                     QMessageBox::No);
            if (answer != QMessageBox::Yes) {
                libraries.save();
                emit libraryRemoved(libraryName, libraries.isEmpty());
                return;
            }
        }

        QDir(LibraryPaths::libraryDataPath(libraryPath)).removeRecursively();
    }

    libraries.save();
    emit libraryRemoved(libraryName, libraries.isEmpty());
}

bool LibraryManagementCoordinator::renameLibrary(const QString &currentName, const QString &newName)
{
    if (newName == currentName)
        return true;
    if (libraries.contains(newName)) {
        showLibraryAlreadyExists(newName);
        return false;
    }

    libraries.rename(currentName, newName);
    libraries.save();
    return true;
}

void LibraryManagementCoordinator::warnIfLibraryCountIsHigh()
{
    if (libraries.getNames().size() < MAX_LIBRARIES_WARNING_NUM)
        return;

    QMessageBox::warning(dialogParent,
                         QCoreApplication::translate("LibraryWindow", "You are adding too many libraries."),
                         QCoreApplication::translate("LibraryWindow", "You are adding too many libraries.\n\nYou probably only need one library in your top-level comics folder. You can browse any subfolders using the folders section in the left sidebar.\n\nYACReaderLibrary will not stop you from creating more libraries, but you should keep the number of libraries low."));
}

void LibraryManagementCoordinator::showLibraryAlreadyExists(const QString &libraryName)
{
    QMessageBox::information(dialogParent,
                             QCoreApplication::translate("LibraryWindow", "Library name already exists"),
                             QCoreApplication::translate("LibraryWindow", "There is another library with the name '%1'.").arg(libraryName));
}

void LibraryManagementCoordinator::stop()
{
    libraryCreator->stop();
    libraryCreator->wait();
    xmlInfoLibraryScanner->stop();
    xmlInfoLibraryScanner->wait();
}

void LibraryManagementCoordinator::startUpgrade(const QString &libraryName, const QString &libraryPath, const QString &libraryDataPath, bool recoveryAttempted)
{
    emit upgradeStarted();
    upgradeFuture = std::async(std::launch::async, [this, libraryName, libraryPath, libraryDataPath, recoveryAttempted] {
        bool acquired;
        bool locked;
        bool success;
        QString error;
        {
            LibraryMaintenanceLock lock(libraryPath);
            acquired = lock.tryLock();
            locked = !acquired && lock.error() == QLockFile::LockFailedError;
            error = lock.errorString();
            success = acquired && DataBaseManagement::updateToCurrentVersion(libraryPath, true);
        }
        QMetaObject::invokeMethod(this, [this, libraryName, libraryPath, libraryDataPath, recoveryAttempted, locked, acquired, error, success] {
            emit operationUiResetRequested();
            if (success) {
                emit libraryReloadRequested(libraryName);
            } else if (locked && !recoveryAttempted) {
                if (recoverLibraryMaintenance(dialogParent, libraryPath, tr("Library upgrade")))
                    startUpgrade(libraryName, libraryPath, libraryDataPath, true);
                else
                    emit libraryManagementOnlyRequested();
            } else {
                if (!acquired)
                    emit openingError(error);
                else
                    emit upgradeFailed(libraryDataPath);
                emit libraryManagementOnlyRequested();
            } }, Qt::QueuedConnection);
    });
}

void LibraryManagementCoordinator::handleCreatorOpeningFailure(const QString &error)
{
    libraryCreator->wait();
    if (retryCreatorAfterLockFailure())
        return;
    emit operationUiResetRequested();
    if (libraryCreator->maintenanceFailure().error != QLockFile::NoError) {
        emit updateFailed(error);
        emit operationAborted();
        return;
    }
    if (!operationLibraryPath.isEmpty() && QFile::exists(LibraryPaths::libraryDatabasePath(operationLibraryPath)) && !DataBaseManagement::isLibraryDatabaseValid(operationLibraryPath)) {
        emit libraryManagementOnlyRequested();
        emit databaseRecoveryRequested(operationLibraryName);
        return;
    }
    emit updateFailed(error);
    emit operationAborted();
}

bool LibraryManagementCoordinator::retryCreatorAfterLockFailure()
{
    if (creatorRecoveryAttempted || libraryCreator->maintenanceFailure().error != QLockFile::LockFailedError)
        return false;
    creatorRecoveryAttempted = true;
    libraryCreator->wait();
    emit operationUiResetRequested();
    if (recoverLibraryMaintenance(dialogParent, operationLibraryPath, tr("Library maintenance"))) {
        QMetaObject::invokeMethod(this, [this] {
            if (creatorIsCreation)
                emit creationStarted();
            else
                emit updateStarted();
            libraryCreator->start(); }, Qt::QueuedConnection);
    } else {
        emit operationAborted();
    }
    return true;
}

void LibraryManagementCoordinator::recoverCurrentLibraryAccess()
{
    const auto libraryName = currentLibraryNameProvider();
    const auto libraryPath = libraries.getPath(libraryName);
    if (!libraryPath.isEmpty() && recoverLibraryMaintenance(dialogParent, libraryPath, tr("Recover library access")))
        loadLibraryAtPath(libraryName, libraryPath, true);
}

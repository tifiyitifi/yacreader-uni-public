#ifndef LIBRARY_MANAGEMENT_COORDINATOR_H
#define LIBRARY_MANAGEMENT_COORDINATOR_H

#include "copy_inheritance.h"

#include <QModelIndex>
#include <QObject>
#include <QString>

#include <functional>
#include <future>
#include <optional>

class AddLibraryDialog;
class CreateLibraryDialog;
class ExportLibraryDialog;
class FolderModel;
class ImportLibraryDialog;
class LibraryCreator;
class PackageManager;
class QSettings;
class QWidget;
class YACReaderLibraries;

namespace YACReader {
class XMLInfoLibraryScanner;
}

class LibraryManagementCoordinator : public QObject
{
    Q_OBJECT

public:
    using CurrentLibraryNameProvider = std::function<QString()>;

    // The folder a page asks to update, with the library it belongs to: a folder id is only
    // unique inside one library, and a page that mixes libraries has to name the one of the
    // row the update was asked from.
    struct FolderUpdateTarget {
        QString libraryName;
        QString libraryPath;
        qulonglong folderId = 0;
    };
    using CurrentFolderProvider = std::function<QModelIndex()>;
    using CurrentFolderUpdateProvider = std::function<std::optional<FolderUpdateTarget>()>;

    LibraryManagementCoordinator(QSettings *settings,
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
                                 QString libraryInfoDialogTitle);

    QList<QPair<QString, QString>> loadLibraries();

    // page-edit: scans `folderId` of one library again, so a file the reader wrote
    // into it is added to the database. False when the scan cannot start - a
    // folder update is already running, or the folder is not in that library -
    // which leaves the file to the next regular scan. `inherit` names the comic
    // the new file was cut from; the scan writes its record as it inserts it.
    bool updateFolderOfLibrary(const QString &libraryName, const QString &libraryPath, qulonglong folderId,
                               const CopyInheritance &inherit = { });
    // The whole library, unless a scan is already running; false means the window
    // should say so instead of queueing a second one.
    bool updateLibraryOf(const QString &libraryName, const QString &libraryPath);

public slots:
    void loadLibrary(const QString &libraryName);
    void showCreateLibraryDialog();
    void showAddLibraryDialog();
    void showExportLibraryDialog();
    void showImportLibraryDialog();
    void createLibrary(const QString &source, const QString &destination, const QString &name);
    void updateCurrentLibrary();
    void updateCurrentFolder();
    void updateFolder(const QModelIndex &folderIndex);
    // Empties a library whose folder holds nothing but its own metadata: the rows
    // of every comic and folder, and the list entries that point at them. The
    // dialog decides whether the metadata is deleted too.
    void emptyCurrentLibrary();
    void rescanCurrentLibraryForXMLInfo();
    void rescanCurrentFolderForXMLInfo();
    void rescanFolderForXMLInfo(const QModelIndex &folderIndex);
    void exportCurrentLibrary(const QString &destinationPath);
    void importLibraryPackage(const QString &packagePath, const QString &destinationPath, const QString &libraryName);
    void addExistingLibrary(QString libraryPath, const QString &libraryName);

    void askToRemoveCurrentLibrary();
    void deleteCurrentLibrary(bool deleteMetadata);
    void renameCurrentLibrary(const QString &newName);
    void openCurrentLibraryFolder();
    void showCurrentLibraryInfo();

    void warnIfLibraryCountIsHigh();
    void showLibraryAlreadyExists(const QString &libraryName);
    void stop();
    void recoverCurrentLibraryAccess();

signals:
    void loadStarted();
    void noLibrariesRequested();
    void libraryReady(const QString &libraryDataPath, bool readOnly);
    void libraryManagementOnlyRequested();
    void databaseRecoveryRequested(const QString &libraryName);
    void upgradeStarted();
    void upgradeFailed(const QString &libraryDataPath);
    void libraryReloadRequested(const QString &libraryName);
    void libraryRecreationRequested(const QString &libraryName, const QString &libraryPath);
    void openingError(const QString &error);

    void creationStarted();
    void updateStarted();
    void operationUiResetRequested();
    void operationAborted();
    void operationFinished();
    void currentLibraryReloadRequested();
    void libraryAdded(const QString &libraryName, const QString &libraryPath);
    void libraryRemoved(const QString &libraryName, bool librariesEmpty);
    void libraryRenamed(const QString &oldName, const QString &newName);
    void folderUpdateFinished(const QString &libraryDataPath, qulonglong folderId);
    void comicAdded(const QString &relativePath, const QString &coverPath);
    void creationFailed(const QString &error);
    void updateFailed(const QString &error);
    void xmlScanStarted();
    void xmlScanFinished();
    void xmlComicScanned(const QString &relativePath, const QString &coverPath);
    void packageFailed(const QString &error);

private:
    bool retryCreatorAfterLockFailure();
    void loadLibraryAtPath(const QString &libraryName, const QString &libraryPath, bool recoveryAttempted = false);
    void updateLibrary(const QString &libraryName, const QString &libraryPath);
    bool startFolderUpdate(const QString &libraryName, const QString &libraryPath, qulonglong folderId,
                           const CopyInheritance &inherit = { });
    void prepareImportedLibrary(const QString &libraryName, const QString &libraryPath);
    void finishAddingLibrary();
    void askToRemoveLibrary(const QString &libraryName);
    void deleteLibrary(const QString &libraryName, bool deleteMetadata);
    bool renameLibrary(const QString &currentName, const QString &newName);
    void startUpgrade(const QString &libraryName, const QString &libraryPath, const QString &libraryDataPath, bool recoveryAttempted = false);
    void handleCreatorOpeningFailure(const QString &error);

    YACReaderLibraries &libraries;
    QWidget *dialogParent;
    CreateLibraryDialog *createLibraryDialog;
    AddLibraryDialog *addLibraryDialog;
    ExportLibraryDialog *exportLibraryDialog;
    ImportLibraryDialog *importLibraryDialog;
    FolderModel *foldersModel;
    CurrentLibraryNameProvider currentLibraryNameProvider;
    CurrentFolderProvider currentFolderProvider;
    CurrentFolderUpdateProvider currentFolderUpdateProvider;
    QString libraryInfoDialogTitle;
    LibraryCreator *libraryCreator;
    PackageManager *packageManager;
    YACReader::XMLInfoLibraryScanner *xmlInfoLibraryScanner;
    QString pendingLibraryName;
    QString pendingLibraryPath;
    QString operationLibraryName;
    QString operationLibraryPath;
    bool creatorRecoveryAttempted { false };
    bool creatorIsCreation { false };
    QString xmlOperationLibraryPath;
    bool xmlRecoveryAttempted { false };
    std::future<void> upgradeFuture;
};

#endif

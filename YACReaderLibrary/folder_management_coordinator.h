#ifndef FOLDER_MANAGEMENT_COORDINATOR_H
#define FOLDER_MANAGEMENT_COORDINATOR_H

#include "yacreader_global.h"

#include <QModelIndex>
#include <QObject>
#include <QString>

#include <functional>
#include <optional>

class FolderModel;
class QWidget;

// The folder a row of the folder panel names, with the library it belongs to. A folder id is
// only unique inside one library, and the all-libraries pages list folders of libraries whose
// tree is not loaded, so the library travels with the folder.
struct FolderTarget {
    qulonglong folderId = 0;
    QString libraryPath;
};

class FolderManagementCoordinator : public QObject
{
    Q_OBJECT

public:
    using CurrentFolderProvider = std::function<QModelIndex()>;
    using SelectedFolderProvider = std::function<QModelIndex()>;
    using LibraryPathProvider = std::function<QString()>;
    using PanelFolderTargetProvider = std::function<std::optional<FolderTarget>()>;

    explicit FolderManagementCoordinator(FolderModel *foldersModel,
                                         QWidget *dialogParent,
                                         CurrentFolderProvider currentFolderProvider,
                                         SelectedFolderProvider selectedFolderProvider,
                                         LibraryPathProvider libraryPathProvider);

    // The folder the panel names when the panel lists folders of libraries that are not
    // loaded. The row, not the loaded tree, is what says where a type goes.
    void setPanelFolderTargetProvider(PanelFolderTargetProvider provider);

    void renameFolder(qulonglong folderId, const QString &libraryPath);
    void setFolderCompleted(qulonglong folderId, const QString &libraryPath, bool completed);
    void setFolderRead(qulonglong folderId, const QString &libraryPath, bool read);
    void setFolderType(qulonglong folderId, const QString &libraryPath, YACReader::FileType type);
    void openFolder(qulonglong folderId, const QString &libraryPath);
    void selectAndSetCustomCover(qulonglong folderId, const QString &libraryPath);
    void setCustomCover(qulonglong folderId, const QString &imagePath);
    void resetCustomCover(qulonglong folderId, const QString &libraryPath);

public slots:
    void addFolderToCurrentFolder();
    void openCurrentFolder();
    void renameCurrentFolder();
    void deleteCurrentFolder();
    void setCurrentFolderCompleted(bool completed);
    void setCurrentFolderRead(bool read);
    void setCurrentFolderType(YACReader::FileType type);
    void selectAndSetCurrentFolderCover();
    void resetCurrentFolderCover();

signals:
    void folderCreationStarted();
    void folderNavigationRequested(const QModelIndex &folder);
    void folderRenamed();
    // The type of a folder and of every comic below it was written. A page that shows rows
    // read from the database has to read them again.
    void folderTypeWritten(qulonglong folderId, const QString &libraryPath);
    void folderAboutToBeDeleted(const QModelIndex &parentFolder);
    void folderDeletionFinished();

private:
    QModelIndex createFolder(const QModelIndex &parent, const QString &parentPath, const QString &folderName);

    enum class RenameError {
        None,
        InvalidName,
        TargetAlreadyExists,
        FileSystemRenameFailed,
        DatabaseUpdateFailed,
        DatabaseUpdateAndRollbackFailed
    };

    struct RenameResult {
        RenameError error { RenameError::None };
        QString folderPath;
        QString databaseError;
    };

    void renameFolder(const QModelIndex &folder, const QString &libraryPath);
    RenameResult renameFolder(const QModelIndex &folder, const QString &libraryPath, const QString &newName);
    void deleteFolder(const QModelIndex &folder, const QString &folderPath);
    void showFolderDeletionError();
    QModelIndex folderIndex(qulonglong folderId, const QString &libraryPath) const;
    void setCustomCover(qulonglong folderId, const QString &libraryPath, const QString &imagePath);

    FolderModel *foldersModel;
    QWidget *dialogParent;
    CurrentFolderProvider currentFolderProvider;
    SelectedFolderProvider selectedFolderProvider;
    LibraryPathProvider libraryPathProvider;
    PanelFolderTargetProvider panelFolderTargetProvider;
};

#endif // FOLDER_MANAGEMENT_COORDINATOR_H

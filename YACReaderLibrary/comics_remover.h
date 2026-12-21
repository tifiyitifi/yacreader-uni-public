#ifndef COMICS_REMOVER_H
#define COMICS_REMOVER_H

#include "comic_deletion.h"

#include <QList>
#include <QModelIndex>
#include <QObject>
#include <QString>

// Moves the files of the selected comics to `trash` (or the recycle bin) through the
// deletion service, then drops the rows from the model. The service removes the `comic` rows,
// so the view is updated without another database write.
//
// `libraryPaths` is parallel to `comicIds`: a unified page mixes libraries, and a comic is
// deleted in the library of its own row. `parentId` is the folder the rows came from, 0 when
// they come from several (the unified page), where no single folder count can be updated.
class ComicsRemover : public QObject
{
    Q_OBJECT
public:
    explicit ComicsRemover(const QModelIndexList &indexList,
                           const QList<qulonglong> &comicIds,
                           const QList<QString> &libraryPaths,
                           qulonglong parentId,
                           YACReader::DeletePolicy policy,
                           QObject *parent = nullptr);

signals:
    void remove(int);
    void removeError();
    void finished();
    void removedItemsFromFolder(qulonglong);

public slots:
    void process();

private:
    QModelIndexList indexList;
    QList<qulonglong> comicIds;
    QList<QString> libraryPaths;
    qulonglong parentId;
    YACReader::DeletePolicy policy;
};

// Deletes the comics of each folder through the service first, then removes the folder rows.
// The folders themselves are only removed from disk when nothing else is left in them.
class FoldersRemover : public QObject
{
    Q_OBJECT
public:
    explicit FoldersRemover(const QModelIndexList &indexList,
                            const QList<QString> &paths,
                            const QList<qulonglong> &folderIds,
                            const QString &libraryPath,
                            YACReader::DeletePolicy policy,
                            QObject *parent = nullptr);

signals:
    void remove(QModelIndex);
    void removeError();
    void finished();

public slots:
    void process();

private:
    QModelIndexList indexList;
    QList<QString> paths;
    QList<qulonglong> folderIds;
    QString libraryPath;
    YACReader::DeletePolicy policy;
};

#endif // COMICS_REMOVER_H

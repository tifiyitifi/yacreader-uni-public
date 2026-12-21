#ifndef YACREADER_LOCAL_CLIENT_H
#define YACREADER_LOCAL_CLIENT_H

#include "comic_db.h"
#include "yacreader_global.h"

#include <QObject>

#include <optional>

class QLocalSocket;

// unified-library: one comic picked at random from the order the reader is following. In the
// unified list the library is the one that holds the order, so it is the one that picks.
struct RandomComicTarget {
    qulonglong libraryId = 0;
    qint64 comicId = 0;
    QString rootPath; // the root of the library the comic belongs to
};

// history: one row of the reading history the library answered with. The comic keeps its
// library-relative path, so `root` is what turns it into a file, and `coverPath` is the cover
// the library already resolved: the reader knows no library of its own.
struct HistoryComic {
    ComicDB comic;
    QString root;
    QString coverPath;
    qulonglong libraryId = 0;
    QString libraryName;
};

class YACReaderLocalClient : public QObject
{
    Q_OBJECT
public:
    explicit YACReaderLocalClient(QObject *parent = nullptr);
    ~YACReaderLocalClient() override;
signals:
    void finished();
public slots:
    void readMessage();
    // position: the index of the opened comic in siblings, -1 if it is not there
    // roots/libraryIds: only for the unified sources; empty when the library did not send them
    // readerType: only for the unified sources; the temporary type of the page, empty when
    // the page follows the type of each comic
    bool requestComicInfo(quint64 libraryId, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position, YACReader::OpenComicSource source,
                          QStringList *roots = nullptr, QList<qulonglong> *libraryIds = nullptr,
                          std::optional<YACReader::FileType> *readerType = nullptr);
    bool sendComicInfo(quint64 libraryId, ComicDB &comic);
    // unified-library: the next comic can belong to another library, 0 meaning this one
    bool sendComicInfo(quint64 libraryId, ComicDB &comic, qulonglong nextComicId, quint64 nextLibraryId = 0);
    // The library moves the file to the trash and deletes the comic from its database; a
    // refusal is explained in `error` and nothing is deleted. `permanent` erases the file
    // instead of moving it to the deleted items.
    bool deleteComic(quint64 libraryId, qulonglong comicId, bool permanent = false, QString *error = nullptr);
    // unified-library: a random comic of the unified order or of the unified search, never
    // the one in `excludeComicId`. False when there is no other comic or the library cannot
    // answer, which leaves the reader with the order it already has.
    bool requestRandomComic(quint64 libraryId, qulonglong excludeComicId, YACReader::OpenComicSource source,
                            RandomComicTarget *target, QString *error = nullptr);
    // history: one page of the reading history, the most recently opened first. `libraryId` 0
    // asks for every library. False when the library cannot answer, which is every library
    // older than this message.
    bool requestHistory(quint64 libraryId, int offset, int limit, QList<HistoryComic> *rows, QString *error = nullptr);
    // page-edit: asks the library to scan `folderId` of the library rooted at
    // `libraryRoot`, so the file the reader just wrote is added to it. The answer
    // means "accepted": the scan runs on the library side. False when the library
    // cannot be reached or does not know the message.
    bool registerComicFile(quint64 libraryId, const QString &libraryRoot, qulonglong folderId,
                           const QString &path, qint64 sourceComicInfoId, bool inheritMetadata,
                           bool inheritLists, QString *error = nullptr);
    // locate-in-library: asks the library window to show the comic in its folder and select
    // it. `libraryRoot` identifies the library even when the id is stale. False when the
    // library cannot be reached, has no window, or the comic is no longer in it; `error`
    // says which.
    bool locateComic(quint64 libraryId, const QString &libraryRoot, qulonglong comicId,
                     const QString &comicPath, QString *error = nullptr);

private:
    // Sends one size-prefixed message and waits for the size-prefixed answer, which is what
    // the two request/answer messages of the library need.
    bool exchange(const QByteArray &block, QByteArray &reply, QString *error = nullptr);

    QLocalSocket *localSocket;
};

#endif // YACREADER_LOCAL_CLIENT_H

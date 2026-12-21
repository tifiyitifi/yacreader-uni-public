#ifndef YACREADER_LOCAL_SERVER_H
#define YACREADER_LOCAL_SERVER_H

#include "comic_deletion.h"
#include "yacreader_global.h"

#include <QList>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>

#include <functional>
#include <memory>
#include <optional>

class QLocalServer;
class QLocalSocket;
class ComicDB;

// unified-library: one answer to "what is next to this comic in the reader". The comics
// keep their library-relative path; `roots` holds the library root of each one, because a
// page can mix libraries.
struct UnifiedSiblings {
    QList<ComicDB> comics;
    QList<QString> roots;
    QList<qulonglong> libraryIds;
    qint32 position = -1;
};

// unified-library: one comic picked at random from the order the reader is following. The
// reader cannot pick it itself: in the unified list it only holds a window of the order.
struct UnifiedRandomComic {
    qulonglong libraryId = 0;
    qint64 comicId = 0;
    QString rootPath;
};

// history: one page of the reading history. The rows keep their library-relative path and
// carry the root and the cover they need, because the reader has no library of its own: the
// reader only knows the root of the comic it is showing.
struct HistoryAnswer {
    QList<ComicDB> comics;
    QStringList roots;
    QList<qulonglong> libraryIds;
    QStringList coverPaths;
    // the name of each library, for the list that mixes them
    QStringList libraryNames;
};

class YACReaderLocalServer : public QObject
{
    Q_OBJECT
public:
    using UnifiedSiblingsProvider = std::function<std::optional<UnifiedSiblings>(
            quint64 libraryId, qint64 comicId, YACReader::OpenComicSource::Source source)>;
    // unified-library: the type the unified page is being read with, empty when the page
    // follows the type of each comic
    using UnifiedTypeProvider = std::function<std::optional<YACReader::FileType>()>;
    // unified-library: a random comic of the order the reader is following, empty when the
    // order is gone or holds no other comic
    using UnifiedRandomProvider = std::function<std::optional<UnifiedRandomComic>(
            quint64 libraryId, qint64 comicId, YACReader::OpenComicSource::Source source)>;
    // history: a page of the reading history of `libraryId`, or of every library when it is 0
    using HistoryProvider = std::function<std::optional<HistoryAnswer>(quint64 libraryId, int offset, int limit)>;
    // page-edit: scans one folder of a library again, so a file the reader wrote into
    // it is added. The answer is "accepted", not "added": the scan runs later.
    using RegisterComicProvider = std::function<bool(quint64 libraryId, const QString &libraryRoot,
                                                     qulonglong folderId, const QString &path,
                                                     qint64 sourceComicInfoId, bool inheritMetadata, bool inheritLists,
                                                     QString *error)>;
    // locate-in-library: brings the window to the front and shows the comic in its folder.
    // `libraryRoot` is the root the reader knows, which identifies the library even when the
    // id is stale; `comicPath` is the file the reader has on screen. The window runs it on
    // its own thread, because only the window can navigate.
    using LocateComicProvider = std::function<bool(quint64 libraryId, const QString &libraryRoot,
                                                   qulonglong comicId, const QString &comicPath,
                                                   QString *error)>;

    explicit YACReaderLocalServer(QObject *parent = nullptr);

    // unified-library: the window answers with the siblings of a unified page or search.
    void setUnifiedSiblingsProvider(UnifiedSiblingsProvider provider);
    // unified-library: the window also answers with the temporary type of that page.
    void setUnifiedTypeProvider(UnifiedTypeProvider provider);
    // unified-library: the window picks the random comic, because the order lives there.
    void setUnifiedRandomProvider(UnifiedRandomProvider provider);
    // history: the window reads the history, because the libraries are its own
    void setHistoryProvider(HistoryProvider provider);
    // page-edit: the window starts the folder scan, because the library is its own
    void setRegisterComicProvider(RegisterComicProvider provider);
    // locate-in-library: the window is the only side that can show a folder
    void setLocateComicProvider(LocateComicProvider provider);

    // unified-library: listens again after close(), so a restart that never started a new
    // process can leave the window as it was instead of without a single-instance socket.
    bool listen();

signals:
    void comicUpdated(quint64 libraryId, const ComicDB &comic);
    // unified-library / reader: a comic the reader deleted no longer exists in the library
    void comicDeleted(quint64 libraryId, quint64 comicId);
public slots:
    bool isListening();
    void sendResponse();
    static bool isRunning();
    void close();

private:
    // void run();
    QLocalServer *localServer;
    QMutex providerMutex;
    std::shared_ptr<UnifiedSiblingsProvider> unifiedSiblingsProvider;
    std::shared_ptr<UnifiedTypeProvider> unifiedTypeProvider;
    std::shared_ptr<UnifiedRandomProvider> unifiedRandomProvider;
    std::shared_ptr<HistoryProvider> historyProvider;
    std::shared_ptr<RegisterComicProvider> registerComicProvider;
    std::shared_ptr<LocateComicProvider> locateComicProvider;
};

class YACReaderClientConnectionWorker : public QThread
{
    Q_OBJECT
public:
    using UnifiedSiblingsProvider = YACReaderLocalServer::UnifiedSiblingsProvider;
    using UnifiedTypeProvider = YACReaderLocalServer::UnifiedTypeProvider;
    using UnifiedRandomProvider = YACReaderLocalServer::UnifiedRandomProvider;
    using HistoryProvider = YACReaderLocalServer::HistoryProvider;
    using RegisterComicProvider = YACReaderLocalServer::RegisterComicProvider;
    using LocateComicProvider = YACReaderLocalServer::LocateComicProvider;

    YACReaderClientConnectionWorker(QLocalSocket *clientConnection,
                                    UnifiedSiblingsProvider unifiedSiblingsProvider = { },
                                    UnifiedTypeProvider unifiedTypeProvider = { },
                                    UnifiedRandomProvider unifiedRandomProvider = { },
                                    HistoryProvider historyProvider = { },
                                    RegisterComicProvider registerComicProvider = { },
                                    LocateComicProvider locateComicProvider = { });
    ~YACReaderClientConnectionWorker() override;
signals:
    void comicUpdated(quint64 libraryId, const ComicDB &comic);
    void comicDeleted(quint64 libraryId, quint64 comicId);

private:
    static QMutex dbMutex;
    // static int count;
    void run() override;

    // position: the index of the opened comic in siblings, -1 if it is not there
    void getComicInfo(quint64 libraryId, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position);
    void getComicInfoFromReadingList(quint64 libraryId, const YACReader::OpenComicSource &source, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position);
    // the comics waiting in `trash`: the reader follows the Trash page
    void getComicInfoFromTrash(quint64 libraryId, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position);
    // the comics the reader followed from the history panel, in its order: the page it was
    // opened from, which can mix every library
    void getComicInfoFromHistory(quint64 libraryId, const YACReader::OpenComicSource &source, ComicDB &comic,
                                 QList<ComicDB> &siblings, qint32 &position, QStringList &roots, QList<qulonglong> &libraryIds);
    void updateComic(quint64 libraryId, ComicDB &comic);
    void updateComic(quint64 libraryId, ComicDB &comic, qulonglong nextComicId, quint64 nextLibraryId);
    // the file and its `comic` row; the reader asked for it
    bool deleteComic(quint64 libraryId, qulonglong comicId, YACReader::DeleteMode mode, QString *error);
    // one size-prefixed answer, sent in one place so both new messages can use it
    void sendBlock(const QByteArray &block);

    QLocalSocket *clientConnection;
    YACReader::OpenComicSource::Source currentSource { YACReader::OpenComicSource::Folder };
    UnifiedSiblingsProvider unifiedSiblingsProvider;
    UnifiedTypeProvider unifiedTypeProvider;
    UnifiedRandomProvider unifiedRandomProvider;
    HistoryProvider historyProvider;
    RegisterComicProvider registerComicProvider;
    LocateComicProvider locateComicProvider;
};

#endif // YACREADER_LOCAL_SERVER_H

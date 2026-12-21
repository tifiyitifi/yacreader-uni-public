#include "yacreader_local_server.h"

#include "QsLog.h"
#include "comic_db.h"
#include "comic_deletion.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "table_projection.h"
#include "yacreader_global.h"
#include "yacreader_libraries.h"

#include <QCoreApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QSqlQuery>
#include <QSqlRecord>

using namespace YACReader;

QMutex YACReaderClientConnectionWorker::dbMutex;
// int YACReaderClientConnectionWorker::count = 0;
YACReaderLocalServer::YACReaderLocalServer(QObject *parent)
    : QObject(parent)
{
    localServer = new QLocalServer(this);
    QLocalServer::removeServer(YACREADERLIBRARY_GUID);
    if (!listen()) {
        QLOG_ERROR() << "Unable to create local server";
    }

    connect(localServer, &QLocalServer::newConnection, this, &YACReaderLocalServer::sendResponse);
}

bool YACReaderLocalServer::listen()
{
    if (localServer->isListening())
        return true;

    return localServer->listen(YACREADERLIBRARY_GUID);
}

bool YACReaderLocalServer::isListening()
{
    return localServer->isListening();
}

/*void YACReaderLocalServer::run()
{
        while(1)
                exec();
}*/

void YACReaderLocalServer::setUnifiedSiblingsProvider(UnifiedSiblingsProvider provider)
{
    QMutexLocker locker(&providerMutex);
    if (!provider)
        unifiedSiblingsProvider.reset();
    else
        unifiedSiblingsProvider = std::make_shared<UnifiedSiblingsProvider>(std::move(provider));
}

void YACReaderLocalServer::setUnifiedTypeProvider(UnifiedTypeProvider provider)
{
    QMutexLocker locker(&providerMutex);
    if (!provider)
        unifiedTypeProvider.reset();
    else
        unifiedTypeProvider = std::make_shared<UnifiedTypeProvider>(std::move(provider));
}

void YACReaderLocalServer::setUnifiedRandomProvider(UnifiedRandomProvider provider)
{
    QMutexLocker locker(&providerMutex);
    if (!provider)
        unifiedRandomProvider.reset();
    else
        unifiedRandomProvider = std::make_shared<UnifiedRandomProvider>(std::move(provider));
}

void YACReaderLocalServer::setHistoryProvider(HistoryProvider provider)
{
    QMutexLocker locker(&providerMutex);
    if (!provider)
        historyProvider.reset();
    else
        historyProvider = std::make_shared<HistoryProvider>(std::move(provider));
}

void YACReaderLocalServer::setRegisterComicProvider(RegisterComicProvider provider)
{
    QMutexLocker locker(&providerMutex);
    if (!provider)
        registerComicProvider.reset();
    else
        registerComicProvider = std::make_shared<RegisterComicProvider>(std::move(provider));
}

void YACReaderLocalServer::setLocateComicProvider(LocateComicProvider provider)
{
    QMutexLocker locker(&providerMutex);
    if (!provider)
        locateComicProvider.reset();
    else
        locateComicProvider = std::make_shared<LocateComicProvider>(std::move(provider));
}

void YACReaderLocalServer::sendResponse()
{
    QLocalSocket *clientConnection = localServer->nextPendingConnection();
    // connect(clientConnection, SIGNAL(disconnected()),clientConnection, SLOT(deleteLater()));
    clientConnection->setParent(0);

    // The worker runs on its own thread, so it gets its own copy: a provider installed or
    // removed while a request is in flight cannot change it under its feet.
    UnifiedSiblingsProvider provider;
    UnifiedTypeProvider typeProvider;
    UnifiedRandomProvider randomProvider;
    HistoryProvider history;
    RegisterComicProvider registerComic;
    LocateComicProvider locateComic;
    {
        QMutexLocker locker(&providerMutex);
        if (unifiedSiblingsProvider)
            provider = *unifiedSiblingsProvider;
        if (unifiedTypeProvider)
            typeProvider = *unifiedTypeProvider;
        if (unifiedRandomProvider)
            randomProvider = *unifiedRandomProvider;
        if (historyProvider)
            history = *historyProvider;
        if (registerComicProvider)
            registerComic = *registerComicProvider;
        if (locateComicProvider)
            locateComic = *locateComicProvider;
    }

    auto worker = new YACReaderClientConnectionWorker(clientConnection, std::move(provider), std::move(typeProvider), std::move(randomProvider), std::move(history), std::move(registerComic), std::move(locateComic));
    if (worker != 0) {
        clientConnection->moveToThread(worker);
        connect(worker, &YACReaderClientConnectionWorker::comicUpdated, this, &YACReaderLocalServer::comicUpdated);
        connect(worker, &YACReaderClientConnectionWorker::comicDeleted, this, &YACReaderLocalServer::comicDeleted);
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    QLOG_TRACE() << "connection incoming";
    // clientConnection->waitForBytesWritten();*/
    // clientConnection->disconnectFromServer();
}

bool YACReaderLocalServer::isRunning()
{
    QLocalSocket socket;
    socket.connectToServer(YACREADERLIBRARY_GUID);
    if (socket.waitForConnected(500))
        return true; // Server is running (another instance of YACReaderLibrary has been launched)
    return false;
}

void YACReaderLocalServer::close()
{
    localServer->close();
}

YACReaderClientConnectionWorker::YACReaderClientConnectionWorker(QLocalSocket *cc, UnifiedSiblingsProvider provider, UnifiedTypeProvider typeProvider, UnifiedRandomProvider randomProvider, HistoryProvider history, RegisterComicProvider registerComic, LocateComicProvider locateComic)
    : QThread(), clientConnection(cc), unifiedSiblingsProvider(std::move(provider)), unifiedTypeProvider(std::move(typeProvider)), unifiedRandomProvider(std::move(randomProvider)), historyProvider(std::move(history)), registerComicProvider(std::move(registerComic)), locateComicProvider(std::move(locateComic))
{
}

YACReaderClientConnectionWorker::~YACReaderClientConnectionWorker()
{
}
/*#include <QFile>
#include <QTextStream>
#include <QDateTime>*/
void YACReaderClientConnectionWorker::run()
{
    /*{
        QFile f(QString("c:/temp/thread%1.txt").arg(count));
        f.open(QIODevice::Append);
        QTextStream out(&f);
        out << QString("Thread%1 starts").arg(count) << endl;
        f.close();
        }
        uint t1 = QDateTime::currentMSecsSinceEpoch();*/

    quint64 libraryId;
    ComicDB comic;
    OpenComicSource source = { OpenComicSource::ReadingList, 0 };
    qulonglong nextComicId;
    int tries = 0;
    int dataAvailable = 0;
    QByteArray packageSize;
    clientConnection->waitForReadyRead(1000);
    while (((long unsigned int)packageSize.size() < sizeof(quint32)) && (tries < 20)) {
        packageSize.append(clientConnection->read(sizeof(quint32) - packageSize.size()));
        clientConnection->waitForReadyRead(100);
        if (dataAvailable == packageSize.size()) {
            tries++;
        }
        dataAvailable = packageSize.size();
    }
    if (tries == 20) {
        QLOG_ERROR() << "Local connection: unable to read the message size" << clientConnection->errorString();
        return;
    }

    QDataStream sizeStream(packageSize);
    sizeStream.setVersion(QDataStream::Qt_4_8);
    quint32 totalSize = 0;
    sizeStream >> totalSize;

    tries = 0;
    QByteArray data;
    int dataRead = 0;
    while ((quint32)data.size() < totalSize && tries < 200) {
        data.append(clientConnection->readAll());
        if ((quint32)data.length() < totalSize)
            clientConnection->waitForReadyRead(100);
        if (dataRead == data.length()) // no bytes were read
            tries++;
        dataRead = data.length();
    }
    if (tries == 200) {
        QLOG_ERROR() << QString("Local connection: unable to read message (%1,%2)").arg(data.size()).arg(totalSize);
        return;
    }
    QDataStream dataStream(data);
    quint8 msgType;
    dataStream >> msgType;

    switch (msgType) {
    case YACReader::RequestComicInfo: {
        dataStream >> libraryId;
        dataStream >> source;
        dataStream >> comic;
        currentSource = source.source;

        // history: the page the comic was opened from, appended after the fields an older
        // reader writes. A reader that does not send them asks for the first page.
        if (source.source == OpenComicSource::History && dataStream.status() == QDataStream::Ok && !dataStream.atEnd()) {
            qint32 historyOffset = 0;
            quint8 historyEveryLibrary = 0;
            dataStream >> historyOffset;
            dataStream >> historyEveryLibrary;
            if (dataStream.status() == QDataStream::Ok) {
                source.historyOffset = qMax(0, historyOffset);
                source.historyEveryLibrary = historyEveryLibrary != 0;
            }
        }

        QList<ComicDB> siblings;
        qint32 position = -1;
        std::optional<UnifiedSiblings> unified;
        // unified-library: the root of every sibling and the library it belongs to, so the
        // reader can build the path of a comic of another library. History needs them too:
        // its page can mix every library.
        QStringList roots;
        QList<qulonglong> libraryIds;
        bool canSendRoots = false;

        // unified-library: the window answers for the unified page, the unified search, and
        // the Trash page, because only it has the order of every library.
        if (unifiedSiblingsProvider &&
            (source.source == OpenComicSource::Unified || source.source == OpenComicSource::UnifiedSearch || source.source == OpenComicSource::Trash))
            unified = unifiedSiblingsProvider(libraryId, comic.file.id.value(), source.source);

        if (unified && unified->position >= 0 && unified->position < unified->comics.size()) {
            comic = unified->comics.at(unified->position);
            siblings = unified->comics;
            position = unified->position;
            roots = unified->roots;
            libraryIds = unified->libraryIds;
            canSendRoots = true;
        } else if (source.source == OpenComicSource::ReadingList) {
            getComicInfoFromReadingList(libraryId, source, comic, siblings, position);
        } else if (source.source == OpenComicSource::History) {
            getComicInfoFromHistory(libraryId, source, comic, siblings, position, roots, libraryIds);
            canSendRoots = true;
        } else if (source.source == OpenComicSource::Trash) {
            // the window could not answer (it is not on the Trash page any more): at least
            // the opened comic can be read on its own
            getComicInfoFromTrash(libraryId, comic, siblings, position);
        } else {
            // also the fallback when the comic is not in the unified list any more
            getComicInfo(libraryId, comic, siblings, position);
            unified.reset();
        }

        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << comic;
        out << siblings;
        out << position;
        if (canSendRoots) {
            out << roots;
            out << libraryIds;

            // unified-library: the type of the page, appended after the fields an older
            // reader already knows. -1 tells it to use the type of every comic, which is what
            // a history page does.
            qint8 readerType = -1;
            if (unified && unifiedTypeProvider) {
                if (const auto type = unifiedTypeProvider())
                    readerType = static_cast<qint8>(*type);
            }
            out << readerType;
        }
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));

        int written = 0;
        tries = 0;
        while (written != block.size() && tries < 200) {
            int ret = clientConnection->write(block);
            clientConnection->waitForBytesWritten(10);
            if (ret != -1) {
                written += ret;
                clientConnection->flush();
            } else
                tries++;
        }
        if (tries == 200 && written != block.size()) {
            QLOG_ERROR() << QString("Local connection (comic info requested): unable to send response (%1,%2)").arg(written).arg(block.size());
        }
        break;
    }
    case YACReader::SendComicInfo: {
        bool nextComicInfoAvailable;

        dataStream >> libraryId;
        dataStream >> comic;

        if (dataStream.atEnd()) {
            nextComicInfoAvailable = false;
        } else {
            nextComicInfoAvailable = true;
            dataStream >> nextComicId;
        }

        // unified-library: the next comic can be in another library, and the reading state
        // has to be written there, not in the library of the comic that just ended.
        quint64 nextLibraryId = libraryId;
        if (!dataStream.atEnd())
            dataStream >> nextLibraryId;

        if (nextComicInfoAvailable) {
            // A deleted comic has no `comic` row to mark as reading; its own progress is
            // written by `comic_info.id` and that is all the reader needs.
            if (currentSource == OpenComicSource::Trash)
                updateComic(libraryId, comic);
            else
                updateComic(libraryId, comic, nextComicId, nextLibraryId);
        } else {
            updateComic(libraryId, comic);
        }
        break;
    }
    case YACReader::DeleteComic: {
        qulonglong comicId = 0;
        dataStream >> libraryId;
        dataStream >> comicId;

        // appended: an older reader sends no mode and asks for a normal deletion
        quint8 mode = 0;
        if (dataStream.status() == QDataStream::Ok && !dataStream.atEnd())
            dataStream >> mode;

        // The reader deletes through the library, so the file and its row go together and
        // nothing is left behind as a missing comic or an orphan file.
        QString error;
        const bool deleted = deleteComic(libraryId, comicId, mode == 1 ? DeleteMode::Permanent : DeleteMode::Normal, &error);

        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << (quint8)(deleted ? 1 : 0);
        out << error;
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));
        sendBlock(block);
        break;
    }
    case YACReader::RequestRandomComic: {
        qulonglong excludeComicId = 0;
        dataStream >> libraryId;
        dataStream >> excludeComicId;
        YACReader::OpenComicSource source { YACReader::OpenComicSource::Folder, 0 };
        if (!dataStream.atEnd())
            dataStream >> source;

        // Only the unified order has to be asked for: the reader holds a window of it, not
        // the whole list. A folder and a reading list are already in the reader, which picks
        // from them without asking.
        std::optional<UnifiedRandomComic> random;
        if (unifiedRandomProvider)
            random = unifiedRandomProvider(libraryId, static_cast<qint64>(excludeComicId), source.source);

        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << (quint8)(random.has_value() ? 1 : 0);
        out << (quint64)(random ? random->libraryId : 0);
        out << (qint64)(random ? random->comicId : 0);
        out << (random ? random->rootPath : QString());
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));
        sendBlock(block);
        break;
    }
    case YACReader::RequestHistory: {
        qulonglong requestedLibraryId = 0;
        qint32 offset = 0;
        qint32 limit = 0;
        dataStream >> requestedLibraryId;
        dataStream >> offset;
        dataStream >> limit;

        std::optional<HistoryAnswer> answer;
        if (historyProvider)
            answer = historyProvider(requestedLibraryId, offset, limit);

        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << (quint8)(answer.has_value() ? 1 : 0);
        if (answer) {
            out << answer->comics;
            out << answer->roots;
            out << answer->libraryIds;
            out << answer->coverPaths;
            out << answer->libraryNames;
        }
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));
        sendBlock(block);
        break;
    }
    case YACReader::RegisterComicFile: {
        qulonglong requestedLibraryId = 0;
        QString libraryRoot;
        qulonglong folderId = 0;
        QString path;
        qint64 sourceComicInfoId = 0;
        bool inheritMetadata = false;
        bool inheritLists = false;
        dataStream >> requestedLibraryId;
        dataStream >> libraryRoot;
        dataStream >> folderId;
        dataStream >> path;
        // A reader older than the inheritance fields ends the stream here; the
        // file is still registered, it just keeps no record of the original.
        if (dataStream.status() == QDataStream::Ok) {
            dataStream >> sourceComicInfoId;
            dataStream >> inheritMetadata;
            dataStream >> inheritLists;
        }
        if (dataStream.status() != QDataStream::Ok) {
            sourceComicInfoId = 0;
            inheritMetadata = false;
            inheritLists = false;
        }

        QString error;
        const bool accepted = registerComicProvider
                ? registerComicProvider(requestedLibraryId, libraryRoot, folderId, path,
                                        sourceComicInfoId, inheritMetadata, inheritLists, &error)
                : false;
        if (!accepted && error.isEmpty())
            error = QStringLiteral("YACReader Library cannot add files to its folders.");

        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << (quint8)(accepted ? 1 : 0);
        out << error;
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));
        sendBlock(block);
        break;
    }
    case YACReader::LocateComic: {
        qulonglong requestedLibraryId = 0;
        QString libraryRoot;
        qulonglong comicId = 0;
        QString comicPath;
        dataStream >> requestedLibraryId;
        dataStream >> libraryRoot;
        dataStream >> comicId;
        dataStream >> comicPath;

        QString error;
        bool shown = false;
        if (locateComicProvider) {
            shown = locateComicProvider(requestedLibraryId, libraryRoot, comicId, comicPath, &error);
        } else {
            // The headless server holds the same socket name but has no window: say so
            // instead of leaving the reader waiting for an answer.
            error = QCoreApplication::translate("YACReaderLibrary",
                                                "YACReader Library is running without a window, so it cannot show comics.");
        }

        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << (quint8)(shown ? 1 : 0);
        out << error;
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));
        sendBlock(block);
        break;
    }
    }

    clientConnection->waitForDisconnected();
    clientConnection->deleteLater();
    /*count++;
        uint t2 = QDateTime::currentMSecsSinceEpoch();
        {
        QFile f(QString("c:/temp/thread%1.txt").arg(count));
        f.open(QIODevice::Append);
        QTextStream out(&f);
        out << QString("Thread%1 ends : time - %2").arg(count).arg(t2-t1) << endl;
        f.close();
        }*/
}

static ComicDB loadRequestedComic(quint64 libraryId, qulonglong id)
{
    if (auto comic = DBHelper::getComicInfo(libraryId, id)) {
        return *comic;
    }

    ComicDB missing;
    missing.file.id = ComicId(id);
    return missing;
}

void YACReaderClientConnectionWorker::getComicInfo(quint64 libraryId, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position)
{
    QMutexLocker locker(&dbMutex);
    comic = loadRequestedComic(libraryId, comic.file.id.value());
    siblings = DBHelper::getSiblings(libraryId, comic.file.folderId.value());
    position = siblings.indexOf(comic);
}

void YACReaderClientConnectionWorker::getComicInfoFromTrash(quint64 libraryId, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position)
{
    QMutexLocker locker(&dbMutex);

    const auto trashId = comic.file.id.value();
    const auto libraryPath = DBHelper::getLibraries().getPath(libraryId);

    bool found = false;
    ComicDB loaded;
    loaded.file.id = ComicId(trashId);

    QString connectionName;
    {
        QSqlDatabase db = DataBaseManagement::loadDatabase(LibraryPaths::libraryDataPath(libraryPath));
        if (db.isValid()) {
            QSqlQuery query(db);
            query.prepare("SELECT rc.storedPath, rc.originalName, rc.originalFolderId, " +
                          TableProjection::selectList("ci", ComicInfo::columns()) +
                          " FROM trash_comic rc INNER JOIN comic_info ci ON (ci.id = rc.comicInfoId)"
                          " WHERE rc.id = :id");
            query.bindValue(":id", trashId);
            if (query.exec() && query.next()) {
                const auto infoIndexes = TableProjection::columnIndexes(query.record(), "ci", ComicInfo::columns());
                loaded.info = ComicInfo::fromQuery(query, infoIndexes);
                loaded.file.path = query.value(0).toString();
                loaded.file.fileName = query.value(1).toString();
                loaded.file.folderId = FolderId(query.value(2).toULongLong());
                found = true;
            }
            connectionName = db.connectionName();
        }
    }
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);

    if (found)
        comic = loaded;

    siblings = { comic };
    position = found ? 0 : -1;
}

void YACReaderClientConnectionWorker::getComicInfoFromReadingList(quint64 libraryId, const OpenComicSource &source, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position)
{
    QMutexLocker locker(&dbMutex);
    comic = loadRequestedComic(libraryId, comic.file.id.value());
    QList<ListItemId> entryIds;
    siblings = DBHelper::getReadingListFullContent(libraryId, source.sourceId, &entryIds);

    // the entry can be gone, or show another comic, since the library started the reader
    position = -1;
    for (qsizetype i = 0; i < entryIds.size(); i++) {
        if (entryIds.at(i).id == source.entryId && siblings.at(i) == comic) {
            position = i;
            break;
        }
    }
    if (position == -1)
        position = siblings.indexOf(comic);
}

// The history panel shows a page of rows, and the reader walks that list: the previous and
// next keys move through the page it came from, which can be any page of the history and can
// mix every library. A comic that is no longer part of it (it was read long ago, or the page it
// was on is gone) opens on its own, with `position` -1, which is what the reader already does
// for a comic that is not in the list it asked for.
void YACReaderClientConnectionWorker::getComicInfoFromHistory(quint64 libraryId, const OpenComicSource &source, ComicDB &comic,
                                                              QList<ComicDB> &siblings, qint32 &position,
                                                              QStringList &roots, QList<qulonglong> &libraryIds)
{
    QMutexLocker locker(&dbMutex);
    comic = loadRequestedComic(libraryId, comic.file.id.value());

    // An empty list of ids is every library of the application.
    const QList<qulonglong> ids = source.historyEveryLibrary ? QList<qulonglong> { } : QList<qulonglong> { libraryId };
    // The panel page size is a setting; the reader is given the first `HistoryPageRows` rows of
    // the page it was opened from, which covers the default page size and every page of a
    // larger one from its first row.
    const auto rows = DBHelper::history(ids, HistoryPageRows, source.historyOffset);

    siblings.clear();
    siblings.reserve(rows.size());
    roots.clear();
    roots.reserve(rows.size());
    libraryIds.clear();
    libraryIds.reserve(rows.size());
    for (const auto &row : rows) {
        siblings.append(row.comic);
        roots.append(row.libraryPath);
        libraryIds.append(row.libraryId);
    }

    // A comic id is only unique inside its library, and a merged page can hold the same id
    // twice: the row is found by both.
    position = -1;
    for (qsizetype index = 0; index < siblings.size(); ++index) {
        if (siblings.at(index).file.id == comic.file.id && libraryIds.at(index) == libraryId) {
            position = static_cast<qint32>(index);
            break;
        }
    }
}

// The reader sends only its current page: the last page means that the comic was read. The other updates of a comic
// must not apply this rule, or a new comic or an unread comic with 1 page becomes read.
static void markAsReadOnTheLastPage(ComicInfo &info)
{
    if (info.currentPage == info.numPages.toInt()) {
        info.read = true;
    }
}

void YACReaderClientConnectionWorker::updateComic(quint64 libraryId, ComicDB &comic)
{
    QMutexLocker locker(&dbMutex);
    markAsReadOnTheLastPage(comic.info);
    DBHelper::update(libraryId, comic.info);
    emit comicUpdated(libraryId, comic);
}

void YACReaderClientConnectionWorker::updateComic(quint64 libraryId, ComicDB &comic, qulonglong nextComicId, quint64 nextLibraryId)
{
    QMutexLocker locker(&dbMutex);
    markAsReadOnTheLastPage(comic.info);
    DBHelper::update(libraryId, comic.info);
    DBHelper::setComicAsReading(nextLibraryId, ComicId(nextComicId));

    // Trade-off, left as is on purpose: the next comic is marked as opened in its own
    // library, but only `comic` is reported. A unified page therefore refreshes the row of
    // the comic that was just read and keeps the "opened" mark of the next row as it was
    // until that page is loaded again. Reporting the next comic too would take a second
    // message (and a second row refresh) on every page turn, for one secondary marker, so
    // it is not done.
    emit comicUpdated(libraryId, comic);
}

bool YACReaderClientConnectionWorker::deleteComic(quint64 libraryId, qulonglong comicId, DeleteMode mode, QString *error)
{
    QMutexLocker locker(&dbMutex);

    // A permanent deletion only exists inside the Trash; anything else is refused
    // even when the client asks for it.
    if (mode == DeleteMode::Permanent && currentSource != OpenComicSource::Trash) {
        if (error != nullptr)
            *error = QCoreApplication::translate("YACReader", "A comic can only be deleted permanently from the Trash.");
        return false;
    }

    // an unknown library id resolves to an empty path, which the deletion refuses with a
    // localized reason
    const auto libraryPath = DBHelper::getLibraries().getPath(libraryId);
    const bool deleted = currentSource == OpenComicSource::Trash
            ? YACReader::deleteTrashComicFromLibrary(libraryPath, comicId, mode, error)
            : YACReader::deleteComicFromLibrary(libraryPath, comicId, YACReader::deletePreferences().policy, DeleteMode::Normal, error);
    if (!deleted)
        return false;

    emit comicDeleted(libraryId, comicId);
    return true;
}

void YACReaderClientConnectionWorker::sendBlock(const QByteArray &block)
{
    int written = 0;
    int tries = 0;
    while (written != block.size() && tries < 200) {
        const int ret = clientConnection->write(block);
        clientConnection->waitForBytesWritten(10);
        if (ret != -1) {
            written += ret;
            clientConnection->flush();
        } else {
            tries++;
        }
    }
    if (tries == 200 && written != block.size())
        QLOG_ERROR() << QString("Local connection: unable to send the response (%1,%2)").arg(written).arg(block.size());
}

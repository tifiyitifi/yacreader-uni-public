#include "yacreader_local_client.h"

#include "QsLog.h"
#include "comic_db.h"
#include "yacreader_global.h"

#include <QLocalSocket>

using namespace YACReader;

namespace {

// Reads exactly `size` bytes into `data`, waiting only when there is nothing left to read.
// `waitForReadyRead()` waits for *new* bytes, so asking it while the answer is already
// buffered blocks until the timeout: that made every request look as if the library had
// taken a second to answer.
bool readBytes(QLocalSocket *socket, QByteArray &data, qsizetype size, int timeout)
{
    while (data.size() < size) {
        if (socket->bytesAvailable() == 0 && !socket->waitForReadyRead(timeout))
            return false;

        const auto chunk = socket->read(size - data.size());
        if (chunk.isEmpty())
            return false;

        data.append(chunk);
    }

    return true;
}

}

YACReaderLocalClient::YACReaderLocalClient(QObject *parent)
    : QObject(parent)
{
    localSocket = new QLocalSocket(this);

    // connect(localSocket, SIGNAL(readyRead()), this, SLOT(readMessage()));

    /*connect(socket, SIGNAL(error(QLocalSocket::LocalSocketError)),
                        this, SLOT(displayError(QLocalSocket::LocalSocketError)));*/
}
YACReaderLocalClient::~YACReaderLocalClient()
{
    delete localSocket;
}
// información de comic recibida...
void YACReaderLocalClient::readMessage()
{
}
#include <QMessageBox>

bool YACReaderLocalClient::requestComicInfo(quint64 libraryId, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position, OpenComicSource source,
                                            QStringList *roots, QList<qulonglong> *libraryIds, std::optional<YACReader::FileType> *readerType)
{
    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_4_8);
    out << (quint32)0;
    out << (quint8)YACReader::RequestComicInfo;
    out << libraryId;
    out << source;
    out << comic;
    if (source.source == OpenComicSource::History) {
        // history: the page the reader was opened from, appended after the comic. An older
        // library stops reading after the comic and simply opens the first page.
        out << (qint32)source.historyOffset;
        out << (quint8)(source.historyEveryLibrary ? 1 : 0);
    }
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));

    QByteArray data;
    if (!exchange(block, data))
        return false;

    QDataStream dataStream(data);
    dataStream.setVersion(QDataStream::Qt_4_8);
    dataStream >> comic;
    dataStream >> siblings;
    dataStream >> position;

    // unified-library: the unified sources add the library root and the library of
    // every sibling, then the temporary type of the page. An older library stops after
    // `position`, which reads as empty, and an older reader ignores the extra field.
    QStringList readRoots;
    QList<qulonglong> readLibraryIds;
    std::optional<YACReader::FileType> readType;
    if (dataStream.status() == QDataStream::Ok && !dataStream.atEnd()) {
        dataStream >> readRoots;
        dataStream >> readLibraryIds;
        qint8 type = -1;
        if (!dataStream.atEnd())
            dataStream >> type;
        if (dataStream.status() != QDataStream::Ok) {
            readRoots.clear();
            readLibraryIds.clear();
            type = -1;
        }
        if (type >= static_cast<qint8>(YACReader::FileType::Comic) && type <= static_cast<qint8>(YACReader::FileType::Yonkoma))
            readType = static_cast<YACReader::FileType>(type);
    }

    if (dataStream.status() != QDataStream::Ok)
        return false;

    if (roots != nullptr)
        *roots = readRoots;
    if (libraryIds != nullptr)
        *libraryIds = readLibraryIds;
    if (readerType != nullptr)
        *readerType = readType;

    return true;
}

bool YACReaderLocalClient::exchange(const QByteArray &block, QByteArray &reply, QString *error)
{
    const auto failWith = [error](const QString &message) {
        if (error != nullptr)
            *error = message;
        return false;
    };

    localSocket->connectToServer(YACREADERLIBRARY_GUID);
    if (!localSocket->isOpen())
        return failWith(tr("YACReader Library is not running."));

    int written = 0;
    int previousWritten = 0;
    int tries = 0;
    while (written != block.size() && tries < 200) {
        written += localSocket->write(block);
        localSocket->flush();
        if (written == previousWritten)
            tries++;
        previousWritten = written;
    }
    if (tries == 200) {
        localSocket->close();
        return failWith(tr("The request could not be sent to YACReader Library."));
    }

    localSocket->waitForBytesWritten(2000);

    // The answer is one size-prefixed block; the library writes it in one go, so most of it
    // is usually buffered already and only the first bytes are worth waiting for.
    QByteArray packageSize;
    if (!readBytes(localSocket, packageSize, sizeof(quint32), 5000)) {
        localSocket->close();
        return failWith(tr("YACReader Library did not answer."));
    }

    QDataStream sizeStream(packageSize);
    sizeStream.setVersion(QDataStream::Qt_4_8);
    quint32 totalSize = 0;
    sizeStream >> totalSize;

    reply.clear();
    if (!readBytes(localSocket, reply, totalSize, 10000)) {
        localSocket->close();
        return failWith(tr("YACReader Library did not answer."));
    }

    localSocket->close();
    return true;
}

bool YACReaderLocalClient::deleteComic(quint64 libraryId, qulonglong comicId, bool permanent, QString *error)
{
    const auto failWith = [error](const QString &message) {
        if (error != nullptr)
            *error = message;
        return false;
    };

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_4_8);
    out << (quint32)0;
    out << (quint8)YACReader::DeleteComic;
    out << libraryId;
    out << comicId;
    // appended: an older library stops reading after the comic id and treats it as a normal
    // deletion
    out << (quint8)(permanent ? 1 : 0);
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));

    QByteArray data;
    if (!exchange(block, data, error))
        return false;

    QDataStream dataStream(data);
    dataStream.setVersion(QDataStream::Qt_4_8);
    quint8 deleted = 0;
    QString message;
    dataStream >> deleted;
    dataStream >> message;
    if (dataStream.status() != QDataStream::Ok)
        return failWith(tr("YACReader Library did not answer."));

    if (deleted == 0) {
        if (error != nullptr)
            *error = message;
        return false;
    }

    return true;
}

bool YACReaderLocalClient::requestRandomComic(quint64 libraryId, qulonglong excludeComicId, YACReader::OpenComicSource source,
                                              RandomComicTarget *target, QString *error)
{
    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_4_8);
    out << (quint32)0;
    out << (quint8)YACReader::RequestRandomComic;
    out << libraryId;
    out << excludeComicId;
    out << source;
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));

    QByteArray data;
    if (!exchange(block, data, error))
        return false;

    QDataStream dataStream(data);
    dataStream.setVersion(QDataStream::Qt_4_8);
    quint8 found = 0;
    quint64 targetLibraryId = 0;
    qint64 targetComicId = 0;
    QString rootPath;
    dataStream >> found;
    dataStream >> targetLibraryId;
    dataStream >> targetComicId;
    dataStream >> rootPath;
    if (dataStream.status() != QDataStream::Ok) {
        if (error != nullptr)
            *error = tr("YACReader Library did not answer.");
        return false;
    }

    // no other comic in the list: not an error, the reader just stays where it is
    if (found == 0)
        return false;

    if (target != nullptr) {
        target->libraryId = targetLibraryId;
        target->comicId = targetComicId;
        target->rootPath = rootPath;
    }

    return true;
}

bool YACReaderLocalClient::registerComicFile(quint64 libraryId, const QString &libraryRoot, qulonglong folderId,
                                             const QString &path, qint64 sourceComicInfoId, bool inheritMetadata,
                                             bool inheritLists, QString *error)
{
    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_4_8);
    out << (quint32)0;
    out << (quint8)YACReader::RegisterComicFile;
    out << libraryId;
    // The id names a library only for as long as the library process lives; the
    // root is what tells it which one when the id is stale.
    out << libraryRoot;
    out << folderId;
    out << path;
    // page-edit: the comic the copy was cut from, and what it should take from
    // it. A library that does not know these fields stops reading at `path`.
    out << sourceComicInfoId;
    out << inheritMetadata;
    out << inheritLists;
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));

    QByteArray data;
    if (!exchange(block, data, error))
        return false;

    QDataStream dataStream(data);
    dataStream.setVersion(QDataStream::Qt_4_8);
    quint8 accepted = 0;
    QString message;
    dataStream >> accepted;
    dataStream >> message;
    if (dataStream.status() != QDataStream::Ok) {
        if (error != nullptr)
            *error = tr("YACReader Library did not answer.");
        return false;
    }

    if (accepted == 0) {
        if (error != nullptr)
            *error = message;
        return false;
    }
    return true;
}

bool YACReaderLocalClient::locateComic(quint64 libraryId, const QString &libraryRoot, qulonglong comicId,
                                       const QString &comicPath, QString *error)
{
    const auto failWith = [error](const QString &message) {
        if (error != nullptr)
            *error = message;
        return false;
    };

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_4_8);
    out << (quint32)0;
    out << (quint8)YACReader::LocateComic;
    out << libraryId;
    out << libraryRoot;
    out << comicId;
    out << comicPath;
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));

    QByteArray data;
    if (!exchange(block, data, error))
        return false;

    QDataStream dataStream(data);
    dataStream.setVersion(QDataStream::Qt_4_8);
    quint8 shown = 0;
    QString message;
    dataStream >> shown;
    dataStream >> message;
    if (dataStream.status() != QDataStream::Ok)
        return failWith(tr("YACReader Library did not answer."));

    if (shown == 0) {
        if (error != nullptr)
            *error = message;
        return false;
    }

    return true;
}

bool YACReaderLocalClient::requestHistory(quint64 libraryId, int offset, int limit, QList<HistoryComic> *rows, QString *error)
{
    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_4_8);
    out << (quint32)0;
    out << (quint8)YACReader::RequestHistory;
    out << (qulonglong)libraryId;
    out << (qint32)offset;
    out << (qint32)limit;
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));

    QByteArray data;
    if (!exchange(block, data, error))
        return false;

    QDataStream dataStream(data);
    dataStream.setVersion(QDataStream::Qt_4_8);
    quint8 found = 0;
    dataStream >> found;
    if (dataStream.status() != QDataStream::Ok || found == 0) {
        if (error != nullptr)
            *error = tr("YACReader Library did not answer.");
        return false;
    }

    QList<ComicDB> comics;
    QStringList roots;
    QList<qulonglong> libraryIds;
    QStringList coverPaths;
    QStringList libraryNames;
    dataStream >> comics;
    dataStream >> roots;
    dataStream >> libraryIds;
    dataStream >> coverPaths;
    dataStream >> libraryNames;
    if (dataStream.status() != QDataStream::Ok || roots.size() != comics.size() || libraryIds.size() != comics.size() || coverPaths.size() != comics.size() || libraryNames.size() != comics.size()) {
        if (error != nullptr)
            *error = tr("YACReader Library did not answer.");
        return false;
    }

    if (rows != nullptr) {
        rows->clear();
        rows->reserve(comics.size());
        for (qsizetype index = 0; index < comics.size(); ++index)
            rows->append(HistoryComic { comics.at(index), roots.at(index), coverPaths.at(index), libraryIds.at(index), libraryNames.at(index) });
    }

    return true;
}

bool YACReaderLocalClient::sendComicInfo(quint64 libraryId, ComicDB &comic)
{
    localSocket->connectToServer(YACREADERLIBRARY_GUID);
    if (localSocket->isOpen()) {
        // QLOG_INFO() << "Connection opened for sending ComicInfo";
        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << (quint8)YACReader::SendComicInfo;
        out << libraryId;
        out << comic;
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));

        int written, previousWritten;
        written = previousWritten = 0;
        int tries = 0;
        while (written != block.size() && tries < 100) {
            written += localSocket->write(block);
            if (written == previousWritten)
                tries++;
            previousWritten = written;
        }
        localSocket->waitForBytesWritten(2000);
        localSocket->close();
        // QLOG_INFO() << QString("Sending Comic Info : writen data (%1,%2)").arg(written).arg(block.size());
        if (tries == 100 && written != block.size()) {
            emit finished();
            QLOG_ERROR() << QString("Sending Comic Info : unable to write data (%1,%2)").arg(written).arg(block.size());
            return false;
        }
        emit finished();
        return true;
    }

    emit finished();
    QLOG_ERROR() << "Sending Comic Info : unable to connect to the server";
    return false;
}

bool YACReaderLocalClient::sendComicInfo(quint64 libraryId, ComicDB &comic, qulonglong nextComicId, quint64 nextLibraryId)
{
    localSocket->connectToServer(YACREADERLIBRARY_GUID);
    if (localSocket->isOpen()) {
        // QLOG_INFO() << "Connection opened for sending ComicInfo";
        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << (quint8)YACReader::SendComicInfo;
        out << libraryId;
        out << comic;
        out << nextComicId;
        // unified-library: the next comic can be in another library. An older library stops
        // reading after `nextComicId` and ignores this.
        out << (nextLibraryId == 0 ? libraryId : nextLibraryId);
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));

        int written, previousWritten;
        written = previousWritten = 0;
        int tries = 0;
        while (written != block.size() && tries < 100) {
            written += localSocket->write(block);
            if (written == previousWritten)
                tries++;
            previousWritten = written;
        }
        localSocket->waitForBytesWritten(2000);
        localSocket->close();
        // QLOG_INFO() << QString("Sending Comic Info : writen data (%1,%2)").arg(written).arg(block.size());
        if (tries == 100 && written != block.size()) {
            emit finished();
            QLOG_ERROR() << QString("Sending Comic Info : unable to write data (%1,%2)").arg(written).arg(block.size());
            return false;
        }
        emit finished();
        return true;
    }

    emit finished();
    QLOG_ERROR() << "Sending Comic Info : unable to connect to the server";
    return false;
}

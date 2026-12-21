#include "ocr_worker_server.h"

#include "ocr_pipeline.h"
#include "rapidocr/rapidocr_loader.h"

#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLocalServer>
#include <QLocalSocket>

namespace Ocr {

WorkerServer::WorkerServer(const EnginePaths &paths, const Options &defaults, QObject *parent)
    : QObject(parent), paths(paths), defaults(defaults), loader(new RapidOcrLoader()), server(new QLocalServer(this))
{
    QString error;
    if (!loader->load(paths.dll, &error)) {
        lastErrorText = error;
    }
    connect(server, &QLocalServer::newConnection, this, &WorkerServer::onNewConnection);
}

WorkerServer::~WorkerServer()
{
    if (server != nullptr) {
        server->close();
    }
    delete loader;
    loader = nullptr;
}

bool WorkerServer::listen(const QString &name, QString *error)
{
    if (name.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("server name is empty");
        }
        return false;
    }

    QLocalServer::removeServer(name);
    if (!server->listen(name)) {
        if (error != nullptr) {
            *error = QStringLiteral("could not listen on %1: %2").arg(name, server->errorString());
        }
        return false;
    }
    return true;
}

QString WorkerServer::serverName() const
{
    return server != nullptr ? server->serverName() : QString();
}

QString WorkerServer::lastError() const
{
    return lastErrorText;
}

void WorkerServer::onNewConnection()
{
    while (server->hasPendingConnections()) {
        QLocalSocket *socket = server->nextPendingConnection();
        if (socket == nullptr) {
            continue;
        }
        buffers.insert(socket, QByteArray());

        connect(socket, &QLocalSocket::readyRead, this, [this, socket]() {
            onReadyRead(socket);
        });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket]() {
            onDisconnected(socket);
        });

        QJsonObject ready;
        ready.insert(QStringLiteral("type"), QStringLiteral("ready"));
        ready.insert(QStringLiteral("version"), 1);
        ready.insert(QStringLiteral("ok"), lastErrorText.isEmpty());
        if (!lastErrorText.isEmpty()) {
            ready.insert(QStringLiteral("error"), lastErrorText);
        }
        QJsonObject models;
        models.insert(QStringLiteral("det"), QFileInfo(paths.det).fileName());
        models.insert(QStringLiteral("cls"), QFileInfo(paths.cls).fileName());
        models.insert(QStringLiteral("rec"), QFileInfo(paths.rec).fileName());
        ready.insert(QStringLiteral("models"), models);
        send(socket, ready);
    }
}

void WorkerServer::onReadyRead(QLocalSocket *socket)
{
    QByteArray &buffer = buffers[socket];
    buffer += socket->readAll();

    int newline = buffer.indexOf('\n');
    while (newline >= 0) {
        const QByteArray line = buffer.left(newline);
        buffer.remove(0, newline + 1);
        handleLine(socket, line);
        newline = buffer.indexOf('\n');
    }
}

void WorkerServer::onDisconnected(QLocalSocket *socket)
{
    buffers.remove(socket);
    socket->deleteLater();
}

void WorkerServer::handleLine(QLocalSocket *socket, const QByteArray &line)
{
    if (line.trimmed().isEmpty()) {
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
    if (!document.isObject()) {
        QJsonObject error;
        error.insert(QStringLiteral("ok"), false);
        error.insert(QStringLiteral("error"),
                     QStringLiteral("invalid request JSON: %1").arg(parseError.errorString()));
        send(socket, error);
        return;
    }

    const QJsonObject request = document.object();
    const QString type = request.value(QStringLiteral("type")).toString();

    if (type == QStringLiteral("ping")) {
        QJsonObject pong;
        pong.insert(QStringLiteral("type"), QStringLiteral("pong"));
        send(socket, pong);
        return;
    }

    if (type != QStringLiteral("ocr")) {
        QJsonObject error;
        error.insert(QStringLiteral("id"), request.value(QStringLiteral("id")));
        error.insert(QStringLiteral("ok"), false);
        error.insert(QStringLiteral("error"), QStringLiteral("unknown request type '%1'").arg(type));
        send(socket, error);
        return;
    }

    QString error;
    const QJsonValue requestId = request.value(QStringLiteral("id"));
    const QJsonObject payload = runRequest(
            request, &error,
            [this, socket, requestId](int done, int total) {
                sendProgress(socket, requestId, done, total);
            });

    QJsonObject response;
    response.insert(QStringLiteral("id"), request.value(QStringLiteral("id")));
    if (!error.isEmpty()) {
        response.insert(QStringLiteral("ok"), false);
        response.insert(QStringLiteral("error"), error);
    } else {
        response.insert(QStringLiteral("ok"), true);
        response.insert(QStringLiteral("blocks"), payload.value(QStringLiteral("blocks")));
        response.insert(QStringLiteral("tiles"), payload.value(QStringLiteral("tiles")));
        response.insert(QStringLiteral("elapsedMs"), payload.value(QStringLiteral("elapsedMs")));
        response.insert(QStringLiteral("model"), payload.value(QStringLiteral("model")));
    }
    send(socket, response);
}

QJsonObject WorkerServer::runRequest(const QJsonObject &request, QString *error,
                                     const std::function<void(int done, int total)> &progress)
{
    QJsonObject payload;

    if (loader == nullptr || !loader->isLoaded()) {
        if (error != nullptr) {
            *error = lastErrorText.isEmpty()
                    ? QStringLiteral("RapidOCR is not loaded")
                    : lastErrorText;
        }
        return payload;
    }

    const QByteArray bytes = QByteArray::fromBase64(
            request.value(QStringLiteral("image")).toString().toLatin1());
    if (bytes.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("request has no image data");
        }
        return payload;
    }

    const QImage image = QImage::fromData(bytes, "PNG");
    if (image.isNull()) {
        if (error != nullptr) {
            *error = QStringLiteral("could not decode the request image as PNG");
        }
        return payload;
    }

    EnginePaths requestPaths = paths;
    const QJsonObject models = request.value(QStringLiteral("models")).toObject();
    if (models.contains(QStringLiteral("det"))) {
        requestPaths.det = models.value(QStringLiteral("det")).toString();
    }
    if (models.contains(QStringLiteral("cls"))) {
        requestPaths.cls = models.value(QStringLiteral("cls")).toString();
    }
    if (models.contains(QStringLiteral("rec"))) {
        requestPaths.rec = models.value(QStringLiteral("rec")).toString();
    }

    Options options = defaults;
    const QJsonObject requestOptions = request.value(QStringLiteral("options")).toObject();
    const QString direction = requestOptions.value(QStringLiteral("direction")).toString();
    if (direction == QStringLiteral("vertical")) {
        options.direction = Direction::Vertical;
    } else if (direction == QStringLiteral("horizontal")) {
        options.direction = Direction::Horizontal;
    } else if (direction == QStringLiteral("auto")) {
        options.direction = Direction::Auto;
    }
    if (requestOptions.contains(QStringLiteral("maxSide"))) {
        options.maxSide = requestOptions.value(QStringLiteral("maxSide")).toInt(options.maxSide);
    }
    if (requestOptions.contains(QStringLiteral("overlap"))) {
        options.overlap = requestOptions.value(QStringLiteral("overlap")).toInt(options.overlap);
    }

    const Result result = runPipeline(*loader, requestPaths, image, options, error, progress);
    if (error != nullptr && !error->isEmpty()) {
        return payload;
    }

    QJsonArray blocks;
    for (const Block &block : result.blocks) {
        QJsonObject object;
        object.insert(QStringLiteral("text"), block.text);
        object.insert(QStringLiteral("score"), block.score);
        QJsonArray box;
        for (const QPointF &point : block.box) {
            box.append(QJsonArray({ qRound(point.x()), qRound(point.y()) }));
        }
        object.insert(QStringLiteral("box"), box);
        blocks.append(object);
    }

    payload.insert(QStringLiteral("blocks"), blocks);
    payload.insert(QStringLiteral("tiles"), result.tiles);
    payload.insert(QStringLiteral("elapsedMs"), result.elapsedMs);
    payload.insert(QStringLiteral("model"), result.model);
    return payload;
}

void WorkerServer::send(QLocalSocket *socket, const QJsonObject &response)
{
    if (socket == nullptr || socket->state() != QLocalSocket::ConnectedState) {
        return;
    }
    socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact));
    socket->write("\n");
    socket->flush();
}

void WorkerServer::sendProgress(QLocalSocket *socket, const QJsonValue &id, int done, int total)
{
    QJsonObject progress;
    progress.insert(QStringLiteral("type"), QStringLiteral("progress"));
    progress.insert(QStringLiteral("id"), id);
    progress.insert(QStringLiteral("done"), done);
    progress.insert(QStringLiteral("total"), total);
    send(socket, progress);
}

} // namespace Ocr

#include "ocr_worker_client.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Ocr {
namespace {

QString directionName(Direction direction)
{
    switch (direction) {
    case Direction::Horizontal:
        return QStringLiteral("horizontal");
    case Direction::Vertical:
        return QStringLiteral("vertical");
    case Direction::Auto:
    default:
        return QStringLiteral("auto");
    }
}

} // namespace

WorkerClient::WorkerClient(QObject *parent, int timeoutMs)
    : QObject(parent), process(new QProcess(this)), socket(new QLocalSocket(this)), timeoutTimer(new QTimer(this)), connectTimer(new QTimer(this)), startupTimer(new QTimer(this))
{
    qRegisterMetaType<Ocr::Block>("Ocr::Block");
    qRegisterMetaType<Ocr::Result>("Ocr::Result");

    timeoutTimer->setSingleShot(true);
    timeoutTimer->setInterval(timeoutMs);
    connect(timeoutTimer, &QTimer::timeout, this, &WorkerClient::onTimeout);

    // A named pipe is not listening the moment the process starts, so the connection is
    // retried until the worker has had time to create it.
    connectTimer->setSingleShot(true);
    connectTimer->setInterval(100);
    connect(connectTimer, &QTimer::timeout, this, &WorkerClient::tryConnect);

    // The whole start (process, pipe and handshake) shares one deadline: a slow disk or a
    // missing model must not freeze the reader's event loop. The old synchronous path allowed
    // up to 30 s; a loaded machine can take longer to load RapidOCR's models, so the deadline
    // is generous while the wait itself stays off the event loop.
    startupTimer->setSingleShot(true);
    startupTimer->setInterval(45000);
    connect(startupTimer, &QTimer::timeout, this, &WorkerClient::onStartupTimeout);

    connect(socket, &QLocalSocket::readyRead, this, &WorkerClient::onReadyRead);
    connect(socket, &QLocalSocket::connected, this, &WorkerClient::onConnected);
    connect(socket, &QLocalSocket::errorOccurred, this, &WorkerClient::onSocketError);
    connect(socket, &QLocalSocket::disconnected, this, &WorkerClient::onSocketError);
    connect(process, &QProcess::started, this, &WorkerClient::onProcessStarted);
    connect(process, &QProcess::finished, this, &WorkerClient::onProcessFinished);
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (starting) {
            failStart(process->errorString());
            return;
        }
        if (process->error() != QProcess::Crashed) {
            failPending(process->errorString());
            markNotReady();
        }
    });

#ifdef Q_OS_WIN
    // The worker is a console executable; a GUI reader must not flash a black
    // window when it starts one.
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
#endif
}

WorkerClient::~WorkerClient()
{
    stop();
}

QString WorkerClient::workerExecutable() const
{
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + QStringLiteral("/yacreader-ocr.exe");
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/yacreader-ocr");
#endif
}

bool WorkerClient::start(const EnginePaths &enginePaths, QString *error)
{
    if (ready && process->state() != QProcess::NotRunning) {
        return true;
    }
    if (starting) {
        // A second request while the worker boots must not start a second process.
        if (enginePaths.dll == paths.dll && enginePaths.det == paths.det &&
            enginePaths.cls == paths.cls && enginePaths.rec == paths.rec) {
            return true;
        }
        stop();
    }

    stop();
    paths = enginePaths;

    const QString executable = workerExecutable();
    if (!QFileInfo::exists(executable)) {
        if (error != nullptr) {
            *error = tr("The OCR worker is missing: %1").arg(executable);
        }
        return false;
    }
    if (!paths.isValid()) {
        if (error != nullptr) {
            *error = tr("The OCR model paths are incomplete");
        }
        return false;
    }

    serverName = QStringLiteral("yacreader-ocr-%1-%2")
                         .arg(QCoreApplication::applicationPid())
                         .arg(nextId++);

    QStringList arguments;
    arguments << QStringLiteral("--server") << serverName
              << QStringLiteral("--dll") << paths.dll
              << QStringLiteral("--det") << paths.det
              << QStringLiteral("--rec") << paths.rec;
    if (!paths.cls.isEmpty()) {
        arguments << QStringLiteral("--cls") << paths.cls;
    } else {
        arguments << QStringLiteral("--no-cls");
    }

    starting = true;
    handshakeReceived = false;
    handshakeOk = false;
    handshakeError.clear();

    process->setProgram(executable);
    process->setArguments(arguments);
    process->setProcessChannelMode(QProcess::SeparateChannels);
    startupTimer->start();
    process->start();
    return true;
}

void WorkerClient::onProcessStarted()
{
    tryConnect();
}

void WorkerClient::tryConnect()
{
    if (!starting || ready || socket->state() == QLocalSocket::ConnectedState) {
        return;
    }
    if (socket->state() != QLocalSocket::UnconnectedState) {
        socket->abort();
    }
    socket->connectToServer(serverName);
}

void WorkerClient::onConnected()
{
    connectTimer->stop();
    // The worker may have written the handshake before the connection signal arrived.
    if (socket->bytesAvailable() > 0) {
        onReadyRead();
    }
}

void WorkerClient::onStartupTimeout()
{
    failStart(tr("The OCR worker did not answer"));
}

void WorkerClient::completeHandshake()
{
    if (!starting) {
        return;
    }
    if (!handshakeOk) {
        failStart(handshakeError.isEmpty() ? tr("The OCR worker failed to load") : handshakeError);
        return;
    }

    starting = false;
    ready = true;
    startupTimer->stop();
    connectTimer->stop();
    // A request made while the worker started goes out before the ready signal, so
    // a slot that reacts to ready cannot take the single in-flight slot first and
    // leave the waiting request stranded.
    flushQueuedRequest();
    emit readyChanged(true);
}

void WorkerClient::failStart(const QString &error)
{
    // A request may already be waiting for the handshake: it fails with the start,
    // not with a timeout later.
    const int id = queuedRequestId >= 0 ? queuedRequestId : pendingId;
    stop();
    if (id >= 0) {
        emit requestFailed(id, error);
    }
    emit errorOccurred(error);
}

void WorkerClient::flushQueuedRequest()
{
    if (!ready || pendingId >= 0 || queuedRequestId < 0) {
        return;
    }

    const int id = queuedRequestId;
    const QJsonObject request = queuedRequest;
    queuedRequest = QJsonObject();
    queuedRequestId = -1;
    pendingId = id;
    timeoutTimer->start();
    if (!sendJson(request)) {
        failPending(tr("The OCR worker connection was lost"));
    }
}

void WorkerClient::stop()
{
    timeoutTimer->stop();
    startupTimer->stop();
    connectTimer->stop();
    starting = false;
    pendingId = -1;
    queuedRequestId = -1;
    queuedRequest = QJsonObject();
    buffer.clear();

    // The worker is being stopped on purpose, not lost: it stops being ready
    // before it is killed, so its exit is not reported as an unexpected failure.
    const bool wasReady = ready;
    ready = false;

    if (socket->state() != QLocalSocket::UnconnectedState) {
        socket->abort();
        socket->close();
    }
    if (process->state() != QProcess::NotRunning) {
        process->kill();
        process->waitForFinished(3000);
    }

    if (wasReady) {
        emit readyChanged(false);
    }
}

void WorkerClient::setModelPaths(const EnginePaths &enginePaths)
{
    if (enginePaths.dll == paths.dll && enginePaths.det == paths.det && enginePaths.cls == paths.cls && enginePaths.rec == paths.rec) {
        return;
    }
    paths = enginePaths;
    // RapidOCR caches engines by model path and never releases them, so a model
    // switch means a new process.
    stop();
}

int WorkerClient::request(const QImage &image, const Options &options)
{
    if (!ready && !starting) {
        return -1;
    }
    if (image.isNull()) {
        emit errorOccurred(tr("The selection is empty"));
        return -1;
    }

    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        emit errorOccurred(tr("Could not encode the selection"));
        return -1;
    }

    const int id = nextId++;
    QJsonObject request;
    request.insert(QStringLiteral("id"), id);
    request.insert(QStringLiteral("type"), QStringLiteral("ocr"));
    request.insert(QStringLiteral("image"), QString::fromLatin1(png.toBase64()));

    QJsonObject requestOptions;
    requestOptions.insert(QStringLiteral("direction"), directionName(options.direction));
    requestOptions.insert(QStringLiteral("maxSide"), options.maxSide);
    requestOptions.insert(QStringLiteral("overlap"), options.overlap);
    request.insert(QStringLiteral("options"), requestOptions);

    // One request is in flight at a time: the worker answers in the order it reads
    // them, so a second request waits here instead of piling up in the pipe. The
    // newest request wins: an older queued one fails as replaced.
    if (ready && pendingId < 0 && socket->state() == QLocalSocket::ConnectedState) {
        pendingId = id;
        timeoutTimer->start();
        if (!sendJson(request)) {
            failPending(tr("The OCR worker connection was lost"));
        }
        return id;
    }

    if (queuedRequestId >= 0) {
        emit requestFailed(queuedRequestId, tr("The OCR request was replaced"));
    }
    queuedRequest = request;
    queuedRequestId = id;
    return id;
}

void WorkerClient::cancelPending()
{
    pendingId = -1;
    queuedRequestId = -1;
    queuedRequest = QJsonObject();
    timeoutTimer->stop();
}

bool WorkerClient::sendJson(const QJsonObject &object)
{
    if (socket->state() != QLocalSocket::ConnectedState)
        return false;

    QByteArray line = QJsonDocument(object).toJson(QJsonDocument::Compact);
    line.append('\n');
    if (socket->write(line) != line.size()) {
        // A short write leaves half a line in the pipe: the next request would
        // be appended to it and the worker would answer garbage. Drop the
        // connection instead of reusing it.
        buffer.clear();
        socket->abort();
        socket->close();
        markNotReady();
        return false;
    }
    socket->flush();
    return true;
}

void WorkerClient::onReadyRead()
{
    buffer += socket->readAll();

    int newline = buffer.indexOf('\n');
    while (newline >= 0) {
        const QByteArray line = buffer.left(newline);
        buffer.remove(0, newline + 1);
        newline = buffer.indexOf('\n');

        if (line.trimmed().isEmpty()) {
            continue;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            // A worker that writes a log line or dies mid-answer must not leave the
            // caller waiting for the full deadline on an answer that never comes.
            if (pendingId >= 0) {
                failPending(tr("The OCR worker sent an unreadable answer"));
            } else {
                emit errorOccurred(tr("The OCR worker sent an unreadable answer"));
            }
            continue;
        }
        const QJsonObject response = document.object();
        if (response.value(QStringLiteral("type")).toString() == QStringLiteral("ready")) {
            handshakeReceived = true;
            handshakeOk = response.value(QStringLiteral("ok")).toBool();
            handshakeError = response.value(QStringLiteral("error")).toString();
            if (starting) {
                completeHandshake();
                return;
            }
            continue;
        }

        const int id = response.value(QStringLiteral("id")).toInt(-1);
        if (id != pendingId) {
            // A cancelled or superseded request; its answer is no longer useful.
            continue;
        }

        if (response.value(QStringLiteral("type")).toString() == QStringLiteral("progress")) {
            // A tile finished: the request is alive, so the timeout counts from
            // this point rather than from the whole image.
            timeoutTimer->start();
            emit progress(id, response.value(QStringLiteral("done")).toInt(),
                          response.value(QStringLiteral("total")).toInt());
            continue;
        }

        pendingId = -1;
        timeoutTimer->stop();

        // The pipe is free again: hand it the waiting request before announcing this
        // answer, so a slot that reacts to the answer cannot take the slot first and
        // leave the queued request stranded.
        flushQueuedRequest();

        if (!response.value(QStringLiteral("ok")).toBool()) {
            emit requestFailed(id, response.value(QStringLiteral("error")).toString());
            continue;
        }

        Result result;
        result.tiles = response.value(QStringLiteral("tiles")).toInt();
        result.elapsedMs = response.value(QStringLiteral("elapsedMs")).toInt();
        result.model = response.value(QStringLiteral("model")).toString();

        const QJsonArray blocks = response.value(QStringLiteral("blocks")).toArray();
        for (const QJsonValue &value : blocks) {
            const QJsonObject object = value.toObject();
            Block block;
            block.text = object.value(QStringLiteral("text")).toString();
            block.score = object.value(QStringLiteral("score")).toDouble();
            const QJsonArray box = object.value(QStringLiteral("box")).toArray();
            for (const QJsonValue &pointValue : box) {
                const QJsonArray point = pointValue.toArray();
                if (point.size() >= 2) {
                    block.box.append(QPointF(point.at(0).toDouble(), point.at(1).toDouble()));
                }
            }
            result.blocks.append(block);
        }
        emit resultReady(id, result);
    }
}

void WorkerClient::onSocketError()
{
    if (starting && !ready) {
        // The named pipe is not there yet: the worker is still creating it. Retry until
        // the startup deadline, instead of failing the first request.
        if (!connectTimer->isActive()) {
            connectTimer->start();
        }
        return;
    }

    const QString message = socket->errorString();
    failPending(message);
    markNotReady();
}

void WorkerClient::onProcessFinished(int exitCode)
{
    Q_UNUSED(exitCode)
    if (starting) {
        failStart(tr("The OCR worker exited while starting"));
        return;
    }
    if (ready) {
        emit errorOccurred(tr("The OCR worker exited"));
    }
    failPending(tr("The OCR worker exited"));
    markNotReady();
}

void WorkerClient::onTimeout()
{
    const int id = pendingId;
    pendingId = -1;
    timeoutTimer->stop();
    if (id >= 0) {
        emit requestFailed(id, tr("OCR timed out"));
    }
    // The worker is about to be stopped, so a request waiting behind the timed-out
    // one can never be answered: report it instead of leaving its caller waiting.
    const bool hadQueued = queuedRequestId >= 0;
    failQueued(tr("OCR timed out"));
    // A request that failed has already put the reason on screen; a second error
    // for the same timeout would only replace it with itself.
    if (id < 0 && !hadQueued) {
        emit errorOccurred(tr("OCR timed out"));
    }
    stop();
}

void WorkerClient::failPending(const QString &error)
{
    const int id = pendingId;
    pendingId = -1;
    timeoutTimer->stop();
    if (id >= 0) {
        emit requestFailed(id, error);
    }
    // A transport failure leaves the pipe unusable, so the waiting request fails
    // with the same error rather than being sent into a dead connection.
    failQueued(error);
}

void WorkerClient::failQueued(const QString &error)
{
    if (queuedRequestId < 0) {
        return;
    }
    const int id = queuedRequestId;
    queuedRequestId = -1;
    queuedRequest = QJsonObject();
    emit requestFailed(id, error);
}

void WorkerClient::markNotReady()
{
    starting = false;
    startupTimer->stop();
    connectTimer->stop();
    if (ready) {
        ready = false;
        emit readyChanged(false);
    }
}

} // namespace Ocr

#ifndef OCR_WORKER_CLIENT_H
#define OCR_WORKER_CLIENT_H

#include "ocr_paths.h"
#include "ocr_types.h"

#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QString>

class QLocalSocket;
class QProcess;
class QTimer;

namespace Ocr {

// Owns the yacreader-ocr process and the named pipe to it. One request is in
// flight at a time and at most one waits behind it: the worker answers in the
// order it reads, so a second request is queued rather than written into the
// pipe while the engine is busy. The newest request wins, and an answer that
// was cancelled is dropped by its id.
class WorkerClient : public QObject
{
    Q_OBJECT

public:
    // `timeoutMs` is the deadline for one answer; it is a parameter so a test can
    // see a timeout without waiting the reader's own minute.
    explicit WorkerClient(QObject *parent = nullptr, int timeoutMs = 60000);
    ~WorkerClient() override;

    // Starts the worker without waiting for its handshake. A request made before
    // the worker is ready is queued and sent once the handshake arrives; an
    // asynchronous failure is reported through requestFailed()/errorOccurred().
    bool start(const EnginePaths &paths, QString *error);
    void stop();
    bool isReady() const { return ready; }
    bool isStarting() const { return starting; }
    EnginePaths modelPaths() const { return paths; }
    void setModelPaths(const EnginePaths &paths);

    // Returns the request id, or -1 when the worker is not available. The
    // caller may keep the id to match resultReady()/requestFailed().
    int request(const QImage &image, const Options &options = Options());
    void cancelPending();

signals:
    void readyChanged(bool ready);
    void progress(int id, int done, int total);
    void resultReady(int id, const Ocr::Result &result);
    void requestFailed(int id, const QString &error);
    void errorOccurred(const QString &error);

private slots:
    void onReadyRead();
    void onSocketError();
    void onProcessFinished(int exitCode);
    void onTimeout();
    void onProcessStarted();
    void onConnected();
    void tryConnect();
    void onStartupTimeout();

private:
    void failStart(const QString &error);
    void completeHandshake();
    void flushQueuedRequest();
    void failPending(const QString &error);
    void failQueued(const QString &error);
    void markNotReady();
    bool sendJson(const QJsonObject &object);
    QString workerExecutable() const;

    QProcess *process = nullptr;
    QLocalSocket *socket = nullptr;
    QTimer *timeoutTimer = nullptr;
    QTimer *connectTimer = nullptr;
    QTimer *startupTimer = nullptr;
    QByteArray buffer;
    EnginePaths paths;
    QString serverName;
    QJsonObject queuedRequest;
    int nextId = 1;
    int pendingId = -1;
    int queuedRequestId = -1;
    bool ready = false;
    bool starting = false;
    bool handshakeReceived = false;
    bool handshakeOk = false;
    QString handshakeError;
};

} // namespace Ocr

#endif // OCR_WORKER_CLIENT_H

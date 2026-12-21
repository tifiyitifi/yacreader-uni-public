#ifndef OCR_WORKER_SERVER_H
#define OCR_WORKER_SERVER_H

#include "ocr_paths.h"
#include "ocr_types.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>

class QLocalServer;
class QLocalSocket;

namespace Ocr {

class RapidOcrLoader;

// One-request-at-a-time JSON server. The reader starts the worker, connects to
// the named pipe and sends newline-delimited requests; every response carries
// the request id so the reader can discard stale results.
class WorkerServer : public QObject
{
    Q_OBJECT

public:
    WorkerServer(const EnginePaths &paths, const Options &defaults, QObject *parent = nullptr);
    ~WorkerServer() override;

    bool listen(const QString &name, QString *error);
    QString serverName() const;
    QString lastError() const;

private slots:
    void onNewConnection();

private:
    void onReadyRead(QLocalSocket *socket);
    void onDisconnected(QLocalSocket *socket);
    void handleLine(QLocalSocket *socket, const QByteArray &line);
    QJsonObject runRequest(const QJsonObject &request, QString *error,
                           const std::function<void(int done, int total)> &progress);
    void send(QLocalSocket *socket, const QJsonObject &response);
    void sendProgress(QLocalSocket *socket, const QJsonValue &id, int done, int total);

    EnginePaths paths;
    Options defaults;
    RapidOcrLoader *loader = nullptr;
    QLocalServer *server = nullptr;
    QHash<QLocalSocket *, QByteArray> buffers;
    QString lastErrorText;
};

} // namespace Ocr

#endif // OCR_WORKER_SERVER_H

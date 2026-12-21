#include "ocr_service.h"

#include "ocr_models.h"
#include "ocr_worker_client.h"

namespace Ocr {

Service::Service(QObject *parent)
    : Recognizer(parent), store(new ModelStore(this)), client(new WorkerClient(this))
{
    connect(client, &WorkerClient::progress, this, [this](int id, int done, int total) {
        if (id == currentId) {
            emit progress(id, done, total);
        }
    });
    connect(client, &WorkerClient::resultReady, this, [this](int id, const Result &result) {
        if (id != currentId) {
            return;
        }
        currentId = -1;
        emit resultReady(id, result);
    });
    connect(client, &WorkerClient::requestFailed, this, [this](int id, const QString &error) {
        if (id != currentId) {
            return;
        }
        currentId = -1;
        emit requestFailed(id, error);
    });
    connect(client, &WorkerClient::errorOccurred, this, &Service::errorOccurred);
    connect(client, &WorkerClient::readyChanged, this, [this](bool) {
        emit availabilityChanged(isAvailable(), unavailableReason());
    });
    connect(store, &ModelStore::modelsChanged, this, [this] {
        const int interrupted = currentId;
        currentId = -1;
        client->stop();
        if (interrupted >= 0) {
            emit requestFailed(interrupted, tr("The OCR models changed"));
        }
        reportAvailability();
    });
}

Service::~Service()
{
    client->stop();
}

bool Service::isAvailable() const
{
    return store->isUsable();
}

QString Service::unavailableReason() const
{
    return store->unavailableReason();
}

int Service::request(const QImage &image, const Options &options, const QString &language)
{
    if (!store->isUsable()) {
        reportAvailability();
        return -1;
    }

    const EnginePaths paths = store->enginePaths(language);
    if (!paths.isValid()) {
        reportAvailability();
        return -1;
    }

    client->setModelPaths(paths);
    if (!client->isReady()) {
        QString error;
        if (!client->start(paths, &error)) {
            emit availabilityChanged(false, error);
            emit errorOccurred(error);
            return -1;
        }
    }

    // A new request supersedes whatever was in flight or waiting. The id is
    // cleared first: replacing a queued request makes the client report that
    // older id as replaced synchronously, and the panel must not flash an error
    // for a request the reader has already moved past.
    currentId = -1;
    const int id = client->request(image, options);
    if (id < 0) {
        emit errorOccurred(tr("Could not send the image to the OCR worker"));
        return -1;
    }
    currentId = id;
    return id;
}

void Service::cancel(int id)
{
    if (id != currentId) {
        return;
    }
    client->cancelPending();
    currentId = -1;
}

void Service::stopWorker()
{
    const int interrupted = currentId;
    currentId = -1;
    client->stop();
    if (interrupted >= 0) {
        emit requestFailed(interrupted, tr("The OCR worker was stopped"));
    }
    reportAvailability();
}

void Service::reportAvailability()
{
    emit availabilityChanged(isAvailable(), unavailableReason());
}

} // namespace Ocr

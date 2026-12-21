#ifndef OCR_SERVICE_H
#define OCR_SERVICE_H

#include "ocr_recognizer.h"

#include <QString>

namespace Ocr {

class ModelStore;
class WorkerClient;

// The one recognizer of the reader. It owns the model catalogue and the worker
// process, and it is shared by the capture panel and the dialogue of a turned
// webtoon slice. Only one request is in flight; a newer one supersedes it.
class Service : public Recognizer
{
    Q_OBJECT

public:
    explicit Service(QObject *parent = nullptr);
    ~Service() override;

    bool isAvailable() const override;
    QString unavailableReason() const override;

    int request(const QImage &image, const Options &options,
                const QString &language) override;
    void cancel(int id) override;
    void stopWorker() override;

    // The model catalogue is the one the options dialog edits.
    ModelStore *models() const { return store; }

private:
    void reportAvailability();

    ModelStore *store = nullptr;
    WorkerClient *client = nullptr;
    int currentId = -1;
};

} // namespace Ocr

#endif // OCR_SERVICE_H

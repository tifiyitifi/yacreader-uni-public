#ifndef OCR_RECOGNIZER_H
#define OCR_RECOGNIZER_H

#include "ocr_types.h"

#include <QImage>
#include <QObject>
#include <QString>

namespace Ocr {

// The seam between a caller that wants text and the process that recognizes it.
// The capture panel and a turned webtoon slice both go through this interface,
// so neither of them owns a worker or a model path, and a test can answer a
// request without the real engine.
class Recognizer : public QObject
{
    Q_OBJECT

public:
    explicit Recognizer(QObject *parent = nullptr)
        : QObject(parent)
    {
    }
    ~Recognizer() override = default;

    virtual bool isAvailable() const = 0;
    virtual QString unavailableReason() const = 0;

    // Returns the request id, or -1 when the request cannot be sent. A newer
    // request supersedes the one in flight: its answer is dropped by id.
    virtual int request(const QImage &image, const Options &options,
                        const QString &language) = 0;
    virtual void cancel(int id) = 0;
    virtual void stopWorker() = 0;

signals:
    void progress(int id, int done, int total);
    void resultReady(int id, const Ocr::Result &result);
    void requestFailed(int id, const QString &error);
    void availabilityChanged(bool available, const QString &reason);
    void errorOccurred(const QString &error);
};

} // namespace Ocr

#endif // OCR_RECOGNIZER_H

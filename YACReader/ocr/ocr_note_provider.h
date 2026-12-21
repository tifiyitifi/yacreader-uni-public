#ifndef OCR_NOTE_PROVIDER_H
#define OCR_NOTE_PROVIDER_H

#include "ocr_recognizer.h"
#include "webtoon/webtoon_dialogue_provider.h"

#include <QHash>
#include <QImage>
#include <QStringList>

#include <functional>

class QTimer;

namespace Ocr {

// The OCR workspace behind Webtoon::DialogueProvider: a turned unit is read
// through the same Recognizer as the capture workspace. A slice in the processing
// mode is composed from its stored bands; anything else is an upright image the
// render composed for the note.
//
// The provider debounces a page turn, composes the upright bands once, and keeps
// the answer by band list or by image key, so turning back to a unit shows its
// dialogue again without starting the worker. A late answer for a unit the reader
// has left is dropped by the token.
class NoteProvider : public Webtoon::DialogueProvider
{
    Q_OBJECT

public:
    using PageImageSource = std::function<QImage(int sourcePage)>;

    NoteProvider(Recognizer *recognizer, PageImageSource pageImageSource,
                 QObject *parent = nullptr);

    void request(int token, const QVector<Webtoon::Slice> &bands) override;
    void requestImage(int token, const QImage &image, const QString &key) override;
    void cancel() override;
    void invalidate() override;
    void reset() override;

private:
    static QString cacheKey(const QVector<Webtoon::Slice> &bands);
    void startRequest();
    void onResult(int id, const Ocr::Result &result);
    void onFailed(int id, const QString &error);
    void onProgress(int id, int done, int total);

    Recognizer *recognizer = nullptr;
    PageImageSource pageImageSource;
    QTimer *debounce = nullptr;
    QHash<QString, QStringList> cache;
    QVector<Webtoon::Slice> pendingBands;
    // An upright image that was already composed by the render: a page manga, a
    // spread or the whole displayed slice.
    QImage pendingImage;
    QString pendingKey;
    // The unit of the last request, kept after its answer so a re-recognition
    // knows which answer to drop.
    QString currentKey;
    int pendingId = -1;
    int currentToken = -1;
    // The image for the pending request is being cropped and scaled on a worker:
    // a second announcement of the same unit must not start that work again.
    bool preparing = false;
};

} // namespace Ocr

#endif // OCR_NOTE_PROVIDER_H

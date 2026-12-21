#include "ocr_note_provider.h"

#include "webtoon/webtoon_slice_image.h"

#include <QFutureWatcher>
#include <QHash>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

namespace Ocr {
namespace {
constexpr int kDebounceMs = 280;
constexpr int kMaxCachedSlices = 64;
} // namespace

NoteProvider::NoteProvider(Recognizer *sharedRecognizer,
                           PageImageSource imageSource, QObject *parent)
    : Webtoon::DialogueProvider(parent),
      recognizer(sharedRecognizer),
      pageImageSource(std::move(imageSource)),
      debounce(new QTimer(this))
{
    debounce->setSingleShot(true);
    debounce->setInterval(kDebounceMs);
    connect(debounce, &QTimer::timeout, this, &NoteProvider::startRequest);

    connect(recognizer, &Recognizer::progress, this, &NoteProvider::onProgress);
    connect(recognizer, &Recognizer::resultReady, this, &NoteProvider::onResult);
    connect(recognizer, &Recognizer::requestFailed, this, &NoteProvider::onFailed);
}

void NoteProvider::request(int token, const QVector<Webtoon::Slice> &bands)
{
    if (bands.isEmpty()) {
        cancel();
        emit dialogueFailed(token, tr("This page has no rows to recognize"));
        return;
    }

    const QString key = cacheKey(bands);
    if (currentToken == token && key == pendingKey && (debounce->isActive() || pendingId >= 0 || preparing)) {
        // The same page was announced again while it is already being read: a
        // redraw must not restart the worker.
        return;
    }

    if (pendingId >= 0) {
        recognizer->cancel(pendingId);
        pendingId = -1;
    }
    debounce->stop();
    currentToken = token;
    pendingKey = key;
    currentKey = key;

    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd()) {
        const QStringList lines = cached.value();
        QTimer::singleShot(0, this, [this, token, lines] {
            if (currentToken != token) {
                return;
            }
            emit dialogueProgress(token, 1, 1);
            emit dialogueReady(token, lines);
        });
        return;
    }

    pendingBands = bands;
    pendingImage = QImage();
    debounce->start();
}

void NoteProvider::requestImage(int token, const QImage &image, const QString &key)
{
    if (image.isNull()) {
        cancel();
        emit dialogueFailed(token, tr("The page is still loading; turn back in a moment"));
        return;
    }
    const QString identity = key.isEmpty() ? QStringLiteral("image:%1x%2").arg(image.width()).arg(image.height()) : key;
    if (currentToken == token && identity == pendingKey && (debounce->isActive() || pendingId >= 0 || preparing)) {
        return;
    }
    if (pendingId >= 0) {
        recognizer->cancel(pendingId);
        pendingId = -1;
    }
    debounce->stop();
    currentToken = token;
    pendingKey = identity;
    currentKey = identity;

    const auto cached = cache.constFind(identity);
    if (cached != cache.constEnd()) {
        const QStringList lines = cached.value();
        QTimer::singleShot(0, this, [this, token, lines] {
            if (currentToken != token) {
                return;
            }
            emit dialogueProgress(token, 1, 1);
            emit dialogueReady(token, lines);
        });
        return;
    }

    pendingBands.clear();
    pendingImage = image;
    debounce->start();
}

void NoteProvider::cancel()
{
    debounce->stop();
    if (pendingId >= 0) {
        recognizer->cancel(pendingId);
        pendingId = -1;
    }
    preparing = false;
    pendingKey.clear();
    pendingBands.clear();
    pendingImage = QImage();
    currentToken = -1;
}

void NoteProvider::invalidate()
{
    if (!currentKey.isEmpty()) {
        cache.remove(currentKey);
    }
    // The answer being replaced is also the one in flight, if any.
    cancel();
}

void NoteProvider::reset()
{
    cancel();
    currentKey.clear();
    cache.clear();
}

QString NoteProvider::cacheKey(const QVector<Webtoon::Slice> &bands)
{
    QStringList parts;
    parts.reserve(bands.size());
    for (const Webtoon::Slice &band : bands) {
        parts.append(QStringLiteral("%1:%2:%3").arg(band.sourcePage).arg(band.top).arg(band.bottom));
    }
    return parts.join(QLatin1Char('|'));
}

void NoteProvider::startRequest()
{
    if (currentToken < 0 || (pendingBands.isEmpty() && pendingImage.isNull())) {
        return;
    }

    if (!recognizer->isAvailable()) {
        const QString reason = recognizer->unavailableReason();
        emit dialogueFailed(currentToken, reason.isEmpty() ? tr("The OCR engine is not available") : reason);
        pendingBands.clear();
        pendingImage = QImage();
        return;
    }

    // The pages are references into the render's decoded cache, and that cache
    // belongs to the UI thread: they are taken here, and the crop, the scale and
    // the stack happen on a worker. A strip of 800 x 9633 is a decode and a
    // composite of tens of megabytes, which is what used to stall a page turn.
    const int token = currentToken;
    const QVector<Webtoon::Slice> bands = pendingBands;
    const QImage image = pendingImage;
    QHash<int, QImage> pages;
    if (image.isNull() && pageImageSource) {
        for (const Webtoon::Slice &band : bands) {
            if (!pages.contains(band.sourcePage)) {
                pages.insert(band.sourcePage, pageImageSource(band.sourcePage));
            }
        }
    }
    pendingBands.clear();
    pendingImage = QImage();
    preparing = true;

    auto *watcher = new QFutureWatcher<QImage>(this);
    connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, token] {
        const QImage prepared = watcher->result();
        watcher->deleteLater();
        preparing = false;
        if (token != currentToken) {
            return;
        }
        if (prepared.isNull()) {
            emit dialogueFailed(token, tr("The page is still loading; turn back in a moment"));
            return;
        }
        pendingId = recognizer->request(prepared, Options(), QStringLiteral("auto"));
        if (pendingId < 0) {
            const QString reason = recognizer->unavailableReason();
            emit dialogueFailed(token, reason.isEmpty() ? tr("The OCR engine is not available") : reason);
        }
    });
    watcher->setFuture(QtConcurrent::run([bands, image, pages] {
        if (!image.isNull()) {
            // An upright unit the render already composed: a page, a spread. It
            // is only scaled, never composed again.
            return Webtoon::boundedForRecognition(image);
        }
        return Webtoon::composeUprightSlice(bands, [&pages](int sourcePage) {
            return pages.value(sourcePage);
        });
    }));
}

void NoteProvider::onResult(int id, const Ocr::Result &result)
{
    if (id != pendingId) {
        return;
    }
    pendingId = -1;

    QStringList lines;
    for (const Block &block : result.blocks) {
        if (!block.text.trimmed().isEmpty()) {
            lines.append(block.text);
        }
    }

    const int token = currentToken;
    const QString key = pendingKey;
    pendingBands.clear();
    pendingImage = QImage();
    pendingKey.clear();
    if (token < 0) {
        return;
    }

    // An answer with no words is the recognizer's reading of this unit, not a
    // fact worth keeping: a later visit asks again, so a page the reader fixed
    // or a model that was still warming up is not written off for the session.
    if (!lines.isEmpty() && !key.isEmpty()) {
        if (cache.size() >= kMaxCachedSlices) {
            cache.clear();
        }
        cache.insert(key, lines);
    }
    emit dialogueProgress(token, 1, 1);
    emit dialogueReady(token, lines);
}

void NoteProvider::onFailed(int id, const QString &error)
{
    if (id != pendingId) {
        return;
    }
    pendingId = -1;
    pendingBands.clear();
    pendingImage = QImage();
    pendingKey.clear();
    const int token = currentToken;
    if (token >= 0) {
        emit dialogueFailed(token, error);
    }
}

void NoteProvider::onProgress(int id, int done, int total)
{
    if (id != pendingId || currentToken < 0) {
        return;
    }
    emit dialogueProgress(currentToken, done, total);
}

} // namespace Ocr

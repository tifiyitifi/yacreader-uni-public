#ifndef WEBTOON_DIALOGUE_PROVIDER_H
#define WEBTOON_DIALOGUE_PROVIDER_H

#include "webtoon_slicer.h"

#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace Webtoon {

// Hook for the OCR workspace.
//
// Turning a very long, continuous slice sideways makes it fit the screen, but
// its dialogue is sideways too. The reader asks a provider for the text of the
// slice *before* anything is rotated: `request()` receives the bands in stored
// coordinates, exactly the upright pixels, so recognition never has to read a
// rotated image. The answer is shown in the floating panel over the page.
//
// The reader never creates a provider of its own. Without one the panel stays
// hidden and rotation behaves as it does today. When the OCR workspace lands, an
// automatic "turn the very long slices sideways" rule must wait for
// `dialogueReady()` before it rotates, so the panel can show what the page says.
class DialogueProvider : public QObject
{
    Q_OBJECT
public:
    explicit DialogueProvider(QObject *parent = nullptr)
        : QObject(parent)
    {
    }
    ~DialogueProvider() override = default;

    // Recognise the dialogue of `bands`, in reading order. `token` is echoed in
    // `dialogueReady`; a late answer for a page the reader has left is ignored.
    virtual void request(int token, const QVector<Slice> &bands) = 0;

    // Recognise the dialogue of an image that is already upright: a page manga,
    // a spread, a webtoon read as whole pages, or a slice the render composed.
    // `key` is the identity of the unit (the pages or the bands, never the
    // rotation), so the same page turned back is answered from the cache. A
    // provider that only knows bands leaves the note waiting.
    virtual void requestImage(int token, const QImage &image, const QString &key)
    {
        Q_UNUSED(token);
        Q_UNUSED(image);
        Q_UNUSED(key);
    }

    // The reader left the page or the mode: the answer is no longer wanted. The
    // provider may keep what it has already learned.
    virtual void cancel() { }
    // The reader asked for the unit on screen to be read again: the next
    // request must not be answered from what the provider kept for it.
    virtual void invalidate() { }
    // Another comic: both the request and everything remembered belong to the
    // old one.
    virtual void reset() { }

signals:
    void dialogueReady(int token, const QStringList &lines);
    // How many tiles of the slice have been recognized. `total <= 1` means the
    // recognizer cannot report anything until the one tile ends.
    void dialogueProgress(int token, int done, int total);
    // The slice could not be read: the page is not decoded, no model is
    // installed, or the worker failed. The reader shows it in the panel.
    void dialogueFailed(int token, const QString &error);
};

} // namespace Webtoon

#endif // WEBTOON_DIALOGUE_PROVIDER_H

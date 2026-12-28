#ifndef OCR_CONTROLLER_H
#define OCR_CONTROLLER_H

#include "ocr_block_geometry.h"
#include "ocr_chinese_converter.h"
#include "ocr_filename_template.h"
#include "ocr_types.h"

#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>

class QTimer;
class Viewer;

namespace Ocr {

class Panel;
class Recognizer;

// Connects the reader selection to the shared recognizer and the panel: one
// request at a time, stale answers dropped, progress shown while a tile runs.
// The worker and the models live in Service, not here.
class Controller : public QObject
{
    Q_OBJECT

public:
    // The comic-side data needed to name a capture. The reader fills it when
    // capture mode starts; the panel may override the folder and template.
    struct SaveContext {
        QString comic;
        QString outputDirectory;
        QHash<QString, QString> metadata;
    };

    Controller(Viewer *viewer, Panel *panel, Recognizer *recognizer, QObject *parent = nullptr);
    ~Controller() override;

    void activate();
    void cancel();
    // A new comic: the rectangle, the text and the last save belonged to the one
    // that was on screen before, so the capture session starts empty again.
    void resetForComic();
    void stopWorker();
    void setSaveContext(const SaveContext &context);

    // The reader shows the question and calls one of these with the answer.
    void confirmPendingSave();
    void cancelPendingSave();

    // The save shortcut in the reader window and the panel's Save button
    // both end up here.
    void saveCrop();

    QImage lastCrop() const { return crop; }
    QList<int> lastPages() const { return pages; }
    Result lastResult() const { return result; }
    bool isCurrentPageRecognized() const { return recognitionCurrent; }

signals:
    void saved(const QString &path);
    void modelManagerRequested();
    // The capture needs a confirmation before it is written. The message says
    // why (not recognized yet, file exists, or both); the reader shows it and
    // answers through confirmPendingSave() / cancelPendingSave().
    void saveConfirmationRequested(const QString &message, const QString &confirmText);

private slots:
    void onSelectionStarted();
    void onSelectionFinished();
    void onPageChanged(int page);
    void onSelectionRefreshed();
    void onRerecognizeRequested(Ocr::Direction direction, const QString &language);
    void onResultReady(int id, const Ocr::Result &result);
    void onRequestFailed(int id, const QString &error);
    void onWorkerError(const QString &error);
    void onAvailabilityChanged(bool available, const QString &reason);
    void updateFilenamePreview();
    // The user stopped typing the manual name: sanitize it and write the final
    // `.png` spelling back into the field.
    void normalizeManualFileName();
    void onAutoConversionChanged(Ocr::ChineseConversion conversion);
    void applySingleConversion(Ocr::ChineseConversion conversion);
    void restoreOriginalText();
    void openOutputDirectory();

private:
    void recognize(const QImage &image, Direction direction, const QString &language);
    // The last answer and the rectangle it describes: a selection that only
    // shrinks inside it keeps the text instead of asking the worker again.
    struct RecognizedAnswer {
        bool valid = false;
        Ocr::CropMapping mapping;
        QList<int> pages;
        Ocr::Result result;
    };
    RecognizedAnswer recognized;
    // What the request in flight was sent for. A late answer for another
    // rectangle is dropped: it is not shown, kept for reuse or saved.
    Ocr::CropMapping requestedMapping;
    QList<int> requestedPages;
    bool reuseRecognizedAnswer();
    void clearRecognizedAnswer();
    bool ensureConverter();
    void applyAutoConversion();
    bool shouldAutoConvert(const QString &language, const QString &text) const;
    // The comic name and the metadata tags name the same page as the recognized
    // text, so a capture written in Simplified Chinese must not sit next to a
    // traditional comic name. This applies the panel's conversion setting to
    // those values; the recognized text is already converted where it is shown.
    QString convertNameComponent(const QString &value);
    // The image the rectangle frames right now. Never the one cached for the
    // preview: after a page turn they are different pages.
    QImage currentSelectionImage() const;
    // Checks the name, asks for confirmation if it has to, and writes.
    void requestSave(bool recognizedNow);
    void writeCrop(const QString &path, const QString &basePath);
    void reportSaveFailure(const QString &reason);

    Viewer *viewer = nullptr;
    Panel *panel = nullptr;
    Recognizer *recognizer = nullptr;
    SaveContext saveContext;
    QImage crop;
    QList<int> pages;
    QString pendingPath;
    // The path the template rendered, before the automatic renaming: comparing
    // it with pendingPath tells whether the next save renames the capture.
    QString pendingBasePath;
    bool pendingPathTooLong = false;
    QString lastAutoText;
    Result result;
    ChineseConverter converter;
    // The dictionaries could not be read: the name conversion gives up silently
    // instead of opening the same files again on every preview update.
    bool nameConverterUnavailable = false;
    QTimer *previewTimer = nullptr;
    int activeId = -1;
    // The text in the panel was recognized from the page on screen. Turning the
    // page or drawing a new rectangle clears it; saving without it recognizes
    // first, because the old text describes different pixels.
    bool recognitionCurrent = false;
    // A save asked for while the current page was not recognized yet.
    bool pendingSave = false;
    // The question is on screen; its answer decides what happens to the save.
    bool awaitingConfirmation = false;
    QString pendingConfirmedPath;
    QString pendingConfirmedBasePath;
};

} // namespace Ocr

#endif // OCR_CONTROLLER_H

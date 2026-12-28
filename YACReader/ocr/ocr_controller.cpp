#include "ocr_controller.h"

#include "ocr_panel.h"
#include "ocr_recognizer.h"
#include "viewer.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStringList>
#include <QTimer>
#include <QUrl>

namespace Ocr {
namespace {

QString formatPages(const QList<int> &pages)
{
    QStringList parts;
    for (int page : pages) {
        parts.append(QStringLiteral("%1").arg(page + 1, 3, 10, QLatin1Char('0')));
    }
    return parts.join(QLatin1Char('-'));
}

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

// A hand-typed name is one component, always written as PNG. The template
// sanitizer escapes the illegal characters; this helper first drops an image
// extension the user may have typed, so `shot.jpg` becomes `shot.png` instead of
// a PNG file literally called `shot.jpg.png`.
QString sanitizedManualStem(const QString &text)
{
    QString name = text.trimmed();
    if (name.compare(QStringLiteral(".png"), Qt::CaseInsensitive) == 0) {
        return QString();
    }

    static const QStringList imageSuffixes = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("bmp"), QStringLiteral("gif"),
        QStringLiteral("tif"), QStringLiteral("tiff")
    };
    const QString suffix = QFileInfo(name).suffix();
    if (!suffix.isEmpty() && imageSuffixes.contains(suffix, Qt::CaseInsensitive)) {
        name.chop(suffix.size() + 1);
    }
    return FileNameTemplate::sanitizeComponent(name);
}

} // namespace

Controller::Controller(Viewer *viewerPane, Panel *capturePanel, Recognizer *sharedRecognizer, QObject *parent)
    : QObject(parent), viewer(viewerPane), panel(capturePanel), recognizer(sharedRecognizer)
{
    previewTimer = new QTimer(this);
    previewTimer->setSingleShot(true);
    previewTimer->setInterval(150);
    connect(previewTimer, &QTimer::timeout, this, &Controller::updateFilenamePreview);

    connect(viewer, &Viewer::ocrSelectionStarted, this, &Controller::onSelectionStarted);
    connect(viewer, &Viewer::ocrSelectionChanged, this, [this](const QRect &rect) {
        if (rect.isEmpty()) {
            panel->setDrawing(false);
        }
    });
    connect(viewer, &Viewer::ocrSelectionFinished, this, [this] {
        panel->setDrawing(false);
        onSelectionFinished();
    });
    // The page changed or the rectangle was remapped onto it: the text in the
    // panel belongs to the page that was on screen when it was recognized.
    connect(viewer, &Viewer::currentPageChanged, this, &Controller::onPageChanged);
    connect(viewer, &Viewer::ocrSelectionRefreshed, this, &Controller::onSelectionRefreshed);
    connect(viewer, &Viewer::ocrModeChanged, this, [this](bool enabled) {
        if (!enabled) {
            cancel();
            panel->setDrawing(false);
        }
    });

    connect(panel, &Panel::rerecognizeRequested, this, &Controller::onRerecognizeRequested);
    connect(panel, &Panel::saveRequested, this, &Controller::saveCrop);
    connect(panel, &Panel::saveSettingsChanged, this, &Controller::updateFilenamePreview);
    connect(panel, &Panel::filenameEdited, this, &Controller::updateFilenamePreview);
    connect(panel, &Panel::filenameEditFinished, this, &Controller::normalizeManualFileName);
    connect(panel, &Panel::filenameOverrideCleared, this, &Controller::updateFilenamePreview);
    connect(panel, &Panel::textChanged, this, [this] {
        previewTimer->start();
    });
    connect(panel, &Panel::autoConversionChanged, this, &Controller::onAutoConversionChanged);
    connect(panel, &Panel::convertRequested, this, &Controller::applySingleConversion);
    connect(panel, &Panel::restoreOriginalRequested, this, &Controller::restoreOriginalText);
    connect(panel, &Panel::modelManagerRequested, this, &Controller::modelManagerRequested);
    connect(panel, &Panel::openOutputDirectoryRequested, this, &Controller::openOutputDirectory);
    connect(panel, &Panel::closed, this, [this] {
        viewer->setOcrMode(false);
    });

    connect(recognizer, &Recognizer::resultReady, this, &Controller::onResultReady);
    connect(recognizer, &Recognizer::requestFailed, this, &Controller::onRequestFailed);
    connect(recognizer, &Recognizer::errorOccurred, this, &Controller::onWorkerError);
    connect(recognizer, &Recognizer::progress, this, [this](int id, int done, int total) {
        if (id == activeId) {
            panel->setProgress(done, total);
        }
    });
    connect(recognizer, &Recognizer::availabilityChanged, this, &Controller::onAvailabilityChanged);
}

Controller::~Controller() = default;

void Controller::activate()
{
    const bool usable = recognizer->isAvailable();
    panel->setModelsAvailable(usable, recognizer->unavailableReason());
    if (viewer != nullptr) {
        viewer->setOcrSelectionEnabled(usable);
    }
    // A new capture session starts without history: the last save belonged to
    // the previous one. A name typed in the previous session goes too.
    panel->setLastSavedPath(QString());
    panel->clearFilenameOverride();
    recognitionCurrent = false;
    awaitingConfirmation = false;
    clearRecognizedAnswer();
    // The dictionaries may have been installed since the last session.
    nameConverterUnavailable = false;
    updateFilenamePreview();
    panel->show();
    panel->raise();
}

void Controller::resetForComic()
{
    // Called when another comic is opened while capture mode is on. The
    // rectangle names a page of the old comic and the text describes it, so
    // both go; the panel settings and the folder stay, they are the user's.
    cancel();
    if (viewer != nullptr) {
        viewer->cancelOcrSelection();
    }
    clearRecognizedAnswer();
    panel->clearFilenameOverride();
    crop = QImage();
    pages.clear();
    pendingPath.clear();
    pendingBasePath.clear();
    pendingPathTooLong = false;
    pendingConfirmedPath.clear();
    pendingConfirmedBasePath.clear();
    awaitingConfirmation = false;
    recognitionCurrent = false;
    lastAutoText.clear();
    result = Result();
    panel->clearContent();
    panel->setPreview(QImage());
    panel->setLastSavedPath(QString());
    panel->setFilenamePreview(QString(), QString(), false);
    panel->showStatus(QString());
}

void Controller::cancel()
{
    if (activeId >= 0) {
        recognizer->cancel(activeId);
    }
    activeId = -1;
    panel->setBusy(false);
    pendingSave = false;
}

void Controller::stopWorker()
{
    activeId = -1;
    recognizer->stopWorker();
    panel->setBusy(false);
}

void Controller::onAvailabilityChanged(bool available, const QString &reason)
{
    // The worker reporting that it has finished starting is not a reason to forget a
    // request that was queued while it started: only an unavailable engine invalidates
    // the request in flight.
    if (!available) {
        activeId = -1;
        panel->setBusy(false);
    }
    panel->setModelsAvailable(available, reason);
    if (viewer != nullptr) {
        viewer->setOcrSelectionEnabled(available);
    }
}

void Controller::setSaveContext(const SaveContext &context)
{
    saveContext = context;
    updateFilenamePreview();
}

void Controller::onSelectionStarted()
{
    panel->setDrawing(true);
    panel->setBusy(false);
    if (activeId >= 0) {
        recognizer->cancel(activeId);
    }
    activeId = -1;
    // A new rectangle frames different pixels, so whatever was recognized
    // belongs to the previous one.
    recognitionCurrent = false;
    clearRecognizedAnswer();
    pendingSave = false;
    crop = QImage();
    pages.clear();
    pendingPath.clear();
    pendingBasePath.clear();
    pendingPathTooLong = false;
    lastAutoText.clear();
    result = Result();
    panel->clearFilenameOverride();
    panel->setPreview(QImage());
    panel->clearContent();
    panel->showStatus(tr("Drag a rectangle over the text"));
}

void Controller::updateFilenamePreview()
{
    if (crop.isNull()) {
        pendingPath.clear();
        pendingBasePath.clear();
        pendingPathTooLong = false;
        panel->setFilenamePreview(QString(), QString(), false);
        return;
    }
    // Do not show a name derived from the previous text while the new
    // selection is still being recognized; the result updates it immediately.
    if (panel->isBusy() || panel->isDrawing()) {
        return;
    }

    const QString outputDirectory = panel->outputDirectory().isEmpty()
            ? saveContext.outputDirectory
            : panel->outputDirectory();

    if (panel->hasFilenameOverride()) {
        // A name typed by hand wins over the template: it is sanitized like any
        // component, but its `{...}` are literal, not expanded a second time.
        const QString name = sanitizedManualStem(panel->manualFileName());
        if (name.isEmpty()) {
            pendingPath.clear();
            pendingBasePath.clear();
            pendingPathTooLong = false;
            panel->setFilenamePreview(QString(), QString(), false,
                                      tr("Type a file name, or reset to the template"));
            return;
        }

        const QString absolute = QDir(outputDirectory).filePath(name + QStringLiteral(".png"));
        const int pathLimit = panel->pathLengthLimit();
        if (absolute.size() > pathLimit) {
            pendingPath.clear();
            pendingBasePath.clear();
            pendingPathTooLong = true;
            panel->setFilenamePreview(
                    QFileInfo(absolute).fileName(),
                    absolute,
                    false,
                    tr("The path is too long: %1 characters over (current %2, allowed %3)")
                            .arg(absolute.size() - pathLimit)
                            .arg(absolute.size())
                            .arg(pathLimit));
            return;
        }

        pendingBasePath = absolute;
        pendingPath = panel->conflictPolicy() == QStringLiteral("rename")
                ? FileNameTemplate::nextAvailablePath(absolute, false)
                : absolute;
        pendingPathTooLong = false;
        panel->setFilenamePreview(QFileInfo(pendingPath).fileName(), pendingPath, true);
        return;
    }

    FileNameContext context;
    context.comic = convertNameComponent(saveContext.comic);
    context.text = panel->text();
    context.page = formatPages(pages);
    context.language = panel->language();
    context.orientation = directionName(panel->direction());
    context.metadata = saveContext.metadata;
    // The metadata names the same comic, so it follows the same script setting.
    for (auto it = context.metadata.begin(); it != context.metadata.end(); ++it) {
        it.value() = convertNameComponent(it.value());
    }
    context.dateTime = QDateTime::currentDateTime();
    context.index = pages.isEmpty() ? 0 : pages.first() + 1;

    const FileNameResult rendered = FileNameTemplate(panel->templatePattern(),
                                                     panel->balanceFileNameLength(),
                                                     panel->pathLengthLimit())
                                            .render(context, outputDirectory);
    if (!rendered.valid) {
        pendingPath.clear();
        pendingBasePath.clear();
        pendingPathTooLong = false;
        // The error belongs on the warning line, not inside the editable field:
        // the field falls back to its placeholder instead of inviting the user
        // to type next to a message.
        panel->setFilenamePreview(QString(), QString(), false, rendered.error);
        return;
    }

    QStringList warnings;
    if (rendered.shortened) {
        warnings.append(tr("The file name was shortened to fit the %1-character path limit")
                                .arg(rendered.maxPathLength));
    }
    if (!rendered.unknownTags.isEmpty()) {
        QStringList names;
        for (const QString &tag : rendered.unknownTags) {
            names.append(QStringLiteral("{%1}").arg(tag));
        }
        warnings.append(tr("Unknown tag(s) in the filename template: %1")
                                .arg(names.join(QStringLiteral(", "))));
    }
    const QString nameWarning = warnings.join(QLatin1Char('\n'));

    if (rendered.overPathLimit) {
        pendingPath.clear();
        pendingBasePath.clear();
        pendingPathTooLong = true;
        QString warning = tr("The path is too long: %1 characters over (current %2, allowed %3)")
                                  .arg(rendered.pathLength - rendered.maxPathLength)
                                  .arg(rendered.pathLength)
                                  .arg(rendered.maxPathLength);
        if (!nameWarning.isEmpty()) {
            warning += QLatin1Char('\n') + nameWarning;
        }
        panel->setFilenamePreview(
                QFileInfo(rendered.relativePath).fileName(),
                rendered.absolutePath,
                false,
                warning);
        return;
    }

    // The preview shows the file the next save would write, so a name that is
    // already on disk turns into the renamed one (`_2`, `_3`, ...) right away:
    // the user sees the renaming before asking for it, not after.
    pendingBasePath = rendered.absolutePath;
    pendingPath = panel->conflictPolicy() == QStringLiteral("rename")
            ? FileNameTemplate::nextAvailablePath(rendered.absolutePath, false)
            : rendered.absolutePath;
    pendingPathTooLong = false;
    panel->setFilenamePreview(QFileInfo(pendingPath).fileName(), pendingPath, true, nameWarning);
}

void Controller::normalizeManualFileName()
{
    if (!panel->hasFilenameOverride()) {
        return;
    }

    const QString name = sanitizedManualStem(panel->manualFileName());
    if (name.isEmpty()) {
        // Clearing the field is the user asking for the template back.
        panel->resetFilenameOverride();
        return;
    }

    panel->setManualFileName(name + QStringLiteral(".png"));
    updateFilenamePreview();
}

void Controller::reportSaveFailure(const QString &reason)
{
    // A save used to report itself only in the small status line at the bottom of
    // the panel, where it was easy to miss. Every outcome now also goes to the
    // card over the reader, and a failure says why.
    panel->showStatus(reason);
    panel->showSaveResult(reason, false);
}

void Controller::saveCrop()
{
    // While the question of a save is on screen, pressing the save shortcut again
    // is the keyboard way to answer yes.
    if (awaitingConfirmation) {
        confirmPendingSave();
        return;
    }

    if (!panel->modelsAvailable()) {
        reportSaveFailure(tr("No OCR model is available"));
        return;
    }
    if (panel->isBusy() || panel->isDrawing()) {
        reportSaveFailure(tr("Wait for the recognition to finish"));
        return;
    }
    if (viewer == nullptr || viewer->ocrSelection().isEmpty()) {
        reportSaveFailure(tr("Draw a rectangle on the page first"));
        return;
    }

    const QImage current = currentSelectionImage();
    if (current.isNull()) {
        // A page turn can race the decode: the rectangle is there but the page it
        // frames is not ready yet.
        reportSaveFailure(tr("The page is still loading; wait a moment and save again"));
        return;
    }

    if (!recognitionCurrent) {
        // The page was turned, or the rectangle was redrawn, after the last
        // recognition: the text on screen describes other pixels. Saving what is
        // framed means recognizing it first, and then asking before writing.
        crop = current;
        pages = viewer->ocrSelectionPages();
        pendingSave = true;
        panel->setPreview(crop);
        recognize(current, panel->direction(), panel->language());
        return;
    }

    requestSave(false);
}

QImage Controller::currentSelectionImage() const
{
    return viewer != nullptr ? viewer->ocrSelectionImage() : QImage();
}

void Controller::requestSave(bool recognizedNow)
{
    // The text may have been edited or converted after the last preview timer
    // fired; recompute before touching the filesystem.
    updateFilenamePreview();
    if (pendingPath.isEmpty()) {
        if (pendingPathTooLong) {
            reportSaveFailure(tr("The filename is longer than %1 characters; "
                                 "shorten the template or the recognized text")
                                      .arg(panel->pathLengthLimit()));
        } else {
            reportSaveFailure(tr("The filename is not valid"));
        }
        return;
    }

    const QString basePath = pendingBasePath;
    const QString policy = panel->conflictPolicy();
    const bool exists = QFileInfo::exists(pendingPath);
    const bool overwrite = exists && policy == QStringLiteral("overwrite");
    QString path = pendingPath;

    if (exists && policy == QStringLiteral("cancel")) {
        reportSaveFailure(tr("Save cancelled: the file already exists"));
        return;
    }
    if (exists && !overwrite) {
        path = FileNameTemplate::nextAvailablePath(path, false);
    }

    if (recognizedNow || overwrite) {
        // One question for one decision: a capture that had to be recognized and
        // also lands on an existing file is not asked about twice.
        QStringList lines;
        if (recognizedNow) {
            lines.append(tr("This page had not been recognized yet, so it was recognized first."));
        }
        if (overwrite) {
            lines.append(tr("%1 already exists and will be overwritten.")
                                 .arg(QFileInfo(path).fileName()));
        }
        lines.append(tr("Save as: %1?").arg(QDir::toNativeSeparators(path)));

        pendingConfirmedPath = path;
        pendingConfirmedBasePath = basePath;
        awaitingConfirmation = true;
        emit saveConfirmationRequested(lines.join(QLatin1Char('\n')),
                                       overwrite ? tr("Overwrite") : tr("Save"));
        return;
    }

    writeCrop(path, basePath);
}

void Controller::confirmPendingSave()
{
    if (!awaitingConfirmation) {
        return;
    }
    awaitingConfirmation = false;
    const QString path = pendingConfirmedPath;
    const QString basePath = pendingConfirmedBasePath;
    pendingConfirmedPath.clear();
    pendingConfirmedBasePath.clear();
    writeCrop(path, basePath);
}

void Controller::cancelPendingSave()
{
    if (!awaitingConfirmation) {
        return;
    }
    awaitingConfirmation = false;
    pendingConfirmedPath.clear();
    pendingConfirmedBasePath.clear();
    // The recognition that ran for this save stays: it describes the page on
    // screen, so the next save has nothing to ask about.
    panel->showStatus(tr("Save cancelled: nothing was written"));
}

void Controller::writeCrop(const QString &path, const QString &basePath)
{
    const QString directory = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(directory)) {
        reportSaveFailure(tr("Could not create %1").arg(directory));
        return;
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        reportSaveFailure(tr("Could not save the image: %1").arg(file.errorString()));
        return;
    }
    if (crop.isNull() || !crop.save(&file, "PNG") || !file.commit()) {
        reportSaveFailure(tr("Could not save the image: %1").arg(file.errorString()));
        return;
    }

    panel->setLastSavedPath(path);
    if (path != basePath) {
        // The name the template rendered was taken, so the capture was renamed.
        // The card names the file that was written; the note says which name
        // was already there.
        panel->showSaveResult(
                tr("%1 already existed, so this file has a new name.")
                        .arg(QFileInfo(basePath).fileName()),
                true, path);
    } else {
        panel->showSaveResult(QString(), true, path);
    }
    panel->showStatus(tr("Saved %1").arg(path));

    // The written file now exists, so the preview below moves on to the name the
    // following save would use.
    updateFilenamePreview();
    emit saved(path);
}

void Controller::onSelectionFinished()
{
    const QImage selection = viewer->ocrSelectionImage();
    if (selection.isNull()) {
        panel->showError(tr("The selection is empty or spans two pages"));
        return;
    }

    crop = selection;
    pages = viewer->ocrSelectionPages();
    panel->setPreview(crop);

    // A rectangle adjusted inside the last one frames pixels the last answer
    // already read: keeping its text costs the worker nothing.
    if (reuseRecognizedAnswer()) {
        return;
    }
    recognize(crop, panel->direction(), panel->language());
}

bool Controller::reuseRecognizedAnswer()
{
    if (!recognized.valid || viewer == nullptr) {
        return false;
    }
    if (recognized.pages != viewer->ocrSelectionPages() || recognized.mapping.display != viewer->ocrDisplayTransform()) {
        return false;
    }
    // The engine shrinks a crop whose long side passes maxSide before reading
    // it: a smaller selection can then find text the larger one lost, so the
    // answer is only kept while it was read at full size.
    if (qMax(recognized.mapping.cropSize.width(), recognized.mapping.cropSize.height()) > Options().maxSide) {
        return false;
    }

    QVector<Block> kept;
    if (reuseRecognizedBlocks(recognized.mapping, recognized.result.blocks,
                              viewer->ocrSelectionSourceRect(), &kept) != Reuse::Kept) {
        return false;
    }

    result = recognized.result;
    result.blocks = kept;
    panel->setResult(result);
    panel->showStatus(tr("Kept the previous recognition (%n line(s))", nullptr, kept.size()));
    // The text describes the rectangle on screen, so saving writes it as it is.
    recognitionCurrent = true;
    lastAutoText.clear();
    applyAutoConversion();
    updateFilenamePreview();
    viewer->setOcrRecognizedBlocks(kept, recognized.mapping);
    return true;
}

void Controller::clearRecognizedAnswer()
{
    recognized = RecognizedAnswer();
    requestedMapping = Ocr::CropMapping();
    requestedPages.clear();
    if (viewer != nullptr) {
        viewer->clearOcrRecognizedBlocks();
    }
}

void Controller::onPageChanged(int page)
{
    Q_UNUSED(page)
    if (viewer == nullptr || !viewer->isOcrMode()) {
        return;
    }

    // The rectangle follows the page, the recognized text does not: the text on
    // screen describes the page that just left, so it is not used until the user
    // asks for it again (by redrawing, "Recognize again", or saving).
    if (viewer->ocrSelection().isEmpty()) {
        recognitionCurrent = false;
        clearRecognizedAnswer();
        return;
    }

    const QList<int> currentPages = viewer->ocrSelectionPages();
    if (currentPages == pages) {
        // The same page, drawn again (spread analysis, webtoon slicing, the final
        // quality pass): the text still describes it.
        return;
    }

    recognitionCurrent = false;
    clearRecognizedAnswer();
    pages = currentPages;
    updateFilenamePreview();
    panel->showStatus(tr("This page has not been recognized yet. "
                         "Ctrl+S recognizes it first, or draw the rectangle again"));
}

void Controller::onSelectionRefreshed()
{
    if (viewer == nullptr || viewer->ocrSelection().isEmpty()) {
        return;
    }

    // The rectangle moved with the page (or with the zoom): the thumbnail has to
    // frame the same part of the page that is on screen now. The page number in
    // the name is not touched here: onPageChanged decides whether the page
    // changed, because this signal also fires for a page that was rendered again.
    const QImage refreshed = viewer->ocrSelectionImage();
    if (!refreshed.isNull()) {
        crop = refreshed;
        panel->setPreview(crop);
    }
    updateFilenamePreview();
}

void Controller::onRerecognizeRequested(Direction direction, const QString &language)
{
    if (viewer == nullptr || viewer->ocrSelection().isEmpty()) {
        panel->showStatus(tr("Draw a rectangle on the page first"));
        return;
    }

    // "Recognize again" means the rectangle on screen now, not the page it was
    // drawn on before the last page turn.
    const QImage current = currentSelectionImage();
    if (current.isNull()) {
        panel->showError(tr("The selection is empty or spans two pages"));
        return;
    }

    crop = current;
    pages = viewer->ocrSelectionPages();
    panel->setPreview(crop);
    recognitionCurrent = false;
    recognize(current, direction, language);
}

void Controller::recognize(const QImage &image, Direction direction, const QString &language)
{
    if (!recognizer->isAvailable()) {
        const QString reason = recognizer->unavailableReason();
        panel->setModelsAvailable(false, reason);
        if (viewer != nullptr) {
            viewer->setOcrSelectionEnabled(false);
        }
        panel->showError(reason);
        return;
    }

    Options options;
    options.direction = direction;
    // What this request describes, so its answer is only kept while the same
    // rectangle is still on screen.
    requestedMapping = Ocr::CropMapping();
    requestedPages = pages;
    if (viewer != nullptr) {
        requestedMapping.displayedCrop = viewer->ocrSelectionSourceRect();
        requestedMapping.cropSize = image.size();
        requestedMapping.display = viewer->ocrDisplayTransform();
    }
    activeId = recognizer->request(image, options, language);
    if (activeId < 0) {
        panel->showError(tr("Could not send the selection to the OCR worker"));
        return;
    }
    panel->setBusy(true, tr("Recognizing..."));
    panel->setProgress(0, 0);
}

bool Controller::ensureConverter()
{
    QString error;
    if (converter.load(&error)) {
        return true;
    }
    panel->showError(error);
    return false;
}

bool Controller::shouldAutoConvert(const QString &language, const QString &text) const
{
    if (language == QStringLiteral("ja") || language == QStringLiteral("en")) {
        return false;
    }
    // A Chinese page with a Japanese sound effect is still Chinese: only a text
    // that really reads as Japanese keeps the recognized characters.
    if (language == QStringLiteral("auto") && ChineseConverter::looksJapanese(text)) {
        return false;
    }
    return true;
}

QString Controller::convertNameComponent(const QString &value)
{
    const ChineseConversion conversion = panel->autoConversion();
    if (conversion == ChineseConversion::Off || value.isEmpty()) {
        return value;
    }
    // The display rule first, so a Japanese page keeps its name as it keeps its
    // text, then the value's own kana: a kana name is never Chinese, whatever
    // the page next to it says.
    if (!shouldAutoConvert(panel->language(), panel->rawText()) || ChineseConverter::containsKana(value)) {
        return value;
    }
    if (!converter.isLoaded()) {
        if (nameConverterUnavailable) {
            return value;
        }
        // Silent retry-free load: a missing dictionary must not turn every preview
        // update into two failed file opens, and it must not open an error dialog
        // over a name the user is still typing.
        if (!converter.load(nullptr)) {
            nameConverterUnavailable = true;
            return value;
        }
    }
    return converter.convert(value, conversion);
}

void Controller::applyAutoConversion()
{
    const ChineseConversion conversion = panel->autoConversion();

    if (conversion == ChineseConversion::Off || !shouldAutoConvert(panel->language(), panel->rawText())) {
        // Turning the option off (or changing to a language that must not be
        // converted) restores the recognizer's text only if the displayed text
        // is still exactly what the automatic step produced. Manual edits win.
        if (!lastAutoText.isEmpty() && panel->text() == lastAutoText && !panel->rawText().isEmpty()) {
            panel->replaceText(panel->rawText());
        }
        lastAutoText.clear();
        updateFilenamePreview();
        return;
    }

    if (panel->rawText().isEmpty()) {
        return;
    }
    if (!ensureConverter()) {
        return;
    }

    const QString base = (!lastAutoText.isEmpty() && panel->text() == lastAutoText)
            ? panel->rawText()
            : panel->text();
    if (base.isEmpty()) {
        return;
    }

    const QString converted = converter.convert(base, conversion);
    if (converted == base) {
        lastAutoText.clear();
        return;
    }

    panel->replaceText(converted);
    lastAutoText = converted;
    updateFilenamePreview();
}

void Controller::onAutoConversionChanged(ChineseConversion conversion)
{
    Q_UNUSED(conversion)
    applyAutoConversion();
    // applyAutoConversion returns early when there is no recognized text, but the
    // comic name and the metadata in the preview follow this setting too.
    updateFilenamePreview();
}

void Controller::applySingleConversion(ChineseConversion conversion)
{
    if (conversion == ChineseConversion::Off || panel->text().isEmpty()) {
        return;
    }
    if (!ensureConverter()) {
        return;
    }

    const QString converted = converter.convert(panel->text(), conversion);
    if (converted == panel->text()) {
        panel->showStatus(tr("The text is already in that script"));
        return;
    }

    panel->replaceText(converted);
    lastAutoText.clear();
    updateFilenamePreview();
    panel->showStatus(tr("Conversion applied"));
}

void Controller::restoreOriginalText()
{
    panel->replaceText(panel->rawText());
    lastAutoText.clear();
    updateFilenamePreview();
    panel->showStatus(tr("Original recognition restored"));
}

void Controller::openOutputDirectory()
{
    const QString directory = panel->outputDirectory().isEmpty()
            ? saveContext.outputDirectory
            : panel->outputDirectory();
    if (directory.isEmpty()) {
        panel->showStatus(tr("Choose a folder first"));
        return;
    }
    if (!QDir().mkpath(directory)) {
        panel->showError(tr("Could not create %1").arg(directory));
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory))) {
        panel->showStatus(tr("Could not open %1").arg(directory));
    }
}

void Controller::onResultReady(int id, const Ocr::Result &ocrResult)
{
    if (id != activeId) {
        return;
    }
    activeId = -1;

    // Only an answer for the rectangle on screen can be shown, kept or saved: a
    // page turn or a new drag while the worker ran leaves the panel as it was
    // for the selection still on screen, and cancels the save waiting for it.
    const bool sameSelection = viewer != nullptr && requestedMapping.isValid() && requestedPages == viewer->ocrSelectionPages() && requestedMapping.displayedCrop == viewer->ocrSelectionSourceRect() && requestedMapping.display == viewer->ocrDisplayTransform();
    if (!sameSelection) {
        pendingSave = false;
        recognitionCurrent = false;
        lastAutoText.clear();
        panel->setBusy(false);
        if (viewer != nullptr && requestedPages == viewer->ocrSelectionPages()) {
            // A moved or resized rectangle on the same page: onPageChanged did
            // not run, so it has not already said the page needs recognizing.
            panel->showStatus(tr("This page has not been recognized yet. "
                                 "Ctrl+S recognizes it first, or draw the rectangle again"));
        }
        return;
    }

    result = ocrResult;
    recognized.valid = true;
    recognized.mapping = requestedMapping;
    recognized.pages = requestedPages;
    recognized.result = ocrResult;
    viewer->setOcrRecognizedBlocks(ocrResult.blocks, requestedMapping);

    panel->setResult(result);
    // From here the text describes the page and the rectangle on screen.
    recognitionCurrent = true;
    lastAutoText.clear();
    applyAutoConversion();
    updateFilenamePreview();

    if (pendingSave) {
        // The save that was waiting for this recognition: now that the name is
        // final, ask once before writing.
        pendingSave = false;
        requestSave(true);
    }
}

void Controller::onRequestFailed(int id, const QString &error)
{
    if (id != activeId) {
        return;
    }
    activeId = -1;
    pendingSave = false;
    panel->showError(error);
}

void Controller::onWorkerError(const QString &error)
{
    activeId = -1;
    pendingSave = false;
    panel->showError(error);
}

} // namespace Ocr

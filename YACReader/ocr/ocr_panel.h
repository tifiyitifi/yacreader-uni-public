#ifndef OCR_PANEL_H
#define OCR_PANEL_H

#include "ocr/ocr_capture_settings.h"
#include "ocr_chinese_converter.h"
#include "ocr_types.h"
#include "panels/floating_panel.h"

#include <QImage>
#include <QPoint>
#include <QPointer>
#include <QSize>
#include <QWidget>

class QAction;
class QCheckBox;
class QComboBox;
class QGraphicsOpacityEffect;
class QLabel;
class QLineEdit;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QSplitter;
class QToolButton;

namespace Ocr {

class SaveResultPopup;

// Floating capture panel: preview, editable text, language/direction, and the
// actions the controller wires to the worker. It is a child of the reader
// window, not a dock, so it can overlap the page and be dragged freely.
//
// It is a FloatingPanel: the title drags it, the corner resizes it and its place
// is a share of the reader, so a window of another size puts it in the same
// relative spot. Its own opacity effect is not the shared fade: it dims the
// workspace while a rectangle is being drawn, and the base class is told not to
// fade it (X22, N20).
class Panel : public YACReader::Panels::FloatingPanel
{
    Q_OBJECT

public:
    explicit Panel(QWidget *parent = nullptr);
    ~Panel() override;

    void setDrawing(bool drawing);
    void setPreview(const QImage &image);
    void setResult(const Result &result);
    void setText(const QString &text);
    void replaceText(const QString &text);
    void clearContent();
    void setBusy(bool busy, const QString &message = QString());
    // How many tiles of the recognition have finished. `total <= 1` is shown as
    // an indeterminate bar, because a single tile reports nothing until it ends.
    void setProgress(int done, int total);
    void showStatus(const QString &message);
    void showError(const QString &error);
    void setFilenamePreview(const QString &fileName, const QString &fullPath,
                            bool valid, const QString &warning = QString());
    // Rewrites the Save button from the shortcut the user currently has.
    // Reading the settings file on every call is why this is only called
    // when the panel is shown or the shortcuts dialog has just closed,
    // never from the typing path.
    void refreshSaveButtonText();
    // The file name of the last capture that was written: the name on screen
    // above would be the one the next save renames, this one is the one that
    // landed on disk.
    void setLastSavedPath(const QString &path);
    // Confirmation of a save, shown as a card over the reader. A written file
    // brings its path so the card can open it or show it in the file manager;
    // a failure brings the reason instead. The card stays until the reader
    // chooses an action, presses Esc, clicks elsewhere or presses any other
    // key (see eventFilter).
    void showSaveResult(const QString &message, bool success,
                        const QString &savedPath = QString());

    // The reader and the model manager share one availability state: with no
    // recognizer the panel still opens, but every action except downloading a
    // model is disabled.
    void setModelsAvailable(bool available, const QString &reason = QString());

    Direction direction() const;
    QString language() const;
    QString text() const;
    QString rawText() const { return originalText; }
    QString outputDirectory() const;
    QString templatePattern() const;
    QString conflictPolicy() const;
    ChineseConversion autoConversion() const;
    // The line edit under the recognized text can be typed into. From the first
    // edit its text wins over the template until it is reset or a new capture
    // starts, so a page turn or a text change cannot overwrite it.
    bool hasFilenameOverride() const { return filenameOverride; }
    QString manualFileName() const { return manualName; }
    void setManualFileName(const QString &name);
    // Clears the override without asking the controller for a new name.
    void clearFilenameOverride();
    // Clears the override and asks the controller to render the template again.
    void resetFilenameOverride();
    bool modelsAvailable() const { return modelsReady; }
    bool isBusy() const { return busy; }
    bool isDrawing() const { return drawing; }
    // A written capture closes the workspace by itself instead of showing the
    // result card. A failure never does: the reason is shown where it happened.
    bool exitAfterSave() const;
    // Long names are fitted by shortening the comic name and keeping the
    // recognized text, unless the reader turns the switch off. The limit is the
    // full path in characters; it also applies to a hand-typed name.
    bool balanceFileNameLength() const;
    int pathLengthLimit() const;

    // The note that tells the user which keys and mouse actions capture mode has
    // taken over. The reader builds it - it owns the configuration - and the panel
    // only shows it.
    void setCaptureNotes(const QString &text);

signals:
    void rerecognizeRequested(Ocr::Direction direction, const QString &language);
    void saveRequested();
    void saveSettingsChanged();
    void textChanged();
    void autoConversionChanged(Ocr::ChineseConversion conversion);
    void convertRequested(Ocr::ChineseConversion conversion);
    void restoreOriginalRequested();
    void modelManagerRequested();
    void openOutputDirectoryRequested();
    void closed();
    // The user typed in the filename field; the controller should preview the
    // sanitized path but must not write the text back while typing.
    void filenameEdited();
    // Editing stopped (Enter or focus left): the controller may now normalize
    // the name and write it back.
    void filenameEditFinished();
    // The user asked for the template name again.
    void filenameOverrideCleared();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    void restorePosition() override;
    QSize naturalSize() const override;

private:
    void buildUi();
    void hideSaveResult(bool restoreFocus = true);
    void placeSaveResult();
    // The one way out of the workspace: the card, the title bar and an automatic
    // exit after a save all end in the same place.
    void leaveCaptureMode();
    void updatePreview();
    void updateActionState();
    // The place and the size belong to the shared floating panel; only the
    // content state of the splitter is the workspace's own.
    void saveSplitterState();
    void restoreSplitterState();
    // A geometry written before the shared store: one opening adopts it, then
    // the old key is marked as read and never changes the place again.
    bool adoptLegacyGeometry();
    void saveCaptureSettings();
    void loadCaptureSettings();
    void restoreCaptureSettings();
    void browseOutputDirectory();
    // The recognized text and the filename rows share one size.
    void applyTextFontSize();
    // The filename field's height is chosen by the splitter between the text and
    // the controls; this only keeps its floor (one wrapped row) so dragging the
    // handle cannot push it out of sight.
    void updateFilenameEditHeight();
    // Writes the field without treating it as a user edit: a template update
    // must not turn into a hand-typed override.
    void setFilenameText(const QString &text, bool cursorToEnd = false);
    // Enter or losing focus ends the edit; the controller then normalizes it.
    void commitFilenameEdit();

    YACReader::Panels::PanelDragHandle *titleBar = nullptr;
    QLabel *titleLabel = nullptr;
    QToolButton *closeButton = nullptr;
    QLabel *modelWarningLabel = nullptr;
    QPushButton *downloadModelsButton = nullptr;
    QLabel *previewLabel = nullptr;
    QPlainTextEdit *textEdit = nullptr;
    // Dragging the two handles changes how much of the panel the recognized
    // text, the template/filename pair, and the controls below each get;
    // no pane can be collapsed away.
    QSplitter *textFilenameSplitter = nullptr;
    QComboBox *postProcessCombo = nullptr;
    QToolButton *convertButton = nullptr;
    QToolButton *fontSmallerButton = nullptr;
    QToolButton *fontLargerButton = nullptr;
    QAction *toSimplifiedAction = nullptr;
    QAction *toTraditionalAction = nullptr;
    QAction *restoreOriginalAction = nullptr;
    QComboBox *languageCombo = nullptr;
    QComboBox *orientationCombo = nullptr;
    QPushButton *rerecognizeButton = nullptr;
    QPushButton *copyButton = nullptr;
    QPushButton *saveButton = nullptr;
    QCheckBox *exitAfterSaveBox = nullptr;
    QCheckBox *balanceFileNameBox = nullptr;
    QSpinBox *pathLengthSpin = nullptr;
    QPushButton *modelButton = nullptr;
    QLineEdit *outputEdit = nullptr;
    QPushButton *outputBrowseButton = nullptr;
    QPushButton *openOutputButton = nullptr;
    QLineEdit *templateEdit = nullptr;
    QComboBox *conflictCombo = nullptr;
    QPlainTextEdit *filenameEdit = nullptr;
    QToolButton *resetFilenameButton = nullptr;
    QLabel *filenameWarningLabel = nullptr;
    QLabel *lastSavedLabel = nullptr;
    QLabel *captureNotesLabel = nullptr;
    SaveResultPopup *saveResultPopup = nullptr;
    QPointer<QWidget> focusBeforeSaveResult;
    QLabel *statusLabel = nullptr;
    QProgressBar *progressBar = nullptr;
    // Not the shared fade: this is the dimming of the workspace while the reader
    // draws the capture rectangle.
    QGraphicsOpacityEffect *drawingEffect = nullptr;

    QImage previewImage;
    QString originalText;
    // What the controls were last loaded with: a save writes only fields that
    // differ from this baseline, so an edit made by the library while the panel
    // stayed visible is not rewritten from the panel's older values.
    YACReader::OcrCapture::Settings loadedCaptureSettings;
    int textFontSize = 0;
    bool busy = false;
    bool drawing = false;
    bool modelsReady = true;
    bool filenameValid = true;
    bool filenameOverride = false;
    // Set while the field is written from code: QPlainTextEdit has no
    // textEdited, so textChanged alone cannot tell a user edit from a refresh.
    bool syncingFilename = false;
    QString manualName;
    bool saveResultFilterInstalled = false;
};

} // namespace Ocr

#endif // OCR_PANEL_H

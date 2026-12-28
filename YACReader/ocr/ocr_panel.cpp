#include "ocr_panel.h"

#include "delete_warning.h"
#include "ocr/ocr_capture_settings.h"
#include "ocr_save_result_popup.h"
#include "panels/panel_layout_store.h"
#include "shortcuts_manager.h"
#include "yacreader_global.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStringList>
#include <QTextCursor>
#include <QTextDocument>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace Ocr {

namespace {
using YACReader::OcrCapture::DefaultPathLength;
using YACReader::OcrCapture::MaxPathLength;
using YACReader::OcrCapture::MaxTextFontSize;
using YACReader::OcrCapture::MinPathLength;
using YACReader::OcrCapture::MinTextFontSize;

// The preview shows the name the save will use without the .png the save adds:
// the extension is a fact of the medium, not part of what the user names here.
// The full path (extension included) stays in the tooltip.
QString previewName(const QString &fileName)
{
    if (fileName.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) {
        return fileName.left(fileName.size() - 4);
    }
    return fileName;
}

bool isModifierKey(int key)
{
    switch (key) {
    case Qt::Key_Shift:
    case Qt::Key_Control:
    case Qt::Key_Alt:
    case Qt::Key_Meta:
    case Qt::Key_AltGr:
    case Qt::Key_CapsLock:
    case Qt::Key_NumLock:
    case Qt::Key_ScrollLock:
        return true;
    default:
        return false;
    }
}
}

Panel::Panel(QWidget *parent)
    : FloatingPanel(parent)
{
    setObjectName(QStringLiteral("ocrPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QStringLiteral(
            "#ocrPanel { background-color: palette(window); border: 1px solid palette(mid); border-radius: 6px; }"));
    // The panel holds a fixed set of rows; the recognized text is the only row
    // that takes extra height. The layout minimum below is what keeps the rows
    // from being squeezed into each other.
    setMinimumSize(400, 520);
    resize(460, 720);

    // The capture workspace is a floating panel like the tool window: a share of
    // the reader, the same clamp, a corner grip and a double click that gives the
    // corner back. It does not fade: the reader needs to read the recognized text
    // while the pointer is on the page, so the only opacity change is the
    // workspace dimming itself while a rectangle is being drawn.
    setLayoutId(QStringLiteral("ocr.panel"));
    setAnchor(Anchor::Fraction);
    setDefaultCorner(YACReader::Panels::PanelCorner::TopRight);
    setResizable(true);
    setFadeEnabled(false);

    drawingEffect = new QGraphicsOpacityEffect(this);
    drawingEffect->setOpacity(1.0);
    setGraphicsEffect(drawingEffect);

    buildUi();
    restoreSplitterState();
    restoreCaptureSettings();
    restorePosition();
    restoreSize();
    hide();
}

Panel::~Panel()
{
    if (saveResultFilterInstalled) {
        qApp->removeEventFilter(this);
    }
    // The confirmation is a child of the window, not of the panel, so that it
    // can sit above the panel; it would outlive a destroyed panel otherwise.
    delete saveResultPopup;
}

void Panel::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 8);
    root->setSpacing(6);

    titleBar = new YACReader::Panels::PanelDragHandle(this);
    titleBar->setObjectName(QStringLiteral("ocrTitleBar"));
    titleBar->setTarget(this);
    auto *titleLayout = titleBar->contentLayout();
    titleLayout->setSpacing(4);

    titleLabel = new QLabel(tr("Capture image (OCR)"), titleBar);
    QFont titleFont = titleLabel->font();
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    titleLayout->addWidget(titleLabel);
    titleLayout->addStretch();

    closeButton = new QToolButton(titleBar);
    closeButton->setText(QStringLiteral("\u00d7"));
    closeButton->setAutoRaise(true);
    closeButton->setToolTip(tr("Close and leave OCR mode"));
    connect(closeButton, &QToolButton::clicked, this, [this] {
        hide();
        emit closed();
    });
    titleLayout->addWidget(closeButton);
    root->addWidget(titleBar);

    auto *modelWarningLayout = new QHBoxLayout();
    modelWarningLayout->setContentsMargins(0, 0, 0, 0);
    modelWarningLayout->setSpacing(6);
    modelWarningLabel = new QLabel(this);
    modelWarningLabel->setObjectName(QStringLiteral("ocrModelWarning"));
    modelWarningLabel->setWordWrap(true);
    modelWarningLabel->setStyleSheet(QStringLiteral("color: #c0392b; font-weight: bold;"));
    modelWarningLabel->hide();
    modelWarningLayout->addWidget(modelWarningLabel, 1);
    downloadModelsButton = new QPushButton(tr("Download a model"), this);
    downloadModelsButton->setToolTip(tr("Open the model manager and download a recognizer"));
    connect(downloadModelsButton, &QPushButton::clicked, this, &Panel::modelManagerRequested);
    downloadModelsButton->hide();
    modelWarningLayout->addWidget(downloadModelsButton);
    root->addLayout(modelWarningLayout);

    previewLabel = new QLabel(this);
    previewLabel->setAlignment(Qt::AlignCenter);
    previewLabel->setFrameShape(QFrame::StyledPanel);
    previewLabel->setMinimumHeight(70);
    previewLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    root->addWidget(previewLabel);

    textEdit = new QPlainTextEdit(this);
    textEdit->setObjectName(QStringLiteral("ocrTextEdit"));
    textEdit->setPlaceholderText(tr("The recognized text appears here"));
    textEdit->setMinimumHeight(60);
    textEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // The filename belongs right under the template it is built from, so
    // editing the recognition or the pattern updates something the eye is
    // already on. It is editable too: a typed name wins over the template
    // until it is reset. A plain text edit instead of a line edit, because a
    // capture name is longer than the panel is wide: it wraps over a few rows
    // so the whole name is readable, and every row accepts a click, not only
    // the visible tail.
    //
    // A splitter holds three panes - the recognized text, the template and
    // filename pair in the middle, and all the controls below - so the user
    // can trade height between the text and the filename, and between that
    // middle pair and the controls. Its two handles are the ones between the
    // panes. No pane collapses: each keeps the floor its minimum height gives
    // it, so a handle never goes out of sight.
    textFilenameSplitter = new QSplitter(Qt::Vertical, this);
    textFilenameSplitter->setObjectName(QStringLiteral("ocrSplit"));
    textFilenameSplitter->setChildrenCollapsible(false);
    textFilenameSplitter->setOpaqueResize(true);
    textFilenameSplitter->setHandleWidth(6);
    textFilenameSplitter->addWidget(textEdit);
    textFilenameSplitter->setStretchFactor(0, 3);

    // The middle pane reads top to bottom: the pattern first, then the name
    // it renders, with the two labels that belong to the name below it.
    auto *middlePane = new QWidget(textFilenameSplitter);
    textFilenameSplitter->addWidget(middlePane);
    textFilenameSplitter->setStretchFactor(1, 1);
    auto *middleLayout = new QVBoxLayout(middlePane);
    middleLayout->setContentsMargins(0, 0, 0, 0);
    middleLayout->setSpacing(6);

    auto *templateLayout = new QHBoxLayout();
    templateLayout->setContentsMargins(0, 0, 0, 0);
    templateLayout->setSpacing(6);
    templateEdit = new QLineEdit(middlePane);
    templateEdit->setObjectName(QStringLiteral("ocrTemplateEdit"));
    templateEdit->setPlaceholderText(QStringLiteral("{comic}_p{page}_{text}.png"));
    templateEdit->setToolTip(tr("Filename template. Optional segments use [ ... ]; an empty one disappears.<br/>"
                                "Tags: {comic} {title} {text} {page} {p} {index} {lang} {orientation} "
                                "{date} {time} {datetime}, plus comic metadata such as {series}.<br/>"
                                "Auto language or direction renders empty. {text} is limited to 50 characters.<br/>"
                                "The comic name and the metadata follow the same Chinese conversion as the "
                                "recognized text.<br/>"
                                "The name below can be edited by hand; the arrow restores the template."));
    templateLayout->addWidget(templateEdit, 1);
    conflictCombo = new QComboBox(middlePane);
    conflictCombo->setObjectName(QStringLiteral("ocrConflictCombo"));
    conflictCombo->addItem(tr("Rename"), QStringLiteral("rename"));
    conflictCombo->addItem(tr("Overwrite"), QStringLiteral("overwrite"));
    conflictCombo->addItem(tr("Cancel"), QStringLiteral("cancel"));
    conflictCombo->setToolTip(tr("What to do when the file already exists"));
    templateLayout->addWidget(conflictCombo);
    middleLayout->addLayout(templateLayout);

    auto *filenameLayout = new QHBoxLayout();
    filenameLayout->setContentsMargins(0, 0, 0, 0);
    filenameLayout->setSpacing(6);
    filenameEdit = new QPlainTextEdit(middlePane);
    filenameEdit->setObjectName(QStringLiteral("ocrFilenamePreview"));
    filenameEdit->setPlaceholderText(tr("The file name the next save will use"));
    filenameEdit->setToolTip(tr("Edit the file name directly, or reset it to the template"));
    filenameEdit->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    filenameEdit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    filenameEdit->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    // Tab moves to the reset button instead of inserting a tab; Enter commits
    // the name instead of inserting a line break (see eventFilter).
    filenameEdit->setTabChangesFocus(true);
    filenameEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    filenameEdit->installEventFilter(this);
    filenameEdit->viewport()->installEventFilter(this);
    filenameLayout->addWidget(filenameEdit, 1);

    resetFilenameButton = new QToolButton(middlePane);
    resetFilenameButton->setObjectName(QStringLiteral("ocrFilenameReset"));
    resetFilenameButton->setText(QStringLiteral("\u21ba"));
    resetFilenameButton->setAutoRaise(true);
    resetFilenameButton->setToolTip(tr("Reset the file name to the template"));
    resetFilenameButton->setEnabled(false);
    connect(resetFilenameButton, &QToolButton::clicked, this, &Panel::resetFilenameOverride);
    // Top aligned: the button stays where it is while the field grows a row.
    filenameLayout->addWidget(resetFilenameButton, 0, Qt::AlignTop);
    // The field takes the middle pane's spare height; the pattern above it
    // stays the height of one row.
    middleLayout->addLayout(filenameLayout, 1);

    // A long comic name can push the recognized text out of the name. With the
    // switch on, fitting shortens the comic in the middle and keeps the text;
    // off puts back the old left cut and the refusal over the limit (N36, N38).
    auto *nameLimitLayout = new QHBoxLayout();
    nameLimitLayout->setContentsMargins(0, 0, 0, 0);
    nameLimitLayout->setSpacing(6);
    balanceFileNameBox = new QCheckBox(tr("Fit long file names automatically"), middlePane);
    balanceFileNameBox->setObjectName(QStringLiteral("ocrBalanceFileName"));
    balanceFileNameBox->setChecked(true);
    balanceFileNameBox->setToolTip(tr("When the full path is too long, shorten the comic name in the middle so the "
                                      "recognized text stays; a name that fits is left alone"));
    connect(balanceFileNameBox, &QCheckBox::toggled, this, [this](bool) {
        saveCaptureSettings();
        emit saveSettingsChanged();
    });
    nameLimitLayout->addWidget(balanceFileNameBox);
    nameLimitLayout->addStretch();
    auto *pathLimitLabel = new QLabel(tr("Path limit"), middlePane);
    nameLimitLayout->addWidget(pathLimitLabel);
    pathLengthSpin = new QSpinBox(middlePane);
    pathLengthSpin->setObjectName(QStringLiteral("ocrPathLimit"));
    pathLengthSpin->setRange(MinPathLength, MaxPathLength);
    pathLengthSpin->setValue(DefaultPathLength);
    pathLengthSpin->setKeyboardTracking(false);
    pathLengthSpin->setToolTip(tr("Maximum length of the full saved path in characters; a name over it is shortened "
                                  "when fitting is on, or refused when it is off"));
    pathLimitLabel->setBuddy(pathLengthSpin);
    connect(pathLengthSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) {
        saveCaptureSettings();
        emit saveSettingsChanged();
    });
    nameLimitLayout->addWidget(pathLengthSpin);
    middleLayout->addLayout(nameLimitLayout);

    // Every control below the template/filename pair lives in one pane, so
    // the second handle trades height between that pair and these controls.
    auto *bottomPane = new QWidget(textFilenameSplitter);
    textFilenameSplitter->addWidget(bottomPane);
    textFilenameSplitter->setStretchFactor(2, 1);
    // Per-widget, too: the children-wide flag alone does not change what
    // isCollapsible() reports for panes added afterwards.
    textFilenameSplitter->setCollapsible(0, false);
    textFilenameSplitter->setCollapsible(1, false);
    textFilenameSplitter->setCollapsible(2, false);
    auto *bottomLayout = new QVBoxLayout(bottomPane);
    bottomLayout->setContentsMargins(0, 0, 0, 0);
    bottomLayout->setSpacing(6);
    root->addWidget(textFilenameSplitter, 1);

    connect(filenameEdit, &QPlainTextEdit::textChanged, this, [this] {
        if (syncingFilename) {
            updateFilenameEditHeight();
            return;
        }

        QString text = filenameEdit->toPlainText();
        if (text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r'))) {
            // A pasted line break would show a row that the name sanitizer then
            // drops. Flatten it now, so the field shows what can be saved.
            text.remove(QLatin1Char('\r'));
            text.remove(QLatin1Char('\n'));
            syncingFilename = true;
            filenameEdit->setPlainText(text);
            filenameEdit->moveCursor(QTextCursor::End);
            syncingFilename = false;
        }

        updateFilenameEditHeight();
        manualName = text;
        filenameOverride = true;
        updateActionState();
        emit filenameEdited();
    });

    // The warning and the saved line belong to the name above them, so they
    // sit in the middle pane with it.
    filenameWarningLabel = new QLabel(middlePane);
    filenameWarningLabel->setObjectName(QStringLiteral("ocrFilenameWarning"));
    filenameWarningLabel->setWordWrap(true);
    filenameWarningLabel->setStyleSheet(QStringLiteral("color: #c0392b;"));
    filenameWarningLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    filenameWarningLabel->hide();
    middleLayout->addWidget(filenameWarningLabel);

    // The preview above shows the name the next save would write, which is the
    // renaming candidate; this line remembers what actually landed on disk.
    lastSavedLabel = new QLabel(middlePane);
    lastSavedLabel->setObjectName(QStringLiteral("ocrLastSaved"));
    lastSavedLabel->setWordWrap(true);
    lastSavedLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lastSavedLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    lastSavedLabel->hide();
    middleLayout->addWidget(lastSavedLabel);

    auto *postLayout = new QHBoxLayout();
    postLayout->setContentsMargins(0, 0, 0, 0);
    postLayout->setSpacing(6);

    auto *postLabel = new QLabel(tr("Auto conversion"), this);
    postLayout->addWidget(postLabel);
    postProcessCombo = new QComboBox(this);
    postProcessCombo->addItem(tr("Off"), QStringLiteral("off"));
    postProcessCombo->addItem(tr("Simplified Chinese"), QStringLiteral("simplified"));
    postProcessCombo->addItem(tr("Traditional Chinese"), QStringLiteral("traditional"));
    postProcessCombo->setToolTip(tr("Runs after every recognition. Japanese and English text is left alone."));
    postLayout->addWidget(postProcessCombo);

    connect(postProcessCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        saveCaptureSettings();
        updateActionState();
        emit autoConversionChanged(autoConversion());
    });

    toSimplifiedAction = new QAction(tr("To simplified"), this);
    toSimplifiedAction->setObjectName(QStringLiteral("ocrConvertSimplified"));
    toSimplifiedAction->setToolTip(tr("Convert the current text once, without changing the automatic setting"));
    connect(toSimplifiedAction, &QAction::triggered, this, [this] {
        emit convertRequested(ChineseConversion::ToSimplified);
    });

    toTraditionalAction = new QAction(tr("To traditional"), this);
    toTraditionalAction->setObjectName(QStringLiteral("ocrConvertTraditional"));
    toTraditionalAction->setToolTip(tr("Convert the current text once, without changing the automatic setting"));
    connect(toTraditionalAction, &QAction::triggered, this, [this] {
        emit convertRequested(ChineseConversion::ToTraditional);
    });

    restoreOriginalAction = new QAction(tr("Restore original"), this);
    restoreOriginalAction->setObjectName(QStringLiteral("ocrRestoreOriginal"));
    restoreOriginalAction->setToolTip(tr("Show the text exactly as the recognizer returned it"));
    connect(restoreOriginalAction, &QAction::triggered, this, &Panel::restoreOriginalRequested);

    auto *convertMenu = new QMenu(this);
    convertMenu->addAction(toSimplifiedAction);
    convertMenu->addAction(toTraditionalAction);
    convertMenu->addSeparator();
    convertMenu->addAction(restoreOriginalAction);

    // The three conversions are rare, so they share one menu instead of three
    // buttons competing with the actions used on every capture.
    convertButton = new QToolButton(this);
    convertButton->setObjectName(QStringLiteral("ocrConvertButton"));
    convertButton->setText(tr("Convert"));
    convertButton->setToolTip(tr("Convert the current text once, without changing the automatic setting"));
    convertButton->setPopupMode(QToolButton::InstantPopup);
    convertButton->setMenu(convertMenu);

    postLayout->addStretch();
    postLayout->addWidget(convertButton);

    // The recognized text and the filename preview share one size: the filename
    // is read from the text above it, so enlarging one without the other would
    // break the pair.
    fontSmallerButton = new QToolButton(this);
    fontSmallerButton->setObjectName(QStringLiteral("ocrFontSmaller"));
    fontSmallerButton->setText(QStringLiteral("A\u2212"));
    fontSmallerButton->setToolTip(tr("Smaller text"));
    fontSmallerButton->setAutoRaise(true);
    connect(fontSmallerButton, &QToolButton::clicked, this, [this] {
        if (textFontSize <= MinTextFontSize) {
            return;
        }
        --textFontSize;
        applyTextFontSize();
        saveCaptureSettings();
    });
    postLayout->addWidget(fontSmallerButton);

    fontLargerButton = new QToolButton(this);
    fontLargerButton->setObjectName(QStringLiteral("ocrFontLarger"));
    fontLargerButton->setText(QStringLiteral("A+"));
    fontLargerButton->setToolTip(tr("Larger text"));
    fontLargerButton->setAutoRaise(true);
    connect(fontLargerButton, &QToolButton::clicked, this, [this] {
        if (textFontSize >= MaxTextFontSize) {
            return;
        }
        ++textFontSize;
        applyTextFontSize();
        saveCaptureSettings();
    });
    postLayout->addWidget(fontLargerButton);
    bottomLayout->addLayout(postLayout);

    connect(textEdit, &QPlainTextEdit::textChanged, this, [this] {
        updateActionState();
        emit textChanged();
    });

    auto *optionsLayout = new QHBoxLayout();
    optionsLayout->setContentsMargins(0, 0, 0, 0);
    optionsLayout->setSpacing(6);

    languageCombo = new QComboBox(this);
    languageCombo->addItem(tr("Auto"), QStringLiteral("auto"));
    languageCombo->addItem(tr("Chinese"), QStringLiteral("zh"));
    languageCombo->addItem(tr("Japanese"), QStringLiteral("ja"));
    languageCombo->addItem(tr("English"), QStringLiteral("en"));
    languageCombo->addItem(tr("Traditional Chinese"), QStringLiteral("zh-Hant"));
    optionsLayout->addWidget(languageCombo);

    orientationCombo = new QComboBox(this);
    orientationCombo->addItem(tr("Auto direction"), QStringLiteral("auto"));
    orientationCombo->addItem(tr("Horizontal"), QStringLiteral("h"));
    orientationCombo->addItem(tr("Vertical"), QStringLiteral("v"));
    optionsLayout->addWidget(orientationCombo);

    connect(languageCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        emit saveSettingsChanged();
        emit autoConversionChanged(autoConversion());
    });
    connect(orientationCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        emit saveSettingsChanged();
    });

    rerecognizeButton = new QPushButton(tr("Recognize again"), this);
    connect(rerecognizeButton, &QPushButton::clicked, this, [this] {
        emit rerecognizeRequested(direction(), language());
    });
    optionsLayout->addWidget(rerecognizeButton);
    bottomLayout->addLayout(optionsLayout);

    auto *outputLayout = new QHBoxLayout();
    outputLayout->setContentsMargins(0, 0, 0, 0);
    outputLayout->setSpacing(6);
    outputEdit = new QLineEdit(this);
    outputEdit->setObjectName(QStringLiteral("ocrOutputEdit"));
    outputEdit->setPlaceholderText(tr("Default: the library's hidden capture folder, or Pictures/YACReader OCR outside a library"));
    outputEdit->setToolTip(tr("Folder where the PNG captures are written"));
    outputLayout->addWidget(outputEdit, 1);
    outputBrowseButton = new QPushButton(QStringLiteral("..."), this);
    outputBrowseButton->setToolTip(tr("Choose the capture folder"));
    connect(outputBrowseButton, &QPushButton::clicked, this, &Panel::browseOutputDirectory);
    outputLayout->addWidget(outputBrowseButton);

    openOutputButton = new QPushButton(tr("Open folder"), this);
    openOutputButton->setObjectName(QStringLiteral("ocrOpenOutputDirectory"));
    openOutputButton->setToolTip(tr("Open the folder where captures are saved"));
    connect(openOutputButton, &QPushButton::clicked, this, &Panel::openOutputDirectoryRequested);
    outputLayout->addWidget(openOutputButton);
    bottomLayout->addLayout(outputLayout);

    // What capture mode takes over, spelled out where the user is looking. It is
    // the answer to "why did my click turn into a rectangle instead of a page
    // turn?": the old action is named, so leaving the mode is an informed choice.
    captureNotesLabel = new QLabel(bottomPane);
    captureNotesLabel->setObjectName(QStringLiteral("ocrCaptureNotes"));
    captureNotesLabel->setWordWrap(true);
    captureNotesLabel->setTextFormat(Qt::PlainText);
    captureNotesLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    captureNotesLabel->setStyleSheet(QStringLiteral("color: palette(dark); font-size: 11px;"));
    captureNotesLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    bottomLayout->addWidget(captureNotesLabel);

    statusLabel = new QLabel(bottomPane);
    statusLabel->setObjectName(QStringLiteral("ocrStatus"));
    statusLabel->setWordWrap(true);
    statusLabel->setStyleSheet(QStringLiteral("color: palette(dark);"));
    statusLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    bottomLayout->addWidget(statusLabel);

    // A thin bar under the status line, so the surface stays the same while a
    // recognition is running. It is hidden whenever the panel is not busy.
    progressBar = new QProgressBar(bottomPane);
    progressBar->setObjectName(QStringLiteral("ocrProgress"));
    progressBar->setTextVisible(false);
    progressBar->setFixedHeight(5);
    progressBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    progressBar->hide();
    bottomLayout->addWidget(progressBar);

    auto *buttonsLayout = new QHBoxLayout();
    buttonsLayout->setContentsMargins(0, 0, 0, 0);
    buttonsLayout->setSpacing(6);

    copyButton = new QPushButton(tr("Copy OCR text"), this);
    connect(copyButton, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(textEdit->toPlainText());
        showStatus(tr("Text copied to the clipboard"));
    });
    buttonsLayout->addWidget(copyButton);

    saveButton = new QPushButton(tr("Save PNG"), this);
    connect(saveButton, &QPushButton::clicked, this, &Panel::saveRequested);
    buttonsLayout->addWidget(saveButton);
    refreshSaveButtonText();

    modelButton = new QPushButton(tr("Models..."), this);
    modelButton->setToolTip(tr("Download, import, replace or delete OCR models"));
    connect(modelButton, &QPushButton::clicked, this, &Panel::modelManagerRequested);
    buttonsLayout->addWidget(modelButton);

    buttonsLayout->addStretch();

    // The corner grip is the shared floating panel's, at the bottom right where
    // the row leaves room for it.

    bottomLayout->addLayout(buttonsLayout);

    // A run of captures is the usual way to work, so the reader who always
    // leaves after a save should not have to press Exit (or Enter on the card)
    // for every file. The switch is remembered with the other capture settings.
    exitAfterSaveBox = new QCheckBox(tr("Leave capture mode after saving"), bottomPane);
    exitAfterSaveBox->setObjectName(QStringLiteral("ocrExitAfterSave"));
    exitAfterSaveBox->setToolTip(tr("A written capture closes the workspace instead of showing the file card"));
    connect(exitAfterSaveBox, &QCheckBox::toggled, this, [this](bool) { saveCaptureSettings(); });
    bottomLayout->addWidget(exitAfterSaveBox);

    // The panel must never be short enough to squeeze its rows into each other:
    // without this the layout still assigns a geometry below its minimum size.
    root->setSizeConstraint(QLayout::SetMinimumSize);

    textFontSize = textEdit->font().pointSize();
    if (textFontSize <= 0) {
        textFontSize = 10;
    }
    applyTextFontSize();

    setBusy(false);
}

void Panel::setDrawing(bool isDrawing)
{
    drawing = isDrawing;
    if (drawing) {
        drawingEffect->setOpacity(0.28);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setFocusPolicy(Qt::NoFocus);
    } else {
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
        drawingEffect->setOpacity(1.0);
        setFocusPolicy(Qt::StrongFocus);
    }
    updateActionState();
}

void Panel::setPreview(const QImage &image)
{
    previewImage = image;
    updatePreview();
}

void Panel::setResult(const Result &result)
{
    QStringList lines;
    for (const Block &block : result.blocks) {
        if (!block.text.trimmed().isEmpty()) {
            lines.append(block.text);
        }
    }
    originalText = lines.join(QLatin1Char('\n'));
    setText(originalText);

    if (!lines.isEmpty()) {
        textEdit->moveCursor(QTextCursor::Start);
    }

    setBusy(false);
    if (lines.isEmpty()) {
        showStatus(tr("No text was found in the selection"));
    } else {
        QString summary = tr("%1 blocks \u00b7 %2 ms \u00b7 %3")
                                  .arg(result.blocks.size())
                                  .arg(result.elapsedMs)
                                  .arg(result.model);
        if (result.tiles > 1) {
            summary = tr("%1 blocks in %2 tiles \u00b7 %3 ms \u00b7 %4")
                              .arg(result.blocks.size())
                              .arg(result.tiles)
                              .arg(result.elapsedMs)
                              .arg(result.model);
        }
        showStatus(summary);
    }
    updateActionState();
}

void Panel::setText(const QString &text)
{
    textEdit->setPlainText(text);
    updateActionState();
}

void Panel::replaceText(const QString &text)
{
    QTextCursor cursor(textEdit->document());
    cursor.beginEditBlock();
    cursor.select(QTextCursor::Document);
    cursor.insertText(text);
    cursor.endEditBlock();
    updateActionState();
}

void Panel::clearContent()
{
    originalText.clear();
    setText(QString());
}

void Panel::setModelsAvailable(bool available, const QString &reason)
{
    modelsReady = available;
    modelWarningLabel->setVisible(!available);
    downloadModelsButton->setVisible(!available);
    if (!available) {
        modelWarningLabel->setText(reason.isEmpty()
                                           ? tr("No OCR model is available. Download a model to start recognizing.")
                                           : reason);
        modelWarningLabel->setToolTip(reason);
    }
    updateActionState();
}

void Panel::setBusy(bool isBusy, const QString &message)
{
    busy = isBusy;
    updateActionState();
    if (progressBar != nullptr) {
        progressBar->setVisible(busy);
        if (!busy) {
            progressBar->setRange(0, 0);
            progressBar->setValue(0);
        }
    }
    if (busy) {
        showStatus(message.isEmpty() ? tr("Recognizing...") : message);
    }
}

void Panel::setProgress(int done, int total)
{
    if (progressBar == nullptr) {
        return;
    }
    if (total <= 1) {
        // One tile reports nothing until it finishes: a moving range is the only
        // honest answer.
        progressBar->setRange(0, 0);
    } else {
        progressBar->setRange(0, total);
        progressBar->setValue(qBound(0, done, total));
        showStatus(tr("Recognizing... %1/%2").arg(done).arg(total));
    }
    progressBar->setVisible(busy);
}

void Panel::updateActionState()
{
    const bool canEdit = modelsReady && !busy && !drawing;
    const bool hasText = !textEdit->toPlainText().trimmed().isEmpty();
    const bool hasOriginal = !originalText.isEmpty();

    textEdit->setEnabled(canEdit);
    postProcessCombo->setEnabled(canEdit);
    toSimplifiedAction->setEnabled(canEdit && hasText);
    toTraditionalAction->setEnabled(canEdit && hasText);
    restoreOriginalAction->setEnabled(canEdit && hasOriginal);
    convertButton->setEnabled(canEdit && (hasText || hasOriginal));
    languageCombo->setEnabled(modelsReady && !drawing);
    orientationCombo->setEnabled(modelsReady && !drawing);
    rerecognizeButton->setEnabled(canEdit);
    copyButton->setEnabled(canEdit && hasText);
    saveButton->setEnabled(canEdit && filenameValid);
    outputEdit->setEnabled(modelsReady);
    outputBrowseButton->setEnabled(modelsReady);
    openOutputButton->setEnabled(modelsReady);
    templateEdit->setEnabled(modelsReady);
    conflictCombo->setEnabled(modelsReady);
    filenameEdit->setEnabled(canEdit);
    resetFilenameButton->setEnabled(canEdit && filenameOverride);
    modelButton->setEnabled(true);
    downloadModelsButton->setEnabled(true);
}

void Panel::applyTextFontSize()
{
    QFont font = textEdit->font();
    font.setPointSize(textFontSize);
    textEdit->setFont(font);
    // The name and the saved line are read from the text, and the warning belongs
    // to the name, so all four follow the same size.
    filenameEdit->setFont(font);
    filenameWarningLabel->setFont(font);
    lastSavedLabel->setFont(font);
    updateFilenameEditHeight();

    fontSmallerButton->setEnabled(textFontSize > MinTextFontSize);
    fontLargerButton->setEnabled(textFontSize < MaxTextFontSize);
}

void Panel::showStatus(const QString &message)
{
    statusLabel->setText(message);
}

void Panel::setCaptureNotes(const QString &text)
{
    captureNotesLabel->setText(text);
}

void Panel::showError(const QString &error)
{
    setBusy(false);
    statusLabel->setText(tr("OCR failed: %1").arg(error));
}

void Panel::setFilenamePreview(const QString &fileName, const QString &fullPath,
                               bool valid, const QString &warning)
{
    filenameValid = valid;

    if (!filenameOverride) {
        // The template name is not being edited, so the field mirrors it -
        // without the extension the save itself will add.
        setFilenameText(previewName(fileName));
        filenameEdit->setToolTip(fileName.isEmpty() || fullPath.isEmpty() ? QString() : fullPath);
        filenameEdit->setStyleSheet(valid || fileName.isEmpty() ? QString() : QStringLiteral("color: #c0392b;"));
    } else {
        // A hand-typed name is never overwritten by a template update: that is
        // what makes it an override. Only the tooltip and the colour change.
        filenameEdit->setToolTip(fullPath.isEmpty() ? QString() : fullPath);
        filenameEdit->setStyleSheet(valid ? QString() : QStringLiteral("color: #c0392b;"));
    }

    if (warning.isEmpty()) {
        filenameWarningLabel->clear();
        filenameWarningLabel->hide();
    } else {
        filenameWarningLabel->setText(warning);
        filenameWarningLabel->show();
    }
    updateActionState();
}

void Panel::setManualFileName(const QString &name)
{
    // The controller writes back the normalized name with its .png; the field
    // keeps only the stem, matching what the user typed.
    manualName = previewName(name);
    setFilenameText(manualName, true);
}

void Panel::setFilenameText(const QString &text, bool cursorToEnd)
{
    if (filenameEdit->toPlainText() == text) {
        updateFilenameEditHeight();
        return;
    }

    // textChanged also fires for setPlainText, and the handler treats it as a
    // user edit unless told otherwise; this flag is what tells it.
    syncingFilename = true;
    filenameEdit->setPlainText(text);
    if (cursorToEnd) {
        filenameEdit->moveCursor(QTextCursor::End);
    }
    syncingFilename = false;
}

void Panel::updateFilenameEditHeight()
{
    // The splitter decides how tall the field actually is; here is only its
    // floor - one wrapped row - so dragging the handle down cannot squeeze the
    // field (or, through the splitter, the text above it) out of sight.
    const int lineHeight = qMax(1, filenameEdit->fontMetrics().lineSpacing());
    const int wanted = lineHeight + qRound(2.0 * filenameEdit->document()->documentMargin()) + 2 * filenameEdit->frameWidth() + 4;

    filenameEdit->setMinimumHeight(wanted);
    filenameEdit->setMaximumHeight(QWIDGETSIZE_MAX);
}

void Panel::commitFilenameEdit()
{
    if (!filenameOverride) {
        return;
    }
    emit filenameEditFinished();
}

void Panel::clearFilenameOverride()
{
    filenameOverride = false;
    manualName.clear();
    updateActionState();
}

void Panel::resetFilenameOverride()
{
    clearFilenameOverride();
    emit filenameOverrideCleared();
}

void Panel::setLastSavedPath(const QString &path)
{
    if (path.isEmpty()) {
        lastSavedLabel->clear();
        lastSavedLabel->setToolTip(QString());
        lastSavedLabel->hide();
        return;
    }

    lastSavedLabel->setText(tr("Already saved: %1").arg(QFileInfo(path).fileName()));
    lastSavedLabel->setToolTip(QDir::toNativeSeparators(path));
    lastSavedLabel->show();
}

void Panel::showSaveResult(const QString &message, bool success, const QString &savedPath)
{
    // The reader asked to leave after every save: the written file is the
    // result, and the card would only be an extra Enter. A failure still has
    // its reason to show, so it keeps the workspace and the card.
    if (success && exitAfterSave()) {
        leaveCaptureMode();
        return;
    }

    const bool wasVisible = saveResultPopup != nullptr && saveResultPopup->isVisible();

    if (saveResultPopup == nullptr) {
        // A child of the window, not of the panel: it can then be drawn above the
        // panel instead of being clipped by it.
        saveResultPopup = new SaveResultPopup(window());

        connect(saveResultPopup, &SaveResultPopup::openRequested, this, [this](const QString &path) {
            hideSaveResult();
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
                showStatus(tr("Could not open %1").arg(QDir::toNativeSeparators(path)));
            }
        });
        connect(saveResultPopup, &SaveResultPopup::revealRequested, this, [this](const QString &path) {
            hideSaveResult();
            if (!YACReader::revealInFileManager(path)) {
                showStatus(tr("Could not show %1 in the file manager").arg(QDir::toNativeSeparators(path)));
            }
        });
        connect(saveResultPopup, &SaveResultPopup::closeRequested, this, [this] {
            hideSaveResult();
        });
        connect(saveResultPopup, &SaveResultPopup::exitRequested, this, [this] {
            leaveCaptureMode();
        });
    }

    if (!wasVisible) {
        // The card takes the keyboard for its default button. Keep the widget
        // that had it, so dismissing the card puts the reader back where it was.
        focusBeforeSaveResult = QApplication::focusWidget();
    }

    saveResultPopup->showResult(message, success, savedPath);
    saveResultPopup->show();
    placeSaveResult();
    saveResultPopup->raise();
    saveResultPopup->defaultButton()->setFocus(Qt::OtherFocusReason);

    if (!saveResultFilterInstalled) {
        qApp->installEventFilter(this);
        saveResultFilterInstalled = true;
    }
}

void Panel::leaveCaptureMode()
{
    // Leaving the mode takes the card with it; restoring the focus to the panel
    // first would put it on a widget that is about to hide.
    hideSaveResult(false);
    hide();
    emit closed();
}

bool Panel::exitAfterSave() const
{
    return exitAfterSaveBox != nullptr && exitAfterSaveBox->isChecked();
}

bool Panel::balanceFileNameLength() const
{
    return balanceFileNameBox == nullptr || balanceFileNameBox->isChecked();
}

int Panel::pathLengthLimit() const
{
    return pathLengthSpin == nullptr ? DefaultPathLength : pathLengthSpin->value();
}

void Panel::hideSaveResult(bool restoreFocus)
{
    const bool wasVisible = saveResultPopup != nullptr && saveResultPopup->isVisible();
    if (saveResultPopup != nullptr) {
        saveResultPopup->hide();
    }
    if (saveResultFilterInstalled) {
        qApp->removeEventFilter(this);
        saveResultFilterInstalled = false;
    }

    if (!wasVisible || !restoreFocus) {
        return;
    }

    QWidget *previous = focusBeforeSaveResult.data();
    focusBeforeSaveResult.clear();
    if (previous != nullptr && previous->isVisible() && previous->window() == window()) {
        previous->setFocus(Qt::OtherFocusReason);
    }
}

void Panel::placeSaveResult()
{
    if (saveResultPopup == nullptr || !saveResultPopup->isVisible()) {
        return;
    }
    QWidget *host = saveResultPopup->parentWidget();
    if (host == nullptr) {
        return;
    }

    const QRect bounds = host->rect().adjusted(12, 12, -12, -12);
    if (bounds.isEmpty()) {
        return;
    }

    // Long paths wrap instead of running off the window; short confirmations stay
    // as narrow as their text.
    saveResultPopup->setMaximumWidth(qMax(320, bounds.width() * 3 / 5));
    saveResultPopup->adjustSize();

    QSize size = saveResultPopup->sizeHint();
    size.setWidth(qMin(size.width(), bounds.width()));
    if (QLayout *layout = saveResultPopup->layout()) {
        if (layout->hasHeightForWidth()) {
            const int wrapped = layout->totalHeightForWidth(size.width());
            if (wrapped > 0) {
                size.setHeight(wrapped);
            }
        }
    }
    saveResultPopup->resize(size);

    // The confirmation is about the save, not about the panel: it belongs in the
    // middle of the reader, where a dialog would appear, instead of hanging off
    // one side of the floating panel.
    QPoint topLeft(bounds.center().x() - size.width() / 2,
                   bounds.center().y() - size.height() / 2);
    topLeft.setX(qBound(bounds.left(), topLeft.x(), qMax(bounds.left(), bounds.right() - size.width() + 1)));
    topLeft.setY(qBound(bounds.top(), topLeft.y(), qMax(bounds.top(), bounds.bottom() - size.height() + 1)));
    saveResultPopup->move(topLeft);
}

Direction Panel::direction() const
{
    const QString value = orientationCombo->currentData().toString();
    if (value == QStringLiteral("h")) {
        return Direction::Horizontal;
    }
    if (value == QStringLiteral("v")) {
        return Direction::Vertical;
    }
    return Direction::Auto;
}

QString Panel::language() const
{
    return languageCombo->currentData().toString();
}

ChineseConversion Panel::autoConversion() const
{
    const QString value = postProcessCombo->currentData().toString();
    if (value == QStringLiteral("simplified")) {
        return ChineseConversion::ToSimplified;
    }
    if (value == QStringLiteral("traditional")) {
        return ChineseConversion::ToTraditional;
    }
    return ChineseConversion::Off;
}

QString Panel::text() const
{
    return textEdit->toPlainText();
}

QString Panel::outputDirectory() const
{
    return outputEdit->text().trimmed();
}

QString Panel::templatePattern() const
{
    return templateEdit->text().trimmed();
}

QString Panel::conflictPolicy() const
{
    return conflictCombo->currentData().toString();
}

void Panel::browseOutputDirectory()
{
    const QString directory = QFileDialog::getExistingDirectory(
            this, tr("Choose the capture folder"), outputEdit->text());
    if (!directory.isEmpty()) {
        outputEdit->setText(directory);
        saveCaptureSettings();
        emit saveSettingsChanged();
    }
}

void Panel::saveCaptureSettings()
{
    YACReader::OcrCapture::Settings settings;
    settings.outputDirectory = outputEdit->text().trimmed();
    settings.fileNameTemplate = templateEdit->text().trimmed();
    settings.conflictPolicy = conflictCombo->currentData().toString();
    settings.autoConversion = postProcessCombo->currentData().toString();
    settings.textFontSize = textFontSize;
    settings.exitAfterSave = exitAfterSaveBox->isChecked();
    settings.balanceFileName = balanceFileNameBox->isChecked();
    settings.pathLengthLimit = pathLengthSpin->value();
    YACReader::OcrCapture::saveCaptureSettings(settings, loadedCaptureSettings);
    loadedCaptureSettings = settings;
}

void Panel::loadCaptureSettings()
{
    const YACReader::OcrCapture::Settings stored = YACReader::OcrCapture::loadCaptureSettings();
    outputEdit->setText(stored.outputDirectory);
    templateEdit->setText(stored.fileNameTemplate);

    {
        const QSignalBlocker blocker(conflictCombo);
        const int policyIndex = conflictCombo->findData(stored.conflictPolicy);
        conflictCombo->setCurrentIndex(policyIndex >= 0 ? policyIndex : 0);
    }

    {
        // A size the user chose earlier wins over the application font; the
        // stored helper already clamps it, and an absent value keeps the font
        // default the panel initialised in buildUi().
        const QSignalBlocker blocker(postProcessCombo);
        const int conversionIndex = postProcessCombo->findData(stored.autoConversion);
        postProcessCombo->setCurrentIndex(conversionIndex >= 0 ? conversionIndex : 1);
    }

    if (stored.textFontSize > 0) {
        textFontSize = stored.textFontSize;
        applyTextFontSize();
    }

    const QSignalBlocker exitBlocker(exitAfterSaveBox);
    exitAfterSaveBox->setChecked(stored.exitAfterSave);

    const QSignalBlocker balanceBlocker(balanceFileNameBox);
    balanceFileNameBox->setChecked(stored.balanceFileName);
    const QSignalBlocker limitBlocker(pathLengthSpin);
    pathLengthSpin->setValue(stored.pathLengthLimit);

    loadedCaptureSettings = stored;
    // A stored 0 means "use the default font"; the panel's effective size is
    // then what an untouched field compares against, not the absent value.
    loadedCaptureSettings.textFontSize = textFontSize;
}

void Panel::restoreCaptureSettings()
{
    loadCaptureSettings();

    connect(outputEdit, &QLineEdit::editingFinished, this, [this] {
        saveCaptureSettings();
        emit saveSettingsChanged();
    });
    connect(templateEdit, &QLineEdit::textChanged, this, [this] {
        emit saveSettingsChanged();
    });
    connect(templateEdit, &QLineEdit::editingFinished, this, [this] {
        saveCaptureSettings();
        emit saveSettingsChanged();
    });
    connect(conflictCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        saveCaptureSettings();
    });
}

void Panel::resizeEvent(QResizeEvent *event)
{
    // The base places the corner grip and keeps the default corner; the preview
    // and the save confirmation size themselves from the new area.
    YACReader::Panels::FloatingPanel::resizeEvent(event);
    updatePreview();
    placeSaveResult();
}

void Panel::showEvent(QShowEvent *event)
{
    YACReader::Panels::FloatingPanel::showEvent(event);
    // The library's Options dialog edits the same reader settings from another
    // process; a panel kept alive between captures has to read them again.
    loadCaptureSettings();
    refreshSaveButtonText();
}

QSize Panel::naturalSize() const
{
    // The size the workspace opens at before the reader has resized it. It is
    // larger than the layout floor because the recognized text is the point of
    // the panel, and a split of 3:1:1 needs room to say something.
    return QSize(460, 720).expandedTo(minimumSize());
}

void Panel::restorePosition()
{
    // A place written by the old reader wins once, before the shared store has
    // anything to say; afterwards the store is the only place that is read.
    if (YACReader::Panels::PanelLayoutStore::shared().hasPosition(layoutId())) {
        YACReader::Panels::FloatingPanel::restorePosition();
        return;
    }
    if (adoptLegacyGeometry()) {
        return;
    }
    YACReader::Panels::FloatingPanel::restorePosition();
}

void Panel::refreshSaveButtonText()
{
    if (saveButton == nullptr) {
        return;
    }
    // One settings-file read per refresh, never per keystroke or per save:
    // the shortcut only changes when the shortcuts dialog closes or the
    // panel is shown again.
    const QString key = ShortcutsManager::getShortcutsManager()
                                .getShortcut(QStringLiteral(SAVE_ACTION_Y));
    const QString base = tr("Save PNG");
    saveButton->setText(key.isEmpty() ? base : tr("Save PNG (%1)").arg(key));
}

void Panel::hideEvent(QHideEvent *event)
{
    // The confirmation belongs to the capture session: leaving it drops it too.
    hideSaveResult(false);
    saveSplitterState();
    YACReader::Panels::FloatingPanel::hideEvent(event);
}

bool Panel::eventFilter(QObject *object, QEvent *event)
{
    // The filename field is handled first: the save confirmation below keeps the
    // keyboard to itself, and that must not swallow Enter inside the field.
    if (filenameEdit != nullptr && (object == filenameEdit || object == filenameEdit->viewport())) {
        if (event->type() == QEvent::Resize) {
            // The splitter trades height between the text and the field; keep
            // the field's one-row floor in step with its current font.
            updateFilenameEditHeight();
            return false;
        }
        if (object == filenameEdit) {
            if (event->type() == QEvent::KeyPress) {
                const int key = static_cast<QKeyEvent *>(event)->key();
                if (key == Qt::Key_Return || key == Qt::Key_Enter) {
                    // A name is one component: Enter confirms it instead of
                    // starting a line that the sanitizer would only drop.
                    commitFilenameEdit();
                    return true;
                }
            } else if (event->type() == QEvent::FocusOut) {
                // Clicking elsewhere ends the edit the same way Enter does.
                commitFilenameEdit();
            }
        }
    }

    if (saveResultPopup != nullptr && saveResultPopup->isVisible()) {
        const QEvent::Type type = event->type();
        auto *target = qobject_cast<QWidget *>(object);
        const bool inside = object == saveResultPopup || (target != nullptr && saveResultPopup->isAncestorOf(target));
        const bool onButton = inside && qobject_cast<QPushButton *>(object) != nullptr;
        const bool sameWindow = target != nullptr && target->window() == saveResultPopup->window();

        if (inside && !onButton) {
            // A click on the card's ground is swallowed: it neither closes the
            // card nor falls through to the page, where it would start a new
            // selection. A button is left alone so its click still runs.
            if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::MouseButtonDblClick || type == QEvent::Wheel) {
                return true;
            }
        } else if (target != nullptr && !inside && (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick)) {
            // Click-outside-to-dismiss, like a popover: any press in the window
            // closes it, and still does whatever it was aimed at. Only a press
            // that reached a widget can say where it landed: the window system
            // dispatches the same press to the QWidgetWindow first, and that
            // dispatch used to hide the card before the button under the
            // pointer ever saw the click.
            hideSaveResult(false);
            return false;
        }

        if (type == QEvent::ShortcutOverride && sameWindow) {
            // The window's own shortcuts (Escape is one) would run before the
            // card sees the key. While the card is up it owns the keyboard, so
            // the key reaches the KeyPress branch below instead.
            if (!isModifierKey(static_cast<QKeyEvent *>(event)->key())) {
                event->accept();
                return true;
            }
        }

        if (type == QEvent::KeyPress) {
            if (!sameWindow) {
                // Another window owns this key. The save question can be on
                // screen while the capture card is still there; its Return must
                // answer the question, not press the card's default button.
                return false;
            }

            const int key = static_cast<QKeyEvent *>(event)->key();
            if (isModifierKey(key)) {
                // A modifier on its own is not a decision; it is the hand
                // getting ready for the next one.
                return false;
            }

            switch (key) {
            case Qt::Key_Left:
            case Qt::Key_Up:
                saveResultPopup->focusPreviousButton();
                return true;
            case Qt::Key_Right:
            case Qt::Key_Down:
                saveResultPopup->focusNextButton();
                return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
                // Enter runs the focused button, which is the way out unless
                // the arrows moved the focus.
                saveResultPopup->activateFocusedButton();
                return true;
            case Qt::Key_Escape:
                hideSaveResult();
                return true;
            default:
                // Any other key dismisses the card. It is consumed, so it
                // cannot press the focused button on its way out.
                hideSaveResult();
                return true;
            }
        }
        if (type == QEvent::WindowDeactivate && target != nullptr && target->window() == saveResultPopup->window()) {
            hideSaveResult(false);
            return false;
        }
        if (object == saveResultPopup->parentWidget() && type == QEvent::Resize) {
            placeSaveResult();
            return false;
        }
    }

    return YACReader::Panels::FloatingPanel::eventFilter(object, event);
}

void Panel::updatePreview()
{
    if (previewImage.isNull()) {
        previewLabel->clear();
        return;
    }
    const QSize target = previewLabel->size() - QSize(4, 4);
    if (target.isEmpty()) {
        return;
    }
    previewLabel->setPixmap(QPixmap::fromImage(
            previewImage.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
}

void Panel::saveSplitterState()
{
    if (textFilenameSplitter == nullptr) {
        return;
    }
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(QStringLiteral("ocr/panelSplitter"), textFilenameSplitter->saveState());
}

void Panel::restoreSplitterState()
{
    // The saved split is in pixels, so it only makes sense against the panel
    // height it was saved at; it is restored after the size above.
    if (textFilenameSplitter == nullptr) {
        return;
    }
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    const QByteArray state = settings.value(QStringLiteral("ocr/panelSplitter")).toByteArray();
    if (!state.isEmpty() && !textFilenameSplitter->restoreState(state)) {
        // A split saved with fewer panes (two, before the controls joined as a
        // third) does not apply here; the stretch factors set in buildUi() leave
        // the default 3:1:1 split in place.
    }
}

bool Panel::adoptLegacyGeometry()
{
    QWidget *parent = parentWidget();
    if (parent == nullptr || parent->width() <= 0 || parent->height() <= 0) {
        return false;
    }

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    if (settings.value(QStringLiteral("ocr/panelGeometryMigrated"), false).toBool()) {
        return false;
    }
    const QRect saved = settings.value(QStringLiteral("ocr/panelGeometry")).toRect();
    if (!saved.isValid()) {
        return false;
    }

    // The old key held a rectangle of the reader; the shared store wants a share
    // of it, so the pixel place becomes a fraction before it is written.
    resize(saved.size().expandedTo(minimumSize()));
    applyPositionFraction(QPointF(static_cast<qreal>(saved.x()) / parent->width(),
                                  static_cast<qreal>(saved.y()) / parent->height()));
    storePosition();
    storeSize();
    settings.setValue(QStringLiteral("ocr/panelGeometryMigrated"), true);
    return true;
}

} // namespace Ocr

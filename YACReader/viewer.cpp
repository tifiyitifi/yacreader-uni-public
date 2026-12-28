#include "viewer.h"

#include "appearance_configuration.h"
#include "book_fold_shadow.h"
#include "bookmarks_dialog.h"
#include "comic_db.h"
#include "comic_page_label.h"
#include "configuration.h"
#include "continuous_page_provider.h"
#include "continuous_page_widget.h"
#include "continuous_view_model.h"
#include "goto_dialog.h"
#include "goto_flow_widget.h"
#include "magnifying_glass.h"
#include "notifications_label_widget.h"
#include "ocr/ocr_note_panel.h"
#include "ocr/ocr_selection_overlay.h"
#include "page_edit/mark_badge_widget.h"
#include "page_edit/page_edit_overlay.h"
#include "page_edit/page_edit_plan_store.h"
#include "page_label_widget.h"
#include "panels/panel_layout_store.h"
#include "panels/tool_panel.h"
#include "panels/tool_section.h"
#include "render.h"
#include "resize_image.h"
#include "shortcuts_manager.h"
#include "spread_join/spread_detector.h"
#include "spread_join/spread_scan_panel.h"
#include "translator.h"
#include "webtoon/webtoon_background_dialog.h"
#include "webtoon/webtoon_cut_overlay.h"
#include "webtoon/webtoon_dialogue_provider.h"
#include "webtoon/webtoon_goto_dialog.h"
#include "webtoon/webtoon_source_map.h"
#include "webtoon/webtoon_tools.h"
#include "yacreader_global.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMessageBox>
#include <QPainter>
#include <QPinchGesture>
#include <QPropertyAnimation>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSettings>
#include <QToolButton>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <utility>

#ifdef Q_OS_MACOS
#include <ApplicationServices/ApplicationServices.h>
#endif

namespace {
// QCursor::setPos moves the pointer by synthesizing a mouse event and injecting
// it into the HID event stream (QCocoaCursor::setPos -> CGEventPost). macOS
// gates that behind the accessibility "control this computer" permission, so on
// a machine that hasn't granted it the call is silently denied and the pointer
// never moves, while the user gets an unexplained permission request.
//
// CGWarpMouseCursorPosition repositions the pointer without injecting an event
// and needs no permission. It doesn't deliver a mouse move to the application,
// which suits the only caller here: the point is to reposition the pointer
// *without* triggering the move handling that would hide the widget again.
//
// Reported upstream as https://qt-project.atlassian.net/browse/QTBUG-148709.
// If Qt switches QCocoaCursor::setPos to the warp, this can go back to being a
// plain QCursor::setPos call once the fixed version is the minimum supported.
void moveCursorTo(const QPoint &globalPos)
{
#ifdef Q_OS_MACOS
    CGWarpMouseCursorPosition(CGPointMake(globalPos.x(), globalPos.y()));
    // Warping leaves a short interval where physical mouse movement is filtered
    // out; re-associating ends it so the next movement registers immediately.
    CGAssociateMouseAndMouseCursorPosition(true);
#else
    QCursor::setPos(globalPos);
#endif
}

// The manual cut holds bare Up/Down as scroll keys, whatever shortcut the
// reader put on them (W118). A modifier chord is a different gesture.
bool isBareVerticalScrollKey(const QKeyEvent *key)
{
    const Qt::KeyboardModifiers modifiers = key->modifiers() & ~Qt::KeypadModifier;
    return modifiers == Qt::NoModifier && (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down);
}
}

Viewer::Viewer(QWidget *parent)
    : QScrollArea(parent),
      fullscreen(false),
      information(false),
      doublePage(false),
      doubleMangaPage(false),
      continuousScroll(false),
      zoom(100),
      currentPage(nullptr),
      wheelStop(false),
      direction(1),
      drag(false),
      shouldOpenNext(false),
      shouldOpenPrevious(false),
      magnifyingGlassShown(false),
      restoreMagnifyingGlass(false),
      pinchStartZoom(100),
      zoomAnchorNormX(0.5),
      zoomAnchorNormY(0.5),
      zoomHud(nullptr),
      zoomHudHideTimer(nullptr),
      zoomPreviewFinishTimer(nullptr),
      resizePreviewFinishTimer(nullptr),
      mouseHandler(std::make_unique<YACReader::MouseHandler>(this))
{
    grabGesture(Qt::PinchGesture);

    zoomHud = new QLabel(this);
    zoomHud->setAlignment(Qt::AlignCenter);
    zoomHud->setAttribute(Qt::WA_TransparentForMouseEvents);
    zoomHud->setTextFormat(Qt::RichText);
    zoomHud->setStyleSheet(
            "background-color: rgba(0, 0, 0, 153); border-radius: 3px;");
    zoomHud->setFixedSize(100, 60);
    zoomHud->hide();

    zoomHudHideTimer = new QTimer(this);
    zoomHudHideTimer->setSingleShot(true);
    connect(zoomHudHideTimer, &QTimer::timeout, zoomHud, &QWidget::hide);

    zoomPreviewFinishTimer = new QTimer(this);
    zoomPreviewFinishTimer->setSingleShot(true);
    zoomPreviewFinishTimer->setInterval(250);
    connect(zoomPreviewFinishTimer, &QTimer::timeout, this, &Viewer::renderFinalZoomImage);

    // A resize (the window, or the history splitter next to it) arrives once per mouse move.
    // Resampling the page with the configured filter on every one of them is what made the
    // splitter stutter: the preview below reuses the pixels already on screen, and this timer
    // runs the real render once the geometry stops changing.
    resizePreviewFinishTimer = new QTimer(this);
    resizePreviewFinishTimer->setSingleShot(true);
    resizePreviewFinishTimer->setInterval(100);
    connect(resizePreviewFinishTimer, &QTimer::timeout, this, &Viewer::renderFinalResizeImage);

    translator = new YACReaderTranslator(this);
    translator->hide();
    translatorAnimation = new QPropertyAnimation(translator, "pos");
    translatorAnimation->setDuration(150);
    translatorXPos = -10000;
    translator->move(-translator->width(), 10);
    // current comic page (used in non-continuous mode when a comic is open)
    content = new ComicPageLabel(this);
    content->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    if (!(devicePixelRatioF() > 1))
        content->setScaledContents(true);
    content->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    content->setMouseTracking(true);
    content->setObjectName(QStringLiteral("comicPageLabel"));
    // page-edit: the removal badge floats over the viewport, not over the page.
    // The page label is exactly as large as the page, so a badge that leaves the
    // paper has nowhere to be painted there; the reader asked to move it onto the
    // margin. One badge, one place, for every book and every page.
    loadMarkBadge();
    markBadge = new YACReader::PageEdit::MarkBadgeWidget(viewport());
    connect(markBadge, &YACReader::PageEdit::MarkBadgeWidget::positionChanged, this, [this](QPointF fraction) {
        markBadgeX = fraction.x();
        markBadgeY = fraction.y();
        QSettings *store = Configuration::getConfiguration().getSettings();
        if (store != nullptr) {
            store->setValue(QStringLiteral("pageEditMarkWindowX"), markBadgeX);
            store->setValue(QStringLiteral("pageEditMarkWindowY"), markBadgeY);
        }
    });
    connect(markBadge, &YACReader::PageEdit::MarkBadgeWidget::scaleChanged, this, [this](qreal scale) {
        markBadgeScale = YACReader::PageEdit::clampMarkScale(scale);
        QSettings *store = Configuration::getConfiguration().getSettings();
        if (store != nullptr) {
            store->setValue(QStringLiteral("pageEditMarkScale"), markBadgeScale);
        }
    });

    // webtoon: the marks of the line editor. Children of the viewport, like the
    // removal badge, because the cut lines stick out of the page on both sides
    // and the page label would clip them. One is created when the editor opens;
    // a slice that joins two files gets one per band.
    webtoonCutOverlayAt(0);

    // dedicated widget for status messages ("Press 'O' to open a comic.", "Loading...", etc.)
    messageLabel = new QLabel(this);
    messageLabel->setObjectName(QStringLiteral("viewerMessage"));
    messageLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    messageLabel->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    messageLabel->setText(tr("Press 'O' to open a comic."));
    messageLabel->setFont(QFont("courier new", 12));
    messageLabel->setMouseTracking(true);

    setWidget(messageLabel);

    ocrOverlay = new Ocr::SelectionOverlay(viewport());
    ocrOverlay->setGeometry(viewport()->rect());
    viewport()->installEventFilter(this);
    // A zoomed page scrolls under the rectangle; the rectangle is stored relative
    // to the page, so it has to be put back where the page went.
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this](int) {
        remapOcrSelection();
        updateWebtoonCutOverlay();
        placeNote();
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int) {
        remapOcrSelection();
        updateWebtoonCutOverlay();
        placeNote();
    });

    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameStyle(QFrame::NoFrame);
    setAlignment(Qt::AlignCenter);

    continuousWidget = new ContinuousPageWidget();
    continuousWidget->setObjectName(QStringLiteral("continuousPageWidget"));
    continuousPageProvider = new ContinuousPageProvider(this);
    continuousViewModel = new ContinuousViewModel(QWIDGETSIZE_MAX, this);
    continuousWidget->setViewModel(continuousViewModel);
    continuousWidget->setProvider(continuousPageProvider);
    continuousWidget->installEventFilter(this);
    //---------------------------------------
    mglass = new MagnifyingGlass(
            Configuration::getConfiguration().getMagnifyingGlassSize(),
            Configuration::getConfiguration().getMagnifyingGlassZoom(),
            Configuration::getConfiguration().getMagnifyingGlassCircular(),
            Configuration::getConfiguration().getMagnifyingGlassRing(),
            this);

    magnifierEdgeEase = Configuration::getConfiguration().getMagnifyingGlassEdgeEase();

    connect(mglass, &MagnifyingGlass::sizeChanged, this, [](QSize size) {
        Configuration::getConfiguration().setMagnifyingGlassSize(size);
    });
    connect(mglass, &MagnifyingGlass::zoomChanged, this, [](float zoom) {
        Configuration::getConfiguration().setMagnifyingGlassZoom(zoom);
    });

    mglass->hide();
    setMouseTracking(true);

    showCursor();

    goToDialog = new GoToDialog(this);
    webtoonGoToDialog = new WebtoonGoToDialog(this);

    // CONFIG GOTO_FLOW--------------------------------------------------------
    goToFlow = new GoToFlowWidget(this, Configuration::getConfiguration().getFlowType());

    goToFlow->setFocusPolicy(Qt::StrongFocus);
    goToFlow->hide();
    showGoToFlowAnimation = new QPropertyAnimation(goToFlow, "pos");
    showGoToFlowAnimation->setDuration(150);

    bd = new BookmarksDialog(this->parentWidget());

    // webtoon: a bookmark is a page of the file. While the book is still being
    // measured its virtual number is the one the reader sees, so that is what
    // the window names; a page that has no number yet keeps its file page.
    bd->setPageLabelProvider([this](int page) {
        if (render == nullptr || !render->isWebtoonActive()) {
            return QString::number(page + 1);
        }
        const int virtualPage = render->virtualPageOf(page, 0);
        return virtualPage >= 0 ? QString::number(virtualPage + 1) : QString::number(page + 1);
    });

    render = new Render();
    // spread-join: both switches are on by default, so the scan always has a
    // reason to run. Render only joins pages in single and double page mode;
    // continuous scroll has its own pipeline and its own switch.
    render->setSpreadJoinContinuousEnabled(Configuration::getConfiguration().getSpreadJoinContinuous());
    // webtoon: the page rule is applied even when slicing is off, so turning the
    // switch on later does not need another trip to the settings.
    render->setWebtoonMinPanelAspect(Configuration::getConfiguration().getWebtoonMinPanelAspect());
    render->setWebtoonBandDrift(Configuration::getConfiguration().getWebtoonBandDrift());
    render->setWebtoonWidthTolerance(Configuration::getConfiguration().getWebtoonWidthTolerance());
    render->setWebtoonGapMode(Configuration::getConfiguration().getWebtoonGapMode());
    render->setWebtoonGapMarginMode(Configuration::getConfiguration().getWebtoonGapMarginMode());
    render->setWebtoonGapMarginPixels(Configuration::getConfiguration().getWebtoonGapMarginPixels());
    render->setWebtoonGapMarginPercent(Configuration::getConfiguration().getWebtoonGapMarginPercent());
    render->setWebtoonPageAspect(Configuration::getConfiguration().getWebtoonPageAspect());
    render->setWebtoonViewWindowPages(Configuration::getConfiguration().getWebtoonViewWindowPages());
    // Spread joining and webtoon slicing are read here and never again on open, so this is
    // also the one place that has to respect comparison mode.
    applyFeatureSettings();
    continuousWidget->setRender(render);
    continuousPageProvider->setRender(render);

    hideCursorTimer = new QTimer();
    hideCursorTimer->setSingleShot(true);

    if (Configuration::getConfiguration().getDoublePage())
        doublePageSwitch();

    if (Configuration::getConfiguration().getDoubleMangaPage())
        setMangaModeImpl(true, false);

    if (Configuration::getConfiguration().getContinuousScroll())
        setContinuousScrollImpl(true, false);

    createConnections();

    hideCursorTimer->start(2500);

    setMouseTracking(true);

    // animations
    verticalScroller = new QPropertyAnimation(verticalScrollBar(), "sliderPosition");
    connect(verticalScroller, &QVariantAnimation::valueChanged, this, &Viewer::backgroundChanges);
    horizontalScroller = new QPropertyAnimation(horizontalScrollBar(), "sliderPosition");
    connect(horizontalScroller, &QVariantAnimation::valueChanged, this, &Viewer::backgroundChanges);
    groupScroller = new QParallelAnimationGroup();
    groupScroller->addAnimation(verticalScroller);
    groupScroller->addAnimation(horizontalScroller);

    notificationsLabel = new NotificationsLabelWidget(this);
    notificationsLabel->hide();

    informationLabel = new PageLabelWidget(this);

    // The dialogue of a unit the reader turned sideways, page manga included.
    // It is a child of the viewport, not of the page or of the view, so it stays
    // put while the page is zoomed or scrolled, and its geometry is already in
    // the coordinates the page rect uses. It is only ever shown when an OCR
    // provider has something to say.
    notePanel = new Ocr::NotePanel(viewport());
    notePanel->setObjectName(QStringLiteral("ocrNotePanel"));
    // The place is a fraction of the view: the note is sized by its own words,
    // so an absolute point stored in a larger window would land elsewhere.
    Configuration &noteConfiguration = Configuration::getConfiguration();
    notePanel->restorePositionFraction(noteConfiguration.getWebtoonTextPanelPositionFraction());
    // The old note was a small strip with a place of its own, and a place stored
    // for it is not the place of this card. It is dropped once, so the reader's
    // first sight of the card is the page-gap rule and not an old drag.
    if (noteConfiguration.getWebtoonTextPanelPosition().x() >= 0) {
        noteConfiguration.setWebtoonTextPanelPosition(QPoint(-1, -1));
    }
    connect(notePanel, &Ocr::NotePanel::positionChanged, this, [this](const QPoint &position) {
        Configuration &configuration = Configuration::getConfiguration();
        if (position.x() < 0 && position.y() < 0) {
            // The reader asked for the page-gap place again; the page may have
            // moved since the drag.
            configuration.setWebtoonTextPanelPositionFraction(QPointF(-1, -1));
            placeNote();
            return;
        }
        configuration.setWebtoonTextPanelPositionFraction(notePanel->positionFraction());
    });
    // Reading the unit again is the reader's decision: the answer kept for it
    // is dropped and the recognizer is asked once more.
    connect(notePanel, &Ocr::NotePanel::reRecogniseRequested, this, [this] {
        if (dialogueProvider == nullptr) {
            return;
        }
        dialogueProvider->invalidate();
        updateNote();
    });

    // spread-join: the cross-page tools of "join page manga spreads". They are
    // the block of the pane's tool window, not a window of their own: the scan
    // brings the window up and the block stays for the corrections. It keeps the
    // progress, the sensitivity and the two manual corrections.
    spreadScanPanel = new SpreadScanPanel(this);
    spreadScanPanel->setSensitivity(Configuration::getConfiguration().getSpreadJoinSensitivity());
    connect(spreadScanPanel, &SpreadScanPanel::sensitivityChanged, this, [this](int level) {
        Configuration::getConfiguration().setSpreadJoinSensitivity(level);
        render->refreshSpreadDetection();
        updateSpreadPanel();
    });
    // Both switches are always on the block, so each one writes its own setting
    // without depending on the reading mode on screen.
    connect(spreadScanPanel, &SpreadScanPanel::autoJoinPagedChanged, this, &Viewer::setSpreadJoin);
    connect(spreadScanPanel, &SpreadScanPanel::autoJoinContinuousChanged, this, &Viewer::setSpreadJoinContinuous);
    connect(spreadScanPanel, &SpreadScanPanel::notSpreadRequested, this, &Viewer::markSpreadPairNotSpread);
    connect(spreadScanPanel, &SpreadScanPanel::joinSideRequested, this, &Viewer::joinSpreadPairSide);
    connect(spreadScanPanel, &SpreadScanPanel::rescanRequested, this, &Viewer::rescanSpreads);
    connect(spreadScanPanel, &SpreadScanPanel::clearRequested, this, [this] {
        const bool cleared = render->clearAllSpreadOverrides();
        updateSpreadPanel();
        if (!cleared && spreadScanPanel != nullptr) {
            // The file is still there, so the next load would bring the verdicts
            // back: say so instead of showing the page as cleared.
            spreadScanPanel->setPairStatus(tr("The manual verdicts could not be cleared"));
        }
    });

    // webtoon: the tool window of the converted reader. It carries the progress
    // of the measurement and every setting of the page rule, so the reader never
    // has to leave the page for the options dialog. The window is a child of the
    // view, so it lies on the page and belongs to this pane of a comparison.
    webtoonToolPanel = new YACReader::Panels::ToolPanel(this);
    webtoonToolPanel->setObjectName(QStringLiteral("webtoonPanel"));
    webtoonToolPanel->setLayoutId(QStringLiteral("webtoon"));
    webtoonToolPanel->setHostId(QStringLiteral("webtoon"));
    webtoonToolPanel->setTitle(tr("Webtoon"));
    webtoonTools = new WebtoonTools(this);
    webtoonTools->build(webtoonToolPanel);
    // The pane has one tool window. A page manga's cross-page tools are its
    // second surface: a block of the same window, not a window of its own, and
    // never on screen with the webtoon tools (a book is one kind or the other).
    webtoonToolPanel->setBlockContent(spreadScanPanel);
    webtoonToolPanel->setBlockVisible(false);
    connect(webtoonToolPanel, &YACReader::Panels::FloatingPanel::positionChanged, this, [](const QPointF &fraction) {
        Configuration::getConfiguration().setWebtoonPanelPositionFraction(fraction);
    });
    // A block dragged out of the window becomes a window of this pane. The pane
    // owns the list so it can hide them with the tool window and let one go
    // once its block has joined another.
    connect(webtoonToolPanel, &YACReader::Panels::ToolPanel::sectionTornOff, this,
            [this](YACReader::Panels::ToolSection *, YACReader::Panels::ToolPanel *window) {
                if (window == nullptr || toolWindows.contains(window)) {
                    return;
                }
                toolWindows.append(window);
                YACReader::Panels::PanelLayoutStore::shared().setHostVisible(window->hostId(), true);
                connect(window, &YACReader::Panels::FloatingPanel::closeRequested, this, [window] {
                    YACReader::Panels::PanelLayoutStore::shared().setHostVisible(window->hostId(), false);
                });
                connect(window, &QObject::destroyed, this,
                        [this, window] { toolWindows.removeAll(window); });
            });
    connect(webtoonToolPanel, &YACReader::Panels::ToolPanel::windowEmptied, this,
            [this](YACReader::Panels::ToolPanel *window) {
                if (window == nullptr) {
                    return;
                }
                toolWindows.removeAll(window);
                window->deleteLater();
            });
    // The View -> Panels entries live with the window, and follow a block
    // wherever it is: the window relays its own sections and the torn ones.
    connect(webtoonToolPanel, &YACReader::Panels::ToolPanel::sectionVisibilityChanged, this,
            &Viewer::toolSectionVisibilityChanged);
    connect(webtoonToolPanel, &YACReader::Panels::FloatingPanel::closeRequested, this, [this] {
        // The × means "hide the tools of this book": a page manga remembers the
        // cross-page block as off, a webtoon is back with the View menu.
        if (spreadToolsShown) {
            setSpreadPanelVisible(false);
            return;
        }
        emit webtoonPanelVisibilityChanged(false);
    });
    connect(webtoonTools, &WebtoonTools::optionsChanged, this, &Viewer::onWebtoonOptionsChanged);
    connect(webtoonTools, &WebtoonTools::backgroundRequested, this, &Viewer::showBackgroundDialog);
    connect(webtoonTools, &WebtoonTools::joinWithPreviousRequested, this, &Viewer::joinCurrentPageWithPrevious);
    connect(webtoonTools, &WebtoonTools::joinWithNextRequested, this, &Viewer::joinCurrentPageWithNext);
    connect(webtoonTools, &WebtoonTools::pageTransformRequested, this, &Viewer::applyPageTransform);
    connect(webtoonTools, &WebtoonTools::goToRequested, this, &Viewer::showWebtoonGoToDialog);
    connect(webtoonTools, &WebtoonTools::undoRequested, this, &Viewer::undoWebtoonLayer);
    connect(webtoonTools, &WebtoonTools::redoRequested, this, &Viewer::redoWebtoonLayer);
    connect(webtoonTools, &WebtoonTools::unjoinRequested, this, &Viewer::unjoinCurrentPage);
    connect(webtoonTools, &WebtoonTools::showWholePageRequested, this, &Viewer::showWholeWebtoonPage);
    connect(webtoonTools, &WebtoonTools::lineEnabledRequested, this, &Viewer::setSelectedWebtoonLineEnabled);
    connect(webtoonTools, &WebtoonTools::lineDeleteRequested, this, &Viewer::deleteSelectedWebtoonLine);
    connect(webtoonTools, &WebtoonTools::rescanRequested, this, &Viewer::webtoonRescanRequested);
    connect(webtoonTools, &WebtoonTools::sweepPauseChanged, this, [this](bool paused) {
        if (render != nullptr) {
            render->setWebtoonSweepPaused(paused);
        }
    });
    connect(webtoonTools, &WebtoonTools::exportCutsRequested, this, &Viewer::exportWebtoonCuts);
    connect(webtoonTools, &WebtoonTools::exportDatasetRequested, this, &Viewer::exportWebtoonDataset);
    connect(webtoonTools, &WebtoonTools::saveDataRequested, this, &Viewer::webtoonDataSaveRequested);
    connect(webtoonTools, &WebtoonTools::drawLineToggled, this, [this](bool active) {
        if (active) {
            startWebtoonLineCut();
        } else if (!requestLeaveWebtoonLineCut()) {
            // The reader stayed: the button must not claim the cut is off.
            if (webtoonTools != nullptr) {
                webtoonTools->setDrawingActive(true);
            }
        }
    });
    connect(webtoonTools, &WebtoonTools::saveRequested, this, [this] { saveWebtoonUserMarks(); });
    connect(webtoonTools, &WebtoonTools::saveExitRequested, this, [this] { finishWebtoonLineCut(true); });
    connect(webtoonTools, &WebtoonTools::cancelExitRequested, this, &Viewer::cancelWebtoonLineCut);
    connect(webtoonTools, &WebtoonTools::viewSourceChanged, this, &Viewer::setWebtoonViewSource);
    connect(webtoonTools, &WebtoonTools::manualWholePageToggled, this, &Viewer::setWebtoonManualWholePage);
    connect(webtoonTools, &WebtoonTools::previewToggled, this, &Viewer::setWebtoonCutPreview);
    connect(webtoonTools, &WebtoonTools::stepRequested, this, &Viewer::stepWebtoonPages);
    connect(webtoonTools, &WebtoonTools::historyStepRequested, this, &Viewer::jumpWebtoonHistory);
    connect(this, &Viewer::webtoonHistoryChanged, this, [this] { updateWebtoonPanel(); });
    connect(this, &Viewer::webtoonLineCutChanged, webtoonTools, &WebtoonTools::setDrawingActive);
    connect(this, &Viewer::webtoonViewSourceChanged, webtoonTools, &WebtoonTools::setViewSource);
    connect(this, &Viewer::webtoonCutPreviewChanged, webtoonTools, &WebtoonTools::setPreview);
    connect(this, &Viewer::webtoonLineCutChanged, this, [this](bool) { updateWebtoonPanel(); });
    connect(this, &Viewer::webtoonViewSourceChanged, this, [this](bool) { updateWebtoonPanel(); });
    connect(this, &Viewer::webtoonUserMarksDirtyChanged, this, [this](bool) { updateWebtoonPanel(); });

    setAcceptDrops(true);

    initTheme(this);
}

Viewer::~Viewer()
{
    delete render;
    delete goToFlow;
    delete translator;
    delete translatorAnimation;
    // messageLabel, content or continuousWidget may not be owned by the scroll area
    // (after takeWidget), so delete whichever ones are not currently set
    if (widget() != messageLabel) {
        delete messageLabel;
    }
    if (widget() != content) {
        delete content;
    }
    if (widget() != continuousWidget) {
        delete continuousWidget;
    }
    delete continuousViewModel;
    delete hideCursorTimer;
    delete informationLabel;
    delete verticalScroller;
    delete horizontalScroller;
    delete groupScroller;
    delete bd;
    delete notificationsLabel;
    delete mglass;
    delete spreadScanPanel;
    if (currentPage != nullptr)
        delete currentPage;
}

QString Viewer::renderingSystemInfo() const
{
    QString text = QStringLiteral("\nRENDERING INFORMATION\n");
    // Qt 6 switches the top-level window to a GPU surface type once it has to compose
    // RHI-rendered widgets (e.g. QRhiWidget); from then on every repaint is composited.
    const QWindow *topLevel = window()->windowHandle();
    if (topLevel == nullptr || topLevel->surfaceType() == QSurface::RasterSurface)
        text.append(QStringLiteral("Reader renderer: QWidget (Raster)\n"));
    else
        text.append(QStringLiteral("Reader renderer: QWidget (Raster, window composited through RHI)\n"));
    text.append(goToFlow->renderingSystemInfo());
    return text;
}

void Viewer::createConnections()
{
    // magnifyingGlass (update mg after a background change
    connect(this, &Viewer::backgroundChanges, mglass, QOverload<>::of(&MagnifyingGlass::updateImage));

    connect(this, &Viewer::magnifyingGlassSizeUp, mglass, &MagnifyingGlass::sizeUp);
    connect(this, &Viewer::magnifyingGlassSizeDown, mglass, &MagnifyingGlass::sizeDown);
    connect(this, &Viewer::magnifyingGlassZoomIn, mglass, &MagnifyingGlass::zoomIn);
    connect(this, &Viewer::magnifyingGlassZoomOut, mglass, &MagnifyingGlass::zoomOut);
    connect(this, &Viewer::resetMagnifyingGlass, mglass, &MagnifyingGlass::reset);

    // goToDialog
    connect(goToDialog, &GoToDialog::goToPage, this, &Viewer::goTo);
    // webtoon: the second window offers both counts.
    connect(webtoonGoToDialog, &WebtoonGoToDialog::goToPage, this, &Viewer::goTo);
    connect(webtoonGoToDialog, &WebtoonGoToDialog::goToVirtualPage, this, &Viewer::goToVirtualPage);
    connect(webtoonGoToDialog, &WebtoonGoToDialog::jumpBy, this, &Viewer::stepWebtoonPages);
    connect(webtoonGoToDialog, &WebtoonGoToDialog::jumpPagesBy, this, &Viewer::stepWebtoonFilePages);
    connect(webtoonGoToDialog, &WebtoonGoToDialog::jumpVirtualPagesBy, this, &Viewer::stepWebtoonVirtualPages);
    connect(goToDialog, &GoToDialog::jumpBy, this, [this](int step) {
        const int target = qBound(0, int(render->getIndex()) + step, int(render->numPages()) - 1);
        goTo(target);
    });

    // goToFlow goTo
    connect(goToFlow, &GoToFlowWidget::goToPage, this, &Viewer::goTo);

    // current time
    auto t = new QTimer(this);
    connect(t, &QTimer::timeout, this, &Viewer::updateInformation);
    t->start(1000);

    // hide cursor
    connect(hideCursorTimer, &QTimer::timeout, this, &Viewer::hideCursor);

    // bookmarks
    connect(bd, &BookmarksDialog::goToPage, this, &Viewer::goTo);

    // render
    connect(render, QOverload<>::of(&Render::errorOpening), this, &Viewer::resetContent);
    connect(render, QOverload<>::of(&Render::errorOpening), this, QOverload<>::of(&Viewer::showMessageErrorOpening));
    connect(render, QOverload<QString>::of(&Render::errorOpening), this, QOverload<QString>::of(&Viewer::showMessageErrorOpening));
    connect(render, &Render::crcError, this, &Viewer::processCRCError);
    connect(render, QOverload<unsigned int>::of(&Render::numPages), goToFlow, &GoToFlowWidget::setNumSlides);
    connect(render, QOverload<unsigned int>::of(&Render::numPages), goToDialog, &GoToDialog::setNumPages);
    connect(render, QOverload<unsigned int>::of(&Render::numPages), webtoonGoToDialog, &WebtoonGoToDialog::setPageCount);
    connect(render, qOverload<unsigned int>(&Render::numPages), this, &Viewer::comicLoaded);
    connect(render, QOverload<int, const QByteArray &>::of(&Render::imageLoaded), goToFlow, &GoToFlowWidget::setImageReady);
    connect(render, &Render::currentPageReady, this, &Viewer::updatePage);
    // Continuous mode is driven by the off-thread page provider, not by Render's
    // (blocking) page buffer. The provider emits pageReady when a full-resolution
    // page has been decoded on a background thread.
    connect(continuousPageProvider, &ContinuousPageProvider::pageReady, continuousWidget, &ContinuousPageWidget::onPageAvailable);
    connect(continuousPageProvider, &ContinuousPageProvider::pageReady, this, &Viewer::onContinuousPageRendered);
    connect(continuousViewModel, &ContinuousViewModel::stateChanged, this, &Viewer::onContinuousViewModelChanged);
    connect(render, qOverload<unsigned int>(&Render::numPages), this, &Viewer::onNumPagesReady);
    connect(render, qOverload<int, const QByteArray &>(&Render::imageLoaded), this, [this](int index, const QByteArray &image) {
        emit pageImageLoaded(index, image);
    });
    // webtoon: a page is readable now, whichever read it. The source strip uses
    // it to fill in a page it had to draw as a placeholder (W128).
    connect(render, qOverload<int>(&Render::imageLoaded), this, &Viewer::webtoonPageBytesReady);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &Viewer::onContinuousScroll);
    connect(render, &Render::processingPage, this, &Viewer::setLoadingMessage);
    connect(render, &Render::currentPageIsBookmark, this, [this](bool isBookmark) {
        if (continuousScroll && render->hasLoadedComic() && continuousViewModel->numPages() > 0) {
            if (Bookmarks *bookmarks = render->getBookmarks()) {
                emit pageIsBookmark(bookmarks->isBookmark(continuousViewModel->readingProgressPage()));
            }
        } else {
            emit pageIsBookmark(isBookmark);
        }
    });
    connect(render, &Render::pageChanged, this, &Viewer::updateInformation);
    connect(render, &Render::pageChanged, this, &Viewer::onRenderPageChanged);
    // webtoon: the floating dialogue panel belongs to the page on screen, not to
    // the book: moving away hides or refreshes it.
    connect(render, &Render::pageChanged, this, &Viewer::updateNote);
    // webtoon: a slice waits for its picture before the note decodes it, and the
    // picture is announced here (N19).
    connect(render, &Render::currentPageReady, this, &Viewer::updateNote);
    // compare: the other pane follows the page before this one has decoded it.
    connect(render, &Render::pageChanged, this, [this](int page) { emit currentPageChanged(page); });
    // webtoon: the marks of the line editor follow the page, and an edit or a
    // save has to reach the button and the panel.
    connect(render, &Render::pageChanged, this, [this](int) {
        // The manual cut keeps the slice it is on: a page change caused by the
        // reader (Go To, a join, a cut that merged two slices) moves the box and
        // the strip with it. Scrolling the whole-page strip is not a page change,
        // so it never moves the session.
        if (webtoonLineCutActive && (webtoonCutWholePage || webtoonCutPreview)) {
            const QVector<Webtoon::Slice> moved = currentWebtoonBands();
            if (!moved.isEmpty()) {
                webtoonFrozenBands = moved;
            }
        }
        updateWebtoonCutOverlay();
        updateWebtoonOriginalStrip();
        if (goToFlow != nullptr && goToFlow->isVisible()) {
            // The flow is a file-page pager: it follows the page the sliced page
            // starts on, and its bar names the sliced page as well.
            goToFlow->setPageNumber(flowPageNumber());
            goToFlow->centerSlide(flowPageNumber());
            updateWebtoonFlowPages();
        }
    });
    connect(render, &Render::webtoonSlicingChanged, this, [this] {
        updateWebtoonCutOverlay();
        updateWebtoonOriginalStrip();
        updateWebtoonFlowPages();
    });
    connect(render, QOverload<unsigned int>::of(&Render::numPages), this, [this](unsigned int) {
        updateWebtoonFlowPages();
    });
    connect(render, &Render::webtoonCutDataChanged, this, [this] {
        updateWebtoonCutOverlay();
        updateWebtoonOriginalStrip();
    });
    connect(render, &Render::webtoonUserMarksDirtyChanged, this, &Viewer::webtoonUserMarksDirtyChanged);

    connect(render, &Render::isLast, this, &Viewer::showIsLastMessage);
    connect(render, &Render::isCover, this, &Viewer::showIsCoverMessage);

    connect(render, &Render::bookmarksUpdated, this, &Viewer::setBookmarks);
    // spread-join: the page numbers of the status label follow the grouping, which
    // the background scan can change after the page is already on screen.
    connect(render, &Render::spreadAnalysisChanged, this, &Viewer::updateInformation);
    // spread-join: a pair discovered (or discarded) after the page is on screen
    // has to be redrawn, in whichever mode is showing.
    connect(render, &Render::spreadAnalysisChanged, this, [this] {
        if (!render->hasLoadedComic()) {
            return;
        }
        if (continuousScroll) {
            updateContinuousSpreads();
        } else {
            updatePage();
        }
    });
    // spread-join: continuous scroll lays out every page, so it needs the results
    // of the whole scan, not just the ones around the page on screen.
    connect(render, &Render::spreadScanAdvanced, this, &Viewer::updateContinuousSpreads);
    // webtoon: slicing changes what a page number means, so the label, the go-to
    // flow and the page itself have to follow it.
    connect(render, &Render::webtoonSlicingChanged, this, [this] {
        if (!render->hasLoadedComic()) {
            return;
        }
        // page-edit: a sliced page set must not be renumbered under the marks.
        // Entering cut mode on the sliced set happens with slicing already on;
        // any later change to it leaves the mode instead of moving a mark to
        // another page. On file pages, turning slicing on leaves the mode.
        if (markMode && (markPageSet == CutPageSet::SlicedPages || isWebtoonSlicingActive())) {
            setMarkMode(false);
        }
        // page-edit: virtual pages do not map to the file pages the plan names.
        if (previewCut && isWebtoonSlicingActive()) {
            setPreviewCutActive(false);
        }
        // Turning slicing on or off moves the browsing page between its own
        // display and the reader's: each keeps its fit and width.
        updateWebtoonDisplayState();
        // A slicing change also arrives from the background measurement while
        // the reader works in the manual cut. The cut's canvas is a frozen
        // draft: laying the page out again here would replace it with the slice
        // the draft now makes and send the scroll back to the top (W87, W112,
        // W116). Only the preview asks for a live page; the whole page has its
        // own strip and the source view its own layer. The one ownership gate
        // answers this, so no second copy of the condition can drift (0062).
        if (continuousScroll) {
            updateContinuousSpreads();
        } else if (!webtoonCanvasOwnedByDraft()) {
            updatePage();
        }
        updateInformation();
        // The bookmark window names pages by file page or by virtual page
        // depending on how far the measurement has got.
        setBookmarks();
        updateNote();
        updateWebtoonPanel();
        if (!webtoonHistoryReady && render->isWebtoonDetected()) {
            resetWebtoonHistory();
        }
        maybeEnterWebtoonProcessing();
        emit webtoonStateChanged();
    });
    // webtoon: the exception list of empty band colours changed.
    connect(render, &Render::webtoonBackgroundChanged, this, [this] {
        if (backgroundDialog != nullptr && backgroundDialog->isVisible()) {
            backgroundDialog->setCandidates(render->backgroundCandidateList(), render->backgroundKeepList());
        }
        emit webtoonBackgroundChanged();
        updateWebtoonPanel();
    });
    // webtoon: the cut table of a complete book changed after the state went out,
    // so the data stored next to the comic has to be written again.
    connect(render, &Render::webtoonCutDataChanged, this, &Viewer::webtoonCutDataChanged);
    // webtoon: the floating panel follows the measurement as it advances, and the
    // window next to the comic writes the snapshot when it does (0019).
    connect(render, &Render::webtoonProgressChanged, this, [this] {
        updateWebtoonPanel();
        refreshLoadingMessage();
        emit webtoonMeasurementChanged();
    });
    connect(render, &Render::pageChanged, this, &Viewer::updateSpreadPanel);
    connect(render, &Render::spreadAnalysisChanged, this, &Viewer::updateSpreadPanel);
    connect(render, &Render::pageTransformsChanged, this, &Viewer::pageTransformsChanged);
    connect(render, &Render::spreadScanProgress, this, [this](int scanned, int total) {
        if (spreadScanPanel == nullptr) {
            return;
        }

        // The scan can be in flight when the comparison opens (the switch that asked for it
        // is turned off then, but the jobs already queued still report). Nothing joins pages
        // in a comparison, so the tool window shows no cross-page block there.
        if (comparisonMode) {
            updateWebtoonPanel();
            return;
        }

        // A very short comic is scanned before the note could be read; from a
        // dozen pages on the scan is noticeable enough to say what is going on.
        // The block stays after the scan: without it the sensitivity and the
        // two manual corrections could not be reached at all.
        if (total < 10) {
            updateWebtoonPanel();
            return;
        }

        // The scan reported for this book: the cross-page block is now part of
        // what the pane's tool window offers, and it stays on screen.
        spreadToolsSeen = true;
        const int percent = qBound(0, int(qint64(scanned) * 100 / total), 100);
        if (scanned >= total) {
            // The progress row folds away; the corrections stay.
            spreadScanPanel->completeProgress();
        } else {
            spreadScanPanel->setProgress(tr("Finding page spreads... %1%").arg(percent), percent);
        }
        updateWebtoonPanel();
        updateSpreadPanel();
    });
}

// Deprecated
void Viewer::prepareForOpening()
{
    if (webtoonLineCutActive) {
        finishWebtoonLineCut(true);
    }
    // Cut mode belongs to the book on screen: the next one starts out of it.
    // Leaving it here also resets the page set and the slicing restore, so a
    // sliced session cannot leave its mode checked on a book that has no slices.
    if (markMode) {
        setMarkMode(false);
    }
    // The mode and its "not this time" belong to the book that is leaving.
    if (webtoonProcessing) {
        setWebtoonProcessing(false);
    }
    webtoonProcessingAutoDeclined = false;
    webtoonAutoEnterQueued = false;
    webtoonHistoryReady = false;
    if (render->hasLoadedComic())
        save();
    // page-edit: the plan of the comic that is leaving is written now, while its
    // path is still the current one. The preview belongs to the book: it goes off
    // with it, and the key asks for the rule again on the next one.
    saveCutPlan();
    clearPreviewFilter();
    setPreviewCutActive(false);
    // bd->setBookmarks(*bm);

    goToFlow->reset();

    // render->update();

    // Drop the previous comic's decoded/scaled pages so we never flash stale
    // content while the new comic loads.
    continuousPageProvider->reset();
    continuousWidget->invalidateScaledImageCache();

    verticalScrollBar()->setSliderPosition(verticalScrollBar()->minimum());

    if (Configuration::getConfiguration().getShowInformation() && !information) {
        QTimer::singleShot(0, this, &Viewer::informationSwitch);
    }

    informationLabel->setText("...");
    informationLabel->setFileText(QString());
}

void Viewer::open(QString pathFile, int atPage)
{
    prepareForOpening();
    // page-edit: a comic opened on its own has no database row of its own, so its
    // plan goes to the settings folder, where it always did.
    setCutPlanComic(pathFile, 0);
    // spread-join: the same for the scan and the manual verdicts.
    setSpreadStoreComic(pathFile, 0);
    // No per-comic filter levels here: match Render, whose filters keep their
    // settings-driven defaults (level -1) on this load path.
    continuousPageProvider->setFilters(-1, -1, -1);
    render->load(pathFile, atPage);
}

void Viewer::open(QString pathFile, const ComicDB &comic)
{
    prepareForOpening();
    // page-edit: the outgoing plan has been written by prepareForOpening(), with
    // the path and the row it belonged to; only now does the new book take over.
    setCutPlanComic(pathFile, comic.info.id.value());
    // spread-join: the scan and the verdicts follow the same record.
    setSpreadStoreComic(pathFile, comic.info.id.value());
    // compare: a folder is not a comic of a library. The record carries no page count and
    // no filters for it, and the folder comic would be left without a path, so it is opened
    // the way the folder reader opens it.
    if (QFileInfo(pathFile).isDir()) {
        continuousPageProvider->setFilters(-1, -1, -1);
        // The record carries the page the pane has to show; the comparison needs both sides on
        // the same one. Without a page the folder reader keeps its own last page.
        const int atPage = comic.info.currentPage > 0 ? comic.info.currentPage - 1 : -1;
        render->load(pathFile, atPage);
        return;
    }
    // Mirror exactly the filter levels Render::load(comicDB) derives, so the
    // decoded pages match single-page mode.
    continuousPageProvider->setFilters(comic.info.brightness == -1 ? 0 : comic.info.brightness,
                                       comic.info.contrast == -1 ? 100 : comic.info.contrast,
                                       comic.info.gamma == -1 ? 100 : comic.info.gamma);
    render->load(pathFile, comic);
}

void Viewer::showMessageErrorOpening()
{
    QMessageBox::critical(this, tr("Not found"), tr("Comic not found"));
    // resetContent(); --> not needed
}

void Viewer::showMessageErrorOpening(QString message)
{
    QMessageBox::critical(this, tr("Error opening comic"), message);
    resetContent();
}

void Viewer::processCRCError(QString message)
{
    QMessageBox::critical(this, tr("CRC Error"), message);
}

void Viewer::next()
{
    if (!render->hasLoadedComic()) {
        return;
    }
    // A hidden band that was shown for a moment is not a page: the turn leaves
    // it and goes on to the slice after it.
    if (leaveWebtoonPeek(1)) {
        return;
    }

    direction = 1;
    syncRenderToContinuousReadingProgress();
    render->nextPage();
    updateInformation();
    shouldOpenPrevious = false;
}

void Viewer::left()
{
    if (!render->hasLoadedComic()) {
        return;
    }

    // The manual cut owns the page. In the whole-page view a turn is one
    // original file page; browsing the original pages outside the cut is the
    // same strip, so its turn is the next file page too.
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole) {
        stepWebtoonOriginalPage(doubleMangaPage ? 1 : -1);
        return;
    }
    if (webtoonLineCutActive) {
        if (webtoonCutWholePage) {
            stepWebtoonOriginalPage(doubleMangaPage ? 1 : -1);
        } else {
            stepWebtoonSlice(doubleMangaPage ? 1 : -1);
        }
        return;
    }

    if (doubleMangaPage) {
        next();
    } else {
        prev();
    }
}

void Viewer::right()
{
    if (!render->hasLoadedComic()) {
        return;
    }

    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole) {
        stepWebtoonOriginalPage(doubleMangaPage ? -1 : 1);
        return;
    }
    if (webtoonLineCutActive) {
        if (webtoonCutWholePage) {
            stepWebtoonOriginalPage(doubleMangaPage ? -1 : 1);
        } else {
            stepWebtoonSlice(doubleMangaPage ? -1 : 1);
        }
        return;
    }

    if (doubleMangaPage) {
        prev();
    } else {
        next();
    }
}

void Viewer::prev()
{
    if (!render->hasLoadedComic()) {
        return;
    }
    // A hidden band that was shown for a moment is not a page: the turn leaves
    // it and goes on to the slice before it.
    if (leaveWebtoonPeek(-1)) {
        return;
    }

    direction = -1;
    syncRenderToContinuousReadingProgress();
    render->previousPage();
    updateInformation();
    shouldOpenNext = false;
}
void Viewer::showGoToDialog()
{
    goToDialog->open();
}

void Viewer::showWebtoonGoToDialog()
{
    if (!render->hasLoadedComic()) {
        return;
    }
    webtoonGoToDialog->setPageCount(static_cast<int>(render->numPages()));
    webtoonGoToDialog->setVirtualPageCount(render->virtualPageCount());
    webtoonGoToDialog->setCurrentPage(static_cast<int>(render->getIndex()) + 1);
    webtoonGoToDialog->setCurrentVirtualPage(currentVirtualPage() + 1);
    webtoonGoToDialog->open();
}

void Viewer::showBackgroundDialog()
{
    if (render == nullptr || !render->hasLoadedComic()) {
        return;
    }
    if (backgroundDialog == nullptr) {
        backgroundDialog = new WebtoonBackgroundDialog(this);
        connect(backgroundDialog, &WebtoonBackgroundDialog::applied, this,
                [this](const QVector<Webtoon::BackgroundColor> &keep) {
                    render->setWebtoonBackgroundKeepList(keep);
                });
        connect(backgroundDialog, &WebtoonBackgroundDialog::pageRequested, this, [this](int page) {
            if (page > 0) {
                goTo(unsigned(page - 1));
            }
        });
    }
    backgroundDialog->setCandidates(render->backgroundCandidateList(), render->backgroundKeepList());
    backgroundDialog->show();
    backgroundDialog->raise();
    backgroundDialog->activateWindow();
    render->markWebtoonBackgroundAsked();
}

void Viewer::goToVirtualPage(int virtualPage)
{
    clearWebtoonPeek();
    int sourcePage = 0;
    int slice = 0;
    if (!render->viewForVirtualPage(virtualPage, &sourcePage, &slice)) {
        return;
    }

    if (continuousScroll) {
        goTo(sourcePage);
        return;
    }

    render->goToSlice(sourcePage, slice);
    updatePage();
    updateInformation();
}
void Viewer::goToFirstPage()
{
    goTo(0);
}
void Viewer::goToLastPage()
{
    if (doublePage && !continuousScroll) {
        direction = 1;
        render->goToLastPage();
        return;
    }

    goTo(this->render->numPages() - 1);
}
void Viewer::goTo(unsigned int page)
{
    clearWebtoonPeek();
    direction = 1; // in "go to" direction is always fordward
    // page-edit: a jump to a page the preview drops lands on the nearest page
    // the reader can see.
    page = static_cast<unsigned int>(qMax(0, nearestVisiblePage(static_cast<int>(page))));

    if (continuousScroll) {
        lastCenterPage = page;
        continuousViewModel->setAnchorPage(static_cast<int>(page));
        render->goTo(page);
        scrollToCurrentContinuousPage();
        return;
    }

    render->goTo(page);
}

void Viewer::onImageOptionsChanged()
{
    // spread-join: the options dialog can turn the feature on or off; comparison mode still
    // has the last word.
    applyFeatureSettings();
    render->updateDoublePageSettings();
    if (continuousScroll) {
        continuousWidget->invalidateScaledImageCache();
    } else {
        updatePage();
    }
}

void Viewer::updatePage()
{
    if (continuousScroll) {
        return;
    }
    if (webtoonSessionEnding) {
        webtoonDeferredPageUpdate = true;
        return;
    }
    ++webtoonPageUpdatesMade;

    QPixmap *previousPage = currentPage;
    currentPageHasDoublePageSeam = false;
    if (doublePage) {
        if (!doubleMangaPage)
            currentPage = render->getCurrentDoublePage(&doublePageSeamRatio, &doublePageSeamOrientation);
        else {
            currentPage = render->getCurrentDoubleMangaPage(&doublePageSeamRatio, &doublePageSeamOrientation);
        }
        currentPageHasDoublePageSeam = currentPage != nullptr && !render->currentPairIsJoinedSpread() && !render->isWebtoonActive();
        if (currentPage == nullptr) {
            currentPage = render->getCurrentPage();
        }
    } else {
        currentPage = render->getCurrentPage();
    }
    // The manual cut holds the page it started on. Swapping the pixmap or laying
    // the label out again would put the live page under marks drawn on another
    // drawing, which is what a double image looks like; the session restores the
    // live page when it ends. While the canvas is owned, the only thing this
    // update may do to the middle is put it back with its scroll preserved: a
    // `setActiveWidget()` before this decision is what reset the scrollbar when
    // a message had taken the label (W116, 0062).
    const bool owned = webtoonCanvasOwnedByDraft();
    // A pending refresh keeps the old picture on screen but still lets the page
    // that arrives replace it.
    const bool frozen = owned && !webtoonFreezeRefresh;
    // A turn of a slice asks for the next band of the same page; the picture of
    // it is still being rendered. Repainting now would freeze the band that is
    // being left (or an empty image), and then the band that arrives would be
    // dropped as "already frozen". Hold the picture the reader has until the
    // band Render names is actually in the buffer.
    const bool waitingForCutSlice = webtoonLineCutActive && !webtoonCutWholePage && !webtoonCutPreview &&
            render != nullptr && !render->currentPageHoldsCurrentSlice();
    const bool heldFrozen = frozen || (waitingForCutSlice && webtoonCutFreeze.valid);
    if (owned) {
        ensureFrozenCanvasActive();
    } else {
        setActiveWidget(content);
    }
    if (!frozen && !waitingForCutSlice) {
        content->setPixmap(*currentPage);
        updateContentSize();
        if (webtoonLineCutActive && !webtoonCutWholePage && !webtoonCutPreview &&
            (webtoonFreezeRefresh || !webtoonCutFreeze.valid)) {
            // A page arrived while the manual cut is open, which is what a strip
            // edit asked for: take it as the frozen page so the marks sit on it.
            captureWebtoonCutFreeze(*currentPage);
            webtoonFreezeRefresh = false;
            updateWebtoonCutOverlay();
        }
        refreshMarkOverlay();
        updateVerticalScrollBar();
    }

    if (autoFocusOnPageUpdate) {
        if (goToFlow->isHidden())
            setFocus(Qt::ShortcutFocusReason);
        else
            goToFlow->setFocus(Qt::OtherFocusReason);
    }
    delete previousPage;

    if (heldFrozen || !currentPage->isNull())
        emit pageAvailable(true);
    else if (webtoonLineCutActive && webtoonCutPreview)
        // The preview has no frozen picture to hold: the slice it is waiting for
        // is still being rendered, which is a wait, not a missing page (W90, 0045).
        setLoadingMessage();
    else if (render != nullptr && !render->currentPageIsUnavailable())
        // A worker in flight, a page being read or a cut still measured: the
        // empty buffer is a wait, not a page the book cannot show (W124).
        setLoadingMessage();
    else
        setPageUnavailableMessage();

    if (heldFrozen) {
        // `setActiveWidget` took `content` out of the scroll area for a moment,
        // and the label was not laid out again: put the marks back on it.
        updateWebtoonCutOverlay();
    }

    emit backgroundChanges();

    if (restoreMagnifyingGlass) {
        restoreMagnifyingGlass = false;
        showMagnifyingGlass();
    }
    updateWebtoonExplanation();
}

void Viewer::updateContentSize(bool preview)
{
    cancelZoomPreview();

    if (!preview) {
        // A final render supersedes any preview still waiting for its timer.
        resizePreviewFinishTimer->stop();
        resizePreviewActive = false;
    }

    // there is an image to resize
    // The manual cut holds the page it started on: the label keeps its size and
    // its pixmap until the session ends, so a cut made inside the page cannot
    // resize the drawing under the marks. A pending refresh is the one layout
    // that has to take the new picture, so it is not held.
    if (!(webtoonCanvasOwnedByDraft() && !webtoonFreezeRefresh) && currentPage != nullptr && !currentPage->isNull()) {
        QSize pagefit = currentPage->size();
        bool stretchImages = Configuration::getConfiguration().getEnlargeImages();
        YACReader::FitMode fitmode = static_cast<YACReader::FitMode>(currentDisplayFit());
        switch (fitmode) {
        case YACReader::FitMode::FullRes:
            break;
        case YACReader::FitMode::ToWidth:
            if (!stretchImages && width() > pagefit.width()) {
                break;
            }
            pagefit.scale(width(), 0, Qt::KeepAspectRatioByExpanding);
            break;
        case YACReader::FitMode::ToHeight:
            if (!stretchImages && height() > pagefit.height()) {
                break;
            }
            pagefit.scale(0, height(), Qt::KeepAspectRatioByExpanding);
            break;
            // if everything fails showing the full page is a good idea
        case YACReader::FitMode::FullPage:
        default:
            pagefit.scale(size(), Qt::KeepAspectRatio);
            break;
        }

        if (zoom != 100) {
            pagefit.scale(floor(pagefit.width() * zoom / 100.0f), 0, Qt::KeepAspectRatioByExpanding);
        }
        // apply size to the container
        content->resize(pagefit);

        // scale the pixmap to physical pixels for crisp rendering on all displays
        auto dpr = devicePixelRatioF();
        // With scaled contents and no device pixel scaling the label already stretches the
        // pixmap it holds, so a preview resize costs nothing at all. Otherwise Nearest is
        // the preview: it keeps the drag cheap, and the final pass below (or the next page
        // turn) renders with the configured filter.
        if (!preview || !content->hasScaledContents()) {
            // compare: while two pages are on screen the resample of every page turn is paid
            // twice, so the comparison view asks for the cheap filter.
            const ScaleMethod method = scalingOverride >= 0
                    ? static_cast<ScaleMethod>(scalingOverride)
                    : Configuration::getConfiguration().getScalingMethod();
            QPixmap page = scalePixmap(*currentPage,
                                       qRound(content->width() * dpr),
                                       qRound(content->height() * dpr),
                                       preview ? ScaleMethod::Nearest : method);
            page.setDevicePixelRatio(dpr);
            content->setPixmap(page);
        }
        content->setBookFoldShadow(currentPageHasDoublePageSeam && Configuration::getConfiguration().getDoublePageShadow(),
                                   doublePageSeamRatio, doublePageSeamOrientation);

        emit backgroundChanges();
    }
    content->update(); // TODO, it shouldn't be neccesary

    // page-edit: the page changed size under the badge, so its diameter and its
    // place have to be worked out again.
    updateMarkBadge();
    // webtoon: the page label has its final size now, and the marks are laid out
    // on it.
    updateWebtoonCutOverlay();

    if (preview)
        resizePreviewActive = true;

    // Runs last so the page has already been resized: a re-render of the page the
    // rectangle sits on leaves it alone, a page that changed or moved drops it.
    if (ocrMode) {
        syncOcrSelectionToContent();
    }

    // The dialogue note is laid out against the page on screen, so a new page
    // size (fit, zoom, page turn) has to move it.
    placeNote();
}

void Viewer::renderFinalResizeImage()
{
    if (!resizePreviewActive)
        return;

    updateContentSize();
}

void Viewer::increaseZoomFactor()
{
    // Each view has its own zoom: the reading zoom, and the page under another
    // view, are not changed by a key that belongs to this one.
    if (isWebtoonManualWholePage()) {
        stepWebtoonWholePageZoom(1);
        return;
    }
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole) {
        stepWebtoonSourceZoom(1);
        return;
    }
    captureZoomAnchor();
    applyZoomAtAnchor(zoom + 10);
    zoomHud->hide();
    notificationsLabel->setText(QString::number(getZoomFactor()) + "%");
    notificationsLabel->flash();
}
void Viewer::decreaseZoomFactor()
{
    if (isWebtoonManualWholePage()) {
        stepWebtoonWholePageZoom(-1);
        return;
    }
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole) {
        stepWebtoonSourceZoom(-1);
        return;
    }
    captureZoomAnchor();
    applyZoomAtAnchor(zoom - 10);
    zoomHud->hide();
    notificationsLabel->setText(QString::number(getZoomFactor()) + "%");
    notificationsLabel->flash();
}

int Viewer::getZoomFactor()
{
    if (webtoonDisplayState == WebtoonDisplayState::CutWhole) {
        return webtoonCutWholePageZoom;
    }
    return zoom;
}

void Viewer::setZoomFactor(int z)
{
    if (webtoonDisplayState == WebtoonDisplayState::CutWhole) {
        setWebtoonWholePageZoom(z);
        return;
    }
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole) {
        setWebtoonSourceZoom(z);
        return;
    }
    if (webtoonDisplayState == WebtoonDisplayState::CutSliced) {
        setCutSliceZoom(z);
        return;
    }
    // this function is mostly used to reset the zoom after a fitmode switch
    if (z > 500)
        zoom = 500;
    else if (z < 30)
        zoom = 30;
    else
        zoom = z;

    storeWebtoonDisplayZoom();
    refreshWebtoonSourceZoom();
    emit zoomUpdated(zoom);
}

void Viewer::updateVerticalScrollBar()
{
    if (direction > 0) {
        verticalScrollBar()->setSliderPosition(verticalScrollBar()->minimum());
    } else {
        verticalScrollBar()->setSliderPosition(verticalScrollBar()->maximum());
    }
}

void Viewer::scrollDown()
{
    if (verticalScrollBar()->sliderPosition() == verticalScrollBar()->maximum()) {
        if (continuousScroll) {
            shouldOpenNext = true;
            emit openNextComic();
        } else {
            next();
        }
    } else {
        int currentPos = verticalScrollBar()->sliderPosition();
        verticalScroller->setDuration(animationDuration());
        verticalScroller->setStartValue(currentPos);
        verticalScroller->setEndValue(nextPos);

        verticalScroller->start();

        emit backgroundChanges();
    }
}

void Viewer::scrollUp()
{
    if (verticalScrollBar()->sliderPosition() == verticalScrollBar()->minimum()) {
        if (continuousScroll) {
            shouldOpenPrevious = true;
            emit openPreviousComic();
        } else {
            prev();
        }
    } else {
        int currentPos = verticalScrollBar()->sliderPosition();
        verticalScroller->setDuration(animationDuration());
        verticalScroller->setStartValue(currentPos);
        verticalScroller->setEndValue(nextPos);

        verticalScroller->start();

        emit backgroundChanges();
    }
}

void Viewer::scrollForward()
{
    nextPos = verticalScrollBar()->sliderPosition() + verticalScrollStep();
    scrollDown();
}

void Viewer::scrollBackward()
{
    nextPos = verticalScrollBar()->sliderPosition() - verticalScrollStep();
    scrollUp();
}

void Viewer::scrollForwardHorizontalFirst()
{
    if (!doubleMangaPage) {
        scrollZigzag(RIGHT, DOWN, true); // right->right->lower left->right->...->next page
    } else {
        scrollZigzag(LEFT, DOWN, true); // left->left->lower right->left->...->next page
    }
}

void Viewer::scrollBackwardHorizontalFirst()
{
    if (!doubleMangaPage) {
        scrollZigzag(LEFT, UP, false); // left->left->upper right->left->...->prev page
    } else {
        scrollZigzag(RIGHT, UP, false); // right->right->upper left->right->...->prev page
    }
}

void Viewer::scrollForwardVerticalFirst()
{
    if (!doubleMangaPage) {
        scrollZigzag(DOWN, RIGHT, true); // down->down->upper right->down->...->next page
    } else {
        scrollZigzag(DOWN, LEFT, true); // down->down->upper left->down->...->next page
    }
}

void Viewer::scrollBackwardVerticalFirst()
{
    if (!doubleMangaPage) {
        scrollZigzag(UP, LEFT, false); // up->up->lower left->up->...->prev page
    } else {
        scrollZigzag(UP, RIGHT, false); // up->up->lower right->up->...->prev page
    }
}

static constexpr auto relativeScrollStep = 0.80;

int Viewer::verticalScrollStep() const
{
    return static_cast<int>(height() * relativeScrollStep);
}

int Viewer::horizontalScrollStep() const
{
    return static_cast<int>(width() * relativeScrollStep);
}

bool Viewer::isEdge(scrollDirection d)
{
    if (d == UP)
        return verticalScrollBar()->sliderPosition() == verticalScrollBar()->minimum();
    else if (d == DOWN)
        return verticalScrollBar()->sliderPosition() == verticalScrollBar()->maximum();
    else if (d == LEFT)
        return horizontalScrollBar()->sliderPosition() == horizontalScrollBar()->minimum();
    else // d == RIGHT
        return horizontalScrollBar()->sliderPosition() == horizontalScrollBar()->maximum();
}

void Viewer::scrollZigzag(scrollDirection d1, scrollDirection d2, bool forward)
{
    if (!isEdge(d1)) {
        if (d1 == UP)
            scrollTo(horizontalScrollBar()->sliderPosition(),
                     verticalScrollBar()->sliderPosition() - verticalScrollStep());
        else if (d1 == DOWN)
            scrollTo(horizontalScrollBar()->sliderPosition(),
                     verticalScrollBar()->sliderPosition() + verticalScrollStep());
        else if (d1 == LEFT)
            scrollTo(horizontalScrollBar()->sliderPosition() - horizontalScrollStep(),
                     verticalScrollBar()->sliderPosition());
        else // d1 == RIGHT
            scrollTo(horizontalScrollBar()->sliderPosition() + horizontalScrollStep(),
                     verticalScrollBar()->sliderPosition());
    } else if (!isEdge(d2)) {
        int x = 0;
        int y = 0;

        if (d1 == UP)
            y = verticalScrollBar()->maximum();
        else if (d1 == DOWN)
            y = verticalScrollBar()->minimum();
        else if (d1 == LEFT)
            x = horizontalScrollBar()->maximum();
        else // d1 == RIGHT
            x = horizontalScrollBar()->minimum();

        if (d2 == UP)
            y = std::max(verticalScrollBar()->sliderPosition() - verticalScrollStep(), verticalScrollBar()->minimum());
        else if (d2 == DOWN)
            y = std::min(verticalScrollBar()->sliderPosition() + verticalScrollStep(), verticalScrollBar()->maximum());
        else if (d2 == LEFT)
            x = std::max(horizontalScrollBar()->sliderPosition() - horizontalScrollStep(), horizontalScrollBar()->minimum());
        else // d2 == RIGHT
            x = std::min(horizontalScrollBar()->sliderPosition() + horizontalScrollStep(), horizontalScrollBar()->maximum());

        scrollTo(x, y);
    } else {
        // next or prev page's corner
        int savedPageNumber = getCurrentPageNumber();

        if (forward)
            next();
        else
            prev();

        if (savedPageNumber != getCurrentPageNumber()) {
            if (d1 == LEFT || d2 == LEFT)
                horizontalScrollBar()->setSliderPosition(horizontalScrollBar()->maximum());
            else
                horizontalScrollBar()->setSliderPosition(horizontalScrollBar()->minimum());
            emit backgroundChanges();
        }
    }
}

void Viewer::scrollTo(int x, int y)
{
    if (groupScroller->state() == QAbstractAnimation::Running)
        return;
    horizontalScroller->setDuration(animationDuration());
    horizontalScroller->setStartValue(horizontalScrollBar()->sliderPosition());
    horizontalScroller->setEndValue(x);
    verticalScroller->setDuration(animationDuration());
    verticalScroller->setStartValue(verticalScrollBar()->sliderPosition());
    verticalScroller->setEndValue(y);
    groupScroller->start();
    emit backgroundChanges();
}

int Viewer::animationDuration() const
{
    if (Configuration::getConfiguration().getDisableScrollAnimation()) {
        return 0;
    } else {
        return 250;
    }
}

void Viewer::moveView(Qt::Key directionKey)
{
    QKeyEvent event(QEvent::KeyPress, directionKey, Qt::NoModifier);
    QAbstractScrollArea::keyPressEvent(&event);
    emit backgroundChanges();
}

void Viewer::animateScroll(QPropertyAnimation &scroller, const QScrollBar &scrollBar, int delta)
{
    int deltaNotFinished = 0;
    if (scroller.state() == QAbstractAnimation::Running) {
        deltaNotFinished = scroller.startValue().toInt() - scroller.endValue().toInt();
        scroller.stop();
    }

    const int currentPos = scrollBar.sliderPosition();
    scroller.setDuration(animationDuration());
    scroller.setStartValue(currentPos);
    scroller.setEndValue(currentPos - delta - deltaNotFinished);

    scroller.start();
}

void Viewer::wheelEvent(QWheelEvent *event)
{
    // Scrolling a zoomed page moves the page under the rectangle; the rectangle
    // is stored relative to the page, so it follows and stays valid. In
    // continuous scroll the rectangle lives in viewport pixels with no page to
    // hold on to, so scrolling has to drop it.
    if (ocrMode && continuousScroll) {
        cancelOcrSelection();
    }

    if (!render->hasLoadedComic()) {
        return;
    }

    // Check the modifier before choosing the regular mouse/trackpad scroll path so
    // high-resolution devices with pixelDelta (notably on macOS) zoom as well. Qt maps
    // ControlModifier to Command on macOS unless the application opts out of that mapping.
    if (event->modifiers() == Qt::ControlModifier && event->angleDelta().y() != 0) {
        wheelEventZoom(event);
        return;
    }

    wheelZoomAccumulator = 0;

    if (!event->pixelDelta().isNull()) {
        wheelEventTrackpad(event);
    } else {
        wheelEventMouse(event);
    }
}

void Viewer::wheelEventZoom(QWheelEvent *event)
{
    static constexpr int wheelStep = 120;
    static constexpr int zoomStep = 10;
    static constexpr qint64 accumulatorResetMs = 400;
    static constexpr int hudTimeoutMs = 500;

    horizontalScroller->stop();
    verticalScroller->stop();
    wheelStop = false;

    if (!wheelZoomTimer.isValid() || wheelZoomTimer.elapsed() > accumulatorResetMs) {
        wheelZoomAccumulator = 0;
    }
    wheelZoomTimer.restart();

    wheelZoomAccumulator += event->angleDelta().y();
    const int steps = wheelZoomAccumulator / wheelStep;
    wheelZoomAccumulator -= steps * wheelStep;

    if (steps != 0) {
        captureZoomAnchor();
        if (applyZoomAtAnchor(getZoomFactor() + steps * zoomStep)) {
            zoomHudHideTimer->start(hudTimeoutMs);
        }
    }

    event->accept();
}

void Viewer::wheelEventMouse(QWheelEvent *event)
{
    auto delta = event->angleDelta();

    if (delta.x() != 0) {
        animateScroll(*horizontalScroller, *horizontalScrollBar(), delta.x());
        return;
    }

    if (continuousScroll) {
        animateScroll(*verticalScroller, *verticalScrollBar(), delta.y());
        return;
    }

    // The preview is a live slice, not the frozen editing canvas: W90 keeps it
    // turning slices like the sliced page. Only the frozen page holds the wheel.
    const bool cutHoldsThePage = webtoonLineCutActive && !webtoonCutPreview && Configuration::getConfiguration().getWebtoonCutWheelScrollsOnly();
    auto turnPageOnScroll = !Configuration::getConfiguration().getDoNotTurnPageOnScroll() && !cutHoldsThePage;
    auto getUseSingleScrollStepToTurnPage = Configuration::getConfiguration().getUseSingleScrollStepToTurnPage();

    if ((delta.y() < 0) && (verticalScrollBar()->sliderPosition() == verticalScrollBar()->maximum()) && turnPageOnScroll) {
        if (wheelStop || getUseSingleScrollStepToTurnPage || verticalScrollBar()->maximum() == verticalScrollBar()->minimum()) {
            if (getMovement(event) == Forward) {
                turnPageOrSlice(1);
                verticalScroller->stop();
                event->accept();
                wheelStop = false;
            }
            return;
        } else
            wheelStop = true;
    } else {
        if ((delta.y() > 0) && (verticalScrollBar()->sliderPosition() == verticalScrollBar()->minimum()) && turnPageOnScroll) {
            if (wheelStop || getUseSingleScrollStepToTurnPage || verticalScrollBar()->maximum() == verticalScrollBar()->minimum()) {
                if (getMovement(event) == Backward) {
                    turnPageOrSlice(-1);
                    verticalScroller->stop();
                    event->accept();
                    wheelStop = false;
                }
                return;
            } else
                wheelStop = true;
        }
    }

    animateScroll(*verticalScroller, *verticalScrollBar(), delta.y());
}

void Viewer::wheelEventTrackpad(QWheelEvent *event)
{
    auto delta = event->pixelDelta();

    // Treat pixel-based scrolling as direct manipulation, not as an animation target.
    horizontalScroller->stop();
    verticalScroller->stop();

    // Apply delta to horizontal scrollbar
    if (delta.x() != 0) {
        int newHorizontalValue = horizontalScrollBar()->value() - delta.x();
        horizontalScrollBar()->setValue(newHorizontalValue);
    }

    // Apply delta to vertical scrollbar
    if (delta.y() != 0) {
        int newVerticalValue = verticalScrollBar()->value() - delta.y();
        verticalScrollBar()->setValue(newVerticalValue);
    }

    if (continuousScroll) {
        return;
    }

    const bool cutHoldsThePage = webtoonLineCutActive && !webtoonCutPreview && Configuration::getConfiguration().getWebtoonCutWheelScrollsOnly();
    auto turnPageOnScroll = !Configuration::getConfiguration().getDoNotTurnPageOnScroll() && !cutHoldsThePage;
    auto getUseSingleScrollStepToTurnPage = Configuration::getConfiguration().getUseSingleScrollStepToTurnPage();

    if ((delta.y() < 0) && (verticalScrollBar()->sliderPosition() == verticalScrollBar()->maximum()) && turnPageOnScroll) {
        if (wheelStop || getUseSingleScrollStepToTurnPage || verticalScrollBar()->maximum() == verticalScrollBar()->minimum()) {
            if (getMovement(event) == Forward) {
                turnPageOrSlice(1);
                event->accept();
                wheelStop = false;
            }
            return;
        } else {
            wheelStop = true;
        }
    } else {
        if ((delta.y() > 0) && (verticalScrollBar()->sliderPosition() == verticalScrollBar()->minimum()) && turnPageOnScroll) {
            if (wheelStop || getUseSingleScrollStepToTurnPage || verticalScrollBar()->maximum() == verticalScrollBar()->minimum()) {
                if (getMovement(event) == Backward) {
                    turnPageOrSlice(-1);
                    event->accept();
                    wheelStop = false;
                }
                return;
            } else {
                wheelStop = true;
            }
        }
    }
}

void Viewer::resizeEvent(QResizeEvent *event)
{
    QScrollArea::resizeEvent(event);

    if (continuousScroll) {
        continuousViewModel->setViewportSize(viewport()->width(), viewport()->height());
        if (webtoonOriginalStripShown()) {
            if (webtoonCutWholePage) {
                // The cut's page is measured against the window: a resize keeps
                // the original page fitted (the model keeps the centre it was on).
                applyWebtoonCutWholePageScale();
            }
            updateWebtoonWholePageOverlays();
        }
    }

    // Everything else moves at once; only the page image waits for the geometry to settle,
    // so dragging the history splitter does not resample the page on every mouse move.
    updateContentSize(true);
    resizePreviewFinishTimer->start();
    goToFlow->updateSize();
    goToFlow->move((width() - goToFlow->width()) / 2, height() - goToFlow->height());
    informationLabel->updatePosition();
    if (notePanel != nullptr && notePanel->isVisible()) {
        // A manual place is clamped; the default one follows the page, whose
        // bottom and top moved with the reader.
        placeNote();
    }
    if (webtoonToolPanel != nullptr && webtoonToolPanel->isVisible()) {
        // The window keeps a fraction of the reader and follows a resize itself;
        // only the pixels of the old size have to be clamped when the reader is
        // smaller than the window.
        webtoonToolPanel->clampToParent();
    }
    // page-edit: the removal badge is placed as a fraction of the viewport, so a
    // resize has to lay it out again.
    updateMarkBadge();
}

QPixmap Viewer::pixmap() const
{
    if (continuousScroll && continuousViewModel->numPages() > 0) {
        // Render's page buffer does not follow the scroll position.
        const QImage *img = continuousPageProvider->image(continuousViewModel->readingProgressPage());
        return img && !img->isNull() ? QPixmap::fromImage(*img) : QPixmap();
    }

    if (currentPage != nullptr && !currentPage->isNull())
        return *currentPage;

    return content->pixmap();
}

QByteArray Viewer::rawPage(int page) const
{
    return render->getRawPage(page);
}

// compare-dupl: `content` is the label the page pixmap is set on, and updateContentSize()
// resizes it to the page: its rectangle is the page as it is drawn.
QWidget *Viewer::pageWidget() const
{
    return content;
}

QList<int> Viewer::currentRenderedPages() const
{
    if (continuousScroll && continuousViewModel->numPages() > 0)
        return { continuousViewModel->readingProgressPage() };

    return currentVisiblePages();
}

QList<int> Viewer::currentVisiblePages() const
{
    QList<int> pages;

    if (continuousScroll && continuousViewModel->numPages() > 0) {
        int firstPage = continuousViewModel->pageAtY(continuousViewModel->scrollY());
        int lastPage = continuousViewModel->pageAtY(continuousViewModel->scrollY() + viewport()->height() - 1);
        firstPage = qBound(0, firstPage, continuousViewModel->numPages() - 1);
        lastPage = qBound(0, lastPage, continuousViewModel->numPages() - 1);
        for (int page = firstPage; page <= lastPage; ++page) {
            pages << page;
        }
        return pages;
    }

    const int currentPage = render->getIndex();
    pages << currentPage;

    if (doublePage && render->currentPageIsDoublePage() && currentPage + 1 < static_cast<int>(render->numPages()))
        pages << currentPage + 1;

    return pages;
}

namespace {
// The magnifier edge easing pushes the loupe's sampled center outward toward the viewport
// edges so edge content is reachable with less cursor travel. Crucially the push is bounded
// by the loupe's own half-size, which (a) keeps the cursor's true point inside the loupe
// view and (b) scales the effect with loupe size: a minimum-size loupe is nearly linear, a
// large one eases strongly.

// Fraction of the half-axis at which the easing reaches full displacement. Smaller = the
// effect ramps in sooner and saturates before the cursor reaches the edge, so edge content
// is reachable well before the pointer is jammed against the border; beyond this the loupe
// is already at full reach (still capped at the loupe half-size, so the cursor point stays
// in view). 1.0 would only reach full push exactly at the edge.
constexpr double edgeReach = 0.4;

// Overall strength of the push, as a fraction of the loupe half-extent (its natural cap). 1.0
// pushes the sampled center by up to a full half-loupe at the edge; lower values keep the
// content swim gentler so it tracks the cursor more closely. The cursor's point stays in view
// for any value in (0, 1].
constexpr double edgeStrength = 0.3;

// Smoothstep ramp: 0 at the viewport center (1:1 there, and zero slope so it stays linear
// near the middle), rising to 1 by edgeReach (and held there to the edge). Multiplied by the
// loupe half-extent to give the outward displacement.
double edgeRamp(double u) // u = |normalized cursor offset from center|, in [0, 1]
{
    u = qBound(0.0, u / edgeReach, 1.0);
    return u * u * (3.0 - 2.0 * u);
}

// The edge easing is canceled on an axis only once the page is letterboxed by at least this
// fraction of its own size on that axis. Below it — a thin margin, an exact fit, or a page
// that overflows the viewport — the curve still applies, so the effect stays visible for
// pages that nearly fill the view instead of vanishing the instant the page is a hair smaller
// than the viewport. Above it the background beside the page is wide enough that easing would
// mostly reveal that background, so the axis is left at 1:1.
constexpr double minLetterboxFraction = 0.10;
}

QPoint Viewer::easeViewerPos(const QPoint &viewerPos, const QSize &glassSize, bool circular) const
{
    if (!magnifierEdgeEase) {
        return viewerPos;
    }
    // Reference frame = the viewport (the visible scroll region the page is drawn in), not the
    // top-level window. The window includes the toolbar/chrome, whose height inflates the
    // frame well beyond the page and pushes the "center" off, so the loupe eases too hard. In
    // fullscreen the viewport already fills the screen, so this matches the old behavior there.
    const double vpW = viewport()->width();
    const double vpH = viewport()->height();
    if (vpW <= 1.0 || vpH <= 1.0) {
        return viewerPos;
    }

    // Normalized cursor offset from the viewport center, per axis in [-1, 1].
    const double tx = qBound(-1.0, (viewerPos.x() - vpW / 2.0) / (vpW / 2.0), 1.0);
    const double ty = qBound(-1.0, (viewerPos.y() - vpH / 2.0) / (vpH / 2.0), 1.0);

    // Easing helps on an axis where there is off-page content to bring toward the cursor. A page
    // that overflows the viewport always qualifies; a letterboxed page qualifies until the
    // margin beside it grows large enough that easing would mostly reveal background. Cancel the
    // curve on an axis only once the letterbox reaches minLetterboxFraction of the page's size on
    // that axis, so a page that nearly fills the viewport (thin margin or exact fit) still eases
    // instead of dropping the effect the instant the page is a hair smaller than the view.
    bool easeX = true;
    bool easeY = true;
    if (const QWidget *w = widget()) {
        double pageW = w->width();
        const double pageH = w->height();
        if (continuousScroll && w == continuousWidget && continuousViewModel != nullptr) {
            // The continuous widget fills the viewport width with each page centered inside it,
            // so the page under the cursor — not the widget — is the horizontal extent. The
            // document is contiguous vertically, so the widget height is the vertical extent.
            const int cwY = viewerPos.y() + verticalScrollBar()->sliderPosition();
            const int idx = qBound(0, continuousViewModel->pageAtY(cwY), continuousViewModel->numPages() - 1);
            pageW = continuousViewModel->scaledPageSize(idx).width();
        }
        // Letterbox = how far the viewport exceeds the page on the axis; keep easing until it
        // reaches minLetterboxFraction of the page dimension (overflow and exact fit stay on the
        // "ease" side).
        easeX = (vpW - pageW) < minLetterboxFraction * pageW;
        easeY = (vpH - pageH) < minLetterboxFraction * pageH;
    }

    // Outward displacement, capped per axis at the loupe half-extent (the loupe's "reach") and
    // scaled by edgeStrength. The cap is what guarantees the cursor's point never leaves the
    // loupe view, and what makes a small loupe nearly linear while a large loupe eases hard.
    double dx = easeX ? edgeStrength * (glassSize.width() / 2.0) * edgeRamp(qAbs(tx)) * (tx < 0.0 ? -1.0 : 1.0) : 0.0;
    double dy = easeY ? edgeStrength * (glassSize.height() / 2.0) * edgeRamp(qAbs(ty)) * (ty < 0.0 ? -1.0 : 1.0) : 0.0;

    if (circular) {
        // A round loupe's limit is radial (Pythagorean): the displacement vector may not
        // exceed the radius, rather than being capped independently on each axis.
        const double radius = qMax(glassSize.width(), glassSize.height()) / 2.0;
        const double mag = std::sqrt(dx * dx + dy * dy);
        if (mag > radius && mag > 0.0) {
            dx *= radius / mag;
            dy *= radius / mag;
        }
    }

    // The displacement is a translation, so add it back in the caller's (viewport) frame.
    return QPoint(qRound(viewerPos.x() + dx), qRound(viewerPos.y() + dy));
}

QImage Viewer::grabMagnifiedRegion(const QPoint &viewerPos, const QSize &glassSize, float zoomLevel) const
{
    // viewerPos is expected already eased (see MagnifyingGlass::updateImage / easeViewerPos):
    // this samples the loupe's *content*, which swims a little toward the edge relative to the
    // loupe widget (which itself follows the cursor).
    const int glassW = glassSize.width();
    const int glassH = glassSize.height();
    const int zoomW = static_cast<int>(glassW * zoomLevel);
    const int zoomH = static_cast<int>(glassH * zoomLevel);
    const QColor bgColor = Configuration::getConfiguration().getBackgroundColor(theme.viewer.defaultBackgroundColor);

    if (continuousScroll) {
        // --- continuous mode ---
        // map viewer coords to continuousWidget coords
        const int scrollPos = verticalScrollBar()->sliderPosition();
        const int cwX = viewerPos.x();
        const int cwY = viewerPos.y() + scrollPos;
        const int widgetW = continuousWidget->width();

        // use the page under the cursor to derive source-to-widget scale factors,
        // so the result image is sized at source resolution (like single-page mode)
        int centerPageIdx = continuousViewModel->pageAtY(cwY);
        centerPageIdx = qBound(0, centerPageIdx, continuousViewModel->numPages() - 1);
        const QImage *centerImg = continuousPageProvider->image(centerPageIdx);
        const QSize centerScaledSize = continuousViewModel->scaledPageSize(centerPageIdx);

        float wFactor = 1.0f, hFactor = 1.0f;
        if (centerImg && !centerImg->isNull() && !centerScaledSize.isEmpty()) {
            wFactor = static_cast<float>(centerImg->width()) / centerScaledSize.width();
            hFactor = static_cast<float>(centerImg->height()) / centerScaledSize.height();
        }

        // result image sized in source-resolution pixels (full quality)
        const int resultW = static_cast<int>(zoomW * wFactor);
        const int resultH = static_cast<int>(zoomH * hFactor);

        QImage result(resultW, resultH, QImage::Format_RGB32);
        result.fill(bgColor);

        // zoom region in widget coordinates (centered on cursor)
        const int regionLeft = cwX - zoomW / 2;
        const int regionTop = cwY - zoomH / 2;
        const int regionRight = regionLeft + zoomW;
        const int regionBottom = regionTop + zoomH;

        // find which pages overlap the zoom region
        int firstPage = continuousViewModel->pageAtY(regionTop);
        int lastPage = continuousViewModel->pageAtY(regionBottom);
        firstPage = qBound(0, firstPage, continuousViewModel->numPages() - 1);
        lastPage = qBound(0, lastPage, continuousViewModel->numPages() - 1);

        QPainter painter(&result);
        for (int i = firstPage; i <= lastPage; ++i) {
            const QImage *srcImg = continuousPageProvider->image(i);
            if (!srcImg || srcImg->isNull()) {
                continue;
            }

            const QSize scaledSize = continuousViewModel->scaledPageSize(i);
            const int pageY = continuousViewModel->yPositionForPage(i);
            int pageX = (widgetW - scaledSize.width()) / 2;
            if (pageX < 0) {
                pageX = 0;
            }

            // intersection of zoom region and page rect (widget coords)
            const int isectLeft = qMax(regionLeft, pageX);
            const int isectTop = qMax(regionTop, pageY);
            const int isectRight = qMin(regionRight, pageX + scaledSize.width());
            const int isectBottom = qMin(regionBottom, pageY + scaledSize.height());

            if (isectLeft >= isectRight || isectTop >= isectBottom) {
                continue;
            }

            // map intersection to source image coordinates (full resolution crop)
            const float pageScaleX = static_cast<float>(srcImg->width()) / scaledSize.width();
            const float pageScaleY = static_cast<float>(srcImg->height()) / scaledSize.height();

            const int srcX = static_cast<int>((isectLeft - pageX) * pageScaleX);
            const int srcY = static_cast<int>((isectTop - pageY) * pageScaleY);
            const int srcW = static_cast<int>((isectRight - isectLeft) * pageScaleX);
            const int srcH = static_cast<int>((isectBottom - isectTop) * pageScaleY);

            // destination in result image (source-resolution coordinates)
            const int dstX = static_cast<int>((isectLeft - regionLeft) * wFactor);
            const int dstY = static_cast<int>((isectTop - regionTop) * hFactor);
            const int dstW = static_cast<int>((isectRight - isectLeft) * wFactor);
            const int dstH = static_cast<int>((isectBottom - isectTop) * hFactor);

            QImage cropped = srcImg->copy(srcX, srcY, srcW, srcH);
            if (cropped.size() != QSize(dstW, dstH)) {
                cropped = cropped.scaled(dstW, dstH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            }
            painter.drawImage(dstX, dstY, cropped);
        }

        return result;
    }

    // --- single-page mode ---
    const QPixmap sourceImage = currentPage != nullptr ? *currentPage : QPixmap();
    if (sourceImage.isNull()) {
        QImage result(zoomW, zoomH, QImage::Format_RGB32);
        result.setDevicePixelRatio(devicePixelRatioF());
        result.fill(bgColor);
        return result;
    }

    const int iWidth = sourceImage.width();
    const int iHeight = sourceImage.height();
    const float wFactor = static_cast<float>(iWidth) / widget()->width();
    const float hFactor = static_cast<float>(iHeight) / widget()->height();
    const int zoomWScaled = static_cast<int>(zoomW * wFactor);
    const int zoomHScaled = static_cast<int>(zoomH * hFactor);

    const int scrollPos = verticalScrollBar()->sliderPosition();
    int xp, yp;
    if (verticalScrollBar()->minimum() == verticalScrollBar()->maximum()) {
        xp = static_cast<int>(((viewerPos.x() - widget()->pos().x()) * wFactor) - zoomWScaled / 2);
        yp = static_cast<int>((viewerPos.y() - widget()->pos().y() + scrollPos) * hFactor - zoomHScaled / 2);
    } else {
        xp = static_cast<int>(((viewerPos.x() - widget()->pos().x()) * wFactor) - zoomWScaled / 2);
        yp = static_cast<int>((viewerPos.y() + scrollPos) * hFactor - zoomHScaled / 2);
    }

    // Keep the unclipped crop origin so the fold also aligns in padded edge crops.
    const QPoint cropOrigin(xp, yp);
    const auto addFoldShadow = [&](QImage &image) {
        if (!currentPageHasDoublePageSeam || !Configuration::getConfiguration().getDoublePageShadow()) {
            return;
        }
        QPainter painter(&image);
        painter.setClipRect(image.rect());
        painter.translate(-cropOrigin.x(), -cropOrigin.y());
        painter.scale(wFactor, hFactor);
        drawBookFoldShadow(painter, QRectF(QPointF(0, 0), content->size()), doublePageSeamRatio, doublePageSeamOrientation);
    };

    int xOffset = 0, yOffset = 0;
    int zw = zoomWScaled, zh = zoomHScaled;
    bool outImage = false;
    if (xp < 0) {
        xOffset = -xp;
        xp = 0;
        zw -= xOffset;
        outImage = true;
    }
    if (yp < 0) {
        yOffset = -yp;
        yp = 0;
        zh -= yOffset;
        outImage = true;
    }
    if (xp + zoomWScaled >= iWidth) {
        zw -= xp + zw - iWidth;
        outImage = true;
    }
    if (yp + zoomHScaled >= iHeight) {
        zh -= yp + zh - iHeight;
        outImage = true;
    }

    if (outImage) {
        // The magnified image is kept at source resolution (device pixel ratio 1),
        // matching the in-bounds path below. Do NOT set a >1 device pixel ratio here:
        // a QPainter draws in logical coordinates, so painting the DPR-1 source crop
        // onto a DPR>1 image would scale the content up by the ratio (and clip it),
        // producing a sudden magnification jump at the image edges on HiDPI displays.
        QImage img(zoomWScaled, zoomHScaled, QImage::Format_RGB32);
        img.fill(bgColor);
        if (zw > 0 && zh > 0) {
            QPainter painter(&img);
            painter.drawPixmap(xOffset, yOffset, sourceImage.copy(xp, yp, zw, zh));
        }
        addFoldShadow(img);
        return img;
    }

    QImage image = sourceImage.copy(xp, yp, zoomWScaled, zoomHScaled).toImage();
    addFoldShadow(image);
    return image;
}

void Viewer::magnifyingGlassSwitch()
{
    magnifyingGlassShown ? hideMagnifyingGlass() : showMagnifyingGlass();
}

void Viewer::showMagnifyingGlass()
{
    if (render->hasLoadedComic()) {
        // The loupe is a child of this viewer, so the cursor is mapped to it and not to the
        // widget that happens to hold the pane.
        QPoint p = mapFromGlobal(cursor().pos());
        moveMagnifyingGlassTo(p);
    }
}

void Viewer::placeMagnifyingGlass(const QPoint &point)
{
    if (!render->hasLoadedComic()) {
        return;
    }

    magnifierPoint = point;
    if (!magnifyingGlassShown) {
        mglass->show();
        setMagnifyingGlassShown(true);
    }
    mglass->updateImage(point.x(), point.y());
}

void Viewer::moveMagnifyingGlassTo(const QPoint &point)
{
    placeMagnifyingGlass(point);
    emit magnifyingGlassMoved(point);
}

QRect Viewer::pageContentRect() const
{
    // A comparison pane always shows a single page, and in that mode the content label is the
    // scroll area's widget. In continuous scroll the widget is a different one, so no page
    // rectangle is reported and the caller falls back to the viewport.
    if (content == nullptr || widget() != content || content->size().isEmpty())
        return { };
    return QRect(content->mapTo(this, QPoint(0, 0)), content->size());
}

QRect Viewer::visiblePageRect() const
{
    const QRect page = pageContentRect();
    if (page.isEmpty() || viewport() == nullptr)
        return { };
    const QRect viewportRect(viewport()->mapTo(this, QPoint(0, 0)), viewport()->size());
    return page.intersected(viewportRect);
}

void Viewer::hideMagnifyingGlass()
{
    mglass->hide();
    setMagnifyingGlassShown(false);
}

void Viewer::setMagnifyingGlassShown(bool shown)
{
    if (magnifyingGlassShown != shown) {
        magnifyingGlassShown = shown;
        emit magnifyingGlassVisibilityChanged(magnifyingGlassShown);
    }
}

void Viewer::informationSwitch()
{
    informationLabel->updatePosition();
    information ? informationLabel->hide() : informationLabel->show();
    // informationLabel->move(QPoint((width()-informationLabel->width())/2,0));
    information = !information;
    Configuration::getConfiguration().setShowInformation(information);
    // TODO it shouldn't be neccesary
    informationLabel->adjustSize();
    informationLabel->update();
}

void Viewer::updateInformation()
{
    if (render->hasLoadedComic()) {
        QString pagesInformation;
        if (continuousScroll && continuousViewModel->numPages() > 0) {
            const int page = continuousViewModel->readingProgressPage();
            if (previewCut && render != nullptr && render->hasVisiblePages()) {
                const int number = render->visiblePageNumber(page);
                pagesInformation = QString::number(number >= 0 ? number + 1 : 0) + "/" +
                        QString::number(render->visiblePageCount()) + " (" + QString::number(render->numPages()) + ")";
            } else {
                pagesInformation = QString::number(page + 1) + "/" + QString::number(continuousViewModel->numPages());
            }
        } else {
            pagesInformation = render->getCurrentPagesInformation();
        }

        // The page's own file name, under the number. The archive or folder
        // named it when it was loaded; the view never lists the source again.
        // A joined spread is two files on one picture, and a double page is
        // two pages, so both are named.
        const auto baseName = [](const QString &name) {
            QString normalized = name;
            normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
            return normalized.section(QLatin1Char('/'), -1);
        };
        const int page = getCurrentPageNumber();
        QString fileInformation = baseName(render->pageFileName(page));
        // The second page is named only when it is really on screen: a double
        // page, or a spread joined in single page mode. The page index alone
        // would name the next page of an ordinary single page view.
        const bool pairOnScreen = !continuousScroll && ((doublePage && render->currentPageIsDoublePage()) || render->currentPairIsJoinedSpread());
        if (pairOnScreen && page + 1 < numPages()) {
            const QString second = baseName(render->pageFileName(page + 1));
            if (!second.isEmpty() && second != fileInformation) {
                fileInformation += QStringLiteral(" + ") + second;
            }
        }

        auto displayTime = Configuration::getConfiguration().getShowTimeInInformation();
        if (displayTime) {
            informationLabel->setText(pagesInformation + " - " + QTime::currentTime().toString("HH:mm"));
        } else {
            informationLabel->setText(pagesInformation);
        }
        informationLabel->setFileText(fileInformation);

        informationLabel->adjustSize();
        informationLabel->update(); // TODO it shouldn't be neccesary
        informationLabel->updatePosition();

        // The panel names the page on screen, and a page turn changes that name.
        // A page change always comes with an information update, so the location
        // line follows here instead of at every call site.
        updateWebtoonPanel();
        // Continuous scroll moves the reading page without a Render page change;
        // the paged reader already emits currentPageChanged from Render.
        if (continuousScroll) {
            emit currentPageChanged(getCurrentPageNumber());
        }
    }
}

void Viewer::goToFlowSwitch()
{
    goToFlow->isVisible() ? animateHideGoToFlow() : showGoToFlow();
}

void Viewer::translatorSwitch()
{
    translator->isVisible() ? animateHideTranslator() : animateShowTranslator();
}

bool Viewer::translatorIsVisible() const
{
    return translator->isVisible();
}

bool Viewer::goToFlowIsVisible() const
{
    return goToFlow->isVisible();
}

int Viewer::flowPageNumber()
{
    if (render != nullptr && render->isWebtoonActive()) {
        // A sliced page can join two files: the flow names the page the slice
        // starts on, which is the earlier one, so its card is where the reader
        // entered the drawing.
        const QVector<Webtoon::Slice> bands = currentWebtoonBands();
        if (!bands.isEmpty()) {
            return bands.first().sourcePage;
        }
    }
    return getCurrentPageNumber();
}

void Viewer::updateWebtoonFlowPages()
{
    if (goToFlow == nullptr || render == nullptr) {
        return;
    }
    const bool sliced = render->isWebtoonActive();
    goToFlow->setVirtualPage(sliced ? currentVirtualPage() + 1 : 0, sliced ? virtualPageCount() : 0, sliced);
}

void Viewer::showGoToFlow()
{
    if (render->hasLoadedComic()) {
        animateShowGoToFlow();
    }
}

void Viewer::animateShowGoToFlow()
{
    // The manual cut owns the pointer: the flow would cover the frozen page and
    // take the clicks meant for its lines. The panel and the go-to window still
    // jump while it is open.
    if (webtoonLineCutActive) {
        return;
    }
    if (goToFlow->usesNativeRhiWindow()) {
        if (goToFlow->isHidden()) {
            showGoToFlowAnimation->stop();
            goToFlow->move((width() - goToFlow->width()) / 2, height() - goToFlow->height());
            goToFlow->setPageNumber(flowPageNumber());
            goToFlow->centerSlide(flowPageNumber());
            goToFlow->show();
            goToFlow->setFocus(Qt::OtherFocusReason);
            moveCursoToGoToFlow();
            updateWebtoonFlowPages();
            emit goToFlowVisibilityChanged(true);
        }
        return;
    }

    if (goToFlow->isHidden() && showGoToFlowAnimation->state() != QPropertyAnimation::Running) {
        disconnect(showGoToFlowAnimation, &QAbstractAnimation::finished, goToFlow, &QWidget::hide);
        connect(showGoToFlowAnimation, &QAbstractAnimation::finished, this, &Viewer::moveCursoToGoToFlow);
        showGoToFlowAnimation->setStartValue(QPoint((width() - goToFlow->width()) / 2, height() - 10));
        showGoToFlowAnimation->setEndValue(QPoint((width() - goToFlow->width()) / 2, height() - goToFlow->height()));
        showGoToFlowAnimation->start();
        goToFlow->show();
        goToFlow->setPageNumber(flowPageNumber());
        goToFlow->centerSlide(flowPageNumber());
        goToFlow->setFocus(Qt::OtherFocusReason);
        updateWebtoonFlowPages();
        emit goToFlowVisibilityChanged(true);
    }
}

void Viewer::animateHideGoToFlow()
{
    if (goToFlow->usesNativeRhiWindow()) {
        if (goToFlow->isVisible()) {
            showGoToFlowAnimation->stop();
            goToFlow->hide();
            goToFlow->centerSlide(flowPageNumber());
            goToFlow->setPageNumber(flowPageNumber());
            viewport()->update();
            setFocus(Qt::OtherFocusReason);
            emit goToFlowVisibilityChanged(false);
        }
        return;
    }

    if (goToFlow->isVisible() && showGoToFlowAnimation->state() != QPropertyAnimation::Running) {
        connect(showGoToFlowAnimation, &QAbstractAnimation::finished, goToFlow, &QWidget::hide);
        disconnect(showGoToFlowAnimation, &QAbstractAnimation::finished, this, &Viewer::moveCursoToGoToFlow);
        showGoToFlowAnimation->setStartValue(QPoint((width() - goToFlow->width()) / 2, height() - goToFlow->height()));
        showGoToFlowAnimation->setEndValue(QPoint((width() - goToFlow->width()) / 2, height()));
        showGoToFlowAnimation->start();
        goToFlow->centerSlide(flowPageNumber());
        goToFlow->setPageNumber(flowPageNumber());
        this->setFocus(Qt::OtherFocusReason);
        emit goToFlowVisibilityChanged(false);
    }
}

void Viewer::moveCursoToGoToFlow()
{
    if (Configuration::getConfiguration().getDisableShowOnMouseOver()) {
        return;
    }

    // Move cursor to goToFlow widget on show (this avoid hide when mouse is moved)
    int y = goToFlow->pos().y();
    int x1 = goToFlow->pos().x();
    int x2 = x1 + goToFlow->width();
    QPoint cursorPos = mapFromGlobal(cursor().pos());
    int cursorX = cursorPos.x();
    int cursorY = cursorPos.y();

    if (cursorY <= y)
        cursorY = y + 10;
    if (cursorX <= x1)
        cursorX = x1 + 10;
    if (cursorX >= x2)
        cursorX = x2 - 10;
    moveCursorTo(mapToGlobal(QPoint(cursorX, cursorY)));
    hideCursorTimer->stop();
    showCursor();
}

void Viewer::rotateLeft()
{
    render->rotateLeft();
    // Mirror Render's rotation (which it never resets) so the provider decodes
    // at the same angle; continuousRotation stays in lockstep with Render.
    continuousRotation = (continuousRotation == 0) ? 270 : continuousRotation - 90;
    continuousPageProvider->setRotation(continuousRotation);
    if (continuousScroll) {
        continuousWidget->invalidateScaledImageCache();
    }
}
void Viewer::rotateRight()
{
    render->rotateRight();
    continuousRotation = (continuousRotation + 90) % 360;
    continuousPageProvider->setRotation(continuousRotation);
    if (continuousScroll) {
        continuousWidget->invalidateScaledImageCache();
    }
}

// TODO
void Viewer::setBookmark(bool set)
{
    if (!render->hasLoadedComic())
        return;

    const int page = (continuousScroll && continuousViewModel->numPages() > 0)
            ? continuousViewModel->readingProgressPage()
            : static_cast<int>(render->getIndex());
    if (set)
        render->setBookmark(page);
    else
        render->removeBookmark(page);

    emit pageIsBookmark(set);
}

void Viewer::save()
{
    if (render->hasLoadedComic()) {
        // Render's current page lags the scroll position in continuous mode;
        // bring it in line before persisting reading progress.
        syncRenderToContinuousPage();
        render->save();
    }
}

void Viewer::doublePageSwitch()
{
    // page-edit: cut mode marks one page at a time. The action is disabled while
    // it is on, and this keeps a shortcut or an outside call from breaking the
    // constraint.
    if (markMode) {
        return;
    }
    setDoublePageImpl(!doublePage, true);
}

void Viewer::setSpreadJoin(bool enabled)
{
    // page-edit: joining two pages leaves no single page to mark.
    if (markMode) {
        updateSpreadPanel();
        return;
    }
    Configuration::getConfiguration().setSpreadJoin(enabled);
    setSpreadJoinForView(enabled);
    // The menu switch and the panel switch follow every setter, not only the
    // ones the reader drives from the panel.
    emit spreadJoinSettingsChanged();
}

void Viewer::setSpreadJoinForView(bool enabled)
{
    // The comparison keeps the two panes page by page, so it does not join spreads even when
    // the setting says so.
    render->setSpreadJoinEnabled(enabled && !comparisonMode);
    // spread-join: the option covers single page mode too, so the redraw is not
    // limited to double page mode.
    if (!continuousScroll) {
        updatePage();
    }
    // The panel reports the switch, so it has to follow it.
    updateSpreadPanel();
}

void Viewer::setSpreadJoinContinuous(bool enabled)
{
    // page-edit: joining two pages leaves no single page to mark.
    if (markMode) {
        updateSpreadPanel();
        return;
    }
    Configuration &config = Configuration::getConfiguration();
    config.setSpreadJoinContinuous(enabled);
    // The comparison keeps both panes page by page; the configured setting is
    // kept and restored when the comparison closes, like the paged switch.
    render->setSpreadJoinContinuousEnabled(enabled && !comparisonMode);
    updateSpreadPanel();
    emit spreadJoinSettingsChanged();
}

void Viewer::onSpreadOptionsChanged()
{
    // spread-join: the two switches are independent, and changing the overlap
    // limit or the sensitivity only takes effect after a rescan, so the open
    // comic is measured again. applyFeatureSettings() reads both switches, so
    // it also keeps them off while a comparison is open.
    applyFeatureSettings();
    if (spreadScanPanel != nullptr) {
        spreadScanPanel->setSensitivity(Configuration::getConfiguration().getSpreadJoinSensitivity());
    }
    render->refreshSpreadDetection();
    updateSpreadPanel();
    // The panel's switch and the options dialog write the same setting; the menu
    // has to follow either of them.
    emit spreadJoinSettingsChanged();
}

void Viewer::rescanSpreads()
{
    // spread-join: the reader asked for a new measurement. The automatic scan is
    // dropped and measured again; the manual verdicts are theirs and stay.
    render->rescanSpreads();
    updateSpreadPanel();
}

void Viewer::updateSpreadPanel()
{
    if (spreadScanPanel == nullptr) {
        return;
    }

    // The panel shows both automatic join switches whatever reading mode is on
    // screen, and both stay usable when their join is off: they are the way back
    // on. Sync them before any of the early returns below, including the one for
    // a book that is not open. The cut mode locks them: joining is off for its
    // single page, and a click that changed nothing would only lie about it.
    spreadScanPanel->setAutoJoinPaged(Configuration::getConfiguration().getSpreadJoin());
    spreadScanPanel->setAutoJoinContinuous(Configuration::getConfiguration().getSpreadJoinContinuous());
    spreadScanPanel->setAutoJoinSwitchesEnabled(!markMode);

    // Turning both automatic switches off stops the scan; a progress row left
    // from the last report must not stay over the page.
    if (render == nullptr || !render->isSpreadScanActive()) {
        spreadScanPanel->completeProgress();
    }

    if (render == nullptr || !render->hasLoadedComic()) {
        // No comic: do not leave the buttons of the previous book enabled.
        spreadScanPanel->setPairStatus(QString());
        spreadScanPanel->setPairSide(false, false);
        spreadScanPanel->setActionsEnabled(false);
        return;
    }

    // The automatic switch of the mode on screen only gates the automatic
    // verdicts. The manual corrections stay usable while it is off; the
    // cross-page block is then the way to join a pair by hand, with no scan.
    const bool autoOn = continuousScroll ? render->isSpreadJoinContinuousEnabled()
                                         : render->isSpreadJoinEnabled();

    const int pair = render->currentSpreadPair();
    const int total = static_cast<int>(render->numPages());
    if (pair < 0 || pair + 1 >= total) {
        spreadScanPanel->setPairStatus(tr("No pair to edit"));
        spreadScanPanel->setPairSide(false, false);
        spreadScanPanel->setActionsEnabled(false);
        return;
    }

    const QString pages = tr("Pages %1-%2").arg(pair + 1).arg(pair + 2);
    const SpreadJoin::SpreadAnalysis analysis = render->effectiveSpreadAnalysis(pair);
    // The page on screen is one of the two: the buttons say where it goes.
    const bool currentIsFirst = static_cast<int>(render->getIndex()) == pair;
    const bool joined = analysis.continuous;
    const bool currentOnLeft = joined && ((analysis.seamSide == SpreadJoin::SeamSide::AOnLeft) == currentIsFirst);
    // The status spells the side with the actual page number, so a reader who is
    // standing on the second half cannot read it the wrong way round.
    const int leftPage = analysis.seamSide == SpreadJoin::SeamSide::BOnLeft ? pair + 2 : pair + 1;

    const bool manual = render->hasSpreadOverride(pair);
    if (manual && analysis.continuous) {
        spreadScanPanel->setPairStatus(tr("%1: joined by hand (%2 on the left)").arg(pages).arg(leftPage));
    } else if (manual) {
        spreadScanPanel->setPairStatus(tr("%1: not a spread, by hand").arg(pages));
    } else if (!autoOn || !render->isSpreadJoinAllowed()) {
        spreadScanPanel->setPairStatus(tr("%1: automatic joining is off").arg(pages));
        spreadScanPanel->setPairSide(false, false);
        spreadScanPanel->setActionsEnabled(true);
        return;
    } else if (!render->isSpreadPairKnown(pair)) {
        spreadScanPanel->setPairStatus(tr("%1: scanning...").arg(pages));
        spreadScanPanel->setPairSide(false, false);
        spreadScanPanel->setActionsEnabled(true);
        return;
    } else if (render->isSpreadJoinSuspended()) {
        // spread-join: a manual double page offset holds the automatic grouping
        // back. Saying "joined automatically" here while nothing is composed is
        // what made a forced join look broken.
        spreadScanPanel->setPairStatus(tr("%1: manual double-page offset is on").arg(pages));
        spreadScanPanel->setPairSide(currentOnLeft, joined);
        spreadScanPanel->setActionsEnabled(true);
        return;
    } else if (analysis.continuous) {
        spreadScanPanel->setPairStatus(tr("%1: joined automatically (%2 on the left)").arg(pages).arg(leftPage));
    } else if (!analysis.aHasContent || !analysis.bHasContent) {
        // spread-join: no artwork on one inner edge is not the same as "measured
        // and rejected". A scan that lost the middle of a spread looks like this,
        // and the reader has to know that the automatic check found nothing to
        // measure before joining it by hand.
        spreadScanPanel->setPairStatus(tr("%1: no seam to measure (a blank inner edge)").arg(pages));
    } else {
        spreadScanPanel->setPairStatus(tr("%1: not a spread automatically").arg(pages));
    }
    spreadScanPanel->setPairSide(currentOnLeft, joined);
    spreadScanPanel->setActionsEnabled(true);
}

void Viewer::markSpreadPairNotSpread()
{
    if (render == nullptr || !render->hasLoadedComic()) {
        return;
    }
    render->markCurrentPairNotSpread();
    updateSpreadPanel();
}

void Viewer::joinSpreadPairSide(bool currentPageOnLeft)
{
    if (render == nullptr || !render->hasLoadedComic()) {
        return;
    }
    const int pair = render->currentSpreadPair();
    if (pair < 0) {
        return;
    }
    // "This page on the left" is relative to the page on screen: when it is the
    // second half of the pair, it means B on the left.
    const bool currentIsFirst = static_cast<int>(render->getIndex()) == pair;
    const bool aOnLeft = currentIsFirst == currentPageOnLeft;
    render->setCurrentPairSide(aOnLeft ? SpreadJoin::SeamSide::AOnLeft : SpreadJoin::SeamSide::BOnLeft);
    updateSpreadPanel();
}

void Viewer::setSpreadPanelVisible(bool visible)
{
    Configuration::getConfiguration().setSpreadPanelVisible(visible);
    if (visible) {
        // The View menu is also the way to reach the block on a short book the
        // scan kept quiet about.
        spreadToolsSeen = true;
    }
    updateWebtoonPanel();
    if (visible) {
        updateSpreadPanel();
    }
}

bool Viewer::isSpreadPanelVisible() const
{
    return spreadToolsShown;
}

int Viewer::spreadScannedPage() const
{
    return render != nullptr ? render->spreadScannedPage() : -1;
}

bool Viewer::isSpreadScanAborted() const
{
    return render != nullptr && render->isSpreadScanAborted();
}

void Viewer::onWebtoonOptionsChanged()
{
    render->setWebtoonMinPanelAspect(Configuration::getConfiguration().getWebtoonMinPanelAspect());
    render->setWebtoonBandDrift(Configuration::getConfiguration().getWebtoonBandDrift());
    render->setWebtoonWidthTolerance(Configuration::getConfiguration().getWebtoonWidthTolerance());
    render->setWebtoonGapMode(Configuration::getConfiguration().getWebtoonGapMode());
    render->setWebtoonGapMarginMode(Configuration::getConfiguration().getWebtoonGapMarginMode());
    render->setWebtoonGapMarginPixels(Configuration::getConfiguration().getWebtoonGapMarginPixels());
    render->setWebtoonGapMarginPercent(Configuration::getConfiguration().getWebtoonGapMarginPercent());
    render->setWebtoonPageAspect(Configuration::getConfiguration().getWebtoonPageAspect());
    render->setWebtoonViewWindowPages(Configuration::getConfiguration().getWebtoonViewWindowPages());
    applyFeatureSettings();
    updateWebtoonPanel();
}

void Viewer::setWebtoonSlicing(bool enabled)
{
    if (webtoonProcessing) {
        // The processing mode owns slicing for the open book; leaving the switch
        // leaves the mode, and the stored value is written below.
        setWebtoonProcessing(false);
    }
    if (!enabled && webtoonLineCutActive) {
        // The page editor belongs to the sliced view; leaving it writes what the
        // reader drew.
        finishWebtoonLineCut(true);
    }
    Configuration::getConfiguration().setWebtoonSlicing(enabled);
    // Comparison mode compares pages, and a sliced strip is not one page per pane.
    render->setWebtoonSlicingEnabled(enabled && !comparisonMode);
}

void Viewer::refreshWebtoonSlicing()
{
    // A re-measure is a new table for the same drawings: the old steps name
    // rows that are still there, but the first one is where this book starts
    // now. Both histories start again, and a cut session keeps going with a
    // fresh one.
    webtoonHistory = Webtoon::WebtoonEditHistory();
    webtoonHistoryReady = false;
    webtoonCutHistory = Webtoon::WebtoonEditHistory();
    webtoonCutHistoryReady = false;
    emit webtoonHistoryChanged();
    render->refreshWebtoonSlicing();
}

Webtoon::State Viewer::webtoonState() const
{
    return render->webtoonState();
}

void Viewer::setStoredWebtoonState(const Webtoon::State &state)
{
    render->setStoredWebtoonState(state);
}

void Viewer::setStoredWebtoonPosition(const Webtoon::ReadingPosition &position)
{
    if (render != nullptr) {
        render->setStoredWebtoonPosition(position);
    }
}

bool Viewer::isWebtoonClassificationDecided() const
{
    return render != nullptr && render->isWebtoonDetectionDone();
}

bool Viewer::isWebtoonDetected() const
{
    return render != nullptr && render->isWebtoonDetected();
}

bool Viewer::slicedWebtoonViewActive() const
{
    if (render == nullptr || !render->hasLoadedComic() || continuousScroll || !render->isWebtoonActive()) {
        return false;
    }
    if (webtoonOriginalStripShown()) {
        return false;
    }
    return webtoonDisplayState == WebtoonDisplayState::ReadSliced ||
            webtoonDisplayState == WebtoonDisplayState::CutSliced;
}

bool Viewer::webtoonReadingPosition(Webtoon::ReadingPosition *position) const
{
    if (position == nullptr || !slicedWebtoonViewActive()) {
        return false;
    }
    const int virtualPage = currentVirtualPage();
    const int sourcePage = render->currentWebtoonSliceSourcePage();
    const int slice = render->currentSlice();
    if (virtualPage < 0 || sourcePage < 0 || slice < 0) {
        return false;
    }
    Webtoon::ReadingPosition found;
    found.sourcePage = sourcePage;
    found.sliceIndex = slice;
    found.virtualPage = virtualPage;
    found.analysisVersion = Webtoon::kAnalysisVersion;
    found.slicingVersion = Webtoon::kSlicingVersion;
    *position = found;
    return true;
}

bool Viewer::webtoonSliceDocument(Webtoon::Sidecar::Document *document, bool withMeasurement) const
{
    return render->webtoonSliceDocument(document, withMeasurement);
}

bool Viewer::webtoonRescanDocument(Webtoon::State *state, Webtoon::Sidecar::Document *document) const
{
    return render->webtoonRescanDocument(state, document);
}

int Viewer::currentSliceIndex() const
{
    return render->currentSlice();
}

int Viewer::currentVirtualPage() const
{
    if (!render->isWebtoonActive()) {
        return -1;
    }
    return render->virtualPageOf(static_cast<int>(render->getIndex()), render->currentSlice());
}

bool Viewer::isWebtoonSlicingComplete() const
{
    return render->isWebtoonCutTableFinal();
}

bool Viewer::isWebtoonCutPending() const
{
    return render != nullptr && render->isWebtoonCutPending();
}

bool Viewer::isWebtoonProvisionalView() const
{
    return render != nullptr && render->isWebtoonProvisionalView();
}

int Viewer::virtualPageCount() const
{
    return render->isWebtoonActive() ? render->virtualPageCount() : 0;
}

int Viewer::webtoonNumberingDefects() const
{
    return render != nullptr && render->isWebtoonActive() ? render->webtoonNumberingDefects() : 0;
}

quint64 Viewer::webtoonStateRevision() const
{
    return render != nullptr ? render->webtoonStateRevision() : 0;
}

bool Viewer::isWebtoonStateFromStorage() const
{
    return render != nullptr && render->isWebtoonStateFromStorage();
}

void Viewer::togglePageRotation()
{
    // The capture owns the page for a moment: a turn would move the rectangle
    // the reader is drawing. The orientation is locked until the mode is left.
    if (ocrMode) {
        return;
    }
    // The menu action stays the quick toggle it always was: one quarter turn and
    // back. The panel has the full set of orientations, including "upright".
    const quint8 current = render->currentPageTransform();
    render->transformCurrentPage(current == 1 ? Webtoon::PageTransform::Reset
                                              : Webtoon::PageTransform::RotateClockwise);
    updateNote();
}

void Viewer::applyPageTransform(int request)
{
    // The capture owns the page: a turn would move the rectangle under the
    // reader's pointer.
    if (ocrMode) {
        return;
    }
    // The history of cuts belongs to the webtoon processing mode; a page manga
    // keeps only the orientation and reports it to the store below.
    const bool webtoon = render->isWebtoonActive();
    if (webtoon) {
        ensureActiveWebtoonHistory();
    }
    QString name;
    switch (request) {
    case WebtoonTools::FlipHorizontal:
        render->transformCurrentPage(Webtoon::PageTransform::FlipHorizontal);
        name = tr("Flip horizontal");
        break;
    case WebtoonTools::FlipVertical:
        render->transformCurrentPage(Webtoon::PageTransform::FlipVertical);
        name = tr("Flip vertical");
        break;
    case WebtoonTools::RotateCounterClockwise:
        render->transformCurrentPage(Webtoon::PageTransform::RotateCounterClockwise);
        name = tr("Rotate 90° left");
        break;
    case WebtoonTools::RotateClockwise:
        render->transformCurrentPage(Webtoon::PageTransform::RotateClockwise);
        name = tr("Rotate 90° right");
        break;
    case WebtoonTools::Rotate180:
        render->transformCurrentPage(Webtoon::PageTransform::Rotate180);
        name = tr("Rotate 180°");
        break;
    case WebtoonTools::ResetTransform:
        render->transformCurrentPage(Webtoon::PageTransform::Reset);
        name = tr("Put the page upright");
        break;
    default:
        return;
    }
    if (webtoon) {
        recordWebtoonHistory(name);
    }
    updateNote();
}

bool Viewer::isCurrentPageRotated() const
{
    return render->isCurrentPageRotated();
}

void Viewer::setStoredPageTransforms(const QHash<int, quint8> &transforms)
{
    render->setStoredPageTransforms(transforms);
    updateNote();
}

QHash<int, quint8> Viewer::pageTransforms() const
{
    return render->pageTransforms();
}

bool Viewer::isDisplayedUnitRotated() const
{
    return render->displayedUnitIsRotated();
}

bool Viewer::joinCurrentPageWithPrevious()
{
    ensureActiveWebtoonHistory();
    const bool changed = render->joinCurrentPageWithPrevious();
    if (changed) {
        recordWebtoonHistory(tr("Join above"));
        if (!webtoonLineCutActive) {
            saveWebtoonUserMarks();
        }
        updateNote();
    }
    return changed;
}

bool Viewer::joinCurrentPageWithNext()
{
    ensureActiveWebtoonHistory();
    const bool changed = render->joinCurrentPageWithNext();
    if (changed) {
        recordWebtoonHistory(tr("Join below"));
        if (!webtoonLineCutActive) {
            saveWebtoonUserMarks();
        }
        updateNote();
    }
    return changed;
}

bool Viewer::unjoinCurrentPage()
{
    ensureActiveWebtoonHistory();
    const int action = webtoonUnjoinAction();
    if (action != int(WebtoonTools::UnjoinAction::Manual) && action != int(WebtoonTools::UnjoinAction::Automatic) &&
        action != int(WebtoonTools::UnjoinAction::Fold)) {
        return false;
    }
    // Only the join goes: the rows the two pages were cut at stay where they
    // are, and a page the reader cut by hand is not touched (the menu's undo and
    // the history still are). The machine's seam answer and folded slice are
    // only marked, never deleted.
    const bool changed = render->unjoinCurrentPage();
    if (changed) {
        recordWebtoonHistory(tr("Cancel the join"));
        if (!webtoonLineCutActive) {
            saveWebtoonUserMarks();
        }
        updateNote();
    }
    return changed;
}
int Viewer::webtoonUnjoinAction() const
{
    if (render == nullptr) {
        return int(WebtoonTools::UnjoinAction::None);
    }
    switch (render->currentWebtoonUnjoinAction().kind) {
    case Render::WebtoonUnjoinAction::Kind::Manual:
        return int(WebtoonTools::UnjoinAction::Manual);
    case Render::WebtoonUnjoinAction::Kind::Automatic:
        return int(WebtoonTools::UnjoinAction::Automatic);
    case Render::WebtoonUnjoinAction::Kind::Fold:
        return int(WebtoonTools::UnjoinAction::Fold);
    case Render::WebtoonUnjoinAction::Kind::None:
        break;
    }
    return int(WebtoonTools::UnjoinAction::None);
}

bool Viewer::currentPageHasManualJoin() const
{
    return render != nullptr && render->currentPageHasManualJoin();
}

bool Viewer::canJoinPreviousPage() const
{
    return render != nullptr && render->canJoinCurrentPageWithPrevious();
}

bool Viewer::canJoinNextPage() const
{
    return render != nullptr && render->canJoinCurrentPageWithNext();
}

void Viewer::exportWebtoonCuts()
{
    if (webtoonToolPanel == nullptr) {
        return;
    }
    const QString path = render->exportWebtoonCuts();
    if (path.isEmpty()) {
        webtoonTools->setNotice(render->isWebtoonComplete()
                                        ? tr("The cut table could not be written.")
                                        : tr("The cut table is written once every page of the book has been measured."));
        return;
    }
    webtoonTools->setNotice(tr("Cut table written to %1").arg(QDir::toNativeSeparators(path)));
}

void Viewer::exportWebtoonDataset()
{
    if (webtoonToolPanel == nullptr) {
        return;
    }
    const QString path = render->webtoonDatasetPath();
    if (!render->exportWebtoonDataset(path)) {
        webtoonTools->setNotice(tr("The corrections and the measurement could not be written."));
        return;
    }
    webtoonTools->setNotice(tr("Corrections and measurement written to %1").arg(QDir::toNativeSeparators(path)));
}

bool Viewer::exportWebtoonDatasetTo(const QString &path)
{
    return render != nullptr && render->exportWebtoonDataset(path);
}

bool Viewer::isCurrentPageTallerThanSource() const
{
    return render->currentVirtualPageExceedsSourceHeight();
}

bool Viewer::isWebtoonSlicingActive() const
{
    return render != nullptr && render->isWebtoonActive();
}

QString Viewer::webtoonLineCutNotice() const
{
    if (render == nullptr || !render->isWebtoonActive()) {
        return tr("This comic is not read as pages.");
    }
    // A provisional table is a look at the page while the formal cut has not
    // reached it: nothing drawn on it survives the hand-off, so the page waits.
    if (render->isWebtoonProvisionalView()) {
        return tr("This page is still being sliced; wait until its cut is final to edit it.");
    }
    // The whole page is the cut's own continuous strip; it is where the lines are
    // drawn, not a place the editor has to leave.
    if (!webtoonCutWholePage && !webtoonViewSource && (continuousScroll || widget() != content)) {
        return tr("Leave continuous scroll to cut a page.");
    }

    int page = 0;
    int top = 0;
    int bottom = 0;
    int bands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&page, &top, &bottom, &bands, &rule) || bands <= 0) {
        return tr("The page on screen has no cut table yet.");
    }
    const QSize size = render->webtoonPageSize(page);
    if (!size.isValid() || bottom <= top) {
        return tr("The page on screen has not been measured yet.");
    }
    if (!webtoonCutWholePage && !webtoonViewSource && render->currentPageTransform() != 0) {
        return tr("Rotate the page upright to cut it.");
    }
    return QString();
}

void Viewer::setWebtoonKeyHints(const QHash<QString, QString> &keys)
{
    if (webtoonTools != nullptr) {
        webtoonTools->setKeyHints(keys);
    }
}

void Viewer::startWebtoonLineCut()
{
    if (webtoonLineCutActive || ocrMode || render == nullptr || !render->isWebtoonActive() ||
        render->isWebtoonProvisionalView()) {
        return;
    }
    // A band the reader was looking at is a look; the session opens on the cut
    // table again.
    clearWebtoonPeek();
    // The page-set axis is kept: entering the cut on the original pages opens
    // the editable whole-page strip; entering it on the sliced pages opens the
    // sliced cut. The two are separate displays with separate fit and zoom.
    const bool keepOriginal = webtoonViewSource;
    webtoonLineCutActive = true;
    // The walk over the rest of the book competes with the decodes this session
    // needs for the page under the pointer; it waits until the session ends, and
    // its progress is on disk either way.
    render->setWebtoonSweepSuspended(true);
    webtoonCutWholePage = keepOriginal;
    webtoonCutPreview = false;
    // The bottom flow is a page pager, and the frozen page must not be left
    // behind it: it is closed when the manual cut opens.
    if (goToFlow != nullptr) {
        showGoToFlowAnimation->stop();
        if (goToFlow->isVisible()) {
            animateHideGoToFlow();
        }
    }
    webtoonSelectedLine = -1;
    webtoonSelectedPage = -1;
    webtoonFrozenBands = currentWebtoonBands();
    if (!webtoonFrozenBands.isEmpty()) {
        webtoonCutWholeReferencePage = int(webtoonFrozenBands.first().sourcePage);
    } else {
        webtoonCutWholeReferencePage = int(render->getIndex());
    }
    // The session's "before": the layer and its dirty flag, kept until the
    // manual cut is left either by saving or by discarding.
    webtoonSessionSnapshot = webtoonLayerSnapshot();
    webtoonSessionSnapshotValid = true;
    webtoonSessionDirtyAtStart = webtoonUserMarksDirty();
    // The session gets a history of its own: an undo inside the cut walks the
    // steps made in it, never a browsing step or a previous session. Saving it
    // appends the whole session to the browsing history as one step.
    if (!webtoonHistoryReady) {
        // The browsing history is the book's floor, even when the session is the
        // first thing that happens to it.
        resetWebtoonHistory();
    }
    webtoonCutHistory.reset(webtoonSessionSnapshot);
    webtoonCutHistoryReady = true;
    webtoonCutFreeze = WebtoonCutFreeze();
    webtoonFreezeRefresh = false;
    clearWebtoonFocusClickGuard();
    // The window is what loses the focus when the reader switches away; this
    // widget is inside it. Watch the window so the press that comes back can be
    // told apart from a press that is meant to draw.
    if (QWidget *top = window(); top != nullptr && top != this) {
        top->installEventFilter(this);
    }
    // The cut's sliced page keeps its own fit and width; opening the session
    // loads them instead of borrowing the browsing page's.
    updateWebtoonDisplayState();
    if (webtoonCutWholePage) {
        // The original page of the cut opens on the current cut, fitted and
        // positioned with its own fit and zoom.
        applyWebtoonCutWholePagePosition();
        QTimer::singleShot(0, this, [this] {
            if (webtoonCutWholePage) {
                applyWebtoonCutWholePagePosition();
            }
        });
    } else {
        // The live page is laid out at the cut's own fit and width before it is
        // frozen, so the drawing the marks sit on is already the one this view uses.
        updateContentSize();
        if (currentPage != nullptr && !currentPage->isNull()) {
            captureWebtoonCutFreeze(*currentPage);
        }
    }
    updateWebtoonCutOverlay();
    updateWebtoonOriginalStrip();
    updateNote();
    updateWebtoonPanel();
    if (webtoonCutWholePage) {
        emit webtoonCutWholePageChanged(true);
    }
    emit webtoonLineCutChanged(true);
    emit webtoonHistoryChanged();
}

void Viewer::finishWebtoonLineCut(bool save)
{
    if (!webtoonLineCutActive) {
        return;
    }
    const bool wasWhole = webtoonCutWholePage;
    const bool wasPreview = webtoonCutPreview;
    webtoonCutPreview = false;
    webtoonCutWholePage = false;
    webtoonLineCutActive = false;
    webtoonSelectedLine = -1;
    webtoonSelectedPage = -1;
    clearWebtoonFocusClickGuard();
    // A saved session is one step of the browsing history: the browsing list
    // records where the session left the book, not the gestures that got there.
    // A discarded one recorded nothing, so the browsing history keeps its place
    // and its redo tail. The session's own steps never were browsing steps and
    // go away with it either way.
    if (save) {
        if (!webtoonHistoryReady) {
            webtoonHistory.reset(webtoonSessionSnapshotValid ? webtoonSessionSnapshot : webtoonLayerSnapshot());
            webtoonHistoryReady = true;
        }
        webtoonHistory.record(tr("Manual cut"), webtoonLayerSnapshot());
    }
    webtoonCutHistory = Webtoon::WebtoonEditHistory();
    webtoonCutHistoryReady = false;
    // The page-set axis is kept: leaving on the cut's original pages returns to
    // browsing the original pages (the strip stays up, now read-only); leaving
    // on the sliced page returns to browsing the sliced pages.
    updateWebtoonDisplayState();
    webtoonFrozenBands.clear();
    webtoonCutFreeze = WebtoonCutFreeze();
    webtoonFreezeRefresh = false;
    webtoonSessionSnapshotValid = false;
    webtoonSessionSnapshot = Webtoon::UserLayerSnapshot();
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonCutOverlays)) {
        overlay->cancelPreview();
        overlay->clearSelection();
        overlay->clearFrozenImage();
        overlay->hide();
    }
    if (webtoonToolPanel != nullptr) {
        webtoonTools->setSelectedLine(-1, false, false, false);
    }
    updateWebtoonOriginalStrip();
    // The label was held on the page the session started on. The book is where
    // the session left it, so the live page comes back when the sliced page is
    // the one on screen.
    if (!webtoonViewSource && content != nullptr && render != nullptr && render->hasLoadedComic()) {
        updatePage();
    }
    if (save && render != nullptr) {
        saveWebtoonUserMarks();
        // The session ended on the page it was on: the strip follows it, even
        // when the reader scrolled the strip somewhere else while editing.
        emit webtoonStripFollowRequested();
    }
    if (wasWhole) {
        emit webtoonCutWholePageChanged(false);
    }
    if (wasPreview) {
        emit webtoonCutPreviewChanged(false);
    }
    if (render != nullptr) {
        // The book is edited and saved: the walk over the rest of it starts again
        // where it stopped.
        render->setWebtoonSweepSuspended(false);
    }
    updateNote();
    emit webtoonLineCutChanged(false);
    emit webtoonHistoryChanged();
}

void Viewer::cancelWebtoonLineCut()
{
    if (!webtoonLineCutActive || render == nullptr) {
        return;
    }

    // The slice the reader was editing, read before finish() drops the freeze:
    // restoring the layer re-cuts the book, so the page has to be found again by
    // a stored row, not by its old virtual number.
    const bool hadFreeze = webtoonCutFreeze.valid;
    const int page = webtoonCutFreeze.page;
    const int row = webtoonCutFreeze.top;

    const bool dirtyAtStart = webtoonSessionDirtyAtStart;
    const bool hasSnapshot = webtoonSessionSnapshotValid;
    const Webtoon::UserLayerSnapshot snapshot = webtoonSessionSnapshot;

    // Leaving the whole page or the preview and restoring the layer are one
    // step: no page is laid out with the draft while the step is under way. The
    // one layout this asks for runs after the layer is restored and anchored, so
    // a discard lays the page out once instead of once per stage (W131).
    webtoonDeferredPageUpdate = false;
    webtoonSessionEnding = true;
    const auto flushPageUpdate = qScopeGuard([this] {
        webtoonSessionEnding = false;
        if (webtoonDeferredPageUpdate) {
            webtoonDeferredPageUpdate = false;
            updatePage();
        }
    });

    finishWebtoonLineCut(false);

    if (!hasSnapshot) {
        return;
    }
    render->restoreWebtoonLayer(snapshot.marks, snapshot.manualJoins, snapshot.seamOverrides, snapshot.rotations,
                                dirtyAtStart);
    // The session's steps were never browsing steps, so the browsing history
    // keeps its place: dropping a draft does not take away an undo the reader
    // made before the session opened.
    if (hadFreeze) {
        render->goToSourceRow(page, row);
    }
    // The layer is back where the session started, so the strip has to be too:
    // the edit may have left it scrolled on the slice the session was editing.
    emit webtoonStripFollowRequested();
}

bool Viewer::requestLeaveWebtoonLineCut()
{
    if (!webtoonLineCutActive) {
        return true;
    }

    // A clean session has nothing to lose: the save is a no-op and no browsing
    // step is recorded, because the snapshot is the one already stored.
    if (!webtoonUserMarksDirty()) {
        finishWebtoonLineCut(true);
        return true;
    }

    Configuration &configuration = Configuration::getConfiguration();
    if (!configuration.getWebtoonCutAskUnsaved()) {
        // The reader chose an answer with "Do not ask again". Save is the default,
        // so a missing answer never throws work away.
        if (configuration.getWebtoonCutUnsavedAnswer() == WebtoonCutDiscards) {
            cancelWebtoonLineCut();
        } else {
            finishWebtoonLineCut(true);
        }
        return true;
    }

    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Unsaved changes"));
    box.setText(tr("The manual cut has changes that are not saved."));
    box.setInformativeText(tr("Save them before leaving the manual cut?"));
    box.setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Save);
    auto *again = new QCheckBox(tr("Do not ask again"), &box);
    box.setCheckBox(again);

    const int answer = box.exec();
    if (answer == QMessageBox::Cancel) {
        // A Cancel does not remember anything: the reader still wants to be asked.
        return false;
    }

    if (again->isChecked()) {
        configuration.setWebtoonCutAskUnsaved(false);
        configuration.setWebtoonCutUnsavedAnswer(answer == QMessageBox::Discard ? WebtoonCutDiscards
                                                                                : WebtoonCutSaves);
    }

    if (answer == QMessageBox::Discard) {
        cancelWebtoonLineCut();
    } else {
        finishWebtoonLineCut(true);
    }
    return true;
}

bool Viewer::webtoonUserMarksDirty() const
{
    return render != nullptr && render->webtoonUserMarksDirty();
}

bool Viewer::flushWebtoonMeasurementLog()
{
    return render != nullptr && render->flushWebtoonMeasurementLog();
}

void Viewer::saveWebtoonUserMarks()
{
    if (render == nullptr) {
        return;
    }
    render->saveWebtoonUserMarks();
    // The window stores the state with the library and next to the comic; the
    // save is what makes the reader's layer part of that state.
    emit webtoonStateChanged();
}

void Viewer::setWebtoonProcessing(bool enabled)
{
    if (webtoonProcessing == enabled || render == nullptr) {
        return;
    }

    if (enabled) {
        if (!render->hasLoadedComic() || (!render->isWebtoonDetected() && !render->isWebtoonActive())) {
            return;
        }
        // One mode at a time: the panes of a comparison and the page editor of
        // cut mode do not describe a sliced strip.
        if (comparisonMode) {
            return;
        }
        if (markMode) {
            setMarkMode(false);
        }

        webtoonProcessing = true;
        webtoonProcessingAutoDeclined = false;
        webtoonCutWholePage = false;
        hideWebtoonWholeOverlays();

        // The processing mode reads pages, not an endless scroll. The reader's
        // own setting is not written: leaving the mode puts it back.
        webtoonProcessingRestoreContinuous = continuousScroll;
        if (continuousScroll) {
            setContinuousScrollWithoutStoringSetting(false);
        }

        // Slicing is what the mode is for. When the stored switch is off it is
        // turned on for this book only, so "open webtoons in processing mode"
        // does not silently decide another setting of the reader.
        webtoonProcessingSlicingWasOff = !Configuration::getConfiguration().getWebtoonSlicing();
        if (webtoonProcessingSlicingWasOff && !render->isWebtoonActive()) {
            render->setWebtoonSlicingEnabled(true);
        }

        updateWebtoonCutOverlay();
        if (Configuration::getConfiguration().getWebtoonViewSource()) {
            setWebtoonViewSource(true);
        }
        updateNote();
        emit webtoonProcessingChanged(true);
        return;
    }

    finishWebtoonLineCut(true);
    clearWebtoonPeek();
    webtoonProcessing = false;
    if (webtoonViewSource) {
        webtoonViewSource = false;
        updateWebtoonDisplayState();
        emit webtoonViewSourceChanged(false);
    } else {
        updateWebtoonDisplayState();
    }
    if (!continuousScroll && render != nullptr && render->hasLoadedComic()) {
        updatePage();
    }
    if (webtoonProcessingSlicingWasOff) {
        render->setWebtoonSlicingEnabled(Configuration::getConfiguration().getWebtoonSlicing());
        webtoonProcessingSlicingWasOff = false;
        updateWebtoonDisplayState();
    }
    if (webtoonProcessingRestoreContinuous) {
        setContinuousScrollWithoutStoringSetting(true);
        webtoonProcessingRestoreContinuous = false;
        updateWebtoonDisplayState();
    }
    // Leaving by hand is a decision about this book: do not enter again until
    // the next one is opened.
    webtoonProcessingAutoDeclined = true;
    updateNote();
    emit webtoonProcessingChanged(false);
}

void Viewer::maybeEnterWebtoonProcessing()
{
    if (webtoonProcessing || webtoonProcessingAutoDeclined || webtoonAutoEnterQueued) {
        return;
    }
    if (render == nullptr || !render->hasLoadedComic()) {
        return;
    }
    if (comparisonMode || markMode || ocrMode) {
        return;
    }
    if (!Configuration::getConfiguration().getWebtoonProcessingAutoEnter() || !render->isWebtoonDetected()) {
        return;
    }

    // The decision arrives inside a signal of the analysis; the mode itself
    // starts on the next event-loop turn, when the state has settled.
    webtoonAutoEnterQueued = true;
    QTimer::singleShot(0, this, [this] {
        webtoonAutoEnterQueued = false;
        if (webtoonProcessing || webtoonProcessingAutoDeclined || comparisonMode || markMode || ocrMode) {
            return;
        }
        if (!Configuration::getConfiguration().getWebtoonProcessingAutoEnter() || render == nullptr ||
            !render->hasLoadedComic() || !render->isWebtoonDetected()) {
            return;
        }
        setWebtoonProcessing(true);
    });
}

QVector<Webtoon::Slice> Viewer::currentWebtoonBands() const
{
    if (render == nullptr || !render->isWebtoonActive()) {
        return { };
    }
    // A peek is what the reader is looking at: the strip boxes those rows so the
    // view says where they are, even though they are not a slice of the book.
    if (render->isWebtoonPeeking()) {
        return { render->webtoonPeekBand() };
    }
    return render->displaySliceBandsOf(render->getIndex(), render->currentSlice());
}

QVector<Webtoon::Slice> Viewer::webtoonSliceAboveCurrent() const
{
    if (render == nullptr || !render->isWebtoonActive() || render->currentSlice() <= 0) {
        return { };
    }
    return render->displaySliceBandsOf(render->getIndex(), render->currentSlice() - 1);
}

QVector<int> Viewer::webtoonBoundariesForPage(int page) const
{
    return render != nullptr ? render->webtoonBoundariesForPage(page) : QVector<int>();
}

QVector<int> Viewer::webtoonAutomaticBoundariesForPage(int page) const
{
    return render != nullptr ? render->webtoonAutomaticBoundariesForPage(page) : QVector<int>();
}

QVector<QPair<int, int>> Viewer::webtoonCompressedRangesForPage(int page) const
{
    if (render == nullptr) {
        return QVector<QPair<int, int>>();
    }
    return Webtoon::remainingCompressedRanges(render->webtoonCompressedRangesForPage(page), page, render->userMarks());
}

QImage Viewer::webtoonPageImage(int page) const
{
    return render != nullptr ? render->webtoonPageImage(page) : QImage();
}

QSize Viewer::webtoonPageSize(int page) const
{
    return render != nullptr ? render->webtoonPageSize(page) : QSize();
}

Webtoon::UserMarks Viewer::webtoonUserMarks() const
{
    return render != nullptr ? render->userMarks() : Webtoon::UserMarks();
}

void Viewer::requestWebtoonCut(int page, int row)
{
    ensureActiveWebtoonHistory();
    int anchorPage = 0;
    int anchorTop = 0;
    int anchorBottom = 0;
    int anchorBands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&anchorPage, &anchorTop, &anchorBottom, &anchorBands, &rule)) {
        return;
    }
    // The line belongs to the frozen sliced page. Render's current cut may
    // already name another piece of the draft, and a joined slice starts on a
    // page the pointer may not be on: anchor the view on the canvas the reader
    // is drawing on, not on the piece the draft leaves current (W116).
    int draftPage = -1;
    int draftRow = anchorTop;
    webtoonFrozenCutAnchor(&draftPage, &draftRow);
    const bool changed = editWebtoonCut(
            [page, row](Webtoon::UserMarks *marks) {
                Webtoon::UserCut cut;
                cut.page = page;
                cut.row = row;
                marks->cuts.append(cut);
            },
            page, row, draftRow, draftPage);
    if (changed) {
        recordWebtoonHistory(tr("Cut at row %1").arg(row));
        // The line was placed by a click or a drag: it is the one the reader is
        // working on, so the panel's delete key and the next drag act on it
        // without a second selection click.
        selectWebtoonLine(page, row);
    }
}

void Viewer::removeWebtoonCut(int page, int row)
{
    ensureActiveWebtoonHistory();
    int anchorPage = 0;
    int anchorTop = 0;
    int anchorBottom = 0;
    int anchorBands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&anchorPage, &anchorTop, &anchorBottom, &anchorBands, &rule)) {
        return;
    }
    int draftPage = -1;
    int draftRow = anchorTop;
    webtoonFrozenCutAnchor(&draftPage, &draftRow);
    const bool changed = editWebtoonCut(
            [page, row](Webtoon::UserMarks *marks) {
                QVector<Webtoon::UserCut> kept;
                kept.reserve(marks->cuts.size());
                for (const Webtoon::UserCut &cut : std::as_const(marks->cuts)) {
                    if (cut.page != page || cut.row != row) {
                        kept.append(cut);
                    }
                }
                marks->cuts = kept;
            },
            page, row, draftRow, draftPage);
    if (changed) {
        recordWebtoonHistory(tr("Remove the line at row %1").arg(row));
    }
}

void Viewer::toggleWebtoonRegion(int page, int top, int bottom)
{
    ensureActiveWebtoonHistory();
    int anchorPage = 0;
    int anchorTop = 0;
    int anchorBottom = 0;
    int anchorBands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&anchorPage, &anchorTop, &anchorBottom, &anchorBands, &rule)) {
        return;
    }

    bool wasDiscarded = false;
    const Webtoon::UserMarks before = Webtoon::normalizeUserMarks(render->userMarks());
    for (const Webtoon::UserDiscard &discard : before.discards) {
        if (discard.page == page && discard.top <= top && discard.bottom >= bottom) {
            wasDiscarded = true;
            break;
        }
    }

    Webtoon::BandedSlice joined;
    if (render->webtoonSliceAtRow(page, top, &joined) && joined.bands.size() > 1) {
        bool wholePageDiscarded = true;
        for (const Webtoon::Slice &band : joined.bands) {
            bool covered = false;
            for (const Webtoon::UserDiscard &discard : before.discards) {
                if (discard.page == band.sourcePage && discard.top <= band.top && discard.bottom >= band.bottom) {
                    covered = true;
                    break;
                }
            }
            if (!covered) {
                wholePageDiscarded = false;
                break;
            }
        }
        const bool changed = editWebtoonCut(
                [joined, wholePageDiscarded](Webtoon::UserMarks *marks) {
                    QVector<Webtoon::UserDiscard> kept;
                    kept.reserve(marks->discards.size());
                    for (const Webtoon::UserDiscard &discard : std::as_const(marks->discards)) {
                        bool onPage = false;
                        for (const Webtoon::Slice &band : joined.bands) {
                            if (discard.page == band.sourcePage && discard.bottom > band.top && discard.top < band.bottom) {
                                onPage = true;
                                break;
                            }
                        }
                        if (!onPage) {
                            kept.append(discard);
                        }
                    }
                    marks->discards = kept;
                    if (!wholePageDiscarded) {
                        for (const Webtoon::Slice &band : joined.bands) {
                            marks->discards.append(Webtoon::UserDiscard { band.sourcePage, band.top, band.bottom });
                        }
                    }
                },
                page, top, anchorTop);
        if (changed) {
            recordWebtoonHistory(wholePageDiscarded ? tr("Keep the joined page") : tr("Discard the joined page"));
            updateWebtoonCutAfterEdit();
        }
        return;
    }

    Webtoon::CutRegion region;
    region.page = page;
    region.top = top;
    region.bottom = bottom;
    const bool changed = editWebtoonCut(
            [region](Webtoon::UserMarks *marks) { *marks = Webtoon::toggleRegionDiscard(*marks, region); },
            page, top, anchorTop);
    if (changed) {
        recordWebtoonHistory(wasDiscarded ? tr("Keep rows %1–%2").arg(top).arg(bottom)
                                          : tr("Discard rows %1–%2").arg(top).arg(bottom));
        // The rows of the page changed, but the session is a draft: the frozen
        // page stays until the view is switched or the session ends (W87, 0041).
        updateWebtoonCutAfterEdit();
    }
}

void Viewer::selectWebtoonLine(int page, int row)
{
    webtoonSelectedLine = row;
    webtoonSelectedPage = page;
    // One line at a time: a page made of two bands has two overlays, and the one
    // the selection is not on has to let go of its own.
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonCutOverlays)) {
        overlay->setSelectedLine(page, row);
    }
    if (webtoonToolPanel == nullptr) {
        return;
    }
    if (row <= 0) {
        webtoonTools->setSelectedLine(-1, false, false, false);
        return;
    }
    const Webtoon::UserMarks marks = render != nullptr ? render->userMarks() : Webtoon::UserMarks();
    // The line under the pointer can be a few rows away from the stored one (a
    // margin, a dropped range): the panel must call it the reader's line anyway.
    const bool user = Webtoon::nearestUserCut(marks, page, row) >= 0;
    const bool disabled = Webtoon::isDisabledBoundary(marks, page, row);
    webtoonTools->setSelectedLine(row, !user, disabled, user);
}

void Viewer::moveWebtoonLine(int page, int oldRow, int newRow)
{
    if (render == nullptr || oldRow == newRow || newRow <= 0) {
        return;
    }
    ensureActiveWebtoonHistory();
    int anchorPage = 0;
    int anchorTop = 0;
    int anchorBottom = 0;
    int anchorBands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&anchorPage, &anchorTop, &anchorBottom, &anchorBands, &rule)) {
        return;
    }
    const Webtoon::UserMarks before = Webtoon::normalizeUserMarks(render->userMarks());
    // The editor reports the edge of the band on screen. The line the reader
    // started from is the one nearest it, within a quiet band: matching the row
    // exactly left that line in place and wrote a second one a few rows away.
    const int userRow = Webtoon::nearestUserCut(before, page, oldRow);
    const bool isUser = userRow >= 0;
    const int removeRow = isUser ? userRow : oldRow;
    const QVector<Webtoon::Slice> shown = currentWebtoonBands();
    // The slice on screen starts at this line: the line is the boundary between
    // the slice above and this one, and moving it has to move that boundary.
    const bool trimsTheStart = !shown.isEmpty() && shown.first().sourcePage == page && shown.first().top == oldRow;
    const QVector<Webtoon::Slice> above = trimsTheStart ? webtoonSliceAboveCurrent() : QVector<Webtoon::Slice>();
    // The first slice of a run has nothing above it: its top is where the run
    // starts, and there is no second slice to give rows to.
    if (trimsTheStart && above.isEmpty()) {
        return;
    }
    // The edge between two slices may only move inside the slice above: past its
    // top the move would swallow a whole page without saying so.
    if (trimsTheStart && !above.isEmpty() && above.first().sourcePage == page) {
        newRow = qMax(newRow, above.first().top);
        if (newRow == oldRow) {
            return;
        }
    }
    int keyPage = -1;
    int keyRow = -1;
    const bool hasKey = render->webtoonCutKeyForLine(page, oldRow, &keyPage, &keyRow);
    if (!isUser && !hasKey) {
        return;
    }

    const QSize size = render->webtoonPageSize(page);
    if (!size.isValid() || newRow >= size.height()) {
        return;
    }
    // Slices are [top, bottom), so a line that is the bottom of the slice on
    // screen belongs to the slice below it. Trimming the end of a page has to
    // stay on the page being trimmed; a top edge, a box drag and a line inside
    // the page already anchor on the slice they leave in view.
    const bool trimsTheEnd = !shown.isEmpty() && shown.last().sourcePage == page && shown.last().bottom == oldRow;
    const int anchorRow = trimsTheEnd ? qMax(0, newRow - 1) : newRow;
    const QVector<QPair<int, int>> boundaryKeys = trimsTheStart ? webtoonTopBoundaryKeys(page, oldRow, newRow, before)
                                                                : QVector<QPair<int, int>>();
    const bool changed = editWebtoonCut(
            [page, oldRow, newRow, isUser, removeRow, keyPage, keyRow, trimsTheStart,
             boundaryKeys](Webtoon::UserMarks *marks) {
                if (trimsTheStart) {
                    Webtoon::moveTopSliceBoundary(marks, page, oldRow, newRow, boundaryKeys);
                    return;
                }
                QVector<Webtoon::UserCut> cuts;
                cuts.reserve(marks->cuts.size() + 1);
                for (const Webtoon::UserCut &cut : std::as_const(marks->cuts)) {
                    if (cut.page == page && cut.row == removeRow) {
                        continue;
                    }
                    cuts.append(cut);
                }
                cuts.append(Webtoon::UserCut { page, newRow });
                marks->cuts = cuts;
                if (!isUser && keyPage >= 0) {
                    const Webtoon::DisabledCut disabled { keyPage, keyRow };
                    if (!marks->disabledCuts.contains(disabled)) {
                        marks->disabledCuts.append(disabled);
                    }
                }
                // The compressed state of the two regions next to the line
                // follows it: the edge of a dropped range on the same page moves
                // with the line.
                for (Webtoon::UserDiscard &discard : marks->discards) {
                    if (discard.page != page) {
                        continue;
                    }
                    if (discard.bottom == oldRow) {
                        discard.bottom = newRow;
                    } else if (discard.top == oldRow) {
                        discard.top = newRow;
                    }
                }
            },
            page, newRow, anchorRow, page);
    if (changed) {
        webtoonSelectedLine = newRow;
        recordWebtoonHistory(tr("Move the line to row %1").arg(newRow));
        selectWebtoonLine(page, newRow);
    }
}

QVector<QPair<int, int>> Viewer::webtoonTopBoundaryKeys(int page, int oldRow, int newRow,
                                                        const Webtoon::UserMarks &before) const
{
    QVector<QPair<int, int>> keys;
    if (render == nullptr || newRow >= oldRow) {
        return keys;
    }
    // The machine cut at the edge itself, and the one at the edge of every
    // dropped range the move walks through: once the rows come back they are one
    // piece of the slice below, not a piece per machine cut.
    QVector<int> rows { oldRow };
    for (const Webtoon::UserDiscard &discard : before.discards) {
        if (discard.page != page || discard.bottom <= newRow || discard.top >= oldRow) {
            continue;
        }
        for (const int row : { int(discard.top), int(discard.bottom) }) {
            if (row > newRow && row < oldRow && !rows.contains(row)) {
                rows.append(row);
            }
        }
    }
    for (const int row : std::as_const(rows)) {
        int keyPage = -1;
        int keyRow = -1;
        if (render->webtoonCutKeyForLine(page, row, &keyPage, &keyRow)) {
            const QPair<int, int> key(qMakePair(keyPage, keyRow));
            if (!keys.contains(key)) {
                keys.append(key);
            }
        }
    }
    return keys;
}

void Viewer::moveWebtoonBox(int page, int oldTop, int oldBottom, int newTop, int newBottom)
{
    if (render == nullptr || page < 0) {
        return;
    }
    int anchorPage = 0;
    int anchorTop = 0;
    int anchorBottom = 0;
    int anchorBands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&anchorPage, &anchorTop, &anchorBottom, &anchorBands, &rule)) {
        return;
    }
    ensureActiveWebtoonHistory();
    const QSize size = render->webtoonPageSize(page);
    if (!size.isValid()) {
        return;
    }

    // The box is the slice itself: its top is the boundary with the slice above,
    // which it cannot pass, and its bottom is the boundary with the slice below.
    const QVector<Webtoon::Slice> above = webtoonSliceAboveCurrent();
    if (!above.isEmpty() && above.first().sourcePage == page && newTop < above.first().top) {
        const int shift = above.first().top - newTop;
        newTop = above.first().top;
        newBottom = qMax(newTop + 1, newBottom + shift);
    }
    newTop = qBound(0, newTop, size.height() - 1);
    newBottom = qBound(newTop + 1, newBottom, size.height());
    const bool topMoved = newTop != oldTop;
    const bool bottomMoved = newBottom != oldBottom;
    if (!topMoved && !bottomMoved) {
        return;
    }

    const Webtoon::UserMarks before = Webtoon::normalizeUserMarks(render->userMarks());
    const auto userCut = [&before, page](int row) {
        return Webtoon::nearestUserCut(before, page, row) >= 0;
    };
    const bool bottomUser = userCut(oldBottom);
    const int removeRow = bottomUser ? Webtoon::nearestUserCut(before, page, oldBottom) : oldBottom;
    int bottomKeyPage = -1;
    int bottomKeyRow = -1;
    if (!bottomUser) {
        render->webtoonCutKeyForLine(page, oldBottom, &bottomKeyPage, &bottomKeyRow);
    }
    const QVector<QPair<int, int>> boundaryKeys = topMoved && newTop < oldTop
            ? webtoonTopBoundaryKeys(page, oldTop, newTop, before)
            : QVector<QPair<int, int>>();
    const bool changed = editWebtoonCut(
            [page, oldTop, oldBottom, newTop, newBottom, topMoved, bottomMoved, bottomUser, removeRow,
             bottomKeyPage, bottomKeyRow, boundaryKeys](Webtoon::UserMarks *marks) {
                if (topMoved) {
                    Webtoon::moveTopSliceBoundary(marks, page, oldTop, newTop, boundaryKeys);
                }
                if (!bottomMoved) {
                    return;
                }
                QVector<Webtoon::UserCut> cuts;
                cuts.reserve(marks->cuts.size() + 1);
                for (const Webtoon::UserCut &cut : std::as_const(marks->cuts)) {
                    // A bottom that lands on the new top is the same line.
                    if (cut.page == page && cut.row == removeRow && cut.row != newTop) {
                        continue;
                    }
                    cuts.append(cut);
                }
                cuts.append(Webtoon::UserCut { page, newBottom });
                marks->cuts = cuts;
                if (!bottomUser && bottomKeyPage >= 0) {
                    const Webtoon::DisabledCut disabled { bottomKeyPage, bottomKeyRow };
                    if (!marks->disabledCuts.contains(disabled)) {
                        marks->disabledCuts.append(disabled);
                    }
                }
                for (Webtoon::UserDiscard &discard : marks->discards) {
                    if (discard.page != page) {
                        continue;
                    }
                    if (discard.bottom == oldBottom) {
                        discard.bottom = newBottom;
                    } else if (discard.top == oldBottom) {
                        discard.top = newBottom;
                    }
                }
            },
            page, newTop, newTop, page);
    if (changed) {
        recordWebtoonHistory(tr("Move the page box"));
    }
}

void Viewer::setSelectedWebtoonLineEnabled(bool enabled)
{
    if (render == nullptr || webtoonSelectedLine <= 0 || webtoonCutPreview) {
        return;
    }
    int page = webtoonSelectedPage;
    if (page < 0) {
        return;
    }
    int anchorPage = 0;
    int top = 0;
    int bottom = 0;
    int bands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&anchorPage, &top, &bottom, &bands, &rule)) {
        return;
    }
    const Webtoon::UserMarks marks = Webtoon::normalizeUserMarks(render->userMarks());
    Webtoon::DisabledCut key;
    bool found = false;
    for (const Webtoon::DisabledCut &cut : marks.disabledCuts) {
        if (cut.page == page && qAbs(int(cut.row) - webtoonSelectedLine) <= Webtoon::kQuietBandRows) {
            key = cut;
            found = true;
            break;
        }
    }
    if (!found) {
        int keyPage = -1;
        int keyRow = -1;
        if (!render->webtoonCutKeyForLine(page, webtoonSelectedLine, &keyPage, &keyRow)) {
            return;
        }
        key.page = keyPage;
        key.row = keyRow;
    }
    int draftPage = -1;
    int draftRow = top;
    webtoonFrozenCutAnchor(&draftPage, &draftRow);
    const bool changed = editWebtoonCut(
            [enabled, key](Webtoon::UserMarks *layer) {
                QVector<Webtoon::DisabledCut> kept;
                kept.reserve(layer->disabledCuts.size() + 1);
                for (const Webtoon::DisabledCut &cut : std::as_const(layer->disabledCuts)) {
                    if (cut.page != key.page || cut.row != key.row) {
                        kept.append(cut);
                    }
                }
                if (!enabled) {
                    kept.append(key);
                }
                layer->disabledCuts = kept;
            },
            page, top, draftRow, draftPage);
    if (changed) {
        recordWebtoonHistory(enabled ? tr("Use the cut at row %1").arg(webtoonSelectedLine)
                                     : tr("Disable the cut at row %1").arg(webtoonSelectedLine));
        selectWebtoonLine(page, webtoonSelectedLine);
    }
}

void Viewer::moveWebtoonLineFromStrip(int page, int oldRow, int newRow)
{
    moveWebtoonLine(page, oldRow, newRow);
    updateWebtoonCutAfterEdit();
}

void Viewer::moveWebtoonBoxFromStrip(int page, int oldTop, int oldBottom, int newTop, int newBottom)
{
    moveWebtoonBox(page, oldTop, oldBottom, newTop, newBottom);
    updateWebtoonCutAfterEdit();
}

void Viewer::toggleWebtoonKeepFromStrip(int page, int top, int bottom)
{
    // The transaction keeps the view the reader is on: the marks change, the
    // frozen page waits for the view to be switched or the session to end.
    toggleWebtoonKeep(page, top, bottom);
}

void Viewer::toggleWebtoonRegionFromStrip(int page, int top, int bottom)
{
    toggleWebtoonRegion(page, top, bottom);
}

void Viewer::refreshWebtoonCutFreeze()
{
    if (!webtoonLineCutActive || render == nullptr || content == nullptr) {
        return;
    }
    if (webtoonOriginalStripShown()) {
        // The strip shows the live pages: only the cut layer has to follow.
        updateWebtoonCutOverlay();
        return;
    }
    // The page changed under the frozen image, so the image is no longer the
    // page on screen. The old page stays until the new one has arrived; then the
    // frozen page is taken again from it.
    webtoonFreezeRefresh = true;
    updateWebtoonCutOverlay();
}

bool Viewer::editWebtoonCut(const std::function<void(Webtoon::UserMarks *)> &edit, int page, int row, int anchorRow,
                            int anchorPage)
{
    if (render == nullptr) {
        return false;
    }
    // The session belongs to the cut on screen, not to the band the pointer
    // landed on: a joined slice is two file pages (W88, 0042). An edge or box
    // edit names its own anchor page, because the direction rule keeps the piece
    // above or below the new cut on the page that was edited.
    if (anchorPage < 0) {
        anchorPage = page;
        int top = 0;
        int bottom = 0;
        int bands = 0;
        Webtoon::CutRule rule;
        render->currentWebtoonCut(&anchorPage, &top, &bottom, &bands, &rule);
    }
    const bool wasDraftEdit = webtoonDraftEdit;
    // A manual cut is a draft: no signal it emits may lay the view out again
    // (W87, 0041). The whole page already keeps its own scroll; the flag is what
    // keeps the source view from following the new band.
    webtoonDraftEdit = webtoonLineCutActive && !webtoonCutWholePage;
    const bool changed = render->editWebtoonUserMarks(edit, page, row, anchorRow, anchorPage);
    webtoonDraftEdit = wasDraftEdit;
    if (changed && webtoonLineCutActive && !webtoonCutWholePage && !webtoonViewSource) {
        // The session is on the piece the edit left in view: a top trim moves the
        // current cut region down to the continuation, so the whole page and a
        // later preview name the same piece the canvas is editing (W88, 0044).
        const QVector<Webtoon::Slice> bands = currentWebtoonBands();
        if (!bands.isEmpty()) {
            webtoonFrozenBands = bands;
        }
    }
    return changed;
}

void Viewer::updateWebtoonCutAfterEdit()
{
    if (webtoonOriginalStripShown()) {
        // The original-page strip is live: an edit changes the layer and the
        // marks on the pages in view and leaves the scroll where the reader put
        // it (W36, W87).
        updateWebtoonWholePageOverlays();
        return;
    }
    if (webtoonLineCutActive) {
        if (webtoonCutPreview) {
            // The preview is the live page: a panel edit changes the cut under
            // it, so it has to be asked for the slice again (W90, 0045).
            updatePage();
            return;
        }
        // The sliced page is the canvas the reader is drawing on: the frozen
        // picture and its rows stay until the view is switched or the session
        // ends (W87, 0041). The marks are repainted on it.
        updateWebtoonCutOverlay();
        return;
    }
    refreshWebtoonCutFreeze();
}

void Viewer::deleteSelectedWebtoonLine()
{
    // The preview is a look: the pointer has no marks to act on.
    if (webtoonCutPreview) {
        return;
    }
    if (webtoonSelectedLine <= 0) {
        int page = -1;
        int top = 0;
        int bottom = 0;
        bool hasRegion = false;
        const auto &overlays = webtoonOriginalStripShown() ? webtoonWholeOverlays : webtoonCutOverlays;
        for (WebtoonCutOverlay *overlay : overlays) {
            if (overlay->isVisible() && overlay->hoveredRegion(&page, &top, &bottom)) {
                hasRegion = true;
                break;
            }
        }
        if (hasRegion) {
            toggleWebtoonRegion(page, top, bottom);
        }
        return;
    }
    if (render == nullptr) {
        return;
    }
    const Webtoon::UserMarks marks = Webtoon::normalizeUserMarks(render->userMarks());
    for (const Webtoon::UserCut &cut : marks.cuts) {
        if (cut.page == webtoonSelectedPage && cut.row == webtoonSelectedLine) {
            // The selected line is the reader's; deleting it is removing it.
            int anchorPage = 0;
            int anchorTop = 0;
            int anchorBottom = 0;
            int anchorBands = 0;
            Webtoon::CutRule rule;
            if (!render->currentWebtoonCut(&anchorPage, &anchorTop, &anchorBottom, &anchorBands, &rule)) {
                return;
            }
            ensureActiveWebtoonHistory();
            int draftPage = -1;
            int draftRow = anchorTop;
            webtoonFrozenCutAnchor(&draftPage, &draftRow);
            const bool changed = editWebtoonCut(
                    [cut](Webtoon::UserMarks *layer) {
                        QVector<Webtoon::UserCut> kept;
                        kept.reserve(layer->cuts.size());
                        for (const Webtoon::UserCut &entry : std::as_const(layer->cuts)) {
                            if (entry.page != cut.page || entry.row != cut.row) {
                                kept.append(entry);
                            }
                        }
                        layer->cuts = kept;
                    },
                    cut.page, anchorTop, draftRow, draftPage);
            if (changed) {
                recordWebtoonHistory(tr("Delete the line at row %1").arg(webtoonSelectedLine));
            }
            webtoonSelectedLine = -1;
            selectWebtoonLine(-1, -1);
            return;
        }
    }
    // A machine line is not deleted, only turned off: its data stays.
    setSelectedWebtoonLineEnabled(false);
}

void Viewer::toggleWebtoonKeep(int page, int top, int bottom)
{
    if (render == nullptr || bottom <= top) {
        return;
    }
    int anchorPage = 0;
    int anchorTop = 0;
    int anchorBottom = 0;
    int anchorBands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&anchorPage, &anchorTop, &anchorBottom, &anchorBands, &rule)) {
        return;
    }
    ensureActiveWebtoonHistory();
    const Webtoon::UserMarks before = Webtoon::normalizeUserMarks(render->userMarks());
    bool kept = false;
    for (const Webtoon::UserKeep &keep : before.keeps) {
        if (keep.page == page && keep.top <= top && keep.bottom >= bottom) {
            kept = true;
            break;
        }
    }
    const bool changed = editWebtoonCut(
            [page, top, bottom, kept](Webtoon::UserMarks *marks) {
                QVector<Webtoon::UserKeep> keeps;
                keeps.reserve(marks->keeps.size() + 1);
                for (const Webtoon::UserKeep &keep : std::as_const(marks->keeps)) {
                    if (keep.page == page && keep.top <= bottom && keep.bottom >= top) {
                        continue;
                    }
                    keeps.append(keep);
                }
                if (!kept) {
                    keeps.append(Webtoon::UserKeep { page, top, bottom });
                }
                marks->keeps = keeps;
            },
            page, top, anchorTop);
    if (changed) {
        recordWebtoonHistory(kept ? tr("Compress the band at rows %1–%2").arg(top).arg(bottom)
                                  : tr("Show the band at rows %1–%2").arg(top).arg(bottom));
        // A keep or a drop changes the rows, not the draft's canvas (W87, 0041).
        updateWebtoonCutAfterEdit();
    }
}

void Viewer::showWholeWebtoonPage()
{
    if (render == nullptr) {
        return;
    }
    int page = 0;
    int top = 0;
    int bottom = 0;
    int bands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&page, &top, &bottom, &bands, &rule)) {
        return;
    }
    ensureActiveWebtoonHistory();
    QVector<int> pages;
    for (const Webtoon::Slice &band : currentWebtoonBands()) {
        if (!pages.contains(band.sourcePage)) {
            pages.append(band.sourcePage);
        }
    }
    if (pages.isEmpty()) {
        pages.append(page);
    }
    QVector<QPair<int, QPair<int, int>>> compressed;
    for (const int sourcePage : std::as_const(pages)) {
        for (const QPair<int, int> &range : render->webtoonCompressedRangesForPage(sourcePage)) {
            compressed.append(qMakePair(sourcePage, range));
        }
    }
    const bool changed = editWebtoonCut(
            [pages, compressed](Webtoon::UserMarks *marks) {
                QVector<Webtoon::UserDiscard> kept;
                kept.reserve(marks->discards.size());
                for (const Webtoon::UserDiscard &discard : std::as_const(marks->discards)) {
                    if (!pages.contains(discard.page)) {
                        kept.append(discard);
                    }
                }
                marks->discards = kept;
                for (const auto &entry : compressed) {
                    const Webtoon::UserKeep keep { entry.first, entry.second.first, entry.second.second };
                    if (!marks->keeps.contains(keep)) {
                        marks->keeps.append(keep);
                    }
                }
            },
            page, top, top);
    if (changed) {
        recordWebtoonHistory(tr("Restore the hidden bands"));
        // The rows come back in the layer; the frozen page shows them when the
        // view is switched or the session ends (W87, 0041).
        updateWebtoonCutAfterEdit();
    } else if (webtoonToolPanel != nullptr) {
        webtoonTools->setNotice(tr("This page already shows every band."));
    }
}

Webtoon::UserLayerSnapshot Viewer::webtoonLayerSnapshot() const
{
    Webtoon::UserLayerSnapshot snapshot;
    if (render == nullptr) {
        return snapshot;
    }
    snapshot.marks = render->userMarks();
    snapshot.manualJoins = render->manualJoins();
    snapshot.seamOverrides = render->seamOverrides();
    snapshot.rotations = render->rotations();
    return snapshot;
}

Webtoon::WebtoonEditHistory &Viewer::activeWebtoonHistory()
{
    return webtoonLineCutActive ? webtoonCutHistory : webtoonHistory;
}

const Webtoon::WebtoonEditHistory &Viewer::activeWebtoonHistory() const
{
    return webtoonLineCutActive ? webtoonCutHistory : webtoonHistory;
}

void Viewer::ensureActiveWebtoonHistory()
{
    if (webtoonLineCutActive) {
        if (!webtoonCutHistoryReady) {
            // A session that was started before the book was measured still has
            // to undo its own steps: its first step is the layer it opened on.
            webtoonCutHistory.reset(webtoonLayerSnapshot());
            webtoonCutHistoryReady = true;
        }
        return;
    }
    if (webtoonHistoryReady) {
        return;
    }
    resetWebtoonHistory();
}

void Viewer::resetWebtoonHistory()
{
    webtoonHistory.reset(webtoonLayerSnapshot());
    webtoonHistoryReady = true;
    emit webtoonHistoryChanged();
}

void Viewer::recordWebtoonHistory(const QString &name)
{
    ensureActiveWebtoonHistory();
    if (activeWebtoonHistory().record(name, webtoonLayerSnapshot())) {
        emit webtoonHistoryChanged();
        updateWebtoonPanel();
    }
}

void Viewer::applyWebtoonHistoryState()
{
    if (render == nullptr) {
        return;
    }
    // A hidden band shown for a moment belongs to the layer that was on screen:
    // the step restores another one, so the look is left first.
    clearWebtoonPeek();
    // The layer is what the table is made of: undo and redo rebuild it under the
    // reader. Keep the page they are on and refresh every surface that draws the
    // marks; what the middle shows depends on which history was walked.
    int page = 0;
    int top = 0;
    int bottom = 0;
    int bands = 0;
    Webtoon::CutRule rule;
    const bool hasCut = render->currentWebtoonCut(&page, &top, &bottom, &bands, &rule);
    const Webtoon::UserLayerSnapshot &snapshot = activeWebtoonHistory().current();

    if (!webtoonLineCutActive) {
        // Browsing writes every gesture as it is made, so walking its history is
        // a gesture too: the step is restored, the file follows it, and the
        // reader stays on the page they were looking at.
        render->restoreWebtoonLayer(snapshot.marks, snapshot.manualJoins, snapshot.seamOverrides,
                                    snapshot.rotations, webtoonUserMarksDirty());
        if (hasCut) {
            render->goToSourceRow(page, top);
        }
        selectWebtoonLine(-1, -1);
        updateWebtoonCutOverlay();
        updateWebtoonOriginalStrip();
        updateWebtoonPanel();
        emit webtoonStripFollowRequested();
        saveWebtoonUserMarks();
        emit webtoonHistoryChanged();
        return;
    }

    // The manual cut keeps the page the session opened on: a step moves lines
    // and marks on that page, it never re-cuts or re-freezes it. Render anchors
    // on the band already, so the sliced view asks for no page of its own; only
    // the whole-page strip has to be named the region, because it is live.
    bool dirtyAfter = webtoonUserMarksDirty();
    if (webtoonSessionSnapshotValid) {
        // Back at the session's first step the book is as clean as it was when
        // the session opened, even though the steps walked through drafts.
        dirtyAfter = webtoonSessionDirtyAtStart || snapshot != webtoonSessionSnapshot;
    }
    // The sliced canvas only ever records marks, but if a step did change a
    // join, a seam or a rotation the table has to be rebuilt like any other
    // view: the layer-only path drops exactly the parts that did not change.
    const bool layerOnly = webtoonCanvasOwnedByDraft() && render->manualJoins() == snapshot.manualJoins &&
            render->seamOverrides() == snapshot.seamOverrides && render->rotations() == snapshot.rotations;
    if (layerOnly) {
        // A marks-only step on the frozen sliced canvas: the layer changes and
        // the canvas does not. Rebuilding the runs would be book-wide work and
        // could move the slice a later updatePage() shows (W117, 0062). The
        // numbering the step rebuilt is what the label and the flow count, so
        // they follow it here even though no slicing change is announced.
        render->applyWebtoonLayerOnly(snapshot.marks, dirtyAfter);
        updateInformation();
        updateWebtoonFlowPages();
    } else {
        render->restoreWebtoonLayer(snapshot.marks, snapshot.manualJoins, snapshot.seamOverrides, snapshot.rotations,
                                    dirtyAfter);
        if (webtoonCutWholePage && hasCut) {
            render->goToSourceRow(page, top);
        }
    }
    // The step may have removed or moved the line that was selected. The overlay
    // paints the selected row even when no mark names it, so a stale selection
    // is what makes an undone line look like it is still there.
    selectWebtoonLine(-1, -1);
    updateWebtoonCutOverlay();
    updateWebtoonOriginalStrip();
    if (webtoonCutPreview) {
        // The preview is the live page: the layer changed under it, so the slice
        // has to be laid out again (W90, 0045).
        updatePage();
    }
    updateWebtoonPanel();
    emit webtoonStripFollowRequested();
    emit webtoonHistoryChanged();
}

void Viewer::undoWebtoonLayer()
{
    if (activeWebtoonHistory().undo()) {
        applyWebtoonHistoryState();
    }
}

void Viewer::redoWebtoonLayer()
{
    if (activeWebtoonHistory().redo()) {
        applyWebtoonHistoryState();
    }
}

void Viewer::jumpWebtoonHistory(int step)
{
    if (activeWebtoonHistory().jumpTo(step)) {
        applyWebtoonHistoryState();
    }
}

void Viewer::goToSourceRow(int page, int row)
{
    if (render != nullptr) {
        clearWebtoonPeek();
        render->goToSourceRow(page, row);
    }
}

bool Viewer::isWebtoonPeeking() const
{
    return render != nullptr && render->isWebtoonPeeking();
}

bool Viewer::peekWebtoonBand(int page, int top, int bottom)
{
    if (render == nullptr || !render->isWebtoonActive() || webtoonLineCutActive || continuousScroll ||
        page < 0 || bottom <= top) {
        return false;
    }
    if (!render->setWebtoonPeek(page, top, bottom)) {
        return false;
    }
    // A look, not an edit: the cut table, the history and the stored state keep
    // the band hidden while the reader sees what is in it.
    updatePage();
    updateInformation();
    const QString notice = tr("Hidden band · page %1 · rows %2-%3").arg(page + 1).arg(top).arg(bottom);
    if (webtoonToolPanel != nullptr) {
        webtoonTools->setNotice(notice);
    }
    // The panel may be closed: the reader still has to know that this is a look
    // and not the page of the book.
    showNotification(notice, 1800);
    emit webtoonStripFollowRequested();
    return true;
}

void Viewer::clearWebtoonPeek()
{
    if (render == nullptr || !render->isWebtoonPeeking()) {
        return;
    }
    render->clearWebtoonPeek();
    if (webtoonToolPanel != nullptr) {
        webtoonTools->setNotice(QString());
    }
    updatePage();
    updateInformation();
    emit webtoonStripFollowRequested();
}

bool Viewer::leaveWebtoonPeek(int direction)
{
    if (render == nullptr || !render->isWebtoonPeeking() || direction == 0) {
        return false;
    }
    const Webtoon::Slice band = render->webtoonPeekBand();
    render->clearWebtoonPeek();
    if (webtoonToolPanel != nullptr) {
        webtoonTools->setNotice(QString());
    }
    // The hidden band sits between two slices: a turn leaves it to the piece
    // after it (`direction` > 0) or before it, not to the slice after the one
    // the reader opened it from. It never becomes a page of the book.
    const int row = direction > 0 ? band.bottom : band.top - 1;
    if (row >= 0 && render->webtoonPageSize(band.sourcePage).height() > 0) {
        render->goToSourceRow(band.sourcePage, row);
    }
    updatePage();
    updateInformation();
    emit webtoonStripFollowRequested();
    return true;
}

void Viewer::goToWebtoonStripPosition(int page, int row)
{
    if (render == nullptr || !render->isWebtoonActive() || webtoonLineCutActive || page < 0) {
        return;
    }
    // A row a band hides has no slice of its own: show that band for a moment.
    // The machine's bands and the reader's own discards are both hidden rows.
    const Webtoon::UserMarks marks = render->userMarks();
    for (const Webtoon::UserDiscard &discard : std::as_const(marks.discards)) {
        if (discard.page == page && discard.top <= row && row < discard.bottom) {
            if (peekWebtoonBand(page, int(discard.top), int(discard.bottom))) {
                return;
            }
        }
    }
    for (const QPair<int, int> &range : webtoonCompressedRangesForPage(page)) {
        if (range.first <= row && row < range.second) {
            if (peekWebtoonBand(page, range.first, range.second)) {
                return;
            }
        }
    }
    // A visible row: land on the slice that shows it. The strip stays up, so the
    // reader can click again to come back.
    int best = -1;
    int bestDistance = -1;
    const int count = render->sliceCountOf(page);
    for (int slice = 0; slice < count; ++slice) {
        for (const Webtoon::Slice &band : render->displaySliceBandsOf(page, slice)) {
            if (band.sourcePage != page) {
                continue;
            }
            if (band.top <= row && row < band.bottom) {
                best = slice;
                bestDistance = 0;
                break;
            }
            const int distance = row < band.top ? band.top - row : row - band.bottom + 1;
            if (best < 0 || distance < bestDistance) {
                best = slice;
                bestDistance = distance;
            }
        }
        if (bestDistance == 0) {
            break;
        }
    }
    if (best < 0) {
        return;
    }
    const int virtualPage = render->virtualPageOf(page, best);
    if (virtualPage >= 0) {
        goToVirtualPage(virtualPage);
    }
}

void Viewer::editWebtoonRegionFromStrip(int page, int top, int bottom, bool compressed)
{
    if (render == nullptr || !render->isWebtoonActive() || render->isWebtoonProvisionalView() || page < 0 ||
        bottom <= top) {
        return;
    }
    // The session opens on the page the reader pointed at, not on the slice the
    // strip happened to be following. A row the cut compressed has no slice of
    // its own, so Render lands on the nearest one of the same page.
    clearWebtoonPeek();
    render->goToSourceRow(page, top);
    updatePage();
    if (!webtoonLineCutActive) {
        startWebtoonLineCut();
    }
    if (!webtoonLineCutActive) {
        return;
    }
    if (compressed) {
        toggleWebtoonKeep(page, top, bottom);
    } else {
        toggleWebtoonRegion(page, top, bottom);
    }
    updateWebtoonCutAfterEdit();
    updateWebtoonPanel();
    updateWebtoonCutOverlay();
}

void Viewer::stepWebtoonPages(int step)
{
    if (render == nullptr || step == 0 || !render->isWebtoonActive()) {
        return;
    }
    clearWebtoonPeek();
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole ||
        webtoonDisplayState == WebtoonDisplayState::CutWhole) {
        stepWebtoonOriginalPage(step);
        return;
    }
    const int current = currentVirtualPage();
    if (current < 0) {
        return;
    }
    goToVirtualPage(qBound(0, current + step, virtualPageCount() - 1));
}

void Viewer::stepWebtoonFilePages(int step)
{
    if (render == nullptr || !render->hasLoadedComic() || step == 0) {
        return;
    }
    clearWebtoonPeek();
    const int count = int(render->numPages());
    if (count <= 0) {
        return;
    }
    // The page the reader is looking at: in the original-page strip that is the
    // one in the middle of the viewport.
    int current = int(render->getIndex());
    if (webtoonOriginalStripShown() && continuousViewModel != nullptr && continuousViewModel->numPages() > 0) {
        current = continuousViewModel->centerPage();
    }
    const int target = qBound(0, current + step, count - 1);
    if (target == current) {
        return;
    }
    // In the sliced view of the manual cut the frozen page belongs to the slice
    // being left; the new page has to replace it when it arrives.
    if (webtoonLineCutActive && !webtoonCutWholePage) {
        webtoonFreezeRefresh = true;
    }
    if (webtoonOriginalStripShown()) {
        // An original-page turn is a scroll of the strip; the slice on screen
        // stays where the reader left it, as scrolling does.
        continuousViewModel->setScrollYFromUser(continuousViewModel->yPositionForPage(target));
        ensureWebtoonStripPagesInView();
        return;
    }
    // `goTo` is the same entry the page field uses: the sliced view lands on
    // the slice that shows the top of it.
    goTo(unsigned(target));
}

void Viewer::stepWebtoonVirtualPages(int step)
{
    if (render == nullptr || step == 0 || !render->isWebtoonActive()) {
        return;
    }
    const int current = currentVirtualPage();
    if (current < 0) {
        return;
    }
    const int target = qBound(0, current + step, virtualPageCount() - 1);
    if (target == current) {
        return;
    }
    const bool wholePage = webtoonOriginalStripShown();
    webtoonSelectedLine = -1;
    webtoonSelectedPage = -1;
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonCutOverlays)) {
        overlay->cancelPreview();
        overlay->clearSelection();
    }
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonWholeOverlays)) {
        overlay->cancelPreview();
        overlay->clearSelection();
    }
    if (webtoonToolPanel != nullptr) {
        webtoonTools->setSelectedLine(-1, false, false, false);
    }
    if (wholePage) {
        // The strip shows whole pages, so the render has to be asked for the
        // slice by name: a jump to a page would land on its first slice.
        int sourcePage = 0;
        int slice = 0;
        if (!render->viewForVirtualPage(target, &sourcePage, &slice)) {
            return;
        }
        render->goToSlice(sourcePage, slice);
        const QVector<Webtoon::Slice> landed = currentWebtoonBands();
        if (!landed.isEmpty()) {
            if (webtoonLineCutActive && webtoonCutWholePage) {
                webtoonFrozenBands = landed;
            }
            scrollWebtoonWholePageToBand(landed.first());
        }
        updateWebtoonCutOverlay();
        updateWebtoonPanel();
        emit webtoonStripFollowRequested();
        return;
    }
    // The page arrives through the render; `updatePage` takes it as the new
    // frozen page instead of keeping the one the session opened on.
    webtoonFreezeRefresh = true;
    goToVirtualPage(target);
    const QVector<Webtoon::Slice> bands = currentWebtoonBands();
    if (!bands.isEmpty()) {
        webtoonFrozenBands = bands;
    }
    updateWebtoonCutOverlay();
    updateWebtoonOriginalStrip();
}

void Viewer::stepWebtoonSlice(int direction)
{
    if (render == nullptr || direction == 0 || !render->isWebtoonActive()) {
        return;
    }
    const int current = currentVirtualPage();
    if (current < 0) {
        return;
    }
    const int target = qBound(0, current + direction, virtualPageCount() - 1);
    if (target == current) {
        return;
    }
    webtoonSelectedLine = -1;
    webtoonSelectedPage = -1;
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonCutOverlays)) {
        overlay->cancelPreview();
        overlay->clearSelection();
    }
    if (webtoonToolPanel != nullptr) {
        webtoonTools->setSelectedLine(-1, false, false, false);
    }
    // The page arrives through the render; `updatePage` takes it as the new
    // frozen page instead of keeping the one the session opened on.
    webtoonFreezeRefresh = true;
    goToVirtualPage(target);
    webtoonFrozenBands = currentWebtoonBands();
    updateWebtoonCutOverlay();
    updateWebtoonOriginalStrip();
}

void Viewer::stepWebtoonOriginalPage(int direction)
{
    if (direction == 0 || render == nullptr || !webtoonOriginalStripShown() || continuousViewModel == nullptr) {
        return;
    }
    // Both original-page looks share the continuous strip: a turn scrolls to
    // the top of the next/previous file page without moving the slice.
    const int count = int(render->numPages());
    if (count <= 0 || continuousViewModel->numPages() <= 0) {
        return;
    }
    const int current = qBound(0, continuousViewModel->centerPage(), count - 1);
    const int target = qBound(0, current + direction, count - 1);
    if (target == current) {
        return;
    }
    continuousViewModel->setScrollYFromUser(continuousViewModel->yPositionForPage(target));
    ensureWebtoonStripPagesInView();
}

void Viewer::refreshWebtoonSourceFit()
{
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole && webtoonOriginalStripShown()) {
        zoom = Configuration::getConfiguration().getWebtoonReadWholeZoom();
        applyWebtoonReadWholeDisplay();
    }
}

void Viewer::refreshWebtoonSourceZoom()
{
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole && webtoonOriginalStripShown() && continuousViewModel != nullptr) {
        continuousViewModel->setZoomFactor(zoom);
        continuousWidget->invalidateScaledImageCache();
    }
}

void Viewer::setWebtoonWholePageZoom(int percent)
{
    const int wanted = qBound(30, percent, 500);
    if (wanted == webtoonCutWholePageZoom) {
        return;
    }
    // The original page of the manual cut keeps its own zoom: 100 is its own
    // fit page, and neither the reading zoom nor any other display is written.
    webtoonCutWholePageZoom = wanted;
    Configuration::getConfiguration().setWebtoonCutWholeZoom(wanted);
    if (webtoonDisplayState == WebtoonDisplayState::CutWhole && webtoonCutWholePage) {
        applyWebtoonCutWholePageScale();
        updateWebtoonCutOverlay();
        if (zoomHud != nullptr) {
            zoomHud->setText(QStringLiteral("<span style=\"color:white; font-size:12px;\">%1%</span>").arg(wanted));
            positionZoomHud();
            zoomHud->show();
            if (zoomHudHideTimer != nullptr) {
                zoomHudHideTimer->start(1200);
            }
        }
        emit zoomUpdated(wanted);
    }
}

void Viewer::stepWebtoonWholePageZoom(int direction)
{
    if (direction == 0) {
        return;
    }
    setWebtoonWholePageZoom(webtoonCutWholePageZoom + (direction > 0 ? 10 : -10));
}

void Viewer::turnPageOrSlice(int direction)
{
    if (direction == 0) {
        return;
    }
    if (webtoonOriginalStripShown()) {
        // The continuous strip already scrolls with the wheel.
        return;
    }
    if (webtoonLineCutActive) {
        if (!webtoonCutWholePage) {
            stepWebtoonSlice(direction);
        }
        return;
    }
    if (direction > 0) {
        next();
    } else {
        prev();
    }
}

namespace {
ContinuousViewModel::FitMode stripFitOf(YACReader::FitMode fit)
{
    switch (fit) {
    case YACReader::FitMode::ToWidth:
        return ContinuousViewModel::FitMode::Width;
    case YACReader::FitMode::ToHeight:
        return ContinuousViewModel::FitMode::Height;
    case YACReader::FitMode::FullRes:
        return ContinuousViewModel::FitMode::FullSize;
    case YACReader::FitMode::FullPage:
    default:
        return ContinuousViewModel::FitMode::Page;
    }
}

YACReader::FitMode fitModeOf(ContinuousViewModel::FitMode fit)
{
    switch (fit) {
    case ContinuousViewModel::FitMode::Width:
        return YACReader::FitMode::ToWidth;
    case ContinuousViewModel::FitMode::Height:
        return YACReader::FitMode::ToHeight;
    case ContinuousViewModel::FitMode::FullSize:
        return YACReader::FitMode::FullRes;
    case ContinuousViewModel::FitMode::Page:
    default:
        return YACReader::FitMode::FullPage;
    }
}

ContinuousViewModel::FitMode storedFitMode(int value)
{
    return static_cast<ContinuousViewModel::FitMode>(qBound(0, value, 3));
}

int storedFitValue(ContinuousViewModel::FitMode fit)
{
    return int(fit);
}

ContinuousViewModel::FitMode wholePageFitMode()
{
    return storedFitMode(Configuration::getConfiguration().getWebtoonCutWholeFit());
}

int wholePageFitValue()
{
    return storedFitValue(wholePageFitMode());
}
} // namespace

int Viewer::currentDisplayFit() const
{
    Configuration &configuration = Configuration::getConfiguration();
    switch (webtoonDisplayState) {
    case WebtoonDisplayState::ReadSliced:
        return configuration.getWebtoonReadSliceFit();
    case WebtoonDisplayState::ReadWhole:
        return int(fitModeOf(storedFitMode(configuration.getWebtoonReadWholeFit())));
    case WebtoonDisplayState::CutSliced:
        return configuration.getWebtoonCutSliceFit();
    case WebtoonDisplayState::CutWhole:
        return int(fitModeOf(storedFitMode(webtoonCutWholePageFit)));
    case WebtoonDisplayState::Reader:
    default:
        return int(configuration.getFitMode());
    }
}

void Viewer::updateWebtoonDisplayState()
{
    WebtoonDisplayState next = WebtoonDisplayState::Reader;
    if (webtoonLineCutActive) {
        next = webtoonCutWholePage ? WebtoonDisplayState::CutWhole : WebtoonDisplayState::CutSliced;
    } else if (webtoonViewSource && render != nullptr && render->isWebtoonActive()) {
        next = WebtoonDisplayState::ReadWhole;
    } else if (render != nullptr && render->isWebtoonActive()) {
        next = WebtoonDisplayState::ReadSliced;
    }
    if (next == webtoonDisplayState) {
        return;
    }
    const WebtoonDisplayState previous = webtoonDisplayState;
    if (previous == WebtoonDisplayState::Reader) {
        // The window's own zoom is a value of its own, not a webtoon view's.
        readerZoom = zoom;
    }
    saveWebtoonDisplayState(previous);
    webtoonDisplayState = next;
    loadWebtoonDisplayState(next);
    const bool wasStrip = previous == WebtoonDisplayState::ReadWhole || previous == WebtoonDisplayState::CutWhole;
    const bool isStrip = next == WebtoonDisplayState::ReadWhole || next == WebtoonDisplayState::CutWhole;
    if (!wasStrip && isStrip) {
        enterWebtoonOriginalStrip();
    } else if (wasStrip && !isStrip) {
        leaveWebtoonOriginalStrip();
    } else if (wasStrip && isStrip) {
        applyWebtoonOriginalStripDisplay();
    }
}

void Viewer::saveWebtoonDisplayState(WebtoonDisplayState state)
{
    Configuration &configuration = Configuration::getConfiguration();
    switch (state) {
    case WebtoonDisplayState::ReadSliced:
        configuration.setWebtoonReadSliceFit(int(currentDisplayFit()));
        configuration.setWebtoonReadSliceZoom(zoom);
        break;
    case WebtoonDisplayState::ReadWhole:
        configuration.setWebtoonReadWholeFit(continuousViewModel != nullptr
                                                     ? int(continuousViewModel->fitMode())
                                                     : configuration.getWebtoonReadWholeFit());
        configuration.setWebtoonReadWholeZoom(zoom);
        break;
    case WebtoonDisplayState::CutSliced:
        configuration.setWebtoonCutSliceFit(int(currentDisplayFit()));
        configuration.setWebtoonCutSliceZoom(zoom);
        break;
    case WebtoonDisplayState::CutWhole:
        configuration.setWebtoonCutWholeFit(webtoonCutWholePageFit);
        configuration.setWebtoonCutWholeZoom(webtoonCutWholePageZoom);
        break;
    case WebtoonDisplayState::Reader:
    default:
        // The reader's own fit and zoom are never written from here.
        break;
    }
}

void Viewer::loadWebtoonDisplayState(WebtoonDisplayState state)
{
    Configuration &configuration = Configuration::getConfiguration();
    switch (state) {
    case WebtoonDisplayState::ReadSliced:
        zoom = configuration.getWebtoonReadSliceZoom();
        break;
    case WebtoonDisplayState::ReadWhole:
        zoom = configuration.getWebtoonReadWholeZoom();
        break;
    case WebtoonDisplayState::CutSliced:
        zoom = configuration.getWebtoonCutSliceZoom();
        break;
    case WebtoonDisplayState::CutWhole:
        webtoonCutWholePageFit = configuration.getWebtoonCutWholeFit();
        webtoonCutWholePageZoom = configuration.getWebtoonCutWholeZoom();
        break;
    case WebtoonDisplayState::Reader:
    default:
        zoom = readerZoom;
        break;
    }
}

void Viewer::storeWebtoonDisplayZoom()
{
    Configuration &configuration = Configuration::getConfiguration();
    switch (webtoonDisplayState) {
    case WebtoonDisplayState::ReadSliced:
        configuration.setWebtoonReadSliceZoom(zoom);
        break;
    case WebtoonDisplayState::CutSliced:
        configuration.setWebtoonCutSliceZoom(zoom);
        break;
    case WebtoonDisplayState::ReadWhole:
        configuration.setWebtoonReadWholeZoom(zoom);
        break;
    case WebtoonDisplayState::CutWhole:
        configuration.setWebtoonCutWholeZoom(webtoonCutWholePageZoom);
        break;
    case WebtoonDisplayState::Reader:
    default:
        break;
    }
}

bool Viewer::applyWebtoonDisplayFit(int fit)
{
    if (fit != YACReader::FitMode::ToWidth && fit != YACReader::FitMode::ToHeight &&
        fit != YACReader::FitMode::FullRes && fit != YACReader::FitMode::FullPage) {
        return false;
    }
    Configuration &configuration = Configuration::getConfiguration();
    switch (webtoonDisplayState) {
    case WebtoonDisplayState::CutWhole:
        webtoonCutWholePageFit = int(stripFitOf(static_cast<YACReader::FitMode>(fit)));
        configuration.setWebtoonCutWholeFit(webtoonCutWholePageFit);
        webtoonCutWholePageZoom = 100;
        configuration.setWebtoonCutWholeZoom(100);
        if (webtoonCutWholePage) {
            applyWebtoonCutWholePageScale();
            updateWebtoonCutOverlay();
        }
        emit zoomUpdated(webtoonCutWholePageZoom);
        return true;
    case WebtoonDisplayState::CutSliced:
        configuration.setWebtoonCutSliceFit(fit);
        configuration.setWebtoonCutSliceZoom(100);
        zoom = 100;
        reapplyCutSliceDisplay();
        return true;
    case WebtoonDisplayState::ReadSliced:
        configuration.setWebtoonReadSliceFit(fit);
        configuration.setWebtoonReadSliceZoom(100);
        zoom = 100;
        updatePage();
        return true;
    case WebtoonDisplayState::ReadWhole:
        configuration.setWebtoonReadWholeFit(int(stripFitOf(static_cast<YACReader::FitMode>(fit))));
        configuration.setWebtoonReadWholeZoom(100);
        zoom = 100;
        if (webtoonViewSource) {
            applyWebtoonReadWholeDisplay();
        }
        emit zoomUpdated(zoom);
        return true;
    case WebtoonDisplayState::Reader:
    default:
        return false;
    }
}

bool Viewer::resetWebtoonDisplayZoom()
{
    switch (webtoonDisplayState) {
    case WebtoonDisplayState::CutWhole:
        setWebtoonWholePageZoom(100);
        return true;
    case WebtoonDisplayState::ReadWhole:
        setWebtoonSourceZoom(100);
        return true;
    case WebtoonDisplayState::CutSliced:
        setCutSliceZoom(100);
        return true;
    case WebtoonDisplayState::ReadSliced:
        setZoomFactor(100);
        updatePage();
        return true;
    case WebtoonDisplayState::Reader:
    default:
        return false;
    }
}

void Viewer::setCutSliceZoom(int percent)
{
    const int wanted = qBound(30, percent, 500);
    if (wanted == zoom) {
        return;
    }
    zoom = wanted;
    Configuration::getConfiguration().setWebtoonCutSliceZoom(wanted);
    // The page is a frozen picture: lay the same picture out at the new size,
    // so the marks stay on the same rows of the drawing and the draft is not
    // cut again by a display key (W112, 0058).
    reapplyCutSliceDisplay();
    emit zoomUpdated(zoom);
}

void Viewer::reapplyCutSliceDisplay()
{
    if (!webtoonLineCutActive || webtoonCutWholePage) {
        return;
    }
    if (webtoonCutPreview) {
        // The preview is already live; a fit change lays it out without asking
        // for a new freeze (W90, 0045).
        updatePage();
        return;
    }
    if (!webtoonCutFreeze.valid || webtoonCutFreeze.image.isNull()) {
        // The session has no frozen picture yet: this is its first layout.
        updatePage();
        return;
    }
    // A display key is not an edit: scale the picture the session is drawing on
    // instead of asking Render for the slice the draft now leaves current
    // (W112, 0058).
    layoutFrozenWebtoonCutPage();
}

void Viewer::layoutFrozenWebtoonCutPage()
{
    if (!webtoonLineCutActive || webtoonCutWholePage || webtoonCutPreview || !webtoonCutFreeze.valid ||
        webtoonCutFreeze.image.isNull() || content == nullptr) {
        return;
    }

    cancelZoomPreview();
    resizePreviewFinishTimer->stop();
    resizePreviewActive = false;

    QSize pagefit = webtoonCutFreeze.image.size();
    const bool stretchImages = Configuration::getConfiguration().getEnlargeImages();
    const YACReader::FitMode fitmode = static_cast<YACReader::FitMode>(currentDisplayFit());
    switch (fitmode) {
    case YACReader::FitMode::FullRes:
        break;
    case YACReader::FitMode::ToWidth:
        if (!stretchImages && width() > pagefit.width()) {
            break;
        }
        pagefit.scale(width(), 0, Qt::KeepAspectRatioByExpanding);
        break;
    case YACReader::FitMode::ToHeight:
        if (!stretchImages && height() > pagefit.height()) {
            break;
        }
        pagefit.scale(0, height(), Qt::KeepAspectRatioByExpanding);
        break;
    case YACReader::FitMode::FullPage:
    default:
        pagefit.scale(size(), Qt::KeepAspectRatio);
        break;
    }
    if (zoom != 100) {
        pagefit.scale(floor(pagefit.width() * zoom / 100.0f), 0, Qt::KeepAspectRatioByExpanding);
    }
    if (pagefit.isEmpty()) {
        return;
    }

    content->resize(pagefit);
    const qreal dpr = devicePixelRatioF();
    const ScaleMethod method = scalingOverride >= 0
            ? static_cast<ScaleMethod>(scalingOverride)
            : Configuration::getConfiguration().getScalingMethod();
    QPixmap page = scalePixmap(webtoonCutFreeze.image, qRound(pagefit.width() * dpr),
                               qRound(pagefit.height() * dpr), method);
    page.setDevicePixelRatio(dpr);
    content->setPixmap(page);
    content->setBookFoldShadow(false, 0.0, Qt::Horizontal);
    content->update();

    updateMarkBadge();
    updateWebtoonCutOverlay();
    placeNote();
    emit backgroundChanges();
}

void Viewer::setWebtoonSourceZoom(int percent)
{
    if (webtoonDisplayState != WebtoonDisplayState::ReadWhole || !webtoonOriginalStripShown()) {
        return;
    }
    const int wanted = qBound(30, percent, 500);
    zoom = wanted;
    Configuration::getConfiguration().setWebtoonReadWholeZoom(wanted);
    if (continuousViewModel != nullptr) {
        continuousViewModel->setZoomFactor(wanted);
    }
    continuousWidget->invalidateScaledImageCache();
    updateWebtoonWholePageOverlays();
    if (zoomHud != nullptr) {
        zoomHud->setText(QStringLiteral("<span style=\"color:white; font-size:12px;\">%1%</span>").arg(wanted));
        positionZoomHud();
        zoomHud->show();
        if (zoomHudHideTimer != nullptr) {
            zoomHudHideTimer->start(1200);
        }
    }
    emit zoomUpdated(wanted);
}

void Viewer::stepWebtoonSourceZoom(int direction)
{
    if (webtoonDisplayState != WebtoonDisplayState::ReadWhole || direction == 0) {
        return;
    }
    setWebtoonSourceZoom(zoom + (direction > 0 ? 10 : -10));
}

void Viewer::setWebtoonViewSource(bool source)
{
    setWebtoonViewSourceInternal(source, true);
}

void Viewer::setWebtoonViewSourceInternal(bool source, bool store)
{
    if (render == nullptr) {
        return;
    }
    if (webtoonLineCutActive) {
        // Inside the manual cut the same Original / Sliced axis chooses between
        // the cut's whole page and its sliced page.
        setWebtoonCutWholePageInternal(source, store);
        return;
    }
    if (webtoonViewSource == source) {
        return;
    }
    if (source && !render->isWebtoonActive()) {
        return;
    }

    if (source) {
        if (webtoonCutPreview) {
            setWebtoonCutPreview(false);
        }
        clearWebtoonPeek();
        webtoonViewSource = true;
        if (store) {
            Configuration::getConfiguration().setWebtoonViewSource(true);
        }
        updateWebtoonDisplayState();
        if (webtoonDisplayState == WebtoonDisplayState::ReadWhole) {
            positionWebtoonReadWholeOnCurrentBand();
            ensureWebtoonStripPagesInView();
            updateWebtoonWholePageOverlays();
        }
        emit webtoonViewSourceChanged(true);
        updateNote();
        updateWebtoonPanel();
        return;
    }

    // The reader may have scrolled the original-page strip: coming back lands
    // on the slice that shows the row in the middle of the view.
    int page = -1;
    int row = 0;
    const bool hasPosition = webtoonStripCenterPosition(&page, &row);
    webtoonViewSource = false;
    if (store) {
        Configuration::getConfiguration().setWebtoonViewSource(false);
    }
    updateWebtoonDisplayState();
    if (hasPosition) {
        render->goToSourceRow(page, row);
    }
    updatePage();
    updateWebtoonCutOverlay();
    emit webtoonViewSourceChanged(false);
    updateNote();
    updateWebtoonPanel();
}

bool Viewer::webtoonOriginalStripShown() const
{
    if (render == nullptr || !render->isWebtoonActive()) {
        return false;
    }
    if (webtoonLineCutActive) {
        return webtoonCutWholePage;
    }
    return webtoonViewSource;
}

void Viewer::applyWebtoonStripPageSizes()
{
    if (render == nullptr || continuousViewModel == nullptr || !render->hasLoadedComic()) {
        return;
    }
    const int count = int(render->numPages());
    if (count <= 0) {
        return;
    }
    QVector<QSize> sizes;
    sizes.reserve(count);
    bool any = false;
    for (int page = 0; page < count; ++page) {
        const QSize size = render->webtoonPageSize(page);
        any = any || size.isValid();
        sizes.append(size);
    }
    if (any) {
        continuousViewModel->setPageNaturalSizes(sizes);
    }
}

void Viewer::applyWebtoonReadWholeDisplay()
{
    if (webtoonDisplayState != WebtoonDisplayState::ReadWhole || !webtoonOriginalStripShown() ||
        continuousViewModel == nullptr) {
        return;
    }
    applyWebtoonStripPageSizes();
    continuousViewModel->setFixedScale(0.0);
    continuousViewModel->setFitMode(storedFitMode(Configuration::getConfiguration().getWebtoonReadWholeFit()));
    continuousViewModel->setZoomFactor(zoom);
    continuousWidget->invalidateScaledImageCache();
    updateWebtoonWholePageOverlays();
}

void Viewer::applyWebtoonOriginalStripDisplay()
{
    if (!webtoonOriginalStripShown()) {
        return;
    }
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole) {
        applyWebtoonReadWholeDisplay();
    } else if (webtoonDisplayState == WebtoonDisplayState::CutWhole) {
        applyWebtoonCutWholePageScale();
        updateWebtoonWholePageOverlays();
    }
}

void Viewer::enterWebtoonOriginalStrip()
{
    if (webtoonStripOwnsContinuous) {
        applyWebtoonOriginalStripDisplay();
        return;
    }
    webtoonStripContinuousBefore = continuousScroll;
    webtoonStripRotationBefore = continuousRotation;
    webtoonStripOwnsContinuous = true;
    if (!continuousScroll) {
        applyContinuousScrollMode(true, false, false);
    } else {
        continuousViewModel->setFixedScale(0.0);
        continuousViewModel->setFitMode(ContinuousViewModel::FitMode::Width);
    }
    // The cut rows are rows of the upright page: the strip is shown upright
    // while the original pages are inspected or edited, whatever the reader
    // did to the book.
    if (continuousRotation != 0) {
        continuousRotation = 0;
        continuousPageProvider->setRotation(0);
        continuousPageProvider->invalidate();
        continuousWidget->invalidateScaledImageCache();
    }
    applyWebtoonOriginalStripDisplay();
    ensureWebtoonStripPagesInView();
}

void Viewer::leaveWebtoonOriginalStrip()
{
    if (!webtoonStripOwnsContinuous) {
        hideWebtoonWholeOverlays();
        return;
    }
    const bool restoreContinuous = webtoonStripContinuousBefore;
    const int restoreRotation = webtoonStripRotationBefore;
    webtoonStripOwnsContinuous = false;
    if (continuousViewModel != nullptr) {
        continuousViewModel->setFixedScale(0.0);
        continuousViewModel->setFitMode(ContinuousViewModel::FitMode::Width);
    }
    if (!restoreContinuous && continuousScroll) {
        applyContinuousScrollMode(false, false, false);
    } else if (restoreContinuous && !continuousScroll) {
        applyContinuousScrollMode(true, false, false);
    }
    continuousRotation = restoreRotation;
    continuousPageProvider->setRotation(continuousRotation);
    continuousPageProvider->invalidate();
    continuousWidget->invalidateScaledImageCache();
    hideWebtoonWholeOverlays();
}

void Viewer::ensureWebtoonStripPagesInView()
{
    if (render == nullptr || continuousViewModel == nullptr || !webtoonOriginalStripShown() ||
        continuousViewModel->numPages() <= 0) {
        return;
    }
    const int numPages = continuousViewModel->numPages();
    const int viewportHeight = continuousViewModel->viewportHeight() > 0 ? continuousViewModel->viewportHeight()
                                                                         : viewport()->height();
    const int top = continuousViewModel->scrollY();
    const int bottom = top + qMax(1, viewportHeight) - 1;
    const int first = qBound(0, continuousViewModel->pageAtY(top) - 2, numPages - 1);
    const int last = qBound(0, continuousViewModel->pageAtY(bottom) + 2, numPages - 1);
    for (int page = first; page <= last; ++page) {
        render->prepareWebtoonPage(page);
    }
    if (continuousPageProvider != nullptr) {
        continuousPageProvider->requestRange(qMax(0, first - 1), qMin(numPages - 1, last + 1));
    }
}

bool Viewer::webtoonStripCenterPosition(int *page, int *row) const
{
    if (render == nullptr || continuousViewModel == nullptr || continuousViewModel->numPages() <= 0 ||
        !webtoonOriginalStripShown()) {
        return false;
    }
    const int center = continuousViewModel->scrollY() + qMax(0, continuousViewModel->viewportHeight()) / 2;
    const int found = continuousViewModel->pageAtY(center);
    if (found < 0) {
        return false;
    }
    const int pageTop = continuousViewModel->yPositionForPage(found);
    const int scaledHeight = continuousViewModel->scaledPageSize(found).height();
    const QSize stored = render->webtoonPageSize(found);
    int foundRow = 0;
    if (scaledHeight > 0 && stored.height() > 0) {
        foundRow = qBound(0, qRound(qreal(center - pageTop) / scaledHeight * stored.height()), stored.height());
    }
    if (page != nullptr) {
        *page = found;
    }
    if (row != nullptr) {
        *row = foundRow;
    }
    return true;
}

void Viewer::positionWebtoonReadWholeOnCurrentBand()
{
    if (webtoonDisplayState != WebtoonDisplayState::ReadWhole || !webtoonOriginalStripShown() ||
        render == nullptr || continuousViewModel == nullptr || continuousViewModel->numPages() <= 0) {
        return;
    }
    const int numPages = continuousViewModel->numPages();
    const int viewportHeight = qMax(1, viewport()->height());
    const QVector<Webtoon::Slice> bands = currentWebtoonBands();
    int target = 0;
    if (bands.size() > 1) {
        const int joinPage = qBound(0, int(bands.last().sourcePage), numPages - 1);
        target = continuousViewModel->yPositionForPage(joinPage) - viewportHeight / 2;
    } else if (!bands.isEmpty()) {
        const Webtoon::Slice &band = bands.first();
        const int page = qBound(0, int(band.sourcePage), numPages - 1);
        const QSize size = render->webtoonPageSize(page);
        const QSize scaled = continuousViewModel->scaledPageSize(page);
        const int pageTop = continuousViewModel->yPositionForPage(page);
        if (scaled.height() <= viewportHeight || size.height() <= 0) {
            target = pageTop;
        } else {
            const qreal rowScale = qreal(scaled.height()) / size.height();
            const int bandTop = pageTop + qRound(band.top * rowScale);
            const int bandHeight = qRound(band.height() * rowScale);
            target = bandTop - qMax(0, viewportHeight - bandHeight) / 2;
        }
    }
    continuousViewModel->setScrollYFromUser(qMax(0, target));
    ensureWebtoonStripPagesInView();
}

void Viewer::updateWebtoonOriginalStrip()
{
    if (!webtoonOriginalStripShown()) {
        hideWebtoonWholeOverlays();
        return;
    }
    applyWebtoonStripPageSizes();
    updateWebtoonWholePageOverlays();
}

WebtoonCutOverlay *Viewer::webtoonCutOverlayAt(int index)
{
    while (webtoonCutOverlays.size() <= index) {
        auto *overlay = new WebtoonCutOverlay(viewport());
        overlay->hide();
        overlay->setAutomaticColor(QColor(238, 238, 242));
        overlay->setDisabledColor(QColor(140, 140, 148));
        if (AppearanceConfiguration *appearance = ThemeManager::instance().getAppearanceConfiguration()) {
            overlay->setCutColor(appearance->cutInOutColor());
            overlay->setRemovalColor(appearance->cutRemovalColor());
            connect(appearance, &AppearanceConfiguration::cutColorsChanged, overlay, [overlay, appearance] {
                overlay->setCutColor(appearance->cutInOutColor());
                overlay->setRemovalColor(appearance->cutRemovalColor());
            });
        }
        connect(overlay, &WebtoonCutOverlay::cutRequested, this, &Viewer::requestWebtoonCut);
        connect(overlay, &WebtoonCutOverlay::cutRemoved, this, &Viewer::removeWebtoonCut);
        connect(overlay, &WebtoonCutOverlay::discardToggled, this, &Viewer::toggleWebtoonRegion);
        connect(overlay, &WebtoonCutOverlay::compressedToggled, this, &Viewer::toggleWebtoonKeepFromStrip);
        connect(overlay, &WebtoonCutOverlay::lineSelected, this, &Viewer::selectWebtoonLine);
        connect(overlay, &WebtoonCutOverlay::lineMoved, this, &Viewer::moveWebtoonLine);
        connect(overlay, &WebtoonCutOverlay::focusGuardUsed, this, &Viewer::clearWebtoonFocusClickGuard);
        connect(overlay, &WebtoonCutOverlay::contextMenuRequested, this,
                &Viewer::webtoonCutContextMenuRequested);
        overlay->setFocusClickGuard(webtoonFocusClickGuard);
        webtoonCutOverlays.append(overlay);
    }
    return webtoonCutOverlays.at(index);
}

WebtoonCutOverlay *Viewer::webtoonWholeOverlayAt(int index)
{
    while (webtoonWholeOverlays.size() <= index) {
        auto *overlay = new WebtoonCutOverlay(continuousWidget);
        overlay->hide();
        overlay->setAutomaticColor(QColor(238, 238, 242));
        overlay->setDisabledColor(QColor(140, 140, 148));
        overlay->setRegionPickEnabled(true);
        if (AppearanceConfiguration *appearance = ThemeManager::instance().getAppearanceConfiguration()) {
            overlay->setCutColor(appearance->cutInOutColor());
            overlay->setRemovalColor(appearance->cutRemovalColor());
            connect(appearance, &AppearanceConfiguration::cutColorsChanged, overlay, [overlay, appearance] {
                overlay->setCutColor(appearance->cutInOutColor());
                overlay->setRemovalColor(appearance->cutRemovalColor());
            });
        }
        connect(overlay, &WebtoonCutOverlay::cutRequested, this, &Viewer::requestWebtoonCut);
        connect(overlay, &WebtoonCutOverlay::cutRemoved, this, &Viewer::removeWebtoonCut);
        connect(overlay, &WebtoonCutOverlay::discardToggled, this, &Viewer::toggleWebtoonRegion);
        connect(overlay, &WebtoonCutOverlay::compressedToggled, this, &Viewer::toggleWebtoonKeep);
        connect(overlay, &WebtoonCutOverlay::lineSelected, this, &Viewer::selectWebtoonLine);
        connect(overlay, &WebtoonCutOverlay::lineMoved, this, &Viewer::moveWebtoonLine);
        connect(overlay, &WebtoonCutOverlay::focusGuardUsed, this, &Viewer::clearWebtoonFocusClickGuard);
        connect(overlay, &WebtoonCutOverlay::contextMenuRequested, this,
                &Viewer::webtoonCutContextMenuRequested);
        overlay->setFocusClickGuard(webtoonFocusClickGuard);
        webtoonWholeOverlays.append(overlay);
    }
    return webtoonWholeOverlays.at(index);
}

void Viewer::hideWebtoonWholeOverlays()
{
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonWholeOverlays)) {
        overlay->cancelPreview();
        overlay->clearSelection();
        overlay->hide();
    }
}

QVector<Webtoon::Slice> Viewer::webtoonCutWholeBands() const
{
    if (!webtoonFrozenBands.isEmpty()) {
        return webtoonFrozenBands;
    }
    return currentWebtoonBands();
}

QVector<Webtoon::Slice> Viewer::webtoonStripBands() const
{
    if (webtoonLineCutActive && webtoonCutWholePage) {
        return webtoonCutWholeBands();
    }
    return currentWebtoonBands();
}

void Viewer::setWebtoonCurrentRegion(int page, int top)
{
    if (!webtoonCutWholePage || render == nullptr || page < 0) {
        return;
    }
    // The slice that contains the row becomes the session's slice: a region of
    // a joined pair keeps the pair, because the render names the virtual page
    // the row belongs to.
    render->goToSourceRow(page, top);
    const QVector<Webtoon::Slice> bands = currentWebtoonBands();
    if (!bands.isEmpty()) {
        webtoonFrozenBands = bands;
    }
    webtoonFreezeRefresh = true;
    updateWebtoonCutOverlay();
    updateWebtoonPanel();
    emit webtoonStripFollowRequested();
}

void Viewer::setWebtoonManualWholePage(bool whole)
{
    setWebtoonCutWholePageInternal(whole, true);
}

void Viewer::setWebtoonCutPreview(bool preview)
{
    if (webtoonCutPreview == preview) {
        return;
    }
    if (!webtoonLineCutActive || render == nullptr || !render->isWebtoonActive()) {
        return;
    }
    // The whole page is the other look at the draft. Leaving it lands the sliced
    // page on the current cut region, which is the slice the preview shows.
    if (preview && webtoonCutWholePage) {
        setWebtoonCutWholePageInternal(false, true);
    }
    webtoonCutPreview = preview;
    if (preview) {
        // The draft's result comes off the frozen page: the sliced page is live
        // and the marks are hidden, so the reader sees the cut the layer makes.
        webtoonCutFreeze = WebtoonCutFreeze();
        webtoonFreezeRefresh = false;
        hideWebtoonCutOverlays();
        updatePage();
    } else {
        // A view switch: the slice that was previewed is frozen as the editing
        // canvas, with the marks on it (W87, W90).
        webtoonFreezeRefresh = true;
        updatePage();
    }
    updateWebtoonCutOverlay();
    updateWebtoonPanel();
    updateNote();
    emit webtoonCutPreviewChanged(preview);
}

void Viewer::setWebtoonCutWholePageInternal(bool whole, bool store)
{
    if (webtoonCutWholePage == whole) {
        return;
    }
    if (!webtoonLineCutActive || render == nullptr || !render->isWebtoonActive()) {
        return;
    }

    const bool wasAxisOriginal = webtoonViewSource;
    if (whole) {
        // The preview is the other look at the draft: one at a time.
        if (webtoonCutPreview) {
            setWebtoonCutPreview(false);
        }
        const QVector<Webtoon::Slice> bands = webtoonCutWholeBands();
        if (bands.isEmpty()) {
            return;
        }
        webtoonCutWholePage = true;
        webtoonViewSource = true;
        if (store) {
            Configuration::getConfiguration().setWebtoonViewSource(true);
        }
        webtoonCutWholeReferencePage = qBound(0, int(bands.first().sourcePage), int(render->numPages()) - 1);
        updateWebtoonDisplayState();
        // The original-page look of the cut opens on the current cut. If the
        // strip was already up (entering the cut from the original-page
        // browser), its layout still has to land on that cut.
        if (continuousViewModel != nullptr && continuousViewModel->numPages() > 0) {
            applyWebtoonCutWholePagePosition();
        }
        // The mode switch and provider invalidation lay the strip out once more
        // after this return: ask again so the cut opens in view.
        QTimer::singleShot(0, this, [this] {
            if (webtoonCutWholePage) {
                applyWebtoonCutWholePagePosition();
            }
        });
        updateWebtoonCutOverlay();
        updateNote();
        updateWebtoonPanel();
        emit webtoonCutWholePageChanged(true);
        if (!wasAxisOriginal) {
            emit webtoonViewSourceChanged(true);
        }
        return;
    }

    // Back to the sliced page of the session.
    const QVector<Webtoon::Slice> bands = webtoonCutWholeBands();
    webtoonCutWholePage = false;
    webtoonViewSource = false;
    if (store) {
        Configuration::getConfiguration().setWebtoonViewSource(false);
    }
    webtoonFreezeRefresh = true;
    updateWebtoonDisplayState();
    if (!continuousScroll && render != nullptr && render->isWebtoonActive()) {
        // The sliced page lands on the region the session is on.
        if (!bands.isEmpty()) {
            render->goToSourceRow(bands.first().sourcePage, bands.first().top);
        }
        updatePage();
    }
    updateWebtoonCutOverlay();
    updateWebtoonPanel();
    updateNote();
    emit webtoonCutWholePageChanged(false);
    if (wasAxisOriginal) {
        emit webtoonViewSourceChanged(false);
    }
}

void Viewer::applyWebtoonCutWholePageScale()
{
    if (continuousViewModel == nullptr || render == nullptr) {
        return;
    }
    // The strip lays every page out from the sizes the book already knows, before
    // anything is decoded: the cut rows are measured against them, and a page
    // that arrives later must not resize the book under the pointer.
    applyWebtoonStripPageSizes();
    const QVector<Webtoon::Slice> bands = webtoonCutWholeBands();
    if (bands.isEmpty()) {
        return;
    }
    const int reference = qBound(0, webtoonCutWholeReferencePage >= 0 ? webtoonCutWholeReferencePage : bands.first().sourcePage,
                                 int(render->numPages()) - 1);
    const QSize size = render->webtoonPageSize(reference);
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0) {
        return;
    }
    const qreal viewportWidth = qMax(1, viewport()->width());
    const qreal viewportHeight = qMax(1, viewport()->height());
    const qreal widthScale = viewportWidth / size.width();
    const qreal heightScale = viewportHeight / size.height();
    qreal scale = 1.0;
    switch (storedFitMode(webtoonCutWholePageFit)) {
    case ContinuousViewModel::FitMode::Height:
        scale = heightScale;
        break;
    case ContinuousViewModel::FitMode::Page:
        scale = qMin(widthScale, heightScale);
        break;
    case ContinuousViewModel::FitMode::FullSize:
        scale = 1.0;
        break;
    case ContinuousViewModel::FitMode::Width:
    default:
        scale = widthScale;
        break;
    }
    if (bands.size() > 1) {
        // A slice that joins two files is shown as one page: the join is in the
        // middle, each original page takes half the window, and the farther cut
        // is what has to fit.
        const qreal half = qMax(bands.first().height(), bands.last().height());
        scale = qMin(scale, viewportHeight / qMax<qreal>(1.0, 2.0 * half));
    }
    scale *= qMax(1, webtoonCutWholePageZoom) / 100.0;

    // The strip's fit and zoom are its own: the reading zoom is never multiplied
    // in, and no other display's fit or zoom is read here.
    continuousViewModel->setFixedScale(scale);
}

void Viewer::applyWebtoonCutWholePagePosition()
{
    if (!webtoonCutWholePage || continuousViewModel == nullptr || continuousViewModel->numPages() <= 0) {
        return;
    }
    const QVector<Webtoon::Slice> bands = webtoonCutWholeBands();
    if (bands.isEmpty()) {
        return;
    }
    const int viewportHeight = qMax(1, viewport()->height());
    int target = 0;
    if (bands.size() > 1) {
        // The join is the top of the second file page: the first page ends
        // there, and the two are adjacent in the strip.
        const int joinPage = qBound(0, int(bands.last().sourcePage), continuousViewModel->numPages() - 1);
        target = continuousViewModel->yPositionForPage(joinPage) - viewportHeight / 2;
    } else {
        const Webtoon::Slice &band = bands.first();
        const int page = qBound(0, int(band.sourcePage), continuousViewModel->numPages() - 1);
        const QSize size = render != nullptr ? render->webtoonPageSize(page) : QSize();
        const QSize scaled = continuousViewModel->scaledPageSize(page);
        const int pageTop = continuousViewModel->yPositionForPage(page);
        if (scaled.height() <= viewportHeight || size.height() <= 0) {
            // The original page fits: the session opens on the whole page.
            target = pageTop;
        } else {
            // The view is zoomed in: the slice being cut is what has to be seen.
            const qreal rowScale = qreal(scaled.height()) / size.height();
            const int bandTop = pageTop + qRound(band.top * rowScale);
            const int bandHeight = qRound(band.height() * rowScale);
            target = bandTop - qMax(0, viewportHeight - bandHeight) / 2;
        }
    }
    continuousViewModel->setScrollYFromUser(qMax(0, target));
    ensureWebtoonStripPagesInView();
}

void Viewer::scrollWebtoonWholePageToBand(const Webtoon::Slice &band)
{
    if (!webtoonOriginalStripShown() || continuousViewModel == nullptr || render == nullptr ||
        continuousViewModel->numPages() <= 0) {
        return;
    }
    const int page = qBound(0, int(band.sourcePage), continuousViewModel->numPages() - 1);
    const QSize size = render->webtoonPageSize(page);
    const QSize scaled = continuousViewModel->scaledPageSize(page);
    const qreal rowScale = size.height() > 0 ? qreal(scaled.height()) / size.height() : 1.0;
    continuousViewModel->setScrollYFromUser(continuousViewModel->yPositionForPage(page) + qRound(band.top * rowScale));
}

void Viewer::updateWebtoonWholePageOverlays()
{
    if (!webtoonOriginalStripShown() || render == nullptr || continuousViewModel == nullptr ||
        continuousWidget == nullptr || continuousViewModel->numPages() <= 0) {
        hideWebtoonWholeOverlays();
        return;
    }

    const bool editable = webtoonLineCutActive && webtoonCutWholePage && render != nullptr &&
            !render->isWebtoonProvisionalView();
    const int numPages = continuousViewModel->numPages();
    const int viewportHeight = continuousViewModel->viewportHeight() > 0 ? continuousViewModel->viewportHeight()
                                                                         : viewport()->height();
    const int top = continuousViewModel->scrollY();
    const int bottom = top + qMax(1, viewportHeight) - 1;
    int first = qBound(0, continuousViewModel->pageAtY(top) - 1, numPages - 1);
    int last = qBound(0, continuousViewModel->pageAtY(bottom) + 1, numPages - 1);

    const QVector<Webtoon::Slice> bands = webtoonStripBands();
    for (const Webtoon::Slice &band : bands) {
        first = qMin(first, int(band.sourcePage));
        last = qMax(last, int(band.sourcePage));
    }

    const int overhang = Configuration::getConfiguration().getWebtoonCutLineOverhang();
    const Webtoon::UserMarks marks = render->userMarks();
    int shown = 0;
    for (int page = first; page <= last; ++page) {
        const QSize size = render->webtoonPageSize(page);
        const QRect rect = continuousWidget->pageRectFor(page);
        if (!size.isValid() || size.height() <= 0 || rect.isEmpty()) {
            continue;
        }
        WebtoonCutOverlay *overlay = webtoonWholeOverlayAt(shown++);
        overlay->setOverhang(overhang);
        // The page tall as its rectangle and wider by the overhang on each side:
        // a line sticks out of the drawing, and two touching pages never overlap.
        overlay->setGeometry(rect.x() - overhang, rect.y(), rect.width() + 2 * overhang, rect.height());
        overlay->setPage(page, size.height());
        overlay->setRowWindow(0, qreal(rect.height()) / size.height());
        overlay->clearFrozenImage();
        overlay->setRegions(Webtoon::buildPageRegions(page, size.height(),
                                                      render->webtoonBoundariesForPage(page), marks)
                                    .regions);
        overlay->setCompressedRanges(page, webtoonCompressedRangesForPage(page));

        // The three kinds of line, as the sliced page names them.
        QVector<int> automaticRows;
        QVector<int> disabledRows;
        QVector<int> userRows;
        const QVector<int> machineRows = render->webtoonAutomaticBoundariesForPage(page);
        for (const int row : machineRows) {
            if (row > 0 && row < size.height()) {
                automaticRows.append(row);
            }
        }
        for (const Webtoon::UserCut &cut : std::as_const(marks.cuts)) {
            if (cut.page == page && cut.row > 0 && cut.row < size.height()) {
                userRows.append(int(cut.row));
            }
        }
        for (const Webtoon::DisabledCut &cut : std::as_const(marks.disabledCuts)) {
            if (cut.page == page && cut.row > 0 && cut.row < size.height() && machineRows.contains(int(cut.row))) {
                disabledRows.append(int(cut.row));
            }
        }
        automaticRows.erase(std::remove_if(automaticRows.begin(), automaticRows.end(),
                                           [&userRows, &disabledRows](int row) {
                                               return userRows.contains(row) || disabledRows.contains(row);
                                           }),
                            automaticRows.end());
        overlay->setLines(automaticRows, disabledRows, userRows);
        overlay->setFrameEdges(true, true, true, true);
        overlay->clearSeam();

        bool onCurrent = false;
        for (const Webtoon::Slice &band : bands) {
            if (band.sourcePage == page) {
                overlay->setCurrentRegion(page, band.top, band.bottom);
                onCurrent = true;
                break;
            }
        }
        if (!onCurrent) {
            overlay->setCurrentRegion(-1, 0, 0);
        }
        if (editable && webtoonSelectedLine > 0) {
            overlay->setSelectedLine(webtoonSelectedPage, webtoonSelectedLine);
        } else {
            overlay->clearSelection();
        }
        overlay->setDrawingEnabled(editable);
        overlay->show();
        overlay->raise();
    }

    for (int index = shown; index < webtoonWholeOverlays.size(); ++index) {
        webtoonWholeOverlays.at(index)->cancelPreview();
        webtoonWholeOverlays.at(index)->clearSelection();
        webtoonWholeOverlays.at(index)->hide();
    }
}

void Viewer::hideWebtoonCutOverlays()
{
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonCutOverlays)) {
        overlay->cancelPreview();
        overlay->hide();
    }
}

void Viewer::armWebtoonFocusClickGuard()
{
    if (!webtoonLineCutActive || webtoonFocusClickGuard) {
        return;
    }
    webtoonFocusClickGuard = true;
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonCutOverlays)) {
        overlay->setFocusClickGuard(true);
    }
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonWholeOverlays)) {
        overlay->setFocusClickGuard(true);
    }
}

void Viewer::clearWebtoonFocusClickGuard()
{
    webtoonFocusClickGuard = false;
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonCutOverlays)) {
        overlay->setFocusClickGuard(false);
    }
    for (WebtoonCutOverlay *overlay : std::as_const(webtoonWholeOverlays)) {
        overlay->setFocusClickGuard(false);
    }
}

bool Viewer::webtoonCanvasOwnedByDraft() const
{
    // A pending refresh does not end the ownership: the old frozen picture is
    // still the canvas on screen until the new slice has been rendered.
    return webtoonLineCutActive && !webtoonCutWholePage && !webtoonCutPreview && webtoonCutFreeze.valid &&
            content != nullptr;
}

void Viewer::ensureFrozenCanvasActive()
{
    if (content == nullptr || widget() == content) {
        return;
    }
    // `QScrollArea::setWidget()` resets the scrollbar to its minimum. The frozen
    // canvas keeps the position the reader had, so save it and put it back; the
    // overlays are laid out again because the label has left and come back.
    const int value = verticalScrollBar()->value();
    setActiveWidget(content);
    verticalScrollBar()->setValue(qBound(0, value, verticalScrollBar()->maximum()));
    content->update();
    updateWebtoonCutOverlay();
}

bool Viewer::webtoonFrozenCutAnchor(int *page, int *row) const
{
    if (!webtoonLineCutActive || webtoonCutWholePage || webtoonViewSource || !webtoonCutFreeze.valid) {
        return false;
    }
    if (page != nullptr) {
        *page = webtoonCutFreeze.page;
    }
    if (row != nullptr) {
        *row = webtoonCutFreeze.top;
    }
    return true;
}

void Viewer::captureWebtoonCutFreeze(const QPixmap &page)
{
    if (!webtoonLineCutActive || webtoonCutWholePage || webtoonCutPreview || render == nullptr || content == nullptr) {
        return;
    }
    // Only the picture of the slice Render names can be frozen: a turn that is
    // still rendering leaves the previous picture on the label, and freezing it
    // under the rows of the new slice would put the marks on another drawing.
    if (!render->currentPageHoldsCurrentSlice()) {
        return;
    }
    int pageNumber = 0;
    int top = 0;
    int bottom = 0;
    int bands = 0;
    Webtoon::CutRule rule;
    if (!render->currentWebtoonCut(&pageNumber, &top, &bottom, &bands, &rule) || bands <= 0) {
        return;
    }
    const QVector<Webtoon::Slice> bandList = currentWebtoonBands();
    if (bandList.isEmpty()) {
        return;
    }
    QPixmap image = page;
    if (image.isNull()) {
        return;
    }
    // The one frozen image is drawn band by band, and the bands are measured in
    // its own pixels. Keep it at one pixel per device pixel so the crop means
    // the same thing on every screen; the label's scaled copy is not the source.
    const qreal dpr = image.devicePixelRatio();
    if (dpr > 0.0 && !qFuzzyCompare(dpr, 1.0)) {
        QPixmap plain(qMax(1, qRound(image.width() / dpr)), qMax(1, qRound(image.height() / dpr)));
        plain.fill(Qt::transparent);
        QPainter painter(&plain);
        painter.drawPixmap(plain.rect(), image);
        painter.end();
        image = plain;
    }
    webtoonCutFreeze = WebtoonCutFreeze();
    webtoonCutFreeze.valid = true;
    webtoonCutFreeze.page = pageNumber;
    webtoonCutFreeze.top = top;
    webtoonCutFreeze.bottom = bottom;
    webtoonCutFreeze.bands = int(bandList.size());
    webtoonCutFreeze.pageSize = render->webtoonPageSize(pageNumber);
    webtoonCutFreeze.bandList = bandList;
    webtoonCutFreeze.image = image;
    // The whole-page view is opened from the session's own bands: when a keep or
    // an edge move re-freezes the sliced page, the whole page has to follow that
    // slice and not the one the session opened on.
    webtoonFrozenBands = bandList;
}

void Viewer::updateWebtoonCutOverlay()
{
    if (webtoonOriginalStripShown()) {
        // The original-page strip draws one overlay per file page, laid over the
        // pages the reader can see; it is read-only while browsing and editable
        // inside the manual cut.
        hideWebtoonCutOverlays();
        updateWebtoonWholePageOverlays();
        return;
    }
    if (!webtoonCutOverlays.isEmpty()) {
        hideWebtoonWholeOverlays();
    }
    if (webtoonCutOverlays.isEmpty()) {
        return;
    }
    if (!webtoonLineCutActive || webtoonCutPreview || render == nullptr ||
        !render->isWebtoonActive() || continuousScroll || widget() != content || content->size().isEmpty() ||
        !webtoonCutFreeze.valid) {
        // A page whose frozen image is not taken yet is not drawn on: the label
        // is about to change, and a mark laid out on the old size would sit on a
        // different drawing. The strip and the source view stay usable.
        hideWebtoonCutOverlays();
        return;
    }

    const QVector<Webtoon::Slice> &bands = webtoonCutFreeze.bandList;
    const QPixmap &frozen = webtoonCutFreeze.image;
    const QRect pageGeometry(content->mapTo(viewport(), QPoint(0, 0)), content->size());
    if (bands.isEmpty() || frozen.isNull() || pageGeometry.isEmpty()) {
        hideWebtoonCutOverlays();
        return;
    }

    int totalRows = 0;
    for (const Webtoon::Slice &band : std::as_const(bands)) {
        totalRows += qMax(0, band.height());
    }
    if (totalRows <= 0) {
        hideWebtoonCutOverlays();
        return;
    }

    // The frozen image stacks the bands at their stored heights and is scaled as
    // one image, so a stored row is the same number of pixels in every band.
    const qreal pixelsPerRow = qreal(pageGeometry.height()) / totalRows;
    const qreal imageRowsPerRow = qreal(frozen.height()) / totalRows;
    const int overhang = Configuration::getConfiguration().getWebtoonCutLineOverhang();
    const Webtoon::UserMarks marks = render->userMarks();
    const bool canDraw = render->currentPageTransform() == 0 && !render->isWebtoonProvisionalView();
    int displayTop = 0;
    int shown = 0;

    for (int index = 0; index < bands.size(); ++index) {
        const Webtoon::Slice &band = bands.at(index);
        const int rows = band.height();
        if (rows <= 0) {
            continue;
        }
        const QSize size = render->webtoonPageSize(band.sourcePage);
        if (!size.isValid()) {
            continue;
        }
        const int y = pageGeometry.y() + qRound(displayTop * pixelsPerRow);
        const int yNext = pageGeometry.y() + qRound((displayTop + rows) * pixelsPerRow);
        const QRect source(0, qRound(displayTop * imageRowsPerRow), frozen.width(), qMax(1, qRound(rows * imageRowsPerRow)));

        WebtoonCutOverlay *overlay = webtoonCutOverlayAt(shown++);
        overlay->setOverhang(overhang);
        overlay->setGeometry(pageGeometry.x() - overhang, y, pageGeometry.width() + 2 * overhang,
                             qMax(1, yNext - y));
        overlay->setPage(band.sourcePage, size.height());
        overlay->setRowWindow(band.top, qreal(qMax(1, yNext - y)) / rows);
        overlay->setFrozenImage(frozen, source);
        overlay->setRegions(
                Webtoon::buildPageRegions(band.sourcePage, size.height(),
                                          render->webtoonBoundariesForPage(band.sourcePage), marks)
                        .regions);
        overlay->setCompressedRanges(band.sourcePage, webtoonCompressedRangesForPage(band.sourcePage));

        // The three kinds of line. Automatic cuts are what the machine made, even
        // the ones the reader turned off; a user line is the reader's own. A
        // disabled cut is named by the page below it, so it may have been stored
        // for another page than the one on screen.
        QVector<int> automaticRows;
        QVector<int> disabledRows;
        QVector<int> userRows;
        const QVector<int> machineRows = render->webtoonAutomaticBoundariesForPage(band.sourcePage);
        for (const int row : machineRows) {
            if (row > 0 && row < size.height()) {
                automaticRows.append(row);
            }
        }
        for (const Webtoon::UserCut &cut : std::as_const(marks.cuts)) {
            if (cut.page == band.sourcePage && cut.row > 0 && cut.row < size.height()) {
                userRows.append(int(cut.row));
            }
        }
        for (const Webtoon::DisabledCut &cut : std::as_const(marks.disabledCuts)) {
            // A disabled cut names a cut the machine made; when the run no longer
            // has one there, there is no line to turn grey.
            if (cut.page == band.sourcePage && cut.row > 0 && cut.row < size.height() &&
                machineRows.contains(int(cut.row))) {
                disabledRows.append(int(cut.row));
            }
        }
        automaticRows.erase(std::remove_if(automaticRows.begin(), automaticRows.end(),
                                           [&userRows, &disabledRows](int row) {
                                               return userRows.contains(row) || disabledRows.contains(row);
                                           }),
                            automaticRows.end());
        overlay->setLines(automaticRows, disabledRows, userRows);
        // One frozen page, one frame: the first band draws its top edge, the
        // last one its bottom edge. The junction between two bands is marked by
        // the seam below, not by two frames meeting.
        overlay->setFrameEdges(index == 0, index == bands.size() - 1, true, true);
        if (index + 1 < bands.size() && bands.at(index + 1).sourcePage != band.sourcePage) {
            overlay->setSeam(QString::number(band.sourcePage + 1) + QStringLiteral("│") +
                             QString::number(bands.at(index + 1).sourcePage + 1));
        } else {
            overlay->clearSeam();
        }
        overlay->setDrawingEnabled(canDraw);
        overlay->show();
        overlay->raise();
        displayTop += rows;
    }

    for (int index = shown; index < webtoonCutOverlays.size(); ++index) {
        webtoonCutOverlays.at(index)->cancelPreview();
        webtoonCutOverlays.at(index)->hide();
    }
}

bool Viewer::isWebtoonComic() const
{
    return render != nullptr && render->isWebtoonDetected();
}

void Viewer::setWebtoonPanelVisible(bool visible)
{
    Configuration::getConfiguration().setWebtoonPanelVisible(visible);
    updateWebtoonPanel();
}

bool Viewer::isWebtoonPanelVisible() const
{
    return webtoonToolPanel != nullptr && !webtoonToolPanel->isHidden();
}

QStringList Viewer::toolSectionIds() const
{
    QStringList ids;
    if (webtoonToolPanel == nullptr) {
        return ids;
    }
    for (YACReader::Panels::ToolSection *section : webtoonToolPanel->sections()) {
        ids.append(section->id());
    }
    return ids;
}

QString Viewer::toolSectionTitle(const QString &id) const
{
    if (YACReader::Panels::ToolPanel *window = toolWindowHolding(id)) {
        if (YACReader::Panels::ToolSection *section = window->section(id)) {
            return section->title();
        }
    }
    return QString();
}

YACReader::Panels::ToolPanel *Viewer::toolWindowHolding(const QString &id) const
{
    if (webtoonToolPanel != nullptr && webtoonToolPanel->section(id) != nullptr) {
        return webtoonToolPanel;
    }
    for (YACReader::Panels::ToolPanel *window : toolWindows) {
        if (window->section(id) != nullptr) {
            return window;
        }
    }
    return nullptr;
}

bool Viewer::isToolSectionShown(const QString &id) const
{
    YACReader::Panels::ToolPanel *window = toolWindowHolding(id);
    if (window == nullptr || !window->isVisible()) {
        return false;
    }
    YACReader::Panels::ToolSection *section = window->section(id);
    return section != nullptr && section->isVisible();
}

void Viewer::setToolSectionShown(const QString &id, bool shown)
{
    YACReader::Panels::ToolPanel *window = toolWindowHolding(id);
    if (window == nullptr) {
        return;
    }
    window->setSectionVisible(id, shown);
    if (!shown) {
        // A window that only held this block goes away with it; a block hidden
        // in a window with others leaves the window alone.
        bool anyShown = false;
        for (YACReader::Panels::ToolSection *section : window->sections()) {
            if (section->isVisible()) {
                anyShown = true;
                break;
            }
        }
        if (!anyShown && window != webtoonToolPanel) {
            window->hide();
            YACReader::Panels::PanelLayoutStore::shared().setHostVisible(window->hostId(), false);
        }
        return;
    }
    if (window != webtoonToolPanel) {
        YACReader::Panels::PanelLayoutStore::shared().setHostVisible(window->hostId(), true);
    }
    window->show();
    window->raise();
}

void Viewer::resetToolPanelLayout()
{
    if (webtoonToolPanel == nullptr) {
        return;
    }
    webtoonToolPanel->resetLayout();
    updateWebtoonPanel();
}

int Viewer::webtoonMeasuredPages() const
{
    return render != nullptr ? render->webtoonMeasuredPages() : 0;
}

int Viewer::webtoonTotalPages() const
{
    return render != nullptr ? render->webtoonTotalPages() : 0;
}

int Viewer::webtoonPagesDelivered() const
{
    return render != nullptr ? render->webtoonPagesDelivered() : 0;
}

int Viewer::webtoonCutPasses() const
{
    return render != nullptr ? render->webtoonCutPasses() : 0;
}

qint64 Viewer::webtoonCutRows() const
{
    return render != nullptr ? render->webtoonCutRows() : 0;
}

int Viewer::webtoonRunRebuilds() const
{
    return render != nullptr ? render->webtoonRunRebuilds() : 0;
}

int Viewer::webtoonPageUpdates() const
{
    return webtoonPageUpdatesMade;
}

bool Viewer::isWebtoonSweepHeld() const
{
    return render != nullptr && render->isWebtoonSweepHeld();
}

int Viewer::webtoonMeasuredContentPages() const
{
    return render != nullptr ? render->webtoonMeasuredContentPages() : 0;
}

int Viewer::webtoonSeamPairsMeasured() const
{
    return render != nullptr ? render->webtoonSeamPairsMeasured() : 0;
}

int Viewer::webtoonSeamPairsTotal() const
{
    return render != nullptr ? render->webtoonSeamPairsTotal() : 0;
}

void Viewer::updateWebtoonPanel()
{
    if (webtoonToolPanel == nullptr || render == nullptr) {
        return;
    }

    // The pane has one tool window, and it carries the task the book is in: the
    // converted webtoon's tools, or the cross-page tools of a page manga. Plain
    // browsing — a page manga with nothing to correct, a conversion that is off —
    // has neither, so the window is not there at all.
    const bool converted = render->isWebtoonSlicingEnabled() &&
            (render->isWebtoonDetected() || render->isWebtoonAnalysing());
    const bool webtoonWanted = Configuration::getConfiguration().getWebtoonPanelVisible() &&
            render->hasLoadedComic() && converted && (!continuousScroll || webtoonOriginalStripShown()) && !comparisonMode;
    const bool spreadWanted = !webtoonWanted && wantsSpreadTools();
    const bool wanted = webtoonWanted || spreadWanted;
    const bool wasVisible = !webtoonToolPanel->isHidden();

    if (wanted) {
        if (!wasVisible) {
            adoptLegacyWebtoonPanelPosition();
            // The blocks the reader tore off last time come back as windows of
            // their own, and only then is the window shown with its size.
            webtoonToolPanel->restoreDetachedSections();
            // Show first: the panel shrinks itself to the reader it finds, and
            // the place of the default corner depends on that size.
            webtoonToolPanel->show();
            webtoonToolPanel->restoreSize();
            placeWebtoonPanel();
        }
        for (YACReader::Panels::ToolPanel *window : toolWindows) {
            if (YACReader::Panels::PanelLayoutStore::shared().hostVisible(window->hostId())) {
                window->show();
            }
        }
        webtoonToolPanel->raise();

        // One task at a time, one frame: the title, the page, the settings gear
        // and the size all follow the task the book is in.
        const bool pageChanged = toolShowsSpread != !webtoonWanted;
        toolShowsSpread = !webtoonWanted;
        webtoonToolPanel->setTitle(webtoonWanted ? tr("Webtoon") : tr("Cross-page"));
        // The state of the book is the webtoon's; a page manga keeps the strip
        // out of the block's way.
        webtoonToolPanel->setStatusVisible(webtoonWanted);
        webtoonToolPanel->settingsButton()->setVisible(webtoonWanted);
        if (QWidget *content = webtoonToolPanel->contentWidget()) {
            content->setVisible(webtoonWanted);
        }
        webtoonToolPanel->setBlockVisible(!webtoonWanted);
        const QString settingsId = webtoonToolPanel->settingsSection();
        if (!settingsId.isEmpty()) {
            // The gear belongs to the webtoon tools; a page manga has no
            // measurement or storage to offer.
            webtoonToolPanel->setSectionVisible(
                    settingsId, webtoonWanted && webtoonToolPanel->settingsButton()->isChecked());
        }
        if (pageChanged) {
            webtoonToolPanel->ensureContentFits();
        }
        if (!webtoonWanted) {
            updateSpreadPanel();
            // The cross-page block is short: a window sized for the webtoon
            // tools would leave a dark column of empty glass under it. Its size
            // only has to be fitted when the panel appears or changes task; a
            // page turn only updates the pair text.
            if (pageChanged || !wasVisible) {
                webtoonToolPanel->shrinkToContent();
            }
        }

        if (webtoonWanted) {
            const QString explanation = webtoonWaitExplanation();
            QString stage;
            QString progress;
            int seamsMeasured = render->webtoonSeamPairsMeasured();
            int seamsTotal = render->webtoonSeamPairsTotal();
            int contentMeasured = render->webtoonMeasuredContentPages();
            const int total = render->webtoonTotalPages();
            if (render->isWebtoonAnalysing()) {
                stage = tr("Recognising the comic…");
            } else if (!render->isWebtoonDetected()) {
                stage = tr("Not converted: this is a page manga");
            } else if (!render->isWebtoonCutTableFinal() && webtoonMeasurementLeft()) {
                // The page shapes may all be known from the stored file while the
                // seams and the content are still being measured: that is what the
                // counters below say. "Ready" before every seam is known was read
                // as "stuck" (H37). A table adopted from the file is final without
                // the measurement, and says Ready (I27).
                stage = render->isWebtoonSourceLoaded() ? tr("Measuring the cuts…") : tr("Reading the file…");
                const int remaining = qMax(0, seamsTotal - seamsMeasured) + qMax(0, total - contentMeasured);
                const qreal perMinute = render->webtoonSweepPerMinute();
                const qint64 idle = render->webtoonSweepIdleMs();
                if (!render->isWebtoonSourceLoaded()) {
                    // The counters above are what storage holds until the file is
                    // read; without this line a loader doing its work and a stuck
                    // one look the same (H37, H38).
                    if (total > 0) {
                        progress = tr("%1 of %2 pages read").arg(render->webtoonPagesDelivered()).arg(total);
                    }
                } else if (render->isWebtoonSweepPaused()) {
                    progress = tr("Background measurement paused · %1 still to measure").arg(remaining);
                } else if (idle >= 45000) {
                    // The watchdog's patience: past it the sweep has been asked
                    // again, and the line says so even when the last rate was
                    // high.
                    progress = tr("No progress for %1 s · asking again").arg(idle / 1000);
                } else if (perMinute > 0.5 && remaining > 0) {
                    const int minutes = qMax(1, qRound(remaining / perMinute));
                    progress = tr("%1 a minute · about %2 min left").arg(qRound(perMinute)).arg(minutes);
                } else {
                    progress = tr("%1 still to measure").arg(remaining);
                }
            } else {
                stage = tr("Ready");
            }
            webtoonTools->setStatus(stage, render->webtoonMeasuredPages(), total, contentMeasured, seamsMeasured,
                                    seamsTotal, render->virtualPageCount(), progress,
                                    render->isWebtoonSourceLoaded() ? -1 : render->webtoonPagesDelivered(),
                                    explanation);
            // Where the page on screen comes from. Render knows the bands and the rule;
            // the panel only formats them. A page can hold several bands of the
            // same file page, which is not a join and must not be called one.
            int cutPage = -1;
            int cutTop = 0;
            int cutBottom = 0;
            int cutBands = 0;
            Webtoon::CutRule rule = Webtoon::CutRule::Start;
            if (render->currentWebtoonCut(&cutPage, &cutTop, &cutBottom, &cutBands, &rule)) {
                webtoonTools->setLocation(render->displaySliceBandsOf(render->getIndex(), render->currentSlice()), rule);
            } else {
                webtoonTools->setLocation({ }, rule);
            }
            webtoonTools->setPageActions(!render->isWebtoonProvisionalView() && render->canJoinCurrentPageWithPrevious(),
                                         !render->isWebtoonProvisionalView() && render->canJoinCurrentPageWithNext());
            webtoonTools->setUnjoinAction(WebtoonTools::UnjoinAction(webtoonUnjoinAction()));
            webtoonTools->setRestoreAvailable(render->currentPageHidesRows());
            webtoonTools->setKeptColours(render->backgroundKeepList().size());
            const Webtoon::UserMarks layer = render->userMarks();
            webtoonTools->setUserLayer(int(layer.cuts.size()), int(layer.discards.size()),
                                       render->webtoonUserMarksDirty());
            webtoonTools->setDrawingActive(webtoonLineCutActive);
            webtoonTools->setViewSource(webtoonViewSource);
            webtoonTools->setWholePage(isWebtoonManualWholePage());
            webtoonTools->setPreview(webtoonCutPreview);
            if (webtoonLineCutActive && !webtoonCutPreview && webtoonSelectedLine > 0) {
                selectWebtoonLine(webtoonSelectedPage, webtoonSelectedLine);
            } else {
                webtoonTools->setSelectedLine(-1, false, false, false);
            }
            // The list is the active history: the book's while browsing, the
            // session's while the manual cut is open.
            webtoonTools->setHistory(activeWebtoonHistory().names(), activeWebtoonHistory().currentIndex());

            // The editor can be on a page it cannot draw on: a slice that joins
            // two files, or a page turned on screen. The pointer reaches the
            // overlay and nothing happens, which is indistinguishable from a broken
            // editor. Say why, in the line the panel already uses for what the mode
            // cannot do; leave the rest of the notices alone on the way out.
            if (webtoonLineCutActive && !webtoonCutWholePage) {
                const QString notice = webtoonCutPreview ? tr("Preview of the current cut: nothing is written.")
                                                         : webtoonLineCutNotice();
                if (!notice.isEmpty()) {
                    webtoonTools->setNotice(notice);
                } else if (!webtoonDrawingNoticeShown.isEmpty()) {
                    webtoonTools->setNotice(QString());
                }
                webtoonDrawingNoticeShown = notice;
            } else if (!webtoonDrawingNoticeShown.isEmpty()) {
                webtoonTools->setNotice(QString());
                webtoonDrawingNoticeShown.clear();
            }
        }
    } else {
        if (wasVisible) {
            webtoonToolPanel->hide();
        }
        webtoonToolPanel->setBlockVisible(false);
        for (YACReader::Panels::ToolPanel *window : toolWindows) {
            window->hide();
        }
    }

    const bool nowVisible = !webtoonToolPanel->isHidden();
    const bool webtoonVisible = nowVisible && webtoonWanted;
    const bool spreadVisible = nowVisible && spreadWanted;
    if (webtoonVisible != webtoonToolsShown) {
        webtoonToolsShown = webtoonVisible;
        emit webtoonPanelVisibilityChanged(webtoonVisible);
    }
    if (spreadVisible != spreadToolsShown) {
        spreadToolsShown = spreadVisible;
        emit spreadPanelVisibilityChanged(spreadVisible);
    }
}

bool Viewer::wantsSpreadTools() const
{
    if (spreadScanPanel == nullptr || render == nullptr) {
        return false;
    }
    // The reader's switch, the book and the point the scan reached: the block is
    // offered from the first progress report on, and the View menu can bring it
    // back on a book the scan kept quiet about.
    if (!Configuration::getConfiguration().getSpreadPanelVisible()) {
        return false;
    }
    return render->hasLoadedComic() && !comparisonMode && spreadToolsSeen;
}

void Viewer::adoptLegacyWebtoonPanelPosition()
{
    if (webtoonToolPanel == nullptr) {
        return;
    }
    YACReader::Panels::PanelLayoutStore &store = YACReader::Panels::PanelLayoutStore::shared();
    const QString layoutId = webtoonToolPanel->layoutId();
    Configuration &configuration = Configuration::getConfiguration();
    // The size the reader set in the old panel is adopted once, with the place;
    // an untouched old size is not, because an old build wrote its own on every
    // hide, shorter than the browsing page.
    if (!store.hasSize(layoutId) && configuration.getWebtoonPanelSizeSet()) {
        const QSize legacySize = configuration.getWebtoonPanelSize();
        if (legacySize.isValid() && !legacySize.isEmpty()) {
            store.setSize(layoutId, legacySize);
        }
    }
    if (store.hasPosition(layoutId)) {
        return;
    }
    const QPointF fraction = configuration.getWebtoonPanelPositionFraction();
    if (fraction.x() >= 0 && fraction.y() >= 0) {
        store.setPositionFraction(layoutId, fraction);
        return;
    }
    const QPoint legacy = configuration.getWebtoonPanelPosition();
    if (legacy.x() < 0 || legacy.y() < 0) {
        return;
    }
    // The old key is absolute pixels. It is only meaningful against a laid-out
    // reader, and a fraction computed in a half-built window would put the panel
    // in the wrong relative place for good, so wait until the panel fits.
    if (width() < webtoonToolPanel->width() || height() < webtoonToolPanel->height()) {
        return;
    }
    store.setPositionFraction(layoutId, QPointF(qreal(legacy.x()) / width(), qreal(legacy.y()) / height()));
}

void Viewer::placeWebtoonPanel()
{
    if (webtoonToolPanel == nullptr) {
        return;
    }
    webtoonToolPanel->restorePosition();
}

void Viewer::setDialogueProvider(Webtoon::DialogueProvider *provider)
{
    if (dialogueProvider != nullptr) {
        // Both directions: the answers, and the book change that resets the
        // provider's cache. A provider replaced at runtime must stop hearing
        // about comics it will never be asked about.
        disconnect(dialogueProvider, nullptr, this, nullptr);
        disconnect(this, nullptr, dialogueProvider, nullptr);
    }
    dialogueProvider = provider;
    if (provider != nullptr) {
        connect(provider, &Webtoon::DialogueProvider::dialogueReady, this,
                [this](int token, const QStringList &lines) {
                    if (token != dialogueRequestToken || notePanel == nullptr) {
                        return;
                    }
                    // A page with no words keeps its card: the reader turned the
                    // page and asked what it says, and "nothing" is an answer,
                    // not a reason to make the note vanish.
                    notePanel->setLines(lines);
                    placeNote();
                });
        connect(provider, &Webtoon::DialogueProvider::dialogueProgress, this,
                [this](int token, int done, int total) {
                    if (token != dialogueRequestToken || notePanel == nullptr) {
                        return;
                    }
                    notePanel->setProgress(done, total);
                    placeNote();
                });
        connect(provider, &Webtoon::DialogueProvider::dialogueFailed, this,
                [this](int token, const QString &error) {
                    if (token != dialogueRequestToken || notePanel == nullptr) {
                        return;
                    }
                    notePanel->setMessage(error);
                    placeNote();
                });
        connect(this, &Viewer::comicLoaded, provider, [provider] { provider->reset(); });
    }
    updateNote();
}

void Viewer::updateNote()
{
    if (notePanel == nullptr) {
        return;
    }

    // The note belongs to one displayed unit, whatever its kind: a page manga, a
    // spread, a whole webtoon page or a slice. The source view and the whole
    // page strip show a different surface, the manual cut and the mark mode own
    // the pointer, the comparison and the OCR capture own the reader, and
    // continuous scroll has no single unit under it.
    const bool unitOnScreen = render != nullptr && render->hasLoadedComic() && !webtoonViewSource &&
            !webtoonLineCutActive && !webtoonCutPreview && !webtoonCutWholePage && !continuousScroll &&
            !comparisonMode && !ocrMode && !isMarkMode() &&
            Configuration::getConfiguration().getOcrNoteOnRotate();
    if (dialogueProvider == nullptr || !unitOnScreen || !render->displayedUnitIsRotated()) {
        notePanel->clear();
        if (dialogueProvider != nullptr) {
            dialogueProvider->cancel();
        }
        // A late answer from the provider must not reappear on another page.
        ++dialogueRequestToken;
        return;
    }

    ++dialogueRequestToken;
    // The card says what it is reading before the answer exists: the unit and
    // the turn are known now, the words are not.
    notePanel->setUnitTitle(noteTitle());
    notePanel->setMessage(tr("Recognising the dialogue..."));
    notePanel->setProgress(0, 0);

    // A slice has stored bands, and the recognizer reads them upright. Any other
    // unit is composed by the render with no page transform and no view
    // rotation; the rotation itself is never part of what is recognized.
    if (render->isWebtoonActive()) {
        const QVector<Webtoon::Slice> bands =
                render->displaySliceBandsOf(static_cast<int>(render->getIndex()), render->currentSlice());
        if (!bands.isEmpty()) {
            // The slice that is still being rendered has no page in the decoded
            // cache yet: composing it here would decode the whole strip on the
            // UI thread, once per signal the load emits. Wait for the picture the
            // reader can already see; Render says so with currentPageReady, and
            // the note asks again then.
            if (!render->currentPageHoldsCurrentSlice()) {
                dialogueProvider->cancel();
                notePanel->setMessage(tr("The page is still loading; turn back in a moment"));
                notePanel->setProgress(0, 0);
                placeNote();
                return;
            }
            dialogueProvider->request(dialogueRequestToken, bands);
            placeNote();
            return;
        }
    }

    const QImage upright = render->uprightDisplayedUnit();
    if (upright.isNull()) {
        notePanel->setMessage(tr("The page is still loading; turn back in a moment"));
        notePanel->setProgress(0, 0);
        placeNote();
        return;
    }
    dialogueProvider->requestImage(dialogueRequestToken, upright, render->displayedUnitKey());
    placeNote();
}

void Viewer::refreshOcrNote()
{
    updateNote();
}

bool Viewer::isDialogueNoteVisible() const
{
    return notePanel != nullptr && notePanel->isVisible();
}

void Viewer::dismissDialogueNote()
{
    if (notePanel != nullptr) {
        notePanel->dismiss();
    }
}

QString Viewer::noteTitle() const
{
    if (render == nullptr || !render->hasLoadedComic()) {
        return QString();
    }
    const int page = static_cast<int>(render->getIndex()) + 1;
    QString title;
    if (render->isWebtoonActive()) {
        title = tr("Page %1 · slice %2").arg(page).arg(render->currentSlice() + 1);
    } else {
        title = tr("Page %1 of %2").arg(page).arg(render->numPages());
    }

    // How the reader turned it. The view rotation is not stored with the page,
    // so it is named separately from the page's own orientation.
    const quint8 transform = render->currentPageTransform();
    QStringList turned;
    switch (Webtoon::transformRotation(transform)) {
    case 1:
        turned << tr("turned 90° right");
        break;
    case 2:
        turned << tr("turned 180°");
        break;
    case 3:
        turned << tr("turned 90° left");
        break;
    default:
        break;
    }
    if (Webtoon::transformMirrored(transform)) {
        turned << tr("flipped");
    }
    if (render->viewRotation() != 0) {
        turned << tr("view turned %1°").arg(render->viewRotation());
    }
    if (!turned.isEmpty()) {
        title += QStringLiteral(" · ") + turned.join(QStringLiteral(" · "));
    }
    return title;
}

QRect Viewer::noteAvoidRect() const
{
    // A visible tool window or page label is a place the note does not cover:
    // it is laid out in the page area beside them, whichever pane they belong
    // to. The labels are children of the reader, so they paint over the
    // viewport's children and would hide the card's own header.
    QRect avoid;
    const auto addWidget = [this, &avoid](QWidget *widget) {
        if (widget == nullptr || !widget->isVisible()) {
            return;
        }
        const QRect rect(widget->mapTo(viewport(), QPoint(0, 0)), widget->size());
        // A window that covers the reader is not a place beside the page: the
        // tool window reports its host's size for one turn before it fits its
        // groups, and using that rect would leave the note with no side to go.
        if (rect.width() >= viewport()->width() - 2 || rect.height() >= viewport()->height() - 2) {
            return;
        }
        avoid = avoid.isNull() ? rect : avoid.united(rect);
    };
    // The tool window is the obstacle the note must clear. The page label and
    // the notices are avoided only while no window is up: unioning a label at
    // the far right with a window at the left would span the whole reader and
    // leave the note no place at all.
    bool windowOnScreen = false;
    if (webtoonToolPanel != nullptr && webtoonToolPanel->isVisible()) {
        addWidget(webtoonToolPanel);
        windowOnScreen = !avoid.isNull();
    }
    for (YACReader::Panels::ToolPanel *window : std::as_const(toolWindows)) {
        addWidget(window);
        windowOnScreen = windowOnScreen || !avoid.isNull();
    }
    if (!windowOnScreen) {
        addWidget(informationLabel);
        addWidget(notificationsLabel);
    }
    return avoid;
}

void Viewer::placeNote()
{
    if (notePanel == nullptr || !notePanel->isVisible()) {
        return;
    }
    const QRect page = ocrContentRectInViewport();
    if (page.isEmpty()) {
        return;
    }
    notePanel->placeAbove(page, noteAvoidRect());
}

QImage Viewer::webtoonSourcePageImage(int sourcePage)
{
    return render != nullptr ? render->webtoonPageImage(sourcePage) : QImage();
}

void Viewer::updateContinuousSpreads()
{
    if (!continuousScroll || !render->hasLoadedComic()) {
        return;
    }

    // The reader's manual joins are laid out whether or not the continuous
    // automatic switch is on; Render supplies the automatic results only while
    // that switch asks for them.
    const QVector<SpreadJoin::SpreadAnalysis> analyses = render->effectiveSpreadAnalysisList();
    QVector<bool> starts(static_cast<int>(render->numPages()), false);
    const int pages = static_cast<int>(render->numPages());
    for (int page = 0; page + 1 < pages && page < analyses.size(); ++page) {
        starts[page] = analyses.at(page).continuous;
    }

    const bool layoutChanged = continuousViewModel->setJoinedPairs(starts);
    const bool picturesChanged = continuousPageProvider->setJoinedSpreads(analyses);
    if (layoutChanged || picturesChanged) {
        continuousWidget->invalidateScaledImageCache();
    }
    continuousViewModel->setAnchorPage(lastCenterPage >= 0 ? lastCenterPage : static_cast<int>(render->getIndex()));
    continuousWidget->update();
}

void Viewer::setDoublePageImpl(bool enabled, bool persistSettings)
{
    if (doublePage == enabled) {
        return;
    }

    doublePage = enabled;
    render->doublePageSwitch();
    if (persistSettings) {
        Configuration::getConfiguration().setDoublePage(doublePage);
    }
    // The menu follows the view, not the stored preference: cut mode takes the
    // second page away without touching the setting.
    emit doublePageChanged(doublePage);
}

void Viewer::setContinuousScrollImpl(bool enabled, bool persistSettings)
{
    applyContinuousScrollMode(enabled, persistSettings, true);
}

void Viewer::applyContinuousScrollMode(bool enabled, bool persistSettings, bool switchRenderMode)
{
    if (continuousScroll == enabled) {
        return;
    }

    continuousScroll = enabled;
    if (persistSettings) {
        Configuration::getConfiguration().setContinuousScroll(continuousScroll);
    }
    // spread-join: the paged grouping stays out of the way while scrolling drives
    // the index, and comes back when the reader returns to pages.
    //
    // The manual cut's whole page is the one caller that leaves Render in its
    // paged mode: the cut tables of a webtoon only exist while Render is sliced
    // (`isWebtoonActive`), and the strip only needs the file pages and their raw
    // data, which the paged pipeline already loads.
    if (switchRenderMode) {
        render->setContinuousMode(continuousScroll);
    }

    if (continuousScroll) {
        continuousViewModel->setFixedScale(0.0);
        continuousViewModel->setZoomFactor(zoom);
        if (render->hasLoadedComic()) {
            continuousViewModel->setViewportSize(viewport()->width(), viewport()->height());
            continuousViewModel->setNumPages(render->numPages());
            continuousPageProvider->setNumPages(render->numPages());
            continuousPageProvider->setRotation(continuousRotation);
            lastCenterPage = render->getIndex();
            continuousViewModel->setAnchorPage(lastCenterPage);
            // spread-join: the pairs the scan has already proved are laid out
            // before the first range is requested.
            updateContinuousSpreads();
            continuousPageProvider->requestRange(lastCenterPage - 2, lastCenterPage + 4);
            setActiveWidget(continuousWidget);
            scrollToCurrentContinuousPage();
            continuousWidget->update();
            viewport()->update();
            // page-edit: setNumPages() clears the model's filter; the preview
            // hands it back when the strip takes over.
            if (previewCut && !previewVisible.isEmpty()) {
                continuousViewModel->setFilteredPages(previewVisible);
            }
        }
    } else {
        // Leaving continuous mode: bring Render to the reading position so
        // single-page mode shows the page the user was on.
        if (render->hasLoadedComic() && lastCenterPage >= 0) {
            const int page = qBound(0, lastCenterPage, static_cast<int>(render->numPages()) - 1);
            if (static_cast<int>(render->getIndex()) != page) {
                render->goTo(page);
            }
        }
        lastCenterPage = -1;
        if (render->hasLoadedComic()) {
            updatePage();
        }
    }
    updateWebtoonPanel();
    // spread-join: the pair the panel reports and the switch the scan follows
    // belong to the mode on screen, so both follow a change of mode.
    updateSpreadPanel();
}

void Viewer::setContinuousScrollWithoutStoringSetting(bool enabled)
{
    setContinuousScrollImpl(enabled, false);
}

void Viewer::setContinuousScroll(bool enabled)
{
    setContinuousScrollImpl(enabled, true);
}

void Viewer::onContinuousScroll(int value)
{
    if (!continuousScroll || !render->hasLoadedComic() || applyingContinuousModelState) {
        return;
    }

    continuousViewModel->setScrollYFromUser(value);

    int currentPage = continuousViewModel->readingProgressPage();

    if (currentPage != lastCenterPage && currentPage >= 0) {
        lastCenterPage = currentPage;
        continuousViewModel->setAnchorPage(currentPage);
        // page-edit: the badge belongs to the page being read, so it follows the
        // strip as it scrolls.
        updateMarkBadge();
        // No render->goTo() here: that drives Render's blocking page buffer and
        // would stall scrolling. The page provider decodes off-thread, driven by
        // the widget's paint. Render's current page is synced lazily (save / mode
        // switch) instead.
        updateInformation();
        emit pageAvailable(true);
        // Render only reports bookmark state for its own page changes.
        if (Bookmarks *bookmarks = render->getBookmarks()) {
            emit pageIsBookmark(bookmarks->isBookmark(currentPage));
        }
    }
}

void Viewer::onContinuousViewModelChanged()
{
    if (!continuousScroll) {
        return;
    }

    applyContinuousStateToUi();
    // The cut layer of the original pages follows the strip: a page that came
    // into view gets its overlay, a page that left gives it back. The visible
    // rows also ask the loader for their bytes, so a long archive can be browsed
    // ahead of the sequential load.
    if (webtoonOriginalStripShown()) {
        ensureWebtoonStripPagesInView();
        updateWebtoonWholePageOverlays();
    }
}

void Viewer::onContinuousPageRendered(int absolutePageIndex)
{
    if (!continuousScroll || !render->hasLoadedComic()) {
        return;
    }

    const QImage *img = continuousPageProvider->image(absolutePageIndex);
    if (!img || img->isNull()) {
        return;
    }

    continuousViewModel->setPageNaturalSize(absolutePageIndex, img->size());
}

void Viewer::probeContinuousBufferedPages()
{
    if (!render->hasLoadedComic()) {
        return;
    }

    const int totalPages = static_cast<int>(render->numPages());
    for (int i = 0; i < totalPages; ++i) {
        const QImage *img = continuousPageProvider->image(i);
        if (img && !img->isNull()) {
            continuousViewModel->setPageNaturalSize(i, img->size());
        }
    }
}

void Viewer::applyContinuousStateToUi()
{
    if (!continuousScroll) {
        return;
    }

    // Save/restore both guards: this can run re-entrantly (e.g. setActiveWidget's
    // setWidget triggers a viewport resize -> setViewportSize -> recompute -> here).
    // Unconditionally clearing them would defeat an outer block: setActiveWidget
    // blocks the scrollbar so setWidget's reset-to-0 won't fire onContinuousScroll;
    // if we unblock it here, that reset then snaps reading progress to the cover.
    const bool wasApplying = applyingContinuousModelState;
    applyingContinuousModelState = true;

    continuousWidget->setFixedHeight(continuousViewModel->totalHeight());
    continuousWidget->updateGeometry();

    auto *sb = verticalScrollBar();
    const int target = qBound(sb->minimum(), continuousViewModel->scrollY(), sb->maximum());
    const bool wasBlocked = sb->blockSignals(true);
    sb->setValue(target);
    sb->blockSignals(wasBlocked);

    applyingContinuousModelState = wasApplying;

    continuousWidget->update();
    viewport()->update();
}

void Viewer::scrollToCurrentContinuousPage()
{
    if (lastCenterPage < 0) {
        return;
    }

    continuousViewModel->setCurrentPage(lastCenterPage);
}

void Viewer::syncRenderToContinuousReadingProgress()
{
    if (!continuousScroll || continuousViewModel->numPages() <= 0) {
        return;
    }

    lastCenterPage = continuousViewModel->readingProgressPage();
    continuousViewModel->setAnchorPage(lastCenterPage);
    syncRenderToContinuousPage();
}

void Viewer::syncRenderToContinuousPage()
{
    if (!continuousScroll || !render->hasLoadedComic() || lastCenterPage < 0) {
        return;
    }

    const int page = qBound(0, lastCenterPage, static_cast<int>(render->numPages()) - 1);
    if (static_cast<int>(render->getIndex()) == page) {
        return;
    }

    syncingRenderFromContinuousScroll = true;
    render->goTo(page);
    syncingRenderFromContinuousScroll = false;
}

void Viewer::onNumPagesReady(unsigned int numPages)
{
    // page-edit: the plan belongs to the file, so it is read once the page count
    // is known, then a book that came back shorter drops the marks past its end.
    const QString path = currentComicPath();
    if (!path.isEmpty() && numPages > 0) {
        loadCutPlan();
        pageMarks.clampToPageCount(path, int(numPages));
        cutSegments.clampToPageCount(path, int(numPages));
        // The history starts at the plan the book was opened with, after the
        // clamp: walking back must never bring a mark of a longer book back.
        planHistory.reset(planSnapshot());
        emit cutPlanHistoryChanged();
    }
    refreshMarkOverlay();

    if (continuousScroll && numPages > 0) {
        setActiveWidget(continuousWidget);

        continuousViewModel->setViewportSize(viewport()->width(), viewport()->height());
        continuousViewModel->setNumPages(numPages);
        continuousPageProvider->setNumPages(numPages);

        int page = lastCenterPage;
        if (page < 0) {
            page = render->getIndex();
        }
        page = qBound(0, page, static_cast<int>(numPages) - 1);
        lastCenterPage = page;
        continuousViewModel->setAnchorPage(page);
        // spread-join: a scan of the previous comic cannot describe this one, and
        // the new one has not been scanned yet.
        updateContinuousSpreads();

        // Kick off decoding around the starting page so the first screens are
        // ready as soon as their raw bytes load.
        continuousPageProvider->requestRange(page - 2, page + 4);

        scrollToCurrentContinuousPage();
    }

    // The filter has to be handed to the continuous model after its page count,
    // and to Render after the comic knows how many pages it has.
    if (previewCut) {
        refreshPreviewCut();
    }
    emit pageCountChanged(int(numPages));
}

void Viewer::onRenderPageChanged(int page)
{
    if (!continuousScroll || page < 0 || page == lastCenterPage || syncingRenderFromContinuousScroll) {
        return;
    }

    lastCenterPage = page;
    continuousViewModel->setAnchorPage(page);
    // The original-page strip is where the reader put it: naming a cut region
    // moves Render, not the strip; scrolling the strip does not move the slice.
    if (webtoonOriginalStripShown()) {
        return;
    }
    scrollToCurrentContinuousPage();
}

void Viewer::setMangaModeImpl(bool manga, bool persistSettings)
{
    if (doubleMangaPage == manga) {
        return;
    }

    doubleMangaPage = manga;

    if (persistSettings) {
        Configuration &config = Configuration::getConfiguration();
        config.setDoubleMangaPage(doubleMangaPage);
        goToFlow->updateConfig(config.getSettings());
    }

    render->setManga(manga);
    goToFlow->setFlowRightToLeft(doubleMangaPage);
}

void Viewer::setMangaWithoutStoringSetting(bool manga)
{
    setMangaModeImpl(manga, false);
}

void Viewer::doubleMangaPageSwitch()
{
    setMangaModeImpl(!doubleMangaPage, true);
}

void Viewer::resetContent()
{
    // A book that goes away takes the webtoon views with it: the next one starts
    // on the reader's own fit and zoom, not on the width of a view that is gone.
    if (webtoonStripOwnsContinuous) {
        const bool restoreContinuous = webtoonStripContinuousBefore;
        const int restoreRotation = webtoonStripRotationBefore;
        webtoonStripOwnsContinuous = false;
        if (continuousScroll != restoreContinuous) {
            applyContinuousScrollMode(restoreContinuous, false, false);
        }
        continuousRotation = restoreRotation;
        continuousPageProvider->setRotation(continuousRotation);
        continuousPageProvider->invalidate();
    }
    if (webtoonDisplayState == WebtoonDisplayState::Reader) {
        readerZoom = zoom;
    } else {
        zoom = readerZoom;
    }
    webtoonDisplayState = WebtoonDisplayState::Reader;
    webtoonLineCutActive = false;
    webtoonCutWholePage = false;
    webtoonCutPreview = false;
    webtoonViewSource = false;
    webtoonCutFreeze = WebtoonCutFreeze();
    webtoonFreezeRefresh = false;
    hideWebtoonWholeOverlays();
    // A scan of the comic that is going away can no longer report progress, and
    // the cross-page block belongs to the book that is leaving.
    notificationsLabel->fade();
    spreadToolsSeen = false;
    spreadToolsShown = false;
    updateWebtoonPanel();
    updateWebtoonExplanation();
    if (notePanel != nullptr) {
        notePanel->clear();
        ++dialogueRequestToken;
    }
    configureContent(tr("Press 'O' to open a comic."));
    goToFlow->reset();
    continuousViewModel->reset();
    continuousPageProvider->reset();
    continuousWidget->reset();
    lastCenterPage = -1;
    refreshMarkOverlay();
    emit reset();
}

void Viewer::releaseCurrentComic()
{
    render->releaseComic();
    resetContent();
}

QString Viewer::waitReasonText(Webtoon::WaitReason reason) const
{
    switch (reason) {
    case Webtoon::WaitReason::FirstMeasurement:
        return tr("First measurement: every page is decoded once to find the cuts. The result is saved, so the next open only measures what is missing.");
    case Webtoon::WaitReason::ResumedMeasurement:
        return tr("Restored from the saved measurement: only the missing pages are being measured.");
    case Webtoon::WaitReason::SolidArchive:
        return tr("This comic is stored as one solid archive: reading or jumping to a later page unpacks the pages before it first.");
    }
    return QString();
}

bool Viewer::webtoonMeasurementLeft() const
{
    if (render == nullptr || !render->isWebtoonActive()) {
        return false;
    }
    return render->webtoonMeasuredContentPages() < render->webtoonTotalPages() ||
            render->webtoonSeamPairsMeasured() < render->webtoonSeamPairsTotal();
}

QString Viewer::webtoonWaitExplanation() const
{
    if (render == nullptr || webtoonTools == nullptr || !render->hasLoadedComic()) {
        return QString();
    }
    if (!render->isWebtoonSlicingEnabled() || !(render->isWebtoonDetected() || render->isWebtoonAnalysing())) {
        return QString();
    }
    Webtoon::WaitFacts facts;
    facts.origin = render->webtoonMeasurementOrigin();
    facts.archiveSolid = render->webtoonArchiveSolid();
    facts.measuring = render->isWebtoonDetected() && !render->isWebtoonCutTableFinal() && webtoonMeasurementLeft();
    facts.pageWaiting = render->isCurrentPageWaitingForBytes();
    QStringList lines;
    const QVector<Webtoon::WaitReason> reasons = Webtoon::waitReasons(facts);
    for (const Webtoon::WaitReason reason : reasons) {
        lines.append(waitReasonText(reason));
    }
    return lines.join(QLatin1Char('\n'));
}

void Viewer::updateWebtoonExplanation()
{
    if (webtoonTools == nullptr) {
        return;
    }
    webtoonTools->setWaitExplanation(webtoonWaitExplanation());
}

QString Viewer::loadingMessageText() const
{
    const QString plain = tr("Loading... please wait!");
    if (render == nullptr || webtoonToolsShown || continuousScroll) {
        return plain;
    }
    Webtoon::WaitFacts facts;
    facts.origin = render->webtoonMeasurementOrigin();
    facts.archiveSolid = render->webtoonArchiveSolid();
    facts.measuring = render->isWebtoonSlicingEnabled() && render->isWebtoonDetected() &&
            !render->isWebtoonCutTableFinal() && webtoonMeasurementLeft();
    facts.pageWaiting = render->isCurrentPageWaitingForBytes();
    const QVector<Webtoon::WaitReason> reasons = Webtoon::waitReasons(facts);
    if (reasons.isEmpty()) {
        return plain;
    }
    QStringList lines { plain };
    for (const Webtoon::WaitReason reason : reasons) {
        lines.append(waitReasonText(reason));
    }
    return lines.join(QLatin1Char('\n'));
}

void Viewer::refreshLoadingMessage()
{
    if (continuousScroll || widget() != messageLabel) {
        return;
    }
    // Only the loading sentence is refreshed; "Page not available!" and the
    // empty-reader note keep their own text while the measurement reports.
    if (!messageLabel->text().startsWith(tr("Loading... please wait!"))) {
        return;
    }
    messageLabel->setText(loadingMessageText());
}

void Viewer::setLoadingMessage()
{
    // A background measurement, a recut or a page decode can announce that it
    // is working while the manual cut is drawing on its frozen page. Taking the
    // label out of the scroll area for a message resets the scroll to the top
    // when it comes back, which is the jump the reader sees on a zoomed page.
    // A pending refresh is still the old frozen picture on screen, so the draft
    // owns the middle then too (W116, 0062).
    if (webtoonCanvasOwnedByDraft()) {
        ensureFrozenCanvasActive();
        emit pageAvailable(true);
        return;
    }
    if (magnifyingGlassShown) {
        hideMagnifyingGlass();
        restoreMagnifyingGlass = true;
    }
    emit pageAvailable(false);
    if (!continuousScroll) {
        configureContent(loadingMessageText());
    }
    updateWebtoonExplanation();
}

void Viewer::setPageUnavailableMessage()
{
    if (webtoonCanvasOwnedByDraft()) {
        ensureFrozenCanvasActive();
        emit pageAvailable(true);
        return;
    }
    if (magnifyingGlassShown) {
        hideMagnifyingGlass();
        restoreMagnifyingGlass = true;
    }
    emit pageAvailable(false);
    configureContent(tr("Page not available!"));
}

void Viewer::configureContent(QString msg)
{
    messageLabel->setText(msg);
    setActiveWidget(messageLabel);
    // The placeholder takes the focus in the single reader; in a comparison the pane that is
    // loading must not take the keyboard from the one the user is on.
    if (autoFocusOnPageUpdate) {
        setFocus(Qt::ShortcutFocusReason);
    }
}

void Viewer::hideCursor()
{
#ifdef Q_OS_MACOS // TODO_Y_MAC_UI isn't BlankCursor supported in macos?
    setCursor(QCursor(QBitmap(1, 1), QBitmap(1, 1)));
#else
    setCursor(Qt::BlankCursor);
#endif
}
void Viewer::showCursor()
{
    if (drag)
        setCursor(Qt::ClosedHandCursor);
    else
        setCursor(Qt::OpenHandCursor);
}

void Viewer::enterEvent(QEnterEvent *event)
{
    // The page owns a grab hand and hides it when the reader rests; the timer
    // stops on leave so it never blanks a panel the pointer is on.
    showCursor();
    hideCursorTimer->start(2500);
    QWidget::enterEvent(event);
}

void Viewer::leaveEvent(QEvent *event)
{
    hideCursorTimer->stop();
    showCursor();
    QWidget::leaveEvent(event);
}

void Viewer::updateOptions()
{
    goToFlow->setFlowType(Configuration::getConfiguration().getFlowType());
    updateBackgroundColor(Configuration::getConfiguration().getBackgroundColor(theme.viewer.defaultBackgroundColor));
    updateContentSize();
    updateInformation();
}

void Viewer::updateBackgroundColor(const QColor &color)
{
    QPalette palette;
    palette.setColor(backgroundRole(), color);
    setPalette(palette);
}

void Viewer::applyTheme(const Theme &theme)
{
    const auto viewerTheme = theme.viewer;

    updateBackgroundColor(Configuration::getConfiguration().getBackgroundColor(viewerTheme.defaultBackgroundColor));

    const QString textColor = viewerTheme.defaultTextColor.name(QColor::HexArgb);
    messageLabel->setStyleSheet(QStringLiteral("QLabel { color : %1; background: transparent; }").arg(textColor));
    content->setStyleSheet(QStringLiteral("QLabel { background: transparent; }"));
}

void Viewer::animateShowTranslator()
{
    if (translator->isHidden() && translatorAnimation->state() != QPropertyAnimation::Running) {
        disconnect(translatorAnimation, &QAbstractAnimation::finished, translator, &QWidget::hide);
        if (translatorXPos == -10000)
            translatorXPos = (width() - translator->width()) / 2;
        int x = qMax(0, qMin(translatorXPos, width() - translator->width()));
        if (translator->pos().x() < 0) {
            translatorAnimation->setStartValue(QPoint(-translator->width(), translator->pos().y()));
        } else {
            translatorAnimation->setStartValue(QPoint(width() + translator->width(), translator->pos().y()));
        }
        translatorAnimation->setEndValue(QPoint(x, translator->pos().y()));
        translatorAnimation->start();
        translator->show();
        translator->setFocus(Qt::OtherFocusReason);
    }
}
void Viewer::animateHideTranslator()
{
    if (translator->isVisible() && translatorAnimation->state() != QPropertyAnimation::Running) {
        connect(translatorAnimation, &QAbstractAnimation::finished, translator, &QWidget::hide);
        translatorAnimation->setStartValue(QPoint(translatorXPos = translator->pos().x(), translator->pos().y()));
        if ((translator->width() / 2) + translator->pos().x() <= width() / 2)
            translatorAnimation->setEndValue(QPoint(-translator->width(), translator->pos().y()));
        else
            translatorAnimation->setEndValue(QPoint(width() + translator->width(), translator->pos().y()));
        translatorAnimation->start();
        this->setFocus(Qt::OtherFocusReason);
    }
}

void Viewer::mousePressEvent(QMouseEvent *event)
{
    // The manual cut owns the pointer: the overlay handles the page itself, and
    // a click beside it must not turn the page or start a pan under the frozen
    // image.
    if (webtoonLineCutActive) {
        event->accept();
        return;
    }

    // compare: clicking a pane is the plainest way to say the keys belong to it. The focus
    // follows the click and the comparison controller listens to both the press and the focus,
    // so this holds whatever widget inside the pane is under the cursor.
    if (comparisonMode && !hasFocus())
        setFocus(Qt::MouseFocusReason);

    mouseHandler->mousePressEvent(event);
}

void Viewer::mouseReleaseEvent(QMouseEvent *event)
{
    if (webtoonLineCutActive) {
        event->accept();
        return;
    }
    mouseHandler->mouseReleaseEvent(event);
}

void Viewer::mouseMoveEvent(QMouseEvent *event)
{
    mouseHandler->mouseMoveEvent(event);
}

bool Viewer::eventFilter(QObject *obj, QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride && webtoonLineCutActive &&
        Configuration::getConfiguration().getWebtoonCutArrowsScrollOnly() &&
        isBareVerticalScrollKey(static_cast<QKeyEvent *>(event))) {
        event->accept();
        return true;
    }
    if (obj != nullptr && obj == window() && obj != this && event->type() == QEvent::WindowDeactivate) {
        armWebtoonFocusClickGuard();
    }
    if (obj == viewport() && event->type() == QEvent::Resize) {
        if (ocrOverlay != nullptr) {
            ocrOverlay->setGeometry(viewport()->rect());
            ocrOverlay->raise();
        }
    }
    if (obj == continuousWidget && event->type() == QEvent::MouseMove) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        // Map position from continuousWidget coords to Viewer coords so the
        // go-to-flow proximity check and cursor management work correctly.
        QPointF viewerPos = mapFromGlobal(mouseEvent->globalPosition().toPoint());
        QMouseEvent mappedEvent(mouseEvent->type(),
                                viewerPos,
                                mouseEvent->globalPosition(),
                                mouseEvent->button(),
                                mouseEvent->buttons(),
                                mouseEvent->modifiers());
        mouseHandler->mouseMoveEvent(&mappedEvent);
        // Consume this event so we don't process the same drag movement again
        // via Viewer::mouseMoveEvent() after bubbling.
        event->accept();
        return true;
    }
    return QScrollArea::eventFilter(obj, event);
}

bool Viewer::event(QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride && webtoonLineCutActive &&
        Configuration::getConfiguration().getWebtoonCutArrowsScrollOnly() &&
        isBareVerticalScrollKey(static_cast<QKeyEvent *>(event))) {
        event->accept();
        return true;
    }
    if (event->type() == QEvent::Gesture) {
        return gestureEvent(static_cast<QGestureEvent *>(event));
    }
    return QScrollArea::event(event);
}

void Viewer::captureZoomAnchor()
{
    zoomAnchorViewport = viewport()->mapFromGlobal(QCursor::pos());
    if (content->width() > 0 && content->height() > 0) {
        const QPoint cursorInContent = content->mapFrom(viewport(), zoomAnchorViewport);
        zoomAnchorNormX = std::clamp(double(cursorInContent.x()) / content->width(), 0.0, 1.0);
        zoomAnchorNormY = std::clamp(double(cursorInContent.y()) / content->height(), 0.0, 1.0);
    } else {
        zoomAnchorNormX = 0.5;
        zoomAnchorNormY = 0.5;
    }
}

bool Viewer::applyZoomAtAnchor(int newZoom)
{
    newZoom = std::clamp(newZoom, 30, 500);
    if (newZoom == getZoomFactor()) {
        return false;
    }
    if (webtoonDisplayState == WebtoonDisplayState::CutWhole) {
        setWebtoonWholePageZoom(newZoom);
        return true;
    }
    if (webtoonDisplayState == WebtoonDisplayState::ReadWhole) {
        setWebtoonSourceZoom(newZoom);
        return true;
    }
    // The capture rectangle is stored relative to the page, so zooming carries it
    // to the new geometry instead of dropping it.

    if (webtoonDisplayState == WebtoonDisplayState::CutSliced) {
        // The frozen cut page is laid out again from its own picture: a preview
        // stretch would leave the marks over a blur that never gets replaced.
        setCutSliceZoom(newZoom);
        restoreZoomAnchor();
    } else if (continuousScroll) {
        zoom = newZoom;
        continuousViewModel->setZoomFactor(zoom);
        continuousWidget->invalidateScaledImageCache();
    } else {
        const int previousZoom = zoom;
        zoom = newZoom;

        if (!zoomPreviewActive) {
            // Reuse the current high-quality pixmap while the label follows the requested
            // geometry. The normal renderer replaces it after the interaction pauses.
            scaledContentsBeforeZoomPreview = content->hasScaledContents();
            zoomPreviewBaseSize = content->size();
            zoomPreviewBaseZoom = previousZoom;
            content->setScaledContents(true);
            zoomPreviewActive = true;
        }

        const double scale = static_cast<double>(newZoom) / zoomPreviewBaseZoom;
        content->resize(std::max(1, qRound(zoomPreviewBaseSize.width() * scale)),
                        std::max(1, qRound(zoomPreviewBaseSize.height() * scale)));
        restoreZoomAnchor();
        zoomPreviewFinishTimer->start();
    }

    zoomHud->setText(QStringLiteral("<span style=\"color:white; font-size:12px;\">%1%</span>").arg(zoom));
    positionZoomHud();
    zoomHud->show();

    storeWebtoonDisplayZoom();
    refreshWebtoonSourceZoom();

    emit zoomUpdated(zoom);
    return true;
}

void Viewer::restoreZoomAnchor()
{
    const int alignX = std::max(0, (viewport()->width() - content->width()) / 2);
    const int alignY = std::max(0, (viewport()->height() - content->height()) / 2);
    const int targetH = std::lround(zoomAnchorNormX * content->width()) + alignX - zoomAnchorViewport.x();
    const int targetV = std::lround(zoomAnchorNormY * content->height()) + alignY - zoomAnchorViewport.y();
    horizontalScrollBar()->setValue(targetH);
    verticalScrollBar()->setValue(targetV);
}

void Viewer::cancelZoomPreview()
{
    if (!zoomPreviewActive) {
        return;
    }

    zoomPreviewFinishTimer->stop();
    content->setScaledContents(scaledContentsBeforeZoomPreview);
    zoomPreviewActive = false;
}

void Viewer::renderFinalZoomImage()
{
    if (!zoomPreviewActive) {
        return;
    }

    cancelZoomPreview();
    updateContentSize();
    restoreZoomAnchor();
}

void Viewer::positionZoomHud()
{
    const int margin = 16;
    zoomHud->move(width() - zoomHud->width() - margin,
                  height() - zoomHud->height() - margin);
    zoomHud->raise();
}

bool Viewer::gestureEvent(QGestureEvent *event)
{
    if (QGesture *g = event->gesture(Qt::PinchGesture)) {
        auto *pinch = static_cast<QPinchGesture *>(g);
        if (!render->hasLoadedComic()) {
            event->accept(pinch);
            return true;
        }
        if (pinch->state() == Qt::GestureStarted) {
            zoomHudHideTimer->stop();
            pinchStartZoom = getZoomFactor();
            captureZoomAnchor();
        }
        int newZoom = std::clamp<int>(std::lround(pinchStartZoom * pinch->totalScaleFactor()), 30, 500);
        applyZoomAtAnchor(newZoom);
        if (pinch->state() == Qt::GestureFinished || pinch->state() == Qt::GestureCanceled) {
            renderFinalZoomImage();
            zoomHud->hide();
        }
        event->accept(pinch);
        return true;
    }
    return QScrollArea::event(event);
}

void Viewer::setActiveWidget(QWidget *w)
{
    if (widget() == w) {
        return;
    }
    cancelZoomPreview();
    verticalScrollBar()->blockSignals(true);
    takeWidget();
    const bool isContinuous = (w == continuousWidget);
    setWidgetResizable(isContinuous);
    setVerticalScrollBarPolicy(isContinuous ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    setWidget(w);
    // The capture overlay is a sibling of the page widget, so the new widget
    // would otherwise cover it after a page/continuous-mode switch.
    if (ocrOverlay != nullptr) {
        ocrOverlay->raise();
    }
    verticalScrollBar()->blockSignals(false);

    // compare: the widget under the cursor is the one that receives the clicks.
    emit activeWidgetChanged();
}

void Viewer::updateZoomRatio(int ratio)
{
    captureZoomAnchor();
    applyZoomAtAnchor(ratio);
    zoomHud->hide();
}

bool Viewer::getIsMangaMode()
{
    return doubleMangaPage;
}

void Viewer::updateConfig(QSettings *settings)
{
    goToFlow->updateConfig(settings);

    mglass->setCircular(Configuration::getConfiguration().getMagnifyingGlassCircular());
    mglass->setRing(Configuration::getConfiguration().getMagnifyingGlassRing());
    magnifierEdgeEase = Configuration::getConfiguration().getMagnifyingGlassEdgeEase();

    QPalette palette;
    palette.setColor(backgroundRole(), Configuration::getConfiguration().getBackgroundColor(theme.viewer.defaultBackgroundColor));
    setPalette(palette);
}

// deprecated
void Viewer::updateImageOptions()
{
    render->reload();
    // Settings-driven image options may have changed; force the provider to
    // re-decode with the current settings.
    continuousPageProvider->invalidate();
    if (continuousScroll) {
        continuousWidget->invalidateScaledImageCache();
    }
}

void Viewer::updateFilters(int brightness, int contrast, int gamma)
{
    render->updateFilters(brightness, contrast, gamma);
    continuousPageProvider->setFilters(brightness, contrast, gamma);
    if (continuousScroll) {
        continuousWidget->invalidateScaledImageCache();
    }
}

void Viewer::setBookmarks()
{
    bd->setBookmarks(*render->getBookmarks());
}

void Viewer::offsetDoublePageToTheLeft()
{
    if (!doublePage) {
        return;
    }

    render->offsetDoublePage(doubleMangaPage ? -1 : 1);

    updateInformation();
}

void Viewer::offsetDoublePageToTheRight()
{
    if (!doublePage) {
        return;
    }

    render->offsetDoublePage(doubleMangaPage ? 1 : -1);

    updateInformation();
}

void Viewer::showIsCoverMessage()
{
    if (!shouldOpenPrevious) {
        notificationsLabel->setText(tr("Cover!"));
        notificationsLabel->flash();
        shouldOpenPrevious = true;
    } else {
        shouldOpenPrevious = false;
        emit openPreviousComic();
    }

    shouldOpenNext = false; // single page comic
}

void Viewer::showIsLastMessage()
{
    if (!shouldOpenNext) {
        notificationsLabel->setText(tr("Last page!"));
        notificationsLabel->flash();
        shouldOpenNext = true;
    } else {
        shouldOpenNext = false;
        emit openNextComic();
    }

    shouldOpenPrevious = false; // single page comic
}

unsigned int Viewer::getIndex()
{
    if (continuousScroll && continuousViewModel->numPages() > 0) {
        return continuousViewModel->readingProgressPage() + 1;
    }
    return render->getIndex() + 1;
}

int Viewer::getCurrentPageNumber()
{
    if (continuousScroll && continuousViewModel->numPages() > 0) {
        return continuousViewModel->readingProgressPage();
    }
    return render->getIndex();
}

int Viewer::numPages() const
{
    return static_cast<int>(render->numPages());
}

bool Viewer::currentPageIsBookmarked()
{
    Bookmarks *bookmarks = render->getBookmarks();
    if (bookmarks == nullptr || !render->hasLoadedComic())
        return false;

    if (continuousScroll && continuousViewModel->numPages() > 0)
        return bookmarks->isBookmark(continuousViewModel->readingProgressPage());

    return bookmarks->isBookmark(render->getIndex());
}

bool Viewer::setComparisonMode(bool enabled)
{
    if (comparisonMode == enabled) {
        return true;
    }
    // The panes are a different reader; page marks are not part of it. Refusing here lets the
    // window keep its own state in step instead of showing a second pane the left viewer never
    // entered.
    if (enabled && markMode) {
        return false;
    }
    if (enabled && webtoonProcessing) {
        setWebtoonProcessing(false);
    }
    if (enabled && previewCut) {
        setPreviewCutActive(false);
    }

    comparisonMode = enabled;
    updateWebtoonPanel();

    if (enabled) {
        rememberReadingModeForComparison();
        reapplyComparisonMode();
        return true;
    }

    // Put back what this pane was showing, without writing the settings: comparison mode is
    // not a preference, and a WebComic opened from a library was made continuous for this
    // comic alone.
    setDoublePageImpl(doublePageBeforeComparison, false);
    setContinuousScrollImpl(continuousScrollBeforeComparison, false);
    render->setBufferRadius(4);
    autoFocusOnPageUpdate = true;
    scalingOverride = -1;
    applyFeatureSettings();
    return true;
}

void Viewer::rememberReadingModeForComparison()
{
    // The continuous switch is the one a comic can have of its own, so it is read from the
    // pane and not from the settings. Double page is not per comic, and the panes force it
    // off, so the setting is the one to go back to.
    continuousScrollBeforeComparison = continuousScroll;
    doublePageBeforeComparison = Configuration::getConfiguration().getDoublePage();
}

void Viewer::reapplyComparisonMode()
{
    if (!comparisonMode) {
        return;
    }

    // Two panes are on screen, so the reader has to show one page per pane and has to
    // keep its huge pages to a minimum: the decoded buffer is the largest allocation of
    // the whole reader. Spread joining and webtoon slicing change what a page is, so they
    // are off while the two panes are compared page by page.
    setDoublePageImpl(false, false);
    setContinuousScrollImpl(false, false);
    render->setBufferRadius(2);
    autoFocusOnPageUpdate = false;
    scalingOverride = static_cast<int>(ScaleMethod::Bilinear);
    applyFeatureSettings();
    // A scan that started before the comparison does not stop the window it already showed:
    // the panel belongs to the pane, and the pane stays on screen. `updateWebtoonPanel()`
    // above has already taken the cross-page block away for the comparison.
}

void Viewer::applyFeatureSettings()
{
    Configuration &config = Configuration::getConfiguration();
    // The comparison and the page-mark mode keep every spread off the page,
    // including the reader's manual joins. The automatic switches stay what
    // they were; only the view is constrained.
    render->setSpreadJoinAllowed(!comparisonMode && !markMode);
    // The comparison keeps every spread off the pages, so both automatic
    // switches are forced off in the view while the configured values stay as
    // they were. The scan follows the switch of the reading mode on screen.
    render->setSpreadJoinEnabled(!comparisonMode && config.getSpreadJoin());
    render->setSpreadJoinContinuousEnabled(!comparisonMode && config.getSpreadJoinContinuous());
    render->setWebtoonSlicingEnabled(!comparisonMode && config.getWebtoonSlicing());
}

bool Viewer::isSpreadJoinEnabled() const
{
    return render->isSpreadJoinEnabled();
}

bool Viewer::isSpreadScanActive() const
{
    return render != nullptr && render->isSpreadScanActive();
}

void Viewer::setOcrMode(bool enabled)
{
    if (ocrMode == enabled) {
        return;
    }
    // The comparison view has its own mouse handling and two panes; capture is
    // defined for the normal reader only.
    if (enabled && comparisonMode) {
        return;
    }
    // Capture and the processing mode may be on together: the capture owns the
    // pointer over the page, and the tool window on its left stays where it is.
    // The manual cut and the mark mode are refused: both take the same pointer
    // and edit a page rather than reading a rectangle off it.
    if (enabled && (markMode || webtoonLineCutActive)) {
        return;
    }

    ocrMode = enabled;
    if (enabled) {
        cancelOcrSelection();
        hideMagnifyingGlass();
        setCursor(Qt::CrossCursor);
        if (ocrOverlay != nullptr) {
            ocrOverlay->setGeometry(viewport()->rect());
            ocrOverlay->raise();
        }
    } else {
        cancelOcrSelection();
        if (ocrOverlay != nullptr) {
            ocrOverlay->hide();
        }
        setCursor(Qt::OpenHandCursor);
    }
    emit ocrModeChanged(ocrMode);
    // Capture owns the reader and the worker; the dialogue note goes away.
    updateNote();
}

QString Viewer::currentComicPath() const
{
    return render != nullptr && render->hasLoadedComic() ? render->currentComicPath() : QString();
}

void Viewer::setMarkMode(bool enabled)
{
    if (markMode == enabled) {
        return;
    }
    // One mode at a time: the comparison has its own page marks ("skip when
    // merging") and the OCR capture owns the left button. A sliced webtoon is
    // not refused any more: the mode edits the virtual pages the reader is
    // browsing, and the table has to be final before its numbering can be used.
    if (enabled && (comparisonMode || ocrMode)) {
        return;
    }
    if (enabled && isWebtoonSlicingActive() && !isWebtoonSlicingComplete()) {
        return;
    }

    const CutPageSet previousSet = markPageSet;
    const bool wasSliced = markMode && markPageSet == CutPageSet::SlicedPages;
    int keepVirtualPage = -1;
    if (enabled) {
        if (isWebtoonSlicingActive()) {
            markPageSet = CutPageSet::SlicedPages;
            // Leaving the processing mode can reset the slice; cut mode must
            // open on the page the reader was looking at.
            keepVirtualPage = currentVirtualPage();
            markModeRestoreSlicing = false;
            // The processing mode and cut mode still refuse each other. Its tool
            // window would sit over the frozen page and its manual cut owns the
            // pointer. The sliced set is what cut mode needs, and it stays on.
            if (webtoonProcessing) {
                const bool processingTurnedSlicingOn = webtoonProcessingSlicingWasOff;
                setWebtoonProcessing(false);
                if (!render->isWebtoonActive()) {
                    render->setWebtoonSlicingEnabled(true);
                    markModeRestoreSlicing = processingTurnedSlicingOn;
                }
            }
        } else {
            markPageSet = CutPageSet::FilePages;
            markModeRestoreSlicing = false;
        }
    }

    // page-edit: the preview filter would hide pages the reader needs to mark.
    if (enabled && previewCut) {
        setPreviewCutActive(false);
    }

    // page-edit: a mark belongs to one page, so the mode shows one page. The
    // view is taken down for as long as the mode lasts; the stored choice is
    // left alone, so leaving the mode finds the reader where they were.
    if (enabled) {
        markModeRestoreDoublePage = doublePage;
        if (doublePage) {
            setDoublePageImpl(false, false);
        }
        markModeRestoreSpreadJoin = render->isSpreadJoinEnabled();
        if (markModeRestoreSpreadJoin) {
            setSpreadJoinForView(false);
        }
        // The manual joins also stay off the single page the mode shows.
        render->setSpreadJoinAllowed(false);
        // The history belongs to one page set. A sliced plan starts from its own
        // marks; a file-page plan starts from its stored one.
        if (markPageSet != previousSet || markPageSet == CutPageSet::SlicedPages) {
            planHistory.reset(planSnapshot());
            emit cutPlanHistoryChanged();
        }
    }

    markMode = enabled;
    if (enabled && keepVirtualPage >= 0 && currentVirtualPage() != keepVirtualPage) {
        goToVirtualPage(keepVirtualPage);
    }
    refreshMarkOverlay();
    emit markModeChanged(markMode);

    // page-edit: put back what entering the mode took away. Same rule: the view,
    // never the stored preference.
    if (!enabled) {
        render->setSpreadJoinAllowed(!comparisonMode);
        if (markModeRestoreSpreadJoin) {
            markModeRestoreSpreadJoin = false;
            setSpreadJoinForView(true);
        }
        if (markModeRestoreDoublePage) {
            markModeRestoreDoublePage = false;
            setDoublePageImpl(true, false);
        }
        if (wasSliced) {
            if (markModeRestoreSlicing && render != nullptr) {
                markModeRestoreSlicing = false;
                render->setWebtoonSlicingEnabled(false);
            }
            markPageSet = CutPageSet::FilePages;
            markModeRestoreSlicing = false;
            // The file-page plan has its own history; the slice history must not
            // become its undo chain.
            planHistory.reset(planSnapshot());
            emit cutPlanHistoryChanged();
        }
    }
    updateSpreadPanel();
}

void Viewer::toggleMarkMode()
{
    setMarkMode(!markMode);
}

int Viewer::markTargetPage() const
{
    if (render == nullptr || !render->hasLoadedComic()) {
        return -1;
    }
    // A sliced webtoon marks the virtual page on screen: it is the page the
    // reader sees and the page the copy has to contain.
    if (markMode && markPageSet == CutPageSet::SlicedPages) {
        return currentVirtualPage();
    }
    // Continuous scroll keeps Render on the page of the last explicit jump, so
    // the page on screen is the one the strip reports.
    if (continuousScroll && continuousViewModel->numPages() > 0) {
        return continuousViewModel->readingProgressPage();
    }
    return int(render->getIndex());
}

int Viewer::cutPageCount() const
{
    return markPageSet == CutPageSet::SlicedPages ? virtualPageCount() : numPages();
}

int Viewer::cutPageIndex() const
{
    return markTargetPage();
}

void Viewer::goToCutPage(int page)
{
    if (markPageSet == CutPageSet::SlicedPages) {
        goToVirtualPage(page);
    } else {
        goTo(static_cast<unsigned int>(qMax(0, page)));
    }
}

QString Viewer::cutPathKey() const
{
    const QString path = currentComicPath();
    if (path.isEmpty() || markPageSet != CutPageSet::SlicedPages) {
        return path;
    }
    // A separate plan for the virtual pages: the file-page marks of the same
    // book must not be read as virtual marks.
    return path + QStringLiteral("::sliced");
}

QVector<YACReader::PageEdit::SliceUnit> Viewer::cutUnitsFor(const QList<int> &pages) const
{
    QVector<YACReader::PageEdit::SliceUnit> units;
    if (render == nullptr || !render->hasLoadedComic()) {
        return units;
    }
    units.reserve(pages.size());
    for (const int page : pages) {
        YACReader::PageEdit::SliceUnit unit;
        if (markPageSet == CutPageSet::SlicedPages) {
            int sourcePage = 0;
            int slice = 0;
            if (!render->viewForVirtualPage(page, &sourcePage, &slice)) {
                continue;
            }
            const QVector<Webtoon::Slice> bands = render->sliceBandsOf(sourcePage, slice);
            if (bands.isEmpty()) {
                continue;
            }
            unit.transform = render->virtualPageTransform(page);
            for (const Webtoon::Slice &band : bands) {
                unit.bands.append(YACReader::PageEdit::Band { band.sourcePage, band.top, band.bottom });
            }
        } else {
            unit.bands.append(YACReader::PageEdit::Band { page, 0, 0 });
        }
        units.append(unit);
    }
    return units;
}

QImage Viewer::cutPageImage(int page) const
{
    if (render == nullptr || !render->hasLoadedComic()) {
        return QImage();
    }
    if (markPageSet == CutPageSet::SlicedPages) {
        return render->webtoonVirtualPageImage(page);
    }
    QImage image;
    image.loadFromData(rawPage(page));
    return image;
}

bool Viewer::currentViewShowsTwoPages() const
{
    if (render == nullptr || !render->hasLoadedComic() || isWebtoonSlicingActive()) {
        return false;
    }
    // Continuous scroll names one page (the reading page), and a slice is one
    // band: neither can show a pair.
    if (continuousScroll) {
        return false;
    }
    if (doublePage && render->currentPageIsDoublePage()) {
        return true;
    }
    // spread-join: the two halves are composed into one picture while only the
    // first page is the index, so marking "the page" would silently pick a half.
    return render->pageStartsJoinedSpread(int(render->getIndex()));
}

int Viewer::markInPoint()
{
    const QString path = cutPathKey();
    const int page = markTargetPage();
    if (path.isEmpty() || page < 0) {
        return -1;
    }
    cutSegments.setIn(path, page);
    recordPlanEdit(YACReader::PageEdit::PlanEditKind::SetIn, planSnapshot(), page);
    refreshMarkOverlay();
    refreshPreviewCut();
    saveCutPlan();
    emit cutsChanged();
    return page;
}

int Viewer::markOutPoint()
{
    const QString path = cutPathKey();
    const int page = markTargetPage();
    if (path.isEmpty() || page < 0) {
        return -1;
    }
    if (!cutSegments.setOut(path, page)) {
        return -1;
    }
    recordPlanEdit(YACReader::PageEdit::PlanEditKind::SetOut, planSnapshot(), page);
    refreshMarkOverlay();
    refreshPreviewCut();
    saveCutPlan();
    emit cutsChanged();
    return page;
}

QList<YACReader::PageEdit::Range> Viewer::cutRanges() const
{
    return cutSegments.ranges(cutPathKey());
}

int Viewer::openRangeStart() const
{
    return cutSegments.openRangeStart(cutPathKey());
}

int Viewer::toggleCurrentPageMark()
{
    const int page = markTargetPage();
    if (page < 0) {
        return -1;
    }
    togglePageRemoval(page);
    return page;
}

void Viewer::togglePageRemoval(int page)
{
    const QString path = cutPathKey();
    if (path.isEmpty() || page < 0 || page >= cutPageCount()) {
        return;
    }
    const bool marked = pageMarks.toggle(path, page);
    recordPlanEdit(marked ? YACReader::PageEdit::PlanEditKind::MarkPage : YACReader::PageEdit::PlanEditKind::UnmarkPage,
                   planSnapshot(), page);
    refreshMarkOverlay();
    refreshPreviewCut();
    saveCutPlan();
    emit marksChanged();
    emit markToggled(page, marked);
}

QList<int> Viewer::markedPages() const
{
    return pageMarks.pages(cutPathKey());
}

QSet<int> Viewer::removedPages() const
{
    const QList<int> pages = pageMarks.pages(cutPathKey());
    QSet<int> set;
    for (const int page : pages) {
        set.insert(page);
    }
    return set;
}

int Viewer::markedPageCount() const
{
    return pageMarks.count(cutPathKey());
}

YACReader::PageEdit::Selection Viewer::selectionForRule(YACReader::PageEdit::CutRule rule) const
{
    return YACReader::PageEdit::buildSelection(cutSegments, removedPages(), cutPathKey(), cutPageCount(), rule);
}

void Viewer::clearMarksForCurrentBook()
{
    const QString path = cutPathKey();
    if (path.isEmpty()) {
        return;
    }
    pageMarks.clearBook(path);
    cutSegments.clearBook(path);
    recordPlanEdit(YACReader::PageEdit::PlanEditKind::ClearAll, planSnapshot());
    // The marks go, the copies saved from this book stay: they are what the reader
    // compares with next time. A sliced plan is not stored, so there is nothing
    // to clear there.
    if (markPageSet == CutPageSet::FilePages) {
        YACReader::PageEdit::PlanStore::clearMarks(cutPlanKey());
    }
    refreshMarkOverlay();
    refreshPreviewCut();
    emit marksChanged();
    emit cutsChanged();
}

bool Viewer::removeCutRange(int first, int last)
{
    const QString path = cutPathKey();
    if (path.isEmpty() || !cutSegments.removeRange(path, first, last)) {
        return false;
    }
    recordPlanEdit(YACReader::PageEdit::PlanEditKind::RemoveRange, planSnapshot(), -1,
                   YACReader::PageEdit::Range { first, last });
    refreshMarkOverlay();
    refreshPreviewCut();
    saveCutPlan();
    emit cutsChanged();
    return true;
}

bool Viewer::removeCutSegments(const QList<YACReader::PageEdit::Range> &ranges,
                               const QList<YACReader::PageEdit::Range> &removalRuns)
{
    const QString path = cutPathKey();
    if (path.isEmpty()) {
        return false;
    }

    int removed = 0;
    for (const YACReader::PageEdit::Range &range : ranges) {
        if (cutSegments.removeRange(path, range.first, range.last)) {
            ++removed;
        }
    }
    for (const YACReader::PageEdit::Range &run : removalRuns) {
        bool changed = false;
        for (int page = run.first; page <= run.last; ++page) {
            if (pageMarks.contains(path, page)) {
                pageMarks.setMarked(path, page, false);
                changed = true;
            }
        }
        if (changed) {
            ++removed;
        }
    }
    if (removed == 0) {
        return false;
    }

    // One step for the whole group: a reader who removes five rows expects one
    // undo to bring the five back, not five.
    recordPlanEdit(YACReader::PageEdit::PlanEditKind::RemoveSegments, planSnapshot(), -1,
                   YACReader::PageEdit::Range(), removed);
    refreshMarkOverlay();
    refreshPreviewCut();
    saveCutPlan();
    emit cutsChanged();
    emit marksChanged();
    return true;
}

bool Viewer::splitCutRange(int first, int last, int page)
{
    const QString path = cutPathKey();
    if (path.isEmpty() || !cutSegments.splitRangeAt(path, first, last, page)) {
        return false;
    }
    recordPlanEdit(YACReader::PageEdit::PlanEditKind::SplitRange, planSnapshot(), page,
                   YACReader::PageEdit::Range { first, last });
    refreshMarkOverlay();
    refreshPreviewCut();
    saveCutPlan();
    emit cutsChanged();
    return true;
}

void Viewer::unmarkRemovalRun(int first, int last)
{
    const QString path = cutPathKey();
    if (path.isEmpty() || first < 0 || last < first) {
        return;
    }
    bool changed = false;
    for (int page = first; page <= last; ++page) {
        if (pageMarks.contains(path, page)) {
            pageMarks.setMarked(path, page, false);
            changed = true;
        }
    }
    if (!changed) {
        return;
    }
    recordPlanEdit(YACReader::PageEdit::PlanEditKind::UnmarkRun, planSnapshot(), -1,
                   YACReader::PageEdit::Range { first, last });
    refreshMarkOverlay();
    refreshPreviewCut();
    saveCutPlan();
    emit marksChanged();
}

YACReader::PageEdit::PlanSnapshot Viewer::planSnapshot() const
{
    YACReader::PageEdit::PlanSnapshot snapshot;
    snapshot.ranges = cutSegments.ranges(cutPathKey());
    snapshot.removed = removedPages();
    return snapshot;
}

void Viewer::recordPlanEdit(YACReader::PageEdit::PlanEditKind kind,
                            const YACReader::PageEdit::PlanSnapshot &after,
                            int page, YACReader::PageEdit::Range range, int count)
{
    if (planHistory.record(kind, after, page, range, count)) {
        emit cutPlanHistoryChanged();
    }
}

void Viewer::applyPlanSnapshot(const YACReader::PageEdit::PlanSnapshot &snapshot)
{
    const QString path = cutPathKey();
    if (path.isEmpty()) {
        return;
    }
    cutSegments.setRanges(path, snapshot.ranges);
    pageMarks.setPages(path, snapshot.removed);
}

void Viewer::refreshPlanAfterHistory()
{
    refreshMarkOverlay();
    refreshPreviewCut();
    // The plan store follows the step that is current now, not only the edits
    // that produced the steps: reopening the book finds the same plan.
    saveCutPlan();
    emit cutsChanged();
    emit marksChanged();
    emit cutPlanHistoryChanged();
}

bool Viewer::canUndoCutPlan() const
{
    return planHistory.canUndo();
}

bool Viewer::canRedoCutPlan() const
{
    return planHistory.canRedo();
}

bool Viewer::undoCutPlan()
{
    const std::optional<YACReader::PageEdit::PlanSnapshot> state = planHistory.undo();
    if (!state) {
        return false;
    }
    applyPlanSnapshot(*state);
    refreshPlanAfterHistory();
    return true;
}

bool Viewer::redoCutPlan()
{
    const std::optional<YACReader::PageEdit::PlanSnapshot> state = planHistory.redo();
    if (!state) {
        return false;
    }
    applyPlanSnapshot(*state);
    refreshPlanAfterHistory();
    return true;
}

bool Viewer::jumpToCutPlanStep(int index)
{
    const std::optional<YACReader::PageEdit::PlanSnapshot> state = planHistory.jumpTo(index);
    if (!state) {
        return false;
    }
    applyPlanSnapshot(*state);
    refreshPlanAfterHistory();
    return true;
}

void Viewer::setCutPlanComic(const QString &comicPath, qint64 comicInfoId)
{
    cutPlanComicInfoId = comicInfoId;
    // The root is found from the file, never guessed from the record: a row id is
    // only unique inside one library, so the row and the database must come from
    // the same library.
    cutPlanLibraryRoot = comicInfoId > 0
            ? YACReader::LibraryPaths::libraryRootContaining(comicPath)
            : QString();
}

YACReader::PageEdit::PlanKey Viewer::cutPlanKey() const
{
    YACReader::PageEdit::PlanKey key;
    key.comicPath = currentComicPath();
    key.libraryRoot = cutPlanLibraryRoot;
    key.comicInfoId = cutPlanComicInfoId;
    return key;
}

void Viewer::setSpreadStoreComic(const QString &comicPath, qint64 comicInfoId)
{
    // The root is found from the file, never guessed from the record: a row id
    // is only unique inside one library, so the row and the database must come
    // from the same library.
    SpreadJoin::SpreadStoreKey key;
    key.comicPath = comicPath;
    key.comicInfoId = comicInfoId;
    key.libraryRoot = comicInfoId > 0 ? YACReader::LibraryPaths::libraryRootContaining(comicPath) : QString();
    render->setSpreadStoreKey(key);
}

bool Viewer::saveCutPlan()
{
    // The virtual-page plan of a sliced webtoon is a session plan: the page set
    // is derived from the cut table, and v1 does not store it. Reopening the
    // book starts it empty, while the file-page plan keeps its own row.
    if (markPageSet == CutPageSet::SlicedPages) {
        return false;
    }
    const QString path = currentComicPath();
    if (path.isEmpty()) {
        return false;
    }

    YACReader::PageEdit::StoredPlan plan;
    plan.ranges = cutSegments.ranges(path);
    for (const int page : pageMarks.pages(path)) {
        plan.removed.insert(page);
    }
    plan.lastRule = int(cutRule);
    return YACReader::PageEdit::PlanStore::save(cutPlanKey(), plan);
}

void Viewer::loadCutPlan()
{
    const QString path = currentComicPath();
    if (path.isEmpty()) {
        return;
    }

    YACReader::PageEdit::StoredPlan plan;
    // The rule belongs to the book: a book with no stored plan starts on the
    // default instead of inheriting the previous book's answer.
    cutRule = YACReader::PageEdit::CutRule::KeepRangesMinusRemoved;
    if (YACReader::PageEdit::PlanStore::load(cutPlanKey(), &plan)) {
        cutSegments.setRanges(path, plan.ranges);
        pageMarks.setPages(path, plan.removed);
        if (plan.lastRule >= int(YACReader::PageEdit::CutRule::KeepRanges) && plan.lastRule <= int(YACReader::PageEdit::CutRule::RemoveOnly)) {
            cutRule = static_cast<YACReader::PageEdit::CutRule>(plan.lastRule);
        }
    }
    emit cutsChanged();
    emit marksChanged();
}

void Viewer::setPreviewCutRule(YACReader::PageEdit::CutRule rule)
{
    if (cutRule == rule) {
        return;
    }
    cutRule = rule;
    if (previewCut) {
        refreshPreviewCut();
    }
    saveCutPlan();
    // The segment list names the rule its counts come from. The signal is what
    // lets that one row change without the list being rebuilt under a selection.
    emit cutRuleChanged();
}

void Viewer::setPreviewCutActive(bool active)
{
    if (active && (comparisonMode || isWebtoonSlicingActive())) {
        return;
    }
    if (previewCut == active) {
        if (active) {
            refreshPreviewCut();
        }
        return;
    }

    previewCut = active;
    if (previewCut) {
        refreshPreviewCut();
    } else {
        clearPreviewFilter();
    }
    emit previewCutChanged(previewCut);
}

int Viewer::visiblePageCount() const
{
    if (!previewCut || previewVisible.isEmpty()) {
        return numPages();
    }
    int count = 0;
    for (const bool visible : previewVisible) {
        if (visible) {
            ++count;
        }
    }
    return count;
}

int Viewer::nearestVisiblePage(int page) const
{
    if (render == nullptr) {
        return page;
    }
    if (!previewCut || previewVisible.isEmpty()) {
        return qBound(0, page, qMax(0, numPages() - 1));
    }
    const int visible = render->snapToVisiblePage(page, 1);
    return visible >= 0 ? visible : page;
}

void Viewer::refreshPreviewCut()
{
    // The preview filter walks file pages; a sliced cut edits virtual pages and
    // has no file-page filter to hand it. The save panel still previews its own
    // selection, so nothing the reader asked for is lost.
    if (markPageSet == CutPageSet::SlicedPages) {
        clearPreviewFilter();
        return;
    }
    if (!previewCut) {
        clearPreviewFilter();
        return;
    }
    if (render == nullptr || !render->hasLoadedComic() || numPages() <= 0) {
        clearPreviewFilter();
        return;
    }

    const YACReader::PageEdit::Selection selection = selectionForRule(cutRule);
    if (!selection.valid || selection.noOp) {
        // The plan has nothing to skip (no marks yet, or a rule that keeps the
        // whole book). The mode stays on: the reader can add a mark and the
        // filter follows, without toggling the key again.
        previewVisible.clear();
        clearPreviewFilter();
        return;
    }

    previewVisible = selection.visible;
    render->setVisiblePages(previewVisible);
    if (continuousViewModel != nullptr) {
        continuousViewModel->setFilteredPages(previewVisible);
    }
    // The bottom page flow is deliberately left whole: it is the map of the
    // book, and only previous/next skip the pages this rule hides.

    // The page on screen may be one the rule drops. Move to the first page the
    // reader can actually see instead of leaving a page behind the filter.
    const int page = markTargetPage();
    if (page >= 0 && !previewVisible.value(page, true)) {
        const int target = render->snapToVisiblePage(page, 1);
        if (target >= 0) {
            goTo(static_cast<unsigned int>(target));
        }
    }

    refreshMarkOverlay();
    updateInformation();
}

void Viewer::clearPreviewFilter()
{
    previewVisible.clear();
    if (render != nullptr) {
        render->clearVisiblePages();
    }
    if (continuousViewModel != nullptr) {
        continuousViewModel->setFilteredPages(QVector<bool>());
    }
    updateInformation();
}

void Viewer::loadMarkBadge()
{
    QSettings *store = Configuration::getConfiguration().getSettings();
    if (store == nullptr) {
        return;
    }
    // page-edit: the place is a fraction of the viewport, not of the page, so the
    // badge can be parked on the margin. The old page-relative keys are gone with
    // the page-bound badge; this fork has not shipped them.
    markBadgeX = qBound(0.0, store->value(QStringLiteral("pageEditMarkWindowX"), 0.94).toDouble(), 1.0);
    markBadgeY = qBound(0.0, store->value(QStringLiteral("pageEditMarkWindowY"), 0.06).toDouble(), 1.0);
    markBadgeScale = YACReader::PageEdit::clampMarkScale(store->value(QStringLiteral("pageEditMarkScale"), 0.5).toDouble());
}

qreal Viewer::markBadgePageShortSide() const
{
    if (continuousScroll && continuousViewModel != nullptr && continuousViewModel->numPages() > 0) {
        const int page = markTargetPage();
        if (page >= 0) {
            const QSize size = continuousViewModel->scaledPageSize(page);
            return qMin(size.width(), size.height());
        }
        return 0.0;
    }
    if (content != nullptr) {
        return qMin(content->width(), content->height());
    }
    return 0.0;
}

void Viewer::updateMarkBadge()
{
    if (markBadge == nullptr) {
        return;
    }

    const QString path = cutPathKey();
    const int page = markTargetPage();
    const qreal side = markBadgePageShortSide();
    const bool marked = markMode && !path.isEmpty() && page >= 0 && pageMarks.contains(path, page);
    if (!marked || side <= 0.0) {
        markBadge->hide();
        return;
    }

    // A page that finishes loading while the reader drags must not move the
    // badge or resize it under the pointer.
    if (markBadge->isDragging()) {
        markBadge->raise();
        markBadge->show();
        return;
    }

    markBadge->setPageShortSide(side);
    markBadge->setDiameter(side * YACReader::PageEdit::clampMarkScale(markBadgeScale));
    markBadge->setPositionFraction(QPointF(markBadgeX, markBadgeY));
    markBadge->raise();
    markBadge->show();
}

void Viewer::refreshMarkOverlay()
{
    if (content == nullptr) {
        return;
    }

    const QString path = cutPathKey();
    // page-edit: the marks are editing aids, not part of the book. They are drawn
    // while cut mode is on and nowhere else, so reading a marked comic shows the
    // pages as they are.
    const bool usable = markMode && !path.isEmpty();
    const QList<YACReader::PageEdit::Range> ranges = usable ? cutSegments.ranges(path) : QList<YACReader::PageEdit::Range>();

    const auto stateFor = [&](int page) {
        YACReader::PageEdit::PageOverlayState state;
        if (!usable) {
            return state;
        }
        state.removed = pageMarks.contains(path, page);
        for (const auto &range : ranges) {
            if (!range.closed()) {
                state.inPoint = range.first == page;
                continue;
            }
            if (page >= range.first && page <= range.last) {
                state.inRange = true;
                state.inPoint = range.first == page;
                state.outPoint = range.last == page;
            }
        }
        return state;
    };

    QList<YACReader::PageEdit::PageOverlayState> sides;
    if (usable && !continuousScroll) {
        // The picture on screen is the virtual page of a sliced webtoon, so the
        // mark it carries is the virtual one.
        const int page = markTargetPage();
        sides.append(stateFor(page));
        if (doublePage && render->currentPageIsDoublePage() && page + 1 < int(render->numPages())) {
            sides.append(stateFor(page + 1));
        }
    }
    content->setPageStates(sides);

    // The continuous strip is a file-page surface; a sliced cut is one page at a
    // time and never reaches it.
    if (continuousWidget != nullptr && markPageSet == CutPageSet::FilePages) {
        QHash<int, YACReader::PageEdit::PageOverlayState> states;
        if (usable) {
            for (const int page : pageMarks.pages(path)) {
                states.insert(page, stateFor(page));
            }
            for (const auto &range : ranges) {
                if (!range.closed()) {
                    states.insert(range.first, stateFor(range.first));
                    continue;
                }
                for (int page = qMax(0, range.first); page <= qMin(int(render->numPages()) - 1, range.last); ++page) {
                    states.insert(page, stateFor(page));
                }
            }
        }
        continuousWidget->setPageStates(states);
    }

    updateMarkBadge();
}

void Viewer::cancelOcrSelection()
{
    clearOcrRecognizedBlocks();
    if (!ocrSelecting && ocrSelectionRect.isEmpty() && ocrDragMode == OcrDragMode::None) {
        return;
    }

    ocrSelecting = false;
    ocrDragMode = OcrDragMode::None;
    ocrDragHandle = Ocr::CropHandle::None;
    ocrSelectionAnnounced = false;
    ocrSelectionRect = QRect();
    ocrSelectionFraction = QRectF();
    if (ocrOverlay != nullptr) {
        ocrOverlay->clearSelection();
    }
    emit ocrSelectionChanged(QRect());
}

void Viewer::syncOcrSelectionToContent()
{
    if (!ocrMode || ocrSelecting) {
        return;
    }

    if (continuousScroll) {
        // Nothing anchors a viewport rectangle to the strip: the page under it
        // changes as the strip scrolls, so it cannot travel with it.
        if (!ocrSelectionRect.isEmpty()) {
            cancelOcrSelection();
        }
        return;
    }

    if (ocrSelectionFraction.isEmpty()) {
        if (!ocrSelectionRect.isEmpty()) {
            cancelOcrSelection();
        }
        return;
    }

    remapOcrSelection();
}

QRect Viewer::ocrContentRectInViewport() const
{
    if (continuousScroll) {
        // A continuous page is handled when the crop is built; clamping to the
        // viewport keeps the rectangle inside what the filter can see.
        return viewport()->rect();
    }
    if (content == nullptr || content->size().isEmpty()) {
        return QRect();
    }
    return QRect(content->mapTo(viewport(), QPoint(0, 0)), content->size());
}

QRect Viewer::ocrPageRectInViewport() const
{
    return ocrContentRectInViewport().intersected(viewport()->rect());
}

QRect Viewer::ocrSelectionFromFraction() const
{
    const QRect page = ocrContentRectInViewport();
    if (page.isEmpty() || ocrSelectionFraction.isEmpty()) {
        return QRect();
    }
    return QRect(page.x() + qRound(ocrSelectionFraction.x() * page.width()),
                 page.y() + qRound(ocrSelectionFraction.y() * page.height()),
                 qRound(ocrSelectionFraction.width() * page.width()),
                 qRound(ocrSelectionFraction.height() * page.height()));
}

void Viewer::storeOcrSelectionFraction()
{
    const QRect page = ocrContentRectInViewport();
    if (continuousScroll || page.isEmpty() || ocrSelectionRect.isEmpty()) {
        ocrSelectionFraction = QRectF();
        return;
    }

    const QRect local = ocrSelectionRect.intersected(page);
    if (local.isEmpty()) {
        ocrSelectionFraction = QRectF();
        return;
    }
    ocrSelectionFraction = QRectF(static_cast<double>(local.x() - page.x()) / page.width(),
                                  static_cast<double>(local.y() - page.y()) / page.height(),
                                  static_cast<double>(local.width()) / page.width(),
                                  static_cast<double>(local.height()) / page.height());
}

void Viewer::remapOcrSelection()
{
    if (!ocrMode || continuousScroll || ocrSelecting || ocrSelectionFraction.isEmpty()) {
        return;
    }

    // The page is between renders: its geometry is momentarily unknown, and
    // dropping the rectangle here would lose it. The next pass puts it back.
    if (ocrContentRectInViewport().isEmpty()) {
        return;
    }

    const QRect remapped = ocrSelectionFromFraction();
    ocrSelectionRect = remapped;
    if (ocrOverlay != nullptr) {
        // Below a couple of pixels the rectangle is neither drawn nor usable; the
        // fraction stays, so zooming back in brings it back.
        ocrOverlay->setSelection(remapped);
    }
    // The page moved under the rectangle, not the other way around: the lines
    // of the last answer still describe the same page area.
    refreshOcrBlockOutlines();
    emit ocrSelectionChanged(remapped);
    emit ocrSelectionRefreshed();
}

QPoint Viewer::ocrClampToPage(const QPoint &viewportPos) const
{
    const QRect page = ocrPageRectInViewport();
    if (page.isEmpty()) {
        return viewportPos;
    }
    return QPoint(qBound(page.left(), viewportPos.x(), page.right()),
                  qBound(page.top(), viewportPos.y(), page.bottom()));
}

void Viewer::ocrBeginSelection(const QPoint &viewportPos)
{
    if (!ocrMode || !ocrSelectionEnabled || !render->hasLoadedComic()) {
        return;
    }

    hideMagnifyingGlass();

    const Ocr::CropHandle handle = ocrSelectionRect.isEmpty()
            ? Ocr::CropHandle::None
            : Ocr::cropHandleAt(ocrSelectionRect, viewportPos);
    if (handle != Ocr::CropHandle::None) {
        // An existing rectangle is edited in place: the text on the panel stays
        // readable while the crop is lined up, and it is recognized again on
        // release. No ocrSelectionStarted here, so nothing is cleared.
        ocrDragMode = handle == Ocr::CropHandle::Inside ? OcrDragMode::Move : OcrDragMode::Resize;
        ocrDragHandle = handle;
        ocrDragStartRect = ocrSelectionRect;
        ocrDragStartPos = viewportPos;
        ocrSelecting = true;
        setCursor(ocrCursorAt(viewportPos));
        return;
    }

    ocrDragMode = OcrDragMode::NewSelection;
    ocrDragHandle = Ocr::CropHandle::None;
    ocrSelecting = true;
    ocrSelectionAnnounced = false;
    ocrSelectionOrigin = ocrClampToPage(viewportPos);
    // The rectangle that is already on screen is left alone until the press turns
    // into a drag: a stray click must not drop it, nor clear the panel.
    setCursor(Qt::CrossCursor);
}

void Viewer::ocrUpdateSelection(const QPoint &viewportPos)
{
    if (!ocrSelecting) {
        return;
    }

    const QRect before = ocrSelectionRect;
    if (ocrDragMode == OcrDragMode::NewSelection) {
        const QPoint current = ocrClampToPage(viewportPos);
        const QRect candidate = QRect(ocrSelectionOrigin, current).normalized();
        if (!ocrSelectionAnnounced) {
            constexpr int dragThreshold = 4;
            if (candidate.width() < dragThreshold && candidate.height() < dragThreshold) {
                // A click, not a drag: the previous rectangle (if any) stays.
                return;
            }
            ocrSelectionAnnounced = true;
            ocrSelectionFraction = QRectF();
            emit ocrSelectionStarted();
        }
        ocrSelectionRect = candidate;
    } else {
        const QPoint delta = viewportPos - ocrDragStartPos;
        ocrSelectionRect = Ocr::cropResizedRect(ocrDragStartRect, ocrDragHandle, delta,
                                                ocrPageRectInViewport());
    }

    if (ocrSelectionRect != before) {
        // The lines of the last answer sit on the old rectangle; while it is
        // being dragged they would point at the wrong place.
        clearOcrRecognizedBlocks();
    }
    if (ocrOverlay != nullptr) {
        ocrOverlay->setSelection(ocrSelectionRect);
    }
    emit ocrSelectionChanged(ocrSelectionRect);
}

void Viewer::ocrFinishSelection(const QPoint &viewportPos)
{
    if (!ocrSelecting) {
        return;
    }

    const OcrDragMode finishedMode = ocrDragMode;
    // The release point counts even when no move event arrived in between.
    ocrUpdateSelection(viewportPos);
    if (finishedMode == OcrDragMode::NewSelection && !ocrSelectionAnnounced) {
        // The press never turned into a drag: nothing was selected, and the
        // rectangle and the text on screen are left exactly as they were.
        ocrSelecting = false;
        ocrDragMode = OcrDragMode::None;
        ocrDragHandle = Ocr::CropHandle::None;
        setCursor(ocrCursorAt(viewportPos));
        return;
    }
    ocrSelecting = false;
    ocrDragMode = OcrDragMode::None;
    ocrDragHandle = Ocr::CropHandle::None;

    if (ocrSelectionRect.width() < 8 || ocrSelectionRect.height() < 8) {
        cancelOcrSelection();
        setCursor(Qt::CrossCursor);
        return;
    }

    // A click inside the rectangle without moving it is not an edit: there is
    // nothing new to recognize.
    const bool unchanged = (finishedMode == OcrDragMode::Move || finishedMode == OcrDragMode::Resize) && ocrSelectionRect == ocrDragStartRect;
    if (unchanged) {
        setCursor(ocrCursorAt(viewportPos));
        return;
    }

    // A moved or resized rectangle is recognized again on release, so the panel
    // text and the filename always describe the crop on screen.
    storeOcrSelectionFraction();
    emit ocrSelectionFinished();
    setCursor(ocrCursorAt(viewportPos));
}

QCursor Viewer::ocrCursorAt(const QPoint &viewportPos) const
{
    switch (Ocr::cropHandleAt(ocrSelectionRect, viewportPos)) {
    case Ocr::CropHandle::Left:
    case Ocr::CropHandle::Right:
        return Qt::SizeHorCursor;
    case Ocr::CropHandle::Top:
    case Ocr::CropHandle::Bottom:
        return Qt::SizeVerCursor;
    case Ocr::CropHandle::TopLeft:
    case Ocr::CropHandle::BottomRight:
        return Qt::SizeFDiagCursor;
    case Ocr::CropHandle::TopRight:
    case Ocr::CropHandle::BottomLeft:
        return Qt::SizeBDiagCursor;
    case Ocr::CropHandle::Inside:
        return Qt::SizeAllCursor;
    case Ocr::CropHandle::None:
    default:
        return Qt::CrossCursor;
    }
}

QRect Viewer::ocrSelectionSourceRect() const
{
    if (!ocrMode || continuousScroll || ocrSelectionRect.width() < 8 || ocrSelectionRect.height() < 8) {
        return QRect();
    }
    if (currentPage == nullptr || currentPage->isNull() || content == nullptr || content->size().isEmpty()) {
        return QRect();
    }

    const QRect contentRect(content->mapTo(viewport(), QPoint(0, 0)), content->size());
    const QRect hit = ocrSelectionRect.intersected(contentRect);
    if (hit.width() < 8 || hit.height() < 8) {
        return QRect();
    }

    const QRect local = hit.translated(-contentRect.topLeft());
    const double scaleX = static_cast<double>(currentPage->width()) / content->width();
    const double scaleY = static_cast<double>(currentPage->height()) / content->height();
    const QRect crop(qRound(local.x() * scaleX), qRound(local.y() * scaleY),
                     qRound(local.width() * scaleX), qRound(local.height() * scaleY));
    return crop.intersected(currentPage->rect());
}

QTransform Viewer::ocrDisplayTransform() const
{
    return render != nullptr ? render->displayedUnitTransform() : QTransform();
}

void Viewer::setOcrRecognizedBlocks(const QVector<Ocr::Block> &blocks, const Ocr::CropMapping &mapping)
{
    ocrRecognizedBlocks = blocks;
    ocrRecognizedMapping = mapping;
    refreshOcrBlockOutlines();
}

void Viewer::clearOcrRecognizedBlocks()
{
    if (ocrRecognizedBlocks.isEmpty() && !ocrRecognizedMapping.isValid()) {
        return;
    }
    ocrRecognizedBlocks.clear();
    ocrRecognizedMapping = Ocr::CropMapping();
    refreshOcrBlockOutlines();
}

void Viewer::refreshOcrBlockOutlines()
{
    if (ocrOverlay == nullptr) {
        return;
    }
    if (!ocrMode || ocrRecognizedBlocks.isEmpty() || !ocrRecognizedMapping.isValid() || continuousScroll || currentPage == nullptr || currentPage->isNull()) {
        ocrOverlay->setTextBoxes({ });
        return;
    }
    const QRect contentRect = ocrContentRectInViewport();
    if (contentRect.isEmpty()) {
        ocrOverlay->setTextBoxes({ });
        return;
    }

    QVector<QRect> rects;
    rects.reserve(ocrRecognizedBlocks.size());
    for (const Ocr::Block &block : ocrRecognizedBlocks) {
        const QRectF displayed = ocrRecognizedMapping.cropToDisplayed(block.bounds());
        if (displayed.isEmpty()) {
            continue;
        }
        const QRectF box = Ocr::displayedToViewport(displayed, contentRect, currentPage->size());
        if (!box.isEmpty()) {
            rects.append(box.toAlignedRect());
        }
    }
    ocrOverlay->setTextBoxes(rects);
}

QImage Viewer::ocrSelectionImage() const
{
    if (!ocrMode || ocrSelectionRect.width() < 8 || ocrSelectionRect.height() < 8) {
        return QImage();
    }

    if (continuousScroll) {
        if (continuousViewModel->numPages() <= 0) {
            return QImage();
        }
        const QRect selection = ocrSelectionRect.intersected(viewport()->rect());
        const QPoint widgetTopLeft = continuousWidget->mapFrom(viewport(), selection.topLeft());
        const QRect widgetSelection(widgetTopLeft, selection.size());
        const int first = continuousViewModel->pageAtY(widgetSelection.top());
        const int last = continuousViewModel->pageAtY(widgetSelection.bottom());
        // v1 asks the user to keep one continuous page in the rectangle; a
        // cross-page crop is not stitched.
        if (first != last || first < 0 || first >= continuousViewModel->numPages()) {
            return QImage();
        }

        const QSize scaledSize = continuousViewModel->scaledPageSize(first);
        if (scaledSize.isEmpty()) {
            return QImage();
        }
        const int pageY = continuousViewModel->yPositionForPage(first);
        const int pageX = qMax(0, (continuousWidget->width() - scaledSize.width()) / 2);
        const QRect pageRect(pageX, pageY, scaledSize.width(), scaledSize.height());
        const QRect hit = widgetSelection.intersected(pageRect);
        if (hit.width() < 8 || hit.height() < 8) {
            return QImage();
        }

        const QImage *source = continuousPageProvider->image(first);
        if (source == nullptr || source->isNull()) {
            return QImage();
        }
        const QRect local = hit.translated(-pageRect.topLeft());
        const double scaleX = static_cast<double>(source->width()) / scaledSize.width();
        const double scaleY = static_cast<double>(source->height()) / scaledSize.height();
        QRect crop(qRound(local.x() * scaleX), qRound(local.y() * scaleY),
                   qRound(local.width() * scaleX), qRound(local.height() * scaleY));
        crop = crop.intersected(source->rect());
        return crop.isEmpty() ? QImage() : source->copy(crop);
    }

    const QRect crop = ocrSelectionSourceRect();
    if (crop.isEmpty()) {
        return QImage();
    }
    const QImage source = currentPage->toImage();
    if (source.isNull()) {
        return QImage();
    }
    QImage selected = source.copy(crop);
    // The screen picture carries the reader's turn and the page's orientation.
    // The saved crop is upright: invert the transform the render applied.
    const QTransform display = ocrDisplayTransform();
    if (!display.isIdentity()) {
        selected = selected.transformed(display.inverted(), Qt::SmoothTransformation);
    }
    return selected;
}

QList<int> Viewer::ocrSelectionPages() const
{
    if (ocrSelectionRect.isEmpty()) {
        return { };
    }

    if (continuousScroll) {
        if (continuousViewModel->numPages() <= 0) {
            return { };
        }
        const QPoint widgetPoint = continuousWidget->mapFrom(viewport(), ocrSelectionRect.center());
        const int page = continuousViewModel->pageAtY(widgetPoint.y());
        if (page < 0 || page >= continuousViewModel->numPages()) {
            return { };
        }
        return { page };
    }

    return currentVisiblePages();
}

void Viewer::setInformationOnLeft(bool onLeft)
{
    const auto anchor = onLeft ? PageLabelWidget::Anchor::Left : PageLabelWidget::Anchor::Right;
    informationLabel->setAnchor(anchor);
    informationLabel->updatePosition();
    informationLabel->raise();
}

bool Viewer::informationIsOnLeft() const
{
    return informationLabel->anchor() == PageLabelWidget::Anchor::Left;
}

void Viewer::showNotification(const QString &text, int msecs)
{
    notificationsLabel->setText(text);
    notificationsLabel->flashFor(msecs);
    notificationsLabel->updatePosition();
}

void Viewer::focusInEvent(QFocusEvent *event)
{
    QScrollArea::focusInEvent(event);
    emit focused();
}

void Viewer::updateComic(ComicDB &comic)
{
    if (render->hasLoadedComic()) {
        // set currentPage
        if (continuousScroll && continuousViewModel->numPages() > 0) {
            comic.info.currentPage = getCurrentPageNumber() + 1;
        } else {
            // webtoon: the database stores a page of the file, so the position
            // still makes sense when the slicing is off or the aspect changes.
            // A slice inside a run is not the run's start: the page saved is the
            // one its first band opens on (W135).
            int page = static_cast<int>(render->getIndex());
            if (slicedWebtoonViewActive()) {
                page = render->currentWebtoonSliceSourcePage();
            } else if (doublePage && !render->isWebtoonActive() && render->currentPageIsDoublePage() &&
                       page + 1 < static_cast<int>(render->numPages())) {
                ++page;
            }
            comic.info.currentPage = std::min(static_cast<int>(render->numPages()), page + 1);
        }
        // set bookmarks
        Bookmarks *boomarks = render->getBookmarks();
        QList<int> boomarksList = boomarks->getBookmarkPages();
        int numBookmarks = boomarksList.size();
        if (numBookmarks > 0)
            comic.info.bookmark1 = boomarksList[0];
        if (numBookmarks > 1)
            comic.info.bookmark2 = boomarksList[1];
        if (numBookmarks > 2)
            comic.info.bookmark3 = boomarksList[2];
        // set filters
        // TODO: avoid use settings for this...
        QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
        int brightness = settings.value(BRIGHTNESS, 0).toInt();
        int contrast = settings.value(CONTRAST, 100).toInt();
        int gamma = settings.value(GAMMA, 100).toInt();

        if (brightness != 0 || comic.info.brightness != -1)
            comic.info.brightness = brightness;
        if (contrast != 100 || comic.info.contrast != -1)
            comic.info.contrast = contrast;
        if (gamma != 100 || comic.info.gamma != -1)
            comic.info.gamma = gamma;
    }
}

#include "main_window_viewer.h"

#include "appearance_configuration.h"
#include "bookmarks_dialog.h"
#include "check_new_version.h"
#include "comic.h"
#include "comic_db.h"
#include "comic_deletion.h"
#include "compare/compare_controller.h"
#include "compare/compare_frame_overlay.h"
#include "compare/compare_pane_overlay.h"
#include "compare/compare_tools_panel.h"
#include "compare/dupl/dupl_comparer.h"
#include "compare/dupl/dupl_difference.h"
#include "compare/dupl/dupl_export.h"
#include "compare/dupl/dupl_export_dialog.h"
#include "compare/dupl/dupl_export_plan.h"
#include "compare/dupl/dupl_export_settings.h"
#include "compare/dupl/dupl_feature.h"
#include "compare/dupl/dupl_merge.h"
#include "compare/dupl/dupl_merge_preview.h"
#include "compare/dupl/dupl_overlay.h"
#include "compare/dupl/dupl_panel_section.h"
#include "compare/dupl/dupl_results_model.h"
#include "compare/dupl/dupl_results_view.h"
#include "compare/dupl/dupl_session_store.h"
#include "compare/dupl/dupl_snapshot_page_source.h"
#include "compressed_archive.h"
#include "configuration.h"
#include "cut_colors_widget.h"
#include "delete_warning.h"
#include "edit_shortcuts_dialog.h"
#include "feature_guide.h"
#include "help_about_dialog.h"
#include "history_panel.h"
#include "ocr/ocr_capture_settings.h"
#include "ocr/ocr_controller.h"
#include "ocr/ocr_model_manager_dialog.h"
#include "ocr/ocr_models.h"
#include "ocr/ocr_note_provider.h"
#include "ocr/ocr_panel.h"
#include "ocr/ocr_save_confirm_dialog.h"
#include "ocr/ocr_service.h"
#include "options_dialog.h"
#include "page_edit/cut_flow_panel.h"
#include "page_edit/cut_segment_panel.h"
#include "page_edit/page_edit_naming.h"
#include "page_edit/page_edit_plan_store.h"
#include "page_edit/page_edit_writer.h"
#include "page_edit/pair_compare_window.h"
#include "page_edit/preview_cut_panel.h"
#include "page_edit/preview_rule_dialog.h"
#include "page_edit/save_edited_copy_dialog.h"
#include "page_edit/saved_copy_result_dialog.h"
#include "page_ops/page_transform_store.h"
#include "qnaturalsorting.h"
#include "random_comic.h"
#include "random_comic_history.h"
#include "shortcuts_manager.h"
#include "theme_manager.h"
#include "update_check_ui.h"
#include "viewer.h"
#include "webtoon/webtoon_sidecar.h"
#include "webtoon/webtoon_source_map.h"
#include "webtoon/webtoon_store.h"
#include "webtoon/webtoon_tools.h"
#include "whats_new_controller.h"
#include "width_slider.h"
#include "yacreader_global.h"
#include "yacreader_global_gui.h"
#include "yacreader_local_client.h"
#include "yacreader_tool_bar_stretch.h"
#include "zip_writer.h"

#include <QActionGroup>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFutureWatcher>
#include <QImage>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLocalSocket>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <atomic>
#include <memory>
#include <utility>

#ifdef Q_OS_WIN
#include <qt_windows.h>

#include <shellapi.h>
#endif

namespace PageEdit = YACReader::PageEdit;

namespace {

// Defined below: walks up from a comic to the folder that owns its library.
QString libraryRootForFile(const QString &filePath);

QString comicBaseName(const QString &path)
{
    QFileInfo comicInfo(path);
    QString baseName = comicInfo.isDir() ? comicInfo.fileName() : comicInfo.completeBaseName();
    if (baseName.isEmpty())
        baseName = "page";

    return baseName;
}

QString pageSuffix(const QList<int> &pages)
{
    QStringList pageNumbers;
    for (const int page : pages)
        pageNumbers << QString::number(page + 1);

    return pageNumbers.join("-");
}

// The ComicInfo.xml of a comic, or nothing when it has none. The merged comic copies the pages
// byte for byte; this is the only metadata a reader can display, so it comes from the first
// book when it is there. A comic without it (or a format the archive reader cannot open) is
// merged all the same.
QByteArray comicInfoXmlOf(const QString &path)
{
    CompressedArchive archive(path);
    if (!archive.isValid())
        return { };

    const QList<QString> names = archive.getFileNames();
    for (int index = 0; index < names.size(); ++index) {
        if (names.at(index).compare(QStringLiteral("ComicInfo.xml"), Qt::CaseInsensitive) == 0)
            return archive.getRawDataAtIndex(index);
    }
    return { };
}

// The archive entry names of a comic's pages, in page order, when the whole archive can be
// mapped to the pages the reader shows. An empty list means the pages have no usable original
// names (a PDF, a sliced book, a damaged archive) and a separate export must number them all.
QStringList archivePageNames(const QString &path, int expectedPages)
{
    if (expectedPages <= 0)
        return { };

    CompressedArchive archive(path);
    if (!archive.isValid())
        return { };

    const QList<QString> names = archive.getFileNames();
    const QVector<quint32> indexes = FileComic::pageArchiveIndexes(names);
    if (indexes.size() != expectedPages)
        return { };

    QStringList pageNames;
    QSet<QString> seen;
    pageNames.reserve(expectedPages);
    for (const quint32 index : indexes) {
        if (index >= quint32(names.size()))
            return { };
        const QString name = names.at(int(index));
        if (name.isEmpty() || seen.contains(name.toLower()))
            return { };
        seen.insert(name.toLower());
        pageNames.append(name);
    }
    return pageNames;
}

// The two panes show the same comic when the paths name the same file, not when the file
// names match: the same book can be reached through a short path, another case or a symlink.
bool pathsNameTheSameComic(const QString &left, const QString &right)
{
    if (left.isEmpty() || right.isEmpty())
        return false;

    const auto canonicalPath = [](const QString &path) {
        const QFileInfo info(path);
        const QString resolved = info.canonicalFilePath();
        return resolved.isEmpty() ? info.absoluteFilePath() : resolved;
    };

#ifdef Q_OS_WIN
    return QString::compare(canonicalPath(left), canonicalPath(right), Qt::CaseInsensitive) == 0;
#else
    return canonicalPath(left) == canonicalPath(right);
#endif
}

QString imageExtension(const QByteArray &rawPage)
{
    QBuffer rawPageBuffer;
    rawPageBuffer.setData(rawPage);
    rawPageBuffer.open(QIODevice::ReadOnly);
    QString extension = QString::fromLatin1(QImageReader::imageFormat(&rawPageBuffer)).toLower();
    if (extension == "jpeg")
        extension = "jpg";
    if (extension.isEmpty())
        extension = "jpg";

    return extension;
}

QString defaultPageExportDirectory()
{
    const auto locations = { QStandardPaths::PicturesLocation,
                             QStandardPaths::DocumentsLocation,
                             QStandardPaths::HomeLocation };

    for (const auto location : locations) {
        const QString path = QStandardPaths::writableLocation(location);
        if (!path.isEmpty())
            return path;
    }

    return QDir::currentPath();
}

QString pageExportDirectory(QSettings *settings, QString key)
{
    const QString directory = settings->value(key, defaultPageExportDirectory()).toString();
    if (QFileInfo(directory).isDir())
        return directory;

    return defaultPageExportDirectory();
}

struct PageExtraction {
    QByteArray rawPage;
    QString outputPath;
};

// The comics of one folder, in the order the reader turns pages in.
QStringList comicFilesInFolder(const QString &folder)
{
    QDir d(folder);
    d.setFilter(QDir::Files | QDir::NoDotAndDotDot);
    d.setNameFilters(Comic::comicExtensions);
    d.setSorting(QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    QStringList list = d.entryList();
    std::sort(list.begin(), list.end(), naturalSortLessThanCI);
    return list;
}

// Whether YACReader Library is listening. A comic that came from a library has to be asked
// for again with its library; a file can be opened on its own.
bool libraryIsRunning()
{
    QLocalSocket socket;
    socket.connectToServer(YACREADERLIBRARY_GUID);
    const bool connected = socket.waitForConnected(500);
    if (connected)
        socket.disconnectFromServer();
    return connected;
}

// A notice that has nothing to confirm: any key closes it, and so does the close button.
class NoticeClosedByAnyKey : public QMessageBox
{
public:
    using QMessageBox::QMessageBox;

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        event->accept();
        accept();
    }
};

}

MainWindowViewer::MainWindowViewer()
    : QMainWindow(), fullscreen(false), toolbars(true), currentDirectory("."), comicToolBar(nullptr), openToolButton(nullptr), isClient(false)
{
    loadConfiguration();
    setupUI();
    afterLaunchTasks();
    initTheme(this);
}

void MainWindowViewer::afterLaunchTasks()
{
    WhatsNewController whatsNewController;

    whatsNewController.showWhatsNewIfNeeded(this);

    // app-update: checks the public fork release feed; outside Qt test mode and
    // at most once a day in the shared settings.
    auto *updateCheck = new UpdateCheckController(this);
    updateCheck->scheduleStartupCheck();

    // page-edit: a plan left in the settings folder by a comic that no longer
    // exists has nobody left to apply it to. The rows of the database go with the
    // comic_info of their library; this is the file fallback's own cleanup.
    PageEdit::PlanStore::pruneMissing();
}

void MainWindowViewer::applySavedReaderMode()
{
    Configuration &config = Configuration::getConfiguration();
    const bool manga = config.getDoubleMangaPage();
    const bool continuousScroll = config.getContinuousScroll();
    viewer->setMangaWithoutStoringSetting(manga);
    viewer->setContinuousScrollWithoutStoringSetting(continuousScroll);
    syncModeActions(manga, continuousScroll);
}

void MainWindowViewer::applyLibraryReaderMode(YACReader::FileType type)
{
    const ReaderMode mode = readerModeFor(type);
    applyReaderModeTo(viewer, mode);
    syncModeActions(mode.manga, mode.continuousScroll);
}

MainWindowViewer::ReaderMode MainWindowViewer::readerModeFor(YACReader::FileType type) const
{
    ReaderMode mode;
    mode.continuousScroll = Configuration::getConfiguration().getContinuousScroll();

    switch (type) {
    case YACReader::FileType::Manga:
        mode.manga = true;
        break;
    case YACReader::FileType::WebComic:
        mode.continuousScroll = true;
        break;
    case YACReader::FileType::Comic:
    case YACReader::FileType::WesternManga:
    case YACReader::FileType::Yonkoma:
    default:
        break;
    }

    return mode;
}

void MainWindowViewer::applyReaderModeTo(Viewer *pane, const ReaderMode &mode) const
{
    pane->setMangaWithoutStoringSetting(mode.manga);
    pane->setContinuousScrollWithoutStoringSetting(mode.continuousScroll);
}

void MainWindowViewer::syncModeActions(bool manga, bool continuousScroll)
{
    doubleMangaPageAction->setChecked(manga);

    if (continuousScroll) {
        continuousScrollAction->setChecked(true);
    } else {
        syncFitModeActions();
    }

    refreshPrevNextActions();
}

void MainWindowViewer::syncFitModeActions()
{
    // The check marks describe the view on screen: the reader's own fit, or the
    // fit of the webtoon view that has its own (the cut's whole page keeps the
    // sliced page's, since it has only a width).
    Viewer *pane = activePane().viewer;
    const int fit = pane != nullptr ? pane->currentDisplayFit()
                                    : int(Configuration::getConfiguration().getFitMode());
    switch (fit) {
    case YACReader::FitMode::ToWidth:
        if (adjustWidthAction != nullptr)
            adjustWidthAction->setChecked(true);
        break;
    case YACReader::FitMode::ToHeight:
        if (adjustHeightAction != nullptr)
            adjustHeightAction->setChecked(true);
        break;
    case YACReader::FitMode::FullRes:
        if (adjustToFullSizeAction != nullptr)
            adjustToFullSizeAction->setChecked(true);
        break;
    case YACReader::FitMode::FullPage:
    default:
        if (fitToPageAction != nullptr)
            fitToPageAction->setChecked(true);
        break;
    }
}

bool MainWindowViewer::fitWebtoonDisplay(int fit)
{
    // Each webtoon view keeps its own fit: the browsing sliced pages, the
    // original pages and the cut's sliced page store it; the cut's whole page
    // only has a width and takes the key without changing anything. False means
    // no webtoon view is up and the reader's own fit owns the key.
    Viewer *pane = activePane().viewer;
    return pane != nullptr && pane->applyWebtoonDisplayFit(fit);
}

MainWindowViewer::~MainWindowViewer()
{
    // The side panel and its table are children of this window: they are destroyed after this
    // body, and a control that still has the focus reads its value on the way out and emits.
    // Cut their connections first, so a signal never reaches a window whose destructor has
    // already run.
    if (duplPanelSection != nullptr)
        duplPanelSection->disconnect(this);
    if (duplResultsView != nullptr)
        duplResultsView->disconnect(this);

    // The pages resize themselves while they are torn down and their resize code reads
    // Configuration, which points at the QSettings this window owns. So the panes (and
    // anything that may ask a pane for its rendering information) go before the settings.
    delete had;
    had = nullptr;

    // The right pane is a child of the splitter, not of the window. Releasing it first keeps
    // the last resize of the left pane from reaching a reader whose settings are already gone.
    if (compareRightViewer != nullptr) {
        delete compareRightViewer;
        compareRightViewer = nullptr;
    }
    delete viewer;
    viewer = nullptr;

    delete settings;
    settings = nullptr;

    // delete sliderAction;
    delete openAction;
    delete openFolderAction;
    delete openLatestComicAction;
    delete saveImageAction;
    delete extractPagesAction;
    delete openComicOnTheLeftAction;
    delete openComicOnTheRightAction;
    delete goToPageOnTheLeftAction;
    delete goToPageOnTheRightAction;
    delete adjustHeightAction;
    delete adjustWidthAction;
    delete leftRotationAction;
    delete rightRotationAction;
    delete doublePageAction;
    delete doubleMangaPageAction;
    delete continuousScrollAction;
    delete increasePageZoomAction;
    delete decreasePageZoomAction;
    delete resetZoomAction;
    delete goToPageAction;
    delete optionsAction;
    delete helpAboutAction;
    delete showMagnifyingGlassAction;
    delete setBookmarkAction;
    delete showBookmarksAction;
    delete showShorcutsAction;
    delete showInfoAction;
    delete closeAction;
    delete exitAction;
    delete showDictionaryAction;
    delete adjustToFullSizeAction;
    delete fitToPageAction;
    delete showFlowAction;
    delete compareMarkAction;
    delete compareLinkAction;
    delete compareSwapAction;
    delete compareExitAction;
    delete showCompareToolsAction;
    delete compareDuplAnalyzeAction;
}
void MainWindowViewer::loadConfiguration()
{
    settings = new QSettings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);

    // compare: the keys of the comparison keep their bindings; what each one does is a choice
    // of its own, kept next to them in the same file. The default opens and closes with the
    // same key and leaves the other one to the panes.
    compareKeysLayout = ShortcutsManager::getShortcutsManager().compareKeysLayout();
    // A deletion closes the two panes and keeps the comic that is left, when the reader asked
    // for it in the side panel. A fresh install keeps the pane that moved on, as before.
    compareLeaveOnDelete = settings->value(QStringLiteral("compareLeaveOnDelete"), false).toBool();

    Configuration &config = Configuration::getConfiguration();
    config.load(settings);
    // compare-dupl: the detection and highlight parameters live in the same file, under
    // their own keys. Loaded here so the floating strip opens with the user's last choice.
    // A new install starts from the Manga profile: it is the one that finds the pages of two
    // editions of a book without the user reading a single parameter.
    const int schema = settings->value(Compare::Dupl::Keys::PresetSchema, 0).toInt();
    duplSettings = Compare::Dupl::presetSettings(Compare::Dupl::Preset::Manga);
    duplSettings.load(*settings, duplSettings);
    // A comparison opened from the library runs the detection by itself unless the reader
    // turned that off in the panel settings. A new install starts with it on.
    duplAutoAnalyseFromLibrary = settings->value(Compare::Dupl::Keys::AutoAnalyseFromLibrary, true).toBool();
    duplExportPreferences.load(*settings);
    if (schema < Compare::Dupl::kPresetSchema) {
        // A settings file older than the profiles, or one written while the first migration
        // rule ran. The detection alone says what the file is: squared sum 5 is there because
        // it was the default, and a detection that already equals a profile but is labelled
        // Custom is that profile with its red boxes or gates moved. Either way the file is
        // put on the profile, once; a detection tuned by hand matches neither and stays
        // Custom. The list mode is a view of the pairs, not a detection value: it survives.
        const Compare::Dupl::ViewMode listMode = duplSettings.viewMode;
        const Compare::Dupl::Settings manga = Compare::Dupl::presetSettings(Compare::Dupl::Preset::Manga);
        const Compare::Dupl::Settings antiDupl = Compare::Dupl::presetSettings(Compare::Dupl::Preset::AntiDupl);
        if (Compare::Dupl::looksLikeTheOldAntiDuplDefaults(duplSettings) || Compare::Dupl::sameDetection(duplSettings, manga)) {
            duplSettings = manga;
        } else if (Compare::Dupl::sameDetection(duplSettings, antiDupl)) {
            duplSettings = antiDupl;
        }
        duplSettings.viewMode = listMode;
        settings->setValue(Compare::Dupl::Keys::PresetSchema, Compare::Dupl::kPresetSchema);
        duplSettings.save(*settings);
    }
    currentDirectory = config.getDefaultPath();
    fullscreen = config.getFullScreen();
}

void MainWindowViewer::setupUI()
{
    // setUnifiedTitleAndToolBarOnMac(true);

    // One recognizer for the reader: the capture panel asks it for a crop and a
    // turned webtoon slice asks it for the stored page. The worker is only
    // started on the first request.
    ocrService = new Ocr::Service(this);

    viewer = new Viewer(this);
    auto *dialogueProvider = new Ocr::NoteProvider(
            ocrService,
            [this](int page) { return viewer->webtoonSourcePageImage(page); },
            viewer);
    viewer->setDialogueProvider(dialogueProvider);
    connect(viewer, &Viewer::pageTransformsChanged, this, [this] {
        savePageTransformsFor(viewer);
        updateRotatePageAction();
    });
    connect(viewer, &Viewer::comicLoaded, this, [this] {
        if (viewer->magnifyingGlassIsVisible())
            setMglassActionsEnabled(true);
        setLoadedComicActionsEnabled(true);
        // spread-join: the option is available as soon as the comic is known,
        // including single page mode. page-edit: not while cut mode owns the view.
        spreadJoinAction->setEnabled(viewer->numPages() > 0 && !viewer->isMarkMode());
        spreadRescanAction->setEnabled(viewer->numPages() > 0);
        doublePageAction->setEnabled(viewer->numPages() > 0 && !viewer->isMarkMode());
        // webtoon: the switch is global, but measuring again needs a comic.
        webtoonSlicingAction->setEnabled(viewer->numPages() > 0);
        rescanWebtoonAction->setEnabled(viewer->numPages() > 0);
        updateRotatePageAction();
        // compare: the pane-scoped actions follow the pane that has the keyboard.
        syncPaneActionState();
        // compare: a loupe that is already open follows the page that has just loaded, in
        // whichever pane it is open.
        if (isComparing()) {
            if (viewer->magnifyingGlassIsVisible())
                mirrorMagnifyingGlass(viewer, viewer->magnifyingGlassPoint());
            else if (compareRightViewer != nullptr && compareRightViewer->magnifyingGlassIsVisible())
                mirrorMagnifyingGlass(compareRightViewer, compareRightViewer->magnifyingGlassPoint());
        }
    });
    connect(viewer, &Viewer::magnifyingGlassVisibilityChanged, this, [this](bool) {
        updateMagnifyingGlassAction();
    });
    connect(viewer, &Viewer::magnifyingGlassMoved, this, [this](const QPoint &point) {
        mirrorMagnifyingGlass(viewer, point);
    });
    connect(viewer, &Viewer::reset, this, &MainWindowViewer::processReset);
    connect(viewer, &Viewer::ocrModeChanged, this, [this](bool enabled) {
        if (markModeAction != nullptr) {
            // The two modes refuse each other, so the menu entry follows the
            // reader that actually entered the mode.
            markModeAction->setEnabled(viewer->numPages() > 0 && !viewer->isOcrMode());
        }
        updateSaveActionState();
        if (!enabled && ocrPanel != nullptr) {
            ocrPanel->hide();
            if (ocrController != nullptr) {
                ocrController->cancel();
            }
        }
    });
    connect(viewer, &Viewer::markModeChanged, this, [this](bool enabled) {
        if (markModeAction != nullptr) {
            const QSignalBlocker blocker(markModeAction);
            markModeAction->setChecked(enabled);
        }
        if (markPageAction != nullptr) {
            markPageAction->setEnabled(enabled);
        }
        // page-edit: a mark is one page, so cut mode takes double page and the
        // joined spreads down for as long as it is on. Both stay visible in the
        // menu, unchecked and disabled, and come back on the way out.
        if (doublePageAction != nullptr) {
            const QSignalBlocker blocker(doublePageAction);
            doublePageAction->setChecked(viewer->isDoublePage());
            doublePageAction->setEnabled(!enabled && viewer->numPages() > 0);
        }
        if (spreadJoinAction != nullptr) {
            const QSignalBlocker blocker(spreadJoinAction);
            spreadJoinAction->setEnabled(!enabled && viewer->numPages() > 0);
        }
        if (cutFlowSlot != nullptr) {
            showCutFlow(enabled);
        }
        if (enabled && cutFlowPanel != nullptr) {
            // The icons are decoded for the book, not for the visit: entering
            // the mode again must keep them (M13). Only a new book or page set
            // rebuilds the cells.
            const QString key = viewer->cutPathKey();
            const int slides = viewer->cutPageCount();
            if (key != cutRailKey || slides != cutRailSlides) {
                cutRailKey = key;
                cutRailSlides = slides;
                cutFlowPanel->setNumSlides(slides);
            }
            cutFlowPanel->setCurrentPage(viewer->cutPageIndex());
            feedCutRailThumbnails();
        }
        if (!enabled) {
            // The mode can end on its own (webtoon slicing started): give the
            // reader's keys back and hide the rail.
            setActionsEnabled(viewer->numPages() > 0);
        }
        syncCutModeKeys();
        updateCutFlowPlan();
        updatePreviewPanel();
        updateSaveActionState();
        if (enabled) {
            viewer->showNotification(tr("Cut mode: %1 / %2 set the in and out points, %3 marks a page, %4 saves the copy")
                                             .arg(ShortcutsManager::getShortcutsManager().getShortcut(MARK_IN_ACTION_Y),
                                                  ShortcutsManager::getShortcutsManager().getShortcut(MARK_OUT_ACTION_Y),
                                                  ShortcutsManager::getShortcutsManager().getShortcut(MARK_PAGE_ACTION_Y),
                                                  ShortcutsManager::getShortcutsManager().getShortcut(SAVE_ACTION_Y)));
            // The rail is inserted under the pointer and its buttons are part of
            // the tab chain no more; the page keeps the keyboard, so the mode's
            // keys work the moment it opens.
            viewer->setFocus(Qt::OtherFocusReason);
        }
    });
    connect(viewer, &Viewer::doublePageChanged, this, [this](bool enabled) {
        if (doublePageAction != nullptr) {
            const QSignalBlocker blocker(doublePageAction);
            doublePageAction->setChecked(enabled);
        }
    });
    connect(viewer, &Viewer::previewCutChanged, this, [this](bool) {
        updatePreviewCutState();
    });
    connect(viewer, &Viewer::markToggled, this, [this](int, bool) {
        const int marked = viewer->markedPageCount();
        if (marked > 0) {
            viewer->showNotification(tr("Pages marked for removal: %1").arg(marked));
        } else {
            viewer->showNotification(tr("No page marked for removal"));
        }
    });
    // detected end of comic
    connect(viewer, &Viewer::openNextComic, this, &MainWindowViewer::openNextComic);
    // detected start of comic
    connect(viewer, &Viewer::openPreviousComic, this, &MainWindowViewer::openPreviousComic);

    // compare: the two panes are inside a splitter of their own, which the history panel
    // shares with the page. With the right pane hidden the splitter has a single visible
    // widget and behaves exactly like the page did before.
    compareSplitter = new QSplitter(Qt::Horizontal, this);
    compareSplitter->setChildrenCollapsible(true);
    compareSplitter->addWidget(viewer);

    historySplitter = new QSplitter(Qt::Horizontal, this);
    historySplitter->setObjectName(QStringLiteral("historySplitter"));
    historySplitter->setChildrenCollapsible(true);
    historySplitter->addWidget(compareSplitter);

    // compare-dupl: the groups of the comparison live in the side panel, not under the pages:
    // the pages keep their whole height whether the panel is open or not.
    duplResultsView = new Compare::Dupl::ResultsView(this);
    duplResultsView->setFocusPolicy(Qt::NoFocus);
    duplResultsView->hide();

    // The shared export preview: one model owned by the window, shown in the side panel tab
    // and in the export dialog. Its marks and order are runtime session data.
    duplMergePreviewModel = new Compare::Dupl::MergePreviewModel(this);
    duplMergePreviewModel->setObjectName(QStringLiteral("duplMergePreviewModel"));
    Compare::Dupl::MergePreviewLayout previewLayout = Compare::Dupl::defaultMergePreviewLayout();
    if (settings != nullptr) {
        const QString leftText = settings->value(QString::fromLatin1(Compare::Dupl::ExportKeys::PreviewLeftColumns)).toString();
        const QString rightText = settings->value(QString::fromLatin1(Compare::Dupl::ExportKeys::PreviewRightColumns)).toString();
        previewLayout.leftColumns = Compare::Dupl::previewColumnsFromStored(leftText, true);
        previewLayout.rightColumns = Compare::Dupl::previewColumnsFromStored(rightText, false);
        bool thumbnailOk = false;
        const int storedThumbnail = settings->value(QString::fromLatin1(Compare::Dupl::ExportKeys::PreviewThumbnailSize), 56).toInt(&thumbnailOk);
        previewLayout.thumbnailSize = qBound(32, thumbnailOk ? storedThumbnail : 56, 128);
    }
    duplMergePreviewModel->setLayout(previewLayout);
    duplMergePreviewModel->setContext(&duplSession, true, duplExportPreferences.content,
                                      [this](const Compare::Dupl::PageRef &page) -> QByteArray {
                                          if (!isComparing() || viewer == nullptr || compareRightViewer == nullptr)
                                              return { };
                                          const Compare::Dupl::Book leftBook = duplLeftIsBookA() ? Compare::Dupl::Book::A : Compare::Dupl::Book::B;
                                          const Compare::Dupl::Book book = page.book;
                                          Viewer *pane = book == leftBook ? viewer : compareRightViewer;
                                          if (page.page < 0 || page.page >= pane->numPages())
                                              return { };
                                          return pane->rawPage(page.page);
                                      });
    connect(duplMergePreviewModel, &Compare::Dupl::MergePreviewModel::exportContentChanged, this,
            [this](Compare::Dupl::ExportContent content) {
                duplExportPreferences.content = content;
                if (settings != nullptr)
                    settings->setValue(QString::fromLatin1(Compare::Dupl::ExportKeys::Content), int(content));
            });
    connect(duplMergePreviewModel, &Compare::Dupl::MergePreviewModel::previewLayoutChanged, this, [this] {
        if (settings == nullptr || duplMergePreviewModel == nullptr)
            return;
        const Compare::Dupl::MergePreviewLayout layout = duplMergePreviewModel->previewLayout();
        settings->setValue(QString::fromLatin1(Compare::Dupl::ExportKeys::PreviewLeftColumns),
                           Compare::Dupl::previewColumnsToString(layout.leftColumns));
        settings->setValue(QString::fromLatin1(Compare::Dupl::ExportKeys::PreviewRightColumns),
                           Compare::Dupl::previewColumnsToString(layout.rightColumns));
        settings->setValue(QString::fromLatin1(Compare::Dupl::ExportKeys::PreviewThumbnailSize), layout.thumbnailSize);
    });
    QScreen *screen = window()->screen();
    if (screen == nullptr) {
        screen = QApplication::screens().constFirst();
    }

    int heightDesktopResolution = screen != nullptr ? screen->size().height() : 600;
    int widthDesktopResolution = screen != nullptr ? screen->size().width() : 1024;
    int height, width;
    height = static_cast<int>(heightDesktopResolution * 0.84);
    width = static_cast<int>(height * 0.70);
    Configuration &conf = Configuration::getConfiguration();
    if (!restoreGeometry(conf.getGeometry())) {
        move(QPoint((widthDesktopResolution - width) / 2, ((heightDesktopResolution - height) - 40) / 2));
        resize(QSize(width, height));
    } else {
        // Only the FULLSCREEN setting starts the viewer in full screen (see toFullScreen() below);
        // a full screen state in the saved geometry would leave fullscreen out of sync.
        if (isFullScreen())
            setWindowState(windowState() & ~Qt::WindowFullScreen);
        // Guard against the window landing off-screen when a monitor is unplugged
        // between sessions. Qt 6 tries to remap the geometry to the primary screen
        // when the saved screen is gone, but the result can still be off-screen.
        const QRect restored = geometry();
        const auto availableScreens = QApplication::screens();
        const bool onScreen = std::any_of(
                availableScreens.cbegin(), availableScreens.cend(),
                [&restored](QScreen *s) { return s->availableGeometry().intersects(restored); });
        if (!onScreen) {
            const QRect avail = QApplication::primaryScreen()->availableGeometry();
            move(avail.center() - QPoint(width / 2, height / 2));
        }
    }

    had = new HelpAboutDialog(this); // TODO load data
    had->setAdditionalSystemInfoProvider([this]() { return viewer->renderingSystemInfo(); });
    // The guide lists every reader feature with the key that is bound to it right now.
    had->setFeatureGuideProvider([] { return YACReader::featureGuideHtml(); });

    had->loadAboutInformation(":/files/about.html");
    had->loadHelp(":/files/helpYACReader.html");

    optionsDialog = new OptionsDialog(this);
    connect(optionsDialog, &QDialog::accepted, viewer, &Viewer::updateOptions);
    connect(optionsDialog, &YACReaderOptionsDialog::optionsChanged, this, &MainWindowViewer::reloadOptions);
    connect(optionsDialog, &OptionsDialog::ocrModelManagerRequested, this, &MainWindowViewer::openOcrModelManager);
    connect(optionsDialog, &OptionsDialog::changedFilters, viewer, &Viewer::updateFilters);
    connect(optionsDialog, &OptionsDialog::changedImageOptions, viewer, &Viewer::onImageOptionsChanged);
    connect(optionsDialog, &OptionsDialog::restartRequested, this, &MainWindowViewer::restartApplication);

    optionsDialog->restoreOptions(settings);
    // shortcutsDialog = new ShortcutsDialog(this);
    editShortcutsDialog = new EditShortcutsDialog(this);
    connect(optionsDialog, &YACReaderOptionsDialog::editShortcuts, editShortcutsDialog, &QWidget::show);
    // compare: the docked tools spell out the comparison keys, so a changed shortcut has to
    // reach them. The OCR panel and its note spell out the save key the same way.
    connect(editShortcutsDialog, &QDialog::finished, this, [this] {
        if (isComparing() && compareTools != nullptr)
            compareTools->refreshShortcuts();
        if (ocrPanel != nullptr) {
            ocrPanel->refreshSaveButtonText();
            if (ocrPanel->isVisible())
                ocrPanel->setCaptureNotes(ocrCaptureNotes());
        }
        // spread-join: the options dialog names the key that brings the panel
        // back; the block has no tooltip of its own to refresh.
        // page-edit: the segment list's help names the keys the reader just set.
        updateCutSegmentPanel();
        if (optionsDialog != nullptr)
            optionsDialog->refreshSpreadPanelHint();
    });

    createActions();
    setUpShortcutsManagement();
    disableActions();
    disablePreviousNextComicActions();

    createToolBars();

    // compare-dupl: the actions, the settings and the results take room beside the pages
    // instead of covering them. The panel is one of the two outer columns of the window:
    // [panel] [pages] [panel], with the panel in one of them and the other empty.
    duplPanelSection = new Compare::Dupl::PanelSection(settings, this);
    duplPanelSection->setSettings(duplSettings);
    duplPanelSection->setAutoAnalyseFromLibrary(duplAutoAnalyseFromLibrary);
    duplPanelSection->setResultsView(duplResultsView);
    duplMergePreviewView = new Compare::Dupl::MergePreviewView(this);
    duplMergePreviewView->setModel(duplMergePreviewModel);
    duplMergePreviewView->setMinimumHeight(260);
    updateDuplPreviewOrderEditing();
    duplPanelSection->setMergePreviewView(duplMergePreviewView);
    connect(duplMergePreviewView, &Compare::Dupl::MergePreviewView::markToggleRequested,
            this, [this](const Compare::Dupl::PageRef &page, bool keep) { applyDuplPageMark(page, keep); });
    connect(duplMergePreviewView, &Compare::Dupl::MergePreviewView::moveRequested,
            this, &MainWindowViewer::moveDuplPreviewRow);
    connect(duplMergePreviewView, &Compare::Dupl::MergePreviewView::resetOrderRequested,
            this, &MainWindowViewer::resetDuplPreviewOrder);
    connect(duplMergePreviewView, &Compare::Dupl::MergePreviewView::exportContentChanged,
            this, [this](Compare::Dupl::ExportContent content) {
                duplExportPreferences.content = content;
                if (settings != nullptr)
                    settings->setValue(QString::fromLatin1(Compare::Dupl::ExportKeys::Content), int(content));
            });
    connect(duplMergePreviewView, &Compare::Dupl::MergePreviewView::pageChosen,
            this, [this](const Compare::Dupl::PageRef &page) {
                if (!duplPanelSection->isVisible())
                    return;
                // Selecting a row in the preview shows that page in its pane; the reader can
                // still turn pages normally afterwards.
                if (duplMergePreviewModel == nullptr || !duplSession.hasBooks())
                    return;
                const Compare::Dupl::Book leftBook = duplLeftIsBookA() ? Compare::Dupl::Book::A : Compare::Dupl::Book::B;
                const bool left = page.book == leftBook;
                Viewer *pane = left ? viewer : compareRightViewer;
                if (pane != nullptr && page.page >= 0 && page.page < pane->numPages() && compareController != nullptr) {
                    const int leftPage = left ? page.page : compareController->page(Compare::Side::Left);
                    const int rightPage = left ? compareController->page(Compare::Side::Right) : page.page;
                    compareController->showPair(leftPage, rightPage);
                }
            });
    const auto panelOnLeft = [this] {
        return settings != nullptr && settings->value(Compare::Dupl::Keys::PanelSide, 0).toInt() == 1;
    };
    duplPanelSection->setPanelOnLeft(panelOnLeft());
    connect(duplPanelSection, &Compare::Dupl::PanelSection::sideChangeRequested, this, [this, panelOnLeft] {
        if (settings != nullptr)
            settings->setValue(Compare::Dupl::Keys::PanelSide, panelOnLeft() ? 0 : 1);
        duplPanelSection->setPanelOnLeft(!panelOnLeft());
        // Moving a visible panel is a new layout, not a new panel: the rows, the controls and
        // the scroll stay where they were.
        if (duplDock != nullptr && duplDock->isVisible())
            showDuplResults(true);
    });

    duplDock = new QWidget(this);
    duplDock->setObjectName(QStringLiteral("duplDock"));
    auto *dockLayout = new QVBoxLayout(duplDock);
    dockLayout->setContentsMargins(6, 6, 6, 6);
    dockLayout->setSpacing(0);
    dockLayout->addWidget(duplPanelSection);
    duplDock->setMinimumWidth(280);
    duplDock->setMaximumWidth(560);
    duplDock->hide();

    const auto makeSlot = [this](const QString &name) {
        auto *slot = new QWidget(this);
        slot->setObjectName(name);
        auto *layout = new QVBoxLayout(slot);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        slot->hide();
        return slot;
    };
    duplPanelSlotLeft = makeSlot(QStringLiteral("duplPanelSlotLeft"));
    duplPanelSlotRight = makeSlot(QStringLiteral("duplPanelSlotRight"));

    // page-edit: the cut rail is a column of its own, beside the page. It is the
    // page flow's software path turned vertical, so it takes its width from the
    // page flow's thumbnail size.
    cutFlowSlot = makeSlot(QStringLiteral("cutFlowSlot"));
    cutFlowPanel = new PageEdit::CutFlowPanel(cutFlowSlot);
    cutFlowPanel->setSettings(settings);
    static_cast<QVBoxLayout *>(cutFlowSlot->layout())->addWidget(cutFlowPanel);
    cutFlowSlot->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    // page-edit: the plan as a list of segments, on the right of the page. The
    // reader reads the plan the way LosslessCut reads its cut list: one row per
    // mark, in reading order, with the keys walking it.
    cutSegmentSlot = makeSlot(QStringLiteral("cutSegmentSlot"));
    cutSegmentPanel = new PageEdit::CutSegmentPanel(cutSegmentSlot);
    cutSegmentPanel->setSettings(settings);
    static_cast<QVBoxLayout *>(cutSegmentSlot->layout())->addWidget(cutSegmentPanel);
    // The segment list is the one cut column the reader sizes: Preferred, with
    // the panel's own limits, so the splitter's handle can move it.
    cutSegmentSlot->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    cutSegmentSlot->setMinimumWidth(PageEdit::CutSegmentPanel::MinWidth);
    cutSegmentSlot->setMaximumWidth(PageEdit::CutSegmentPanel::MaxWidth);

    comparisonSplitter = new QSplitter(Qt::Horizontal, this);
    comparisonSplitter->setObjectName(QStringLiteral("comparisonSplitter"));
    comparisonSplitter->setChildrenCollapsible(false);
    comparisonSplitter->addWidget(duplPanelSlotLeft);
    comparisonSplitter->addWidget(historySplitter);
    comparisonSplitter->addWidget(duplPanelSlotRight);
    comparisonSplitter->setStretchFactor(0, 0);
    comparisonSplitter->setStretchFactor(1, 1);
    comparisonSplitter->setStretchFactor(2, 0);
    comparisonSplitter->installEventFilter(this);
    connect(comparisonSplitter, &QSplitter::splitterMoved, this, [this] {
        if (settings != nullptr && duplDock != nullptr && duplDock->isVisible())
            settings->setValue(Compare::Dupl::Keys::PanelWidth, duplDock->width());
        // The segment list's width is the reader's, not the layout's: it is
        // stored as soon as the handle is let go.
        if (viewer != nullptr && viewer->isMarkMode())
            saveCutSegmentWidth();
    });
    setCentralWidget(comparisonSplitter);

    // page-edit: the preview panel floats over the page. It is a FloatingPanel,
    // so it is dragged by its sheet and its place is kept by the shared store;
    // it belongs to the viewport, not the scroll area, so it sits inside the page
    // and leaves the vertical scroll bar alone. It stays a window of its own: the
    // cross-page block and the preview may be on screen together (X34).
    previewCutPanel = new PageEdit::PreviewCutPanel(viewer->viewport());
    previewCutPanel->hide();
    connect(previewCutPanel, &PageEdit::PreviewCutPanel::ruleChanged, this, [this](PageEdit::CutRule rule) {
        if (viewer != nullptr) {
            viewer->setPreviewCutRule(rule);
            updatePreviewPanel();
        }
    });
    connect(previewCutPanel, &PageEdit::PreviewCutPanel::saveRequested, this, [this](PageEdit::CutRule rule) {
        openSaveEditedCopy(rule);
    });
    connect(previewCutPanel, &PageEdit::PreviewCutPanel::disableRequested, this, [this] {
        if (previewCutAction != nullptr) {
            previewCutAction->setChecked(false);
        }
        togglePreviewCut(false);
    });

    connect(viewer, &Viewer::pageCountChanged, this, [this](int pages) {
        if (cutFlowPanel != nullptr) {
            const int count = viewer->isMarkMode() ? viewer->cutPageCount() : pages;
            cutRailSlides = count;
            cutRailKey = viewer->cutPathKey();
            cutFlowPanel->setNumSlides(count);
            cutFlowPanel->setCurrentPage(viewer->isMarkMode() ? viewer->cutPageIndex() : viewer->getCurrentPageNumber());
        }
        updateCutFlowPlan();
        updatePreviewPanel();
        updatePreviewCutState();
        updateSaveActionState();
    });
    connect(viewer, &Viewer::pageImageLoaded, this, [this](int index, const QByteArray &image) {
        if (cutFlowPanel != nullptr) {
            cutFlowPanel->setImageReady(index, image);
        }
    });
    connect(viewer, &Viewer::currentPageChanged, this, [this](int page) {
        if (cutFlowPanel != nullptr) {
            cutFlowPanel->setCurrentPage(viewer->isMarkMode() ? viewer->cutPageIndex() : page);
        }
        // page-edit: the segment list follows the page too, so the row under the
        // page is the one the buttons act on.
        if (cutSegmentPanel != nullptr && viewer->isMarkMode()) {
            cutSegmentPanel->setCurrentPage(viewer->cutPageIndex());
            // The split point is the page on screen: the key follows it.
            updateCutSplitActionState();
            feedCutRailThumbnails();
        }
    });
    // A rail that scrolls past the window it was filled for asks for the cell
    // it now shows. The bytes go to the panel, whose worker decodes them; a
    // sliced page is composed here because it has no archive entry of its own.
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::pageThumbnailNeeded, this, [this](int page) {
        if (cutFlowPanel == nullptr || viewer == nullptr || !viewer->isMarkMode())
            return;
        if (page < 0 || page >= viewer->cutPageCount())
            return;
        if (viewer->cutModeUsesSlicedPages()) {
            const QImage image = viewer->cutPageImage(page);
            if (image.isNull()) {
                cutFlowPanel->clearThumbnailRequest(page);
                return;
            }
            QByteArray bytes;
            QBuffer buffer(&bytes);
            if (buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG"))
                cutFlowPanel->setImageReady(page, bytes);
            else
                cutFlowPanel->clearThumbnailRequest(page);
        } else {
            const QByteArray bytes = viewer->rawPage(page);
            if (!bytes.isEmpty())
                cutFlowPanel->setImageReady(page, bytes);
            else
                cutFlowPanel->clearThumbnailRequest(page);
        }
    });
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::goToPage, this, [this](int page) {
        if (viewer != nullptr) {
            viewer->goToCutPage(page);
        }
    });
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::pageRemovalToggled, this, [this](int page) {
        if (viewer != nullptr) {
            viewer->togglePageRemoval(page);
            updateCutFlowPlan();
        }
    });
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::settingsRequested, this, [this] {
        if (optionsDialog != nullptr) {
            optionsDialog->show();
            optionsDialog->raise();
            optionsDialog->activateWindow();
        }
    });
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::clearRequested, this, [this] {
        if (viewer != nullptr) {
            viewer->clearMarksForCurrentBook();
            updateCutFlowPlan();
            viewer->showNotification(tr("Cut marks cleared"));
        }
    });
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::undoRequested, this, &MainWindowViewer::undoCutPlan);
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::redoRequested, this, &MainWindowViewer::redoCutPlan);
    // The two colours of the marks, beside the page: a tool window, not a modal
    // one, so the rail and the marks can be watched while they change.
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::colorsRequested, this, [this] {
        if (cutColorsDialog != nullptr) {
            cutColorsDialog->show();
            cutColorsDialog->raise();
            cutColorsDialog->activateWindow();
            return;
        }
        auto *dialog = new QDialog(this);
        dialog->setObjectName(QStringLiteral("cutColorsDialog"));
        dialog->setWindowTitle(tr("Cut mode colors"));
        dialog->setWindowFlag(Qt::Tool, true);
        dialog->setAttribute(Qt::WA_DeleteOnClose, true);
        auto *layout = new QVBoxLayout(dialog);
        layout->addWidget(new CutColorsWidget(ThemeManager::instance().getAppearanceConfiguration(), dialog));
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
        layout->addWidget(buttons);
        cutColorsDialog = dialog;
        dialog->show();
    });
    // The rail's Preview button is the short way into the rule panel: it leaves
    // cut mode, which preview requires, and turns the preview on in one step.
    connect(cutFlowPanel, &PageEdit::CutFlowPanel::previewRequested, this, [this] {
        if (viewer == nullptr || previewCutAction == nullptr) {
            return;
        }
        if (viewer->isMarkMode()) {
            viewer->setMarkMode(false);
        }
        previewCutAction->setChecked(true);
        togglePreviewCut(true);
        viewer->setFocus(Qt::OtherFocusReason);
    });

    // page-edit: the segment list edits the same plan the rail draws. A click
    // jumps to the first page of a row; the buttons change the plan through the
    // viewer, which saves it and reports the change like the keys do.
    connect(cutSegmentPanel, &PageEdit::CutSegmentPanel::goToPage, this, [this](int page) {
        if (viewer != nullptr) {
            viewer->goToCutPage(page);
        }
    });
    connect(cutSegmentPanel, &PageEdit::CutSegmentPanel::inPointRequested, this, &MainWindowViewer::markInPoint);
    connect(cutSegmentPanel, &PageEdit::CutSegmentPanel::outPointRequested, this, &MainWindowViewer::markOutPoint);
    connect(cutSegmentPanel, &PageEdit::CutSegmentPanel::removeRowsRequested, this, [this](const QList<PageEdit::CutSegment> &segments) {
        if (viewer == nullptr || segments.isEmpty()) {
            return;
        }
        // One row keeps the detailed wording and the history step that names its
        // pages; a group is one edit with one count.
        if (segments.size() == 1) {
            const PageEdit::CutSegment &segment = segments.first();
            if (segment.removal) {
                viewer->unmarkRemovalRun(segment.range.first, segment.range.last);
                viewer->showNotification(tr("Removal marks cleared from pages %1–%2")
                                                 .arg(segment.range.first + 1)
                                                 .arg(segment.range.last + 1));
            } else if (viewer->removeCutRange(segment.range.first, segment.range.last)) {
                viewer->showNotification(tr("Cut segment removed"));
            }
            return;
        }

        QList<PageEdit::Range> ranges;
        QList<PageEdit::Range> removalRuns;
        for (const PageEdit::CutSegment &segment : segments) {
            if (segment.removal) {
                removalRuns.append(segment.range);
            } else {
                ranges.append(segment.range);
            }
        }
        if (viewer->removeCutSegments(ranges, removalRuns)) {
            viewer->showNotification(tr("%1 segments removed").arg(segments.size()));
        }
    });
    connect(cutSegmentPanel, &PageEdit::CutSegmentPanel::splitRequested, this, [this](int first, int last, int page) {
        if (viewer != nullptr && viewer->splitCutRange(first, last, page)) {
            viewer->showNotification(tr("Cut segment split at page %1").arg(page + 1));
        }
    });
    connect(cutSegmentPanel, &PageEdit::CutSegmentPanel::undoRequested, this, &MainWindowViewer::undoCutPlan);
    connect(cutSegmentPanel, &PageEdit::CutSegmentPanel::redoRequested, this, &MainWindowViewer::redoCutPlan);
    connect(cutSegmentPanel, &PageEdit::CutSegmentPanel::historyStepRequested, this, &MainWindowViewer::jumpToCutPlanStep);

    connect(viewer, &Viewer::cutsChanged, this, [this] {
        updateCutFlowPlan();
        // A plan that was empty now has rows (or the other way round): the
        // segment keys follow it without a mode change.
        syncCutModeKeys();
        updateSaveActionState();
    });
    connect(viewer, &Viewer::marksChanged, this, [this] {
        updateCutFlowPlan();
        syncCutModeKeys();
        updateSaveActionState();
    });
    connect(viewer, &Viewer::cutPlanHistoryChanged, this, [this] {
        // A step was added, dropped or walked to: the two panels of the history
        // and the four entry points follow the viewer, which owns the states.
        updateCutSegmentPanel();
        syncCutModeKeys();
    });
    connect(viewer, &Viewer::cutRuleChanged, this, [this] {
        // Only the named rule changes here: the plan and the selection stay, so
        // the list must not be rebuilt under the pointer.
        updateCutSegmentRule();
        updatePreviewPanel();
    });

    // compare: the tools of the comparison are the first row of the side panel, under its
    // title. They cannot float over the pages: the panel is a column of the window and the
    // artwork keeps its whole width.
    compareTools = new Compare::CompareToolsPanel(compareLinkAction, compareSwapAction,
                                                  compareMarkAction, compareExitAction, this);
    duplPanelSection->setToolsWidget(compareTools);
    // The tool tiles name the two compare keys after the layout in force; the keys themselves
    // stay where the shortcut editor put them.
    applyCompareKeyLayout();
    compareTools->setLeaveOnDelete(compareLeaveOnDelete);
    connect(compareTools, &Compare::CompareToolsPanel::leaveOnDeleteChanged, this, [this](bool enabled) {
        compareLeaveOnDelete = enabled;
        settings->setValue(QStringLiteral("compareLeaveOnDelete"), enabled);
    });

    // compare: when both panes show the same comic, one title over the divider says so; a
    // pane overlay cannot draw outside its pane, so this one belongs to the window and follows
    // the splitter. It is transparent to the mouse: clicks go to the pages below.
    compareSharedTitle = new QLabel(this);
    compareSharedTitle->setObjectName(QStringLiteral("compareSharedTitle"));
    compareSharedTitle->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    compareSharedTitle->setFocusPolicy(Qt::NoFocus);
    compareSharedTitle->setAlignment(Qt::AlignCenter);
    compareSharedTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    const int sharedTitleFontPx = Compare::ComparePaneOverlay::titleFontPixelSize(this);
    compareSharedTitle->setStyleSheet(Compare::ComparePaneOverlay::titleStyleSheet(theme, sharedTitleFontPx));
    // fontMetrics() has to measure the font the stylesheet draws with, or the pill is sized
    // for a font that is not the one on screen.
    QFont sharedTitleFont = compareSharedTitle->font();
    sharedTitleFont.setPixelSize(sharedTitleFontPx);
    compareSharedTitle->setFont(sharedTitleFont);
    compareSharedTitle->hide();

    // The splitter is resized by the window and by the history panel (which does not resize
    // the window), so the shared title follows it from here.
    compareSplitter->installEventFilter(this);
    // page-edit: the preview panel follows the page's width.
    viewer->installEventFilter(this);
    viewer->viewport()->installEventFilter(this);

    // Dragging the divider moves the handle without resizing the splitter, so the shared title
    // has to follow that too: its centre always sits on the divider.
    connect(compareSplitter, &QSplitter::splitterMoved, this, [this] {
        placeCompareFrames();
        placeCompareSharedTitle();
    });

    // compare: both panes exist for the life of the window, configured the same way. The
    // right one stays hidden until a comparison shows it.
    viewer->setObjectName(QStringLiteral("mainViewer"));
    setupPane(viewer);
    setupComparePane();

    setWindowTitle("YACReader");

    // unified-library: Uni is a private fork with no public version feed. The upstream check
    // would offer the official build from yacreader.com, so updates are installed by replacing
    // the portable folder instead.

    viewer->setFocusPolicy(Qt::StrongFocus);

    if (fullscreen)
        toFullScreen();

    setAcceptDrops(true);

    if (Configuration::getConfiguration().getShowToolbars() && !Configuration::getConfiguration().getFullScreen())
        showToolBars();
    else
        hideToolBars();
}

void MainWindowViewer::createActions()
{
    openAction = new QAction(tr("&Open"), this);
    openAction->setToolTip(tr("Open a comic"));
    openAction->setData(OPEN_ACTION_Y);
    openAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_ACTION_Y));
    connect(openAction, &QAction::triggered, this, QOverload<>::of(&MainWindowViewer::open));

#ifdef Q_OS_MACOS
    newInstanceAction = new QAction(tr("New instance"), this);
    newInstanceAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(NEW_INSTANCE_ACTION_Y));
    connect(newInstanceAction, &QAction::triggered,
            [=]() {
                QStringList possiblePaths { QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../../") };
                possiblePaths += QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);

                for (auto &&ypath : possiblePaths) {
                    QString yacreaderPath = QDir::cleanPath(ypath + "/YACReader.app");
                    if (QFileInfo(yacreaderPath).exists()) {
                        QStringList parameters { "-n", "-a", yacreaderPath };
                        QProcess::startDetached("open", parameters);
                        break;
                    }
                }
            });
    newInstanceAction->setData(NEW_INSTANCE_ACTION_Y);
#endif

    openFolderAction = new QAction(tr("Open Folder"), this);
    openFolderAction->setToolTip(tr("Open image folder"));
    openFolderAction->setData(OPEN_FOLDER_ACTION_Y);
    openFolderAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_FOLDER_ACTION_Y));
    connect(openFolderAction, &QAction::triggered, this, &MainWindowViewer::openFolder);

    openContainingFolderAction = new QAction(tr("Open containing folder"), this);
    openContainingFolderAction->setToolTip(tr("Show the comic file in its folder"));
    openContainingFolderAction->setData(OPEN_CONTAINING_FOLDER_ACTION_Y);
    openContainingFolderAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_CONTAINING_FOLDER_ACTION_Y));
    connect(openContainingFolderAction, &QAction::triggered, this, &MainWindowViewer::openContainingFolder);

    // locate-in-library: the same "where is this comic" question, answered by the library
    // window instead of the file manager. A comic opened on its own has no library row.
    locateInLibraryAction = new QAction(tr("Locate in library"), this);
    locateInLibraryAction->setToolTip(tr("Only a comic opened from YACReader Library can be located in it"));
    connect(locateInLibraryAction, &QAction::triggered, this, &MainWindowViewer::locateInLibrary);

    deleteComicAction = new QAction(tr("Delete comic file"), this);
    deleteComicAction->setToolTip(tr("Delete the comic file from the disk"));
    deleteComicAction->setData(DELETE_COMIC_ACTION_Y);
    deleteComicAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(DELETE_COMIC_ACTION_Y));
    // `Delete` also erases text: only the reading area (and its children) takes it, never a
    // text field of the window.
    deleteComicAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(deleteComicAction, &QAction::triggered, this, &MainWindowViewer::deleteCurrentComic);

    permanentlyDeleteComicAction = new QAction(tr("Delete comic file permanently"), this);
    permanentlyDeleteComicAction->setToolTip(tr("Delete the comic file from the disk for good"));
    permanentlyDeleteComicAction->setData(PERMANENT_DELETE_COMIC_ACTION_Y);
    permanentlyDeleteComicAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(PERMANENT_DELETE_COMIC_ACTION_Y));
    permanentlyDeleteComicAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    permanentlyDeleteComicAction->setVisible(false);
    connect(permanentlyDeleteComicAction, &QAction::triggered, this, &MainWindowViewer::permanentlyDeleteCurrentComic);

    openLatestComicAction = addActionWithShortcut(tr("Open latest comic"), OPEN_LATEST_COMIC_Y);
    openLatestComicAction->setToolTip(tr("Open the latest comic opened in the previous reading session"));
    connect(openLatestComicAction, &QAction::triggered, this, &MainWindowViewer::openLatestComic);

    // history: the list of everything that was read, which is what "the latest comic" is the
    // first row of. The panel is closed at start: only the key or the menu opens it.
    showHistoryPanelAction = addActionWithShortcut(tr("Show/hide reading history"), SHOW_HISTORY_PANEL_ACTION_Y);
    showHistoryPanelAction->setCheckable(true);
    showHistoryPanelAction->setToolTip(tr("Show the comics that were read, the most recent first"));
    connect(showHistoryPanelAction, &QAction::triggered, this, &MainWindowViewer::toggleHistoryPanel);

    historyPanel = new HistoryPanel(this);
    historyPanel->hide();
    connect(historyPanel, &HistoryPanel::closed, this, &MainWindowViewer::closeHistoryPanel);
    connect(historyPanel, &HistoryPanel::comicActivated, this, [this](quint64 libraryId, qint64 comicId, const QString &root, int offset, bool everyLibrary) {
        // the same call the library makes when it starts the reader, so the panel's order is
        // the one the previous and next keys walk
        YACReader::OpenComicSource source { OpenComicSource::History, libraryId, 0 };
        source.historyOffset = offset;
        source.historyEveryLibrary = everyLibrary;
        open(root, comicId, libraryId, source);
    });

    QAction *recentFileAction = nullptr;
    // TODO: Replace limit with a configurable value
    for (int i = 0; i < Configuration::getConfiguration().getOpenRecentSize(); i++) {
        recentFileAction = new QAction(this);
        recentFileAction->setVisible(false);
        QObject::connect(recentFileAction, &QAction::triggered, this, &MainWindowViewer::openRecent);
        recentFilesActionList.append(recentFileAction);
    }

    clearRecentFilesAction = new QAction(tr("Clear"), this);
    clearRecentFilesAction->setToolTip(tr("Clear open recent list"));
    connect(clearRecentFilesAction, &QAction::triggered, this, &MainWindowViewer::clearRecentFiles);

    saveImageAction = new QAction(tr("Save"), this);
    saveImageAction->setToolTip(tr("Save current page"));
    saveImageAction->setData(SAVE_IMAGE_ACTION_Y);
    saveImageAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SAVE_IMAGE_ACTION_Y));
    connect(saveImageAction, &QAction::triggered, this, &MainWindowViewer::saveImage);

    extractPagesAction = new QAction(tr("Extract page(s)"), this);
    extractPagesAction->setToolTip(tr("Extract page(s) from the original source"));
    extractPagesAction->setData(EXTRACT_PAGES_ACTION_Y);
    extractPagesAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(EXTRACT_PAGES_ACTION_Y));
    connect(extractPagesAction, &QAction::triggered, this, &MainWindowViewer::extractPages);

    openComicOnTheLeftAction = new QAction(tr("Previous Comic"), this);
    openComicOnTheLeftAction->setToolTip(tr("Open previous comic"));
    openComicOnTheLeftAction->setData(OPEN_PREVIOUS_COMIC_ACTION_Y);
    openComicOnTheLeftAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_PREVIOUS_COMIC_ACTION_Y));
    connect(openComicOnTheLeftAction, &QAction::triggered, this, &MainWindowViewer::openLeftComic);

    openComicOnTheRightAction = new QAction(tr("Next Comic"), this);
    openComicOnTheRightAction->setToolTip(tr("Open next comic"));
    openComicOnTheRightAction->setData(OPEN_NEXT_COMIC_ACTION_Y);
    openComicOnTheRightAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_NEXT_COMIC_ACTION_Y));
    connect(openComicOnTheRightAction, &QAction::triggered, this, &MainWindowViewer::openRightComic);

    // `,` and `.` are the keys of `<` and `>`, and each opens the comic on its own side of
    // the screen: in manga mode the one on the left is the next book, like Ctrl+Left.
    openPreviousComicInNewWindowAction = new QAction(tr("Previous comic in a new window"), this);
    openPreviousComicInNewWindowAction->setToolTip(tr("Open previous comic in a new window"));
    openPreviousComicInNewWindowAction->setData(OPEN_PREVIOUS_COMIC_NEW_WINDOW_ACTION_Y);
    openPreviousComicInNewWindowAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_PREVIOUS_COMIC_NEW_WINDOW_ACTION_Y));
    connect(openPreviousComicInNewWindowAction, &QAction::triggered, this, &MainWindowViewer::openPreviousComicInNewWindow);

    openNextComicInNewWindowAction = new QAction(tr("Next comic in a new window"), this);
    openNextComicInNewWindowAction->setToolTip(tr("Open next comic in a new window"));
    openNextComicInNewWindowAction->setData(OPEN_NEXT_COMIC_NEW_WINDOW_ACTION_Y);
    openNextComicInNewWindowAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_NEXT_COMIC_NEW_WINDOW_ACTION_Y));
    connect(openNextComicInNewWindowAction, &QAction::triggered, this, &MainWindowViewer::openNextComicInNewWindow);

    openRandomComicAction = new QAction(tr("Open a random comic"), this);
    openRandomComicAction->setToolTip(tr("Jump to a random comic of the list that is open"));
    openRandomComicAction->setData(OPEN_RANDOM_COMIC_ACTION_Y);
    openRandomComicAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_RANDOM_COMIC_ACTION_Y));
    connect(openRandomComicAction, &QAction::triggered, this, &MainWindowViewer::openRandomComic);

    openRandomComicInNewWindowAction = new QAction(tr("Open a random comic in a new window"), this);
    openRandomComicInNewWindowAction->setToolTip(tr("Open a random comic of the list that is open in a new window"));
    openRandomComicInNewWindowAction->setData(OPEN_RANDOM_COMIC_NEW_WINDOW_ACTION_Y);
    openRandomComicInNewWindowAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPEN_RANDOM_COMIC_NEW_WINDOW_ACTION_Y));
    connect(openRandomComicInNewWindowAction, &QAction::triggered, this, &MainWindowViewer::openRandomComicInNewWindow);

    goToPageOnTheLeftAction = new QAction(tr("&Previous"), this);
    goToPageOnTheLeftAction->setShortcutContext(Qt::WidgetShortcut);
    goToPageOnTheLeftAction->setToolTip(tr("Go to previous page"));
    goToPageOnTheLeftAction->setData(PREV_ACTION_Y);
    goToPageOnTheLeftAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(PREV_ACTION_Y));
    connect(goToPageOnTheLeftAction, &QAction::triggered, this, [this] { activeViewer()->left(); });

    goToPageOnTheRightAction = new QAction(tr("&Next"), this);
    goToPageOnTheRightAction->setShortcutContext(Qt::WidgetShortcut);
    goToPageOnTheRightAction->setToolTip(tr("Go to next page"));
    goToPageOnTheRightAction->setData(NEXT_ACTION_Y);
    goToPageOnTheRightAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(NEXT_ACTION_Y));
    connect(goToPageOnTheRightAction, &QAction::triggered, this, [this] { activeViewer()->right(); });

    adjustHeightAction = new QAction(tr("Fit Height"), this);
    adjustHeightAction->setToolTip(tr("Fit image to height"));
    adjustHeightAction->setData(ADJUST_HEIGHT_ACTION_Y);
    adjustHeightAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(ADJUST_HEIGHT_ACTION_Y));
    adjustHeightAction->setCheckable(true);
    connect(adjustHeightAction, &QAction::triggered, this, &MainWindowViewer::fitToHeight);

    adjustWidthAction = new QAction(tr("Fit Width"), this);
    adjustWidthAction->setToolTip(tr("Fit image to width"));
    adjustWidthAction->setData(ADJUST_WIDTH_ACTION_Y);
    adjustWidthAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(ADJUST_WIDTH_ACTION_Y));
    adjustWidthAction->setCheckable(true);
    connect(adjustWidthAction, &QAction::triggered, this, &MainWindowViewer::fitToWidth);

    adjustToFullSizeAction = new QAction(tr("Show full size"), this);
    adjustToFullSizeAction->setCheckable(false);
    adjustToFullSizeAction->setData(ADJUST_TO_FULL_SIZE_ACTION_Y);
    adjustToFullSizeAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(ADJUST_TO_FULL_SIZE_ACTION_Y));
    adjustToFullSizeAction->setCheckable(true);
    connect(adjustToFullSizeAction, &QAction::triggered, this, &MainWindowViewer::adjustToFullSizeSwitch);

    fitToPageAction = new QAction(tr("Fit to page"), this);
    fitToPageAction->setData(FIT_TO_PAGE_ACTION_Y);
    fitToPageAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(FIT_TO_PAGE_ACTION_Y));
    fitToPageAction->setCheckable(true);
    connect(fitToPageAction, &QAction::triggered, this, &MainWindowViewer::fitToPageSwitch);

    continuousScrollAction = new QAction(tr("Continuous scroll"), this);
    continuousScrollAction->setToolTip(tr("Switch to continuous scroll mode"));
    continuousScrollAction->setCheckable(true);
    continuousScrollAction->setData(CONTINUOUS_SCROLL_ACTION_Y);
    continuousScrollAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(CONTINUOUS_SCROLL_ACTION_Y));
    continuousScrollAction->setChecked(Configuration::getConfiguration().getContinuousScroll());
    connect(continuousScrollAction, &QAction::toggled, viewer, &Viewer::setContinuousScroll);

    // fit modes have to be exclusive and checkable
    auto fitModes = new QActionGroup(this);
    fitModes->addAction(adjustHeightAction);
    fitModes->addAction(adjustWidthAction);
    fitModes->addAction(adjustToFullSizeAction);
    fitModes->addAction(fitToPageAction);
    fitModes->addAction(continuousScrollAction);

    if (Configuration::getConfiguration().getContinuousScroll()) {
        continuousScrollAction->setChecked(true);
    } else {
        switch (Configuration::getConfiguration().getFitMode()) {
        case YACReader::FitMode::ToWidth:
            adjustWidthAction->setChecked(true);
            break;
        case YACReader::FitMode::ToHeight:
            adjustHeightAction->setChecked(true);
            break;
        case YACReader::FitMode::FullRes:
            adjustToFullSizeAction->setChecked(true);
            break;
        case YACReader::FitMode::FullPage:
        default:
            fitToPageAction->setChecked(true);
        }
    }

    resetZoomAction = new QAction(tr("Reset zoom"), this);
    resetZoomAction->setData(RESET_ZOOM_ACTION_Y);
    resetZoomAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(RESET_ZOOM_ACTION_Y));
    connect(resetZoomAction, &QAction::triggered, this, &MainWindowViewer::resetZoomLevel);

    showZoomSliderlAction = new QAction(tr("Show zoom slider"), this);
    showZoomSliderlAction->setCheckable(true);

    increasePageZoomAction = new QAction(tr("Zoom+"), this);
    increasePageZoomAction->setData(ZOOM_PLUS_ACTION_Y);
    increasePageZoomAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(ZOOM_PLUS_ACTION_Y));
    connect(increasePageZoomAction, &QAction::triggered, this, &MainWindowViewer::increasePageZoomLevel);

    decreasePageZoomAction = new QAction(tr("Zoom-"), this);
    decreasePageZoomAction->setData(ZOOM_MINUS_ACTION_Y);
    decreasePageZoomAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(ZOOM_MINUS_ACTION_Y));
    connect(decreasePageZoomAction, &QAction::triggered, this, &MainWindowViewer::decreasePageZoomLevel);

    leftRotationAction = new QAction(tr("Rotate image to the left"), this);
    leftRotationAction->setData(LEFT_ROTATION_ACTION_Y);
    leftRotationAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(LEFT_ROTATION_ACTION_Y));
    connect(leftRotationAction, &QAction::triggered, this, [this] {
        if (compareMode != Compare::CompareMode::Off && compareController != nullptr)
            compareController->rotateLeft();
        else
            viewer->rotateLeft();
    });

    rightRotationAction = new QAction(tr("Rotate image to the right"), this);
    rightRotationAction->setData(RIGHT_ROTATION_ACTION_Y);
    rightRotationAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(RIGHT_ROTATION_ACTION_Y));
    connect(rightRotationAction, &QAction::triggered, this, [this] {
        if (compareMode != Compare::CompareMode::Off && compareController != nullptr)
            compareController->rotateRight();
        else
            viewer->rotateRight();
    });

    doublePageAction = new QAction(tr("Double page mode"), this);
    doublePageAction->setToolTip(tr("Switch to double page mode"));
    doublePageAction->setCheckable(true);
    doublePageAction->setChecked(Configuration::getConfiguration().getDoublePage());
    doublePageAction->setData(DOUBLE_PAGE_ACTION_Y);
    doublePageAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(DOUBLE_PAGE_ACTION_Y));
    connect(doublePageAction, &QAction::triggered, viewer, &Viewer::doublePageSwitch);

    // inversed pictures mode
    doubleMangaPageAction = new QAction(tr("Double page manga mode"), this);
    doubleMangaPageAction->setToolTip(tr("Reverse reading order in double page mode"));
    doubleMangaPageAction->setCheckable(true);
    doubleMangaPageAction->setChecked(Configuration::getConfiguration().getDoubleMangaPage());
    doubleMangaPageAction->setData(DOUBLE_MANGA_PAGE_ACTION_Y);
    doubleMangaPageAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(DOUBLE_MANGA_PAGE_ACTION_Y));
    connect(doubleMangaPageAction, &QAction::triggered, viewer, &Viewer::doubleMangaPageSwitch);
    connect(doubleMangaPageAction, &QAction::triggered, this, &MainWindowViewer::refreshPrevNextActions);

    // spread-join: automatic, no per comic question. The option covers single and
    // double page mode, so it does not follow the double page switch. It keeps no
    // key of its own: the cross-page panel (and the options) carry it, and `K`
    // belongs to the panel.
    spreadJoinAction = new QAction(tr("Join page manga spreads"), this);
    spreadJoinAction->setToolTip(tr("Show the two halves of a spread as one picture"));
    spreadJoinAction->setCheckable(true);
    spreadJoinAction->setChecked(Configuration::getConfiguration().getSpreadJoin());
    spreadJoinAction->setData(SPREAD_JOIN_ACTION_Y);
    spreadJoinAction->setEnabled(false);
    connect(spreadJoinAction, &QAction::triggered, viewer, &Viewer::setSpreadJoin);
    // The options dialog carries the same switch, so the menu has to follow it.
    connect(optionsDialog, &OptionsDialog::changedImageOptions, this, [this] {
        const QSignalBlocker blocker(spreadJoinAction);
        spreadJoinAction->setChecked(Configuration::getConfiguration().getSpreadJoin());
    });
    // The panel's paged auto-join switch writes the same setting; a reader who
    // turned it off there must not find the menu still ticked.
    connect(viewer, &Viewer::spreadJoinSettingsChanged, this, [this] {
        if (spreadJoinAction != nullptr) {
            const QSignalBlocker blocker(spreadJoinAction);
            spreadJoinAction->setChecked(Configuration::getConfiguration().getSpreadJoin());
        }
    });
    // spread-join: the settings dialog also owns the continuous switch and the
    // overlap limit; both need the open comic to be measured again.
    connect(optionsDialog, &OptionsDialog::spreadOptionsChanged, viewer, &Viewer::onSpreadOptionsChanged);

    // spread-join: a book is measured once and the result is stored. The reader
    // still needs a way to ask for a new measurement; the manual verdicts are
    // kept, because they are the reader's and not the scan's.
    spreadRescanAction = new QAction(tr("Measure page spreads again"), this);
    spreadRescanAction->setObjectName(QStringLiteral("spreadRescan"));
    spreadRescanAction->setData(SPREAD_RESCAN_ACTION_Y);
    spreadRescanAction->setToolTip(
            tr("Forget the stored spread scan of the open comic and measure it again; the manual corrections are kept"));
    spreadRescanAction->setEnabled(false);
    connect(spreadRescanAction, &QAction::triggered, viewer, &Viewer::rescanSpreads);

    // spread-join: the floating cross-page panel. It shows by itself while a
    // scan runs; its × and this action stay in step, and the action is the way
    // back when the panel hid itself.
    spreadPanelAction = new QAction(tr("Cross-page panel"), this);
    spreadPanelAction->setToolTip(tr("Show the cross-page scan progress, sensitivity and corrections over the page"));
    spreadPanelAction->setCheckable(true);
    // The preference may be "shown", but the panel is only ever shown once a
    // comic is open: checking the preference alone leaves the first press doing
    // nothing, because the panel is already (still) hidden.
    spreadPanelAction->setChecked(viewer->isSpreadPanelVisible());
    spreadPanelAction->setData(SPREAD_PANEL_ACTION_Y);
    spreadPanelAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SPREAD_PANEL_ACTION_Y));
    spreadPanelAction->setEnabled(false);
    connect(spreadPanelAction, &QAction::triggered, viewer, &Viewer::setSpreadPanelVisible);
    connect(viewer, &Viewer::spreadPanelVisibilityChanged, this, [this](bool visible) {
        if (spreadPanelAction != nullptr) {
            const QSignalBlocker blocker(spreadPanelAction);
            spreadPanelAction->setChecked(visible);
        }
    });

    // webtoon: slicing is automatic; the menu only carries the master switch and
    // a way to measure the open comic again.
    webtoonSlicingAction = new QAction(tr("Convert webtoons to pages"), this);
    webtoonSlicingAction->setToolTip(tr("Read a long vertical strip as pages, one drawing at a time"));
    webtoonSlicingAction->setCheckable(true);
    webtoonSlicingAction->setChecked(Configuration::getConfiguration().getWebtoonSlicing());
    webtoonSlicingAction->setEnabled(false);
    connect(webtoonSlicingAction, &QAction::triggered, viewer, &Viewer::setWebtoonSlicing);
    // Turning the strip off leaves the layer's steps behind with the strip, so
    // the two keys follow the switch even outside the processing mode.
    connect(webtoonSlicingAction, &QAction::toggled, this, [this](bool) { updateWebtoonUndoActions(); });
    connect(optionsDialog, &OptionsDialog::webtoonOptionsChanged, this, [this] {
        const QSignalBlocker blocker(webtoonSlicingAction);
        webtoonSlicingAction->setChecked(Configuration::getConfiguration().getWebtoonSlicing());
        // The Ctrl+S setting is shown by the save action's tooltip and decides
        // whether the key can leave a clean cut.
        updateSaveActionState();
        updateWebtoonUndoActions();
    });
    connect(optionsDialog, &OptionsDialog::webtoonOptionsChanged, viewer, &Viewer::onWebtoonOptionsChanged);

    rescanWebtoonAction = new QAction(tr("Measure this comic again"), this);
    rescanWebtoonAction->setObjectName(QStringLiteral("webtoonRescan"));
    rescanWebtoonAction->setToolTip(tr("Forget the stored measurement of the open comic and measure it again"));
    rescanWebtoonAction->setEnabled(false);
    connect(rescanWebtoonAction, &QAction::triggered, this, [this] {
        // Forget the measurement, not the reader's layer: the reduced state is
        // written to the stores the reader chose before the analysis restarts, so
        // an interrupted re-measure cannot take the lines with it (0036).
        storeWebtoonRescanState(currentComicPath, isClient ? currentComicDB.info.id.value() : 0, viewer);
        viewer->refreshWebtoonSlicing();
    });

    // webtoon: a page much taller than the screen reads better turned sideways.
    // The button is manual for now; once the OCR workspace provides the dialogue
    // of a strip, a very long continuous one can be turned automatically.
    rotatePageAction = new QAction(tr("Rotate this page"), this);
    rotatePageAction->setToolTip(tr("Turn the page on screen sideways, for a strip much taller than the screen"));
    rotatePageAction->setCheckable(true);
    rotatePageAction->setEnabled(false);
    connect(rotatePageAction, &QAction::triggered, viewer, &Viewer::togglePageRotation);
    connect(viewer, &Viewer::currentPageChanged, this, [this](int) { updateRotatePageAction(); });

    // webtoon: taking a join back. One entry for every kind of join, whatever
    // holds the page together; the machine keeps its own answer and the reader
    // does not have to know who made the join (0053).
    unjoinAction = new QAction(tr("Cancel the join"), this);
    unjoinAction->setToolTip(tr("Take this page apart at its join; the machine's own cutting is kept and "
                                "the page can be joined again"));
    unjoinAction->setEnabled(false);
    unjoinAction->setVisible(false);
    connect(unjoinAction, &QAction::triggered, viewer, [this] {
        if (viewer != nullptr) {
            viewer->unjoinCurrentPage();
        }
    });
    connect(viewer, &Viewer::currentPageChanged, this, [this](int) { updateRotatePageAction(); });

    // webtoon: the processing mode of a strip. The mode keeps the reader on
    // pages, offers the line editor and the source strip, and is where the cuts
    // are shown and corrected; leaving it goes back to plain browsing.
    webtoonProcessingAction = new QAction(tr("Webtoon processing"), this);
    webtoonProcessingAction->setToolTip(tr("Show the cut lines and the source pages of this webtoon"));
    webtoonProcessingAction->setCheckable(true);
    webtoonProcessingAction->setEnabled(false);
    connect(webtoonProcessingAction, &QAction::toggled, viewer, &Viewer::setWebtoonProcessing);
    connect(viewer, &Viewer::webtoonProcessingChanged, this, [this](bool enabled) {
        if (webtoonProcessingAction == nullptr) {
            return;
        }
        const QSignalBlocker blocker(webtoonProcessingAction);
        webtoonProcessingAction->setChecked(enabled);
    });

    // webtoon: the line editor of the processing mode. The button enters and
    // leaves the drawing state only; the page on screen shows its regions and
    // the pointer draws on them.
    drawLineAction = new QAction(tr("Manual cut"), this);
    drawLineAction->setData(WEBTOON_MANUAL_CUT_ACTION_Y);
    drawLineAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(WEBTOON_MANUAL_CUT_ACTION_Y));
    drawLineAction->setToolTip(tr("Cut this page by hand: draw horizontal cut lines and choose the regions to keep"));
    drawLineAction->setCheckable(true);
    drawLineAction->setEnabled(false);
    connect(drawLineAction, &QAction::toggled, viewer, [this](bool active) {
        if (active) {
            viewer->startWebtoonLineCut();
            // The switch may be refused (continuous scroll, a turned page, no cut
            // table): the menu must not stay checked on a session that did not
            // start, and the reader is told why.
            if (!viewer->isWebtoonLineCutActive()) {
                const QSignalBlocker blocker(drawLineAction);
                drawLineAction->setChecked(false);
                const QString notice = viewer->webtoonLineCutNotice();
                if (!notice.isEmpty()) {
                    viewer->showNotification(notice);
                }
            }
        } else if (!viewer->requestLeaveWebtoonLineCut()) {
            // The reader stayed in the cut: the menu must not claim they left.
            const QSignalBlocker blocker(drawLineAction);
            drawLineAction->setChecked(true);
        }
    });
    // The key belongs to the action, and the panel only shows it: pushing it from
    // the action (not from the settings file) means a rebind in the shortcut
    // editor reaches the panel at once, before the editor writes it back. The
    // other keyed tools are pushed the same way where they are created.
    connect(drawLineAction, &QAction::changed, this, [this] { pushWebtoonKeys(); });
    connect(viewer, &Viewer::webtoonLineCutChanged, this, [this](bool active) {
        if (drawLineAction == nullptr) {
            return;
        }
        const QSignalBlocker blocker(drawLineAction);
        drawLineAction->setChecked(active);
        // The save key may be able to leave a clean cut when its setting says
        // "save and exit", so the action's state follows the cut, not only dirty.
        updateSaveActionState();
        syncFitModeActions();
    });
    // The whole-page view has a fit of its own: the toolbar keeps showing the
    // mode reading will use, whichever mode the view is left in.
    connect(viewer, &Viewer::webtoonViewSourceChanged, this, [this](bool) { syncFitModeActions(); });
    connect(viewer, &Viewer::webtoonUserMarksDirtyChanged, this, [this](bool) { updateSaveActionState(); });

    // webtoon: one step per gesture on the reader's own layer. The two keys are
    // the usual ones; the page plan's history has its own pair, and the modes
    // never run at once.
    webtoonUndoAction = addActionWithShortcut(tr("Undo the cut"), WEBTOON_UNDO_ACTION_Y);
    webtoonUndoAction->setToolTip(tr("Go back one step of the reader's own cuts"));
    webtoonUndoAction->setEnabled(false);
    connect(webtoonUndoAction, &QAction::triggered, viewer, &Viewer::undoWebtoonLayer);
    webtoonRedoAction = addActionWithShortcut(tr("Redo the cut"), WEBTOON_REDO_ACTION_Y);
    webtoonRedoAction->setToolTip(tr("Go forward one step of the reader's own cuts"));
    webtoonRedoAction->setEnabled(false);
    {
        // Ctrl+Shift+Z, the default, and Ctrl+Y, the other spelling readers know.
        const QKeySequence redo = ShortcutsManager::getShortcutsManager().getShortcut(WEBTOON_REDO_ACTION_Y);
        webtoonRedoAction->setShortcuts({ redo, QKeySequence(Qt::CTRL | Qt::Key_Y) });
    }
    connect(webtoonRedoAction, &QAction::triggered, viewer, &Viewer::redoWebtoonLayer);
    connect(webtoonUndoAction, &QAction::changed, this, [this] { pushWebtoonKeys(); });
    connect(webtoonRedoAction, &QAction::changed, this, [this] { pushWebtoonKeys(); });
    connect(viewer, &Viewer::webtoonHistoryChanged, this, [this] { updateWebtoonUndoActions(); });
    connect(viewer, &Viewer::webtoonProcessingChanged, this, [this](bool) { updateWebtoonUndoActions(); });

    // webtoon: the colours the comic uses as paper, and the way back to the
    // candidates when the reader closed the window.
    backgroundAction = new QAction(tr("Empty band colours…"), this);
    backgroundAction->setToolTip(tr("Choose which colours of empty band are kept on the page"));
    backgroundAction->setEnabled(false);
    connect(backgroundAction, &QAction::triggered, viewer, &Viewer::showBackgroundDialog);

    // webtoon: the floating panel of the converted reader. It shows by itself in
    // the converted view; its own close button and this action stay in step.
    webtoonPanelAction = new QAction(tr("Webtoon panel"), this);
    webtoonPanelAction->setObjectName(QStringLiteral("webtoonPanelAction"));
    webtoonPanelAction->setToolTip(tr("Show the measurement progress and the page settings over the page"));
    webtoonPanelAction->setCheckable(true);
    webtoonPanelAction->setChecked(Configuration::getConfiguration().getWebtoonPanelVisible());
    webtoonPanelAction->setEnabled(false);
    connect(webtoonPanelAction, &QAction::triggered, viewer, &Viewer::setWebtoonPanelVisible);
    connect(viewer, &Viewer::webtoonPanelVisibilityChanged, this, [this](bool visible) {
        if (webtoonPanelAction != nullptr) {
            const QSignalBlocker blocker(webtoonPanelAction);
            webtoonPanelAction->setChecked(visible);
        }
    });

    // View -> Panels: the window and every block it can hold, so a block turned
    // off or torn off is never reachable by the pointer alone. The keys are the
    // reader's own (Ctrl+Alt+1..5, Ctrl+Alt+0 for the reset).
    panelsMenu = new QMenu(tr("Panels"), this);
    panelsMenu->setObjectName(QStringLiteral("panelsMenu"));
    panelsMenu->addAction(webtoonPanelAction);
    panelsMenu->addSeparator();
    const QList<QPair<QString, QString>> sectionKeys = {
        { QStringLiteral("webtoon.page"), QStringLiteral(PANEL_PAGE_ACTION_Y) },
        { QStringLiteral("webtoon.cut"), QStringLiteral(PANEL_CUT_ACTION_Y) },
        { QStringLiteral("webtoon.view"), QStringLiteral(PANEL_VIEW_ACTION_Y) },
        { QStringLiteral("webtoon.history"), QStringLiteral(PANEL_HISTORY_ACTION_Y) },
        { QStringLiteral("webtoon.settings"), QStringLiteral(PANEL_SETTINGS_ACTION_Y) },
    };
    for (const QPair<QString, QString> &entry : sectionKeys) {
        QAction *action = addActionWithShortcut(viewer->toolSectionTitle(entry.first), entry.second);
        action->setObjectName(QStringLiteral("panelSectionAction_") + entry.first);
        action->setCheckable(true);
        action->setChecked(viewer->isToolSectionShown(entry.first));
        action->setEnabled(false);
        const QString id = entry.first;
        Viewer *target = viewer;
        connect(action, &QAction::triggered, target, [target, id](bool shown) {
            target->setToolSectionShown(id, shown);
        });
        connect(viewer, &Viewer::toolSectionVisibilityChanged, this,
                [action, id](const QString &changed, bool visible) {
                    if (changed != id) {
                        return;
                    }
                    const QSignalBlocker blocker(action);
                    action->setChecked(visible);
                });
        webtoonSectionActions.append(action);
        panelsMenu->addAction(action);
    }
    panelsMenu->addSeparator();
    resetPanelLayoutAction = addActionWithShortcut(tr("Reset panel layout"), RESET_PANEL_LAYOUT_ACTION_Y);
    resetPanelLayoutAction->setObjectName(QStringLiteral("resetPanelLayoutAction"));
    resetPanelLayoutAction->setEnabled(false);
    connect(resetPanelLayoutAction, &QAction::triggered, viewer, &Viewer::resetToolPanelLayout);
    panelsMenu->addAction(resetPanelLayoutAction);

    // webtoon: Delete and Backspace remove the selected cut line (a machine line
    // is only turned off). The draw surface has no focus of its own, so the keys
    // are window actions that exist only while the line editor is on.
    auto *deleteCutLineAction = new QAction(tr("Delete the selected cut line"), this);
    deleteCutLineAction->setShortcut(Qt::Key_Delete);
    deleteCutLineAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    deleteCutLineAction->setEnabled(false);
    connect(deleteCutLineAction, &QAction::triggered, viewer, &Viewer::deleteSelectedWebtoonLine);
    connect(viewer, &Viewer::webtoonLineCutChanged, deleteCutLineAction, &QAction::setEnabled);
    addAction(deleteCutLineAction);

    auto *backspaceCutLineAction = new QAction(tr("Delete the selected cut line"), this);
    backspaceCutLineAction->setShortcut(Qt::Key_Backspace);
    backspaceCutLineAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    backspaceCutLineAction->setEnabled(false);
    connect(backspaceCutLineAction, &QAction::triggered, viewer, &Viewer::deleteSelectedWebtoonLine);
    connect(viewer, &Viewer::webtoonLineCutChanged, backspaceCutLineAction, &QAction::setEnabled);
    addAction(backspaceCutLineAction);

    // webtoon: the source pages beside the page. The strip is a child of the
    // window, so the page keeps the whole window to centre itself in.
    webtoonSourceMap = new WebtoonSourceMap(this);
    webtoonSourceMap->setObjectName(QStringLiteral("webtoonSourceMap"));
    webtoonSourceMap->hide();
    webtoonSourceImageTimer = new QTimer(this);
    webtoonSourceImageTimer->setSingleShot(true);
    webtoonSourceImageTimer->setInterval(60);
    connect(webtoonSourceImageTimer, &QTimer::timeout, this, &MainWindowViewer::feedWebtoonSourceImages);
    connect(webtoonSourceMap, &WebtoonSourceMap::visiblePagesChanged, this, [this](int, int) {
        // The marks are what the click and the right click act on, so they are
        // fed at once; the images can wait for the reader to stop scrolling.
        feedWebtoonSourceMarks();
        if (webtoonSourceImageTimer != nullptr) {
            webtoonSourceImageTimer->start();
        }
    });
    // webtoon: a page the strip shows has just become readable. The strip was fed
    // when the view moved, which can be before the page was here; without this
    // its placeholder stayed until the next turn (W128). The timer is started
    // only when it is idle, so a burst of pages does not starve it.
    connect(viewer, &Viewer::webtoonPageBytesReady, this, [this](int page) {
        if (webtoonSourceMap == nullptr || webtoonSourceImageTimer == nullptr || webtoonSourceImageTimer->isActive() ||
            !webtoonSourceMap->isVisible()) {
            return;
        }
        const QPair<int, int> range = webtoonSourceMap->visiblePageRange();
        bool shown = page >= range.first && page <= range.second;
        if (!shown) {
            for (const Webtoon::Slice &band : viewer->currentWebtoonBands()) {
                if (band.sourcePage == page) {
                    shown = true;
                    break;
                }
            }
        }
        if (shown) {
            webtoonSourceImageTimer->start();
        }
    });
    connect(webtoonSourceMap, &WebtoonSourceMap::widthDragged, this, [this](int width) {
        const int maxWidth = qMax(WebtoonSourceMap::MinimumWidth, qMin(int(this->width() * 0.4), 900));
        // A width the reader chose is theirs: the strip stops following the page
        // aspect until it is asked to again (double click on the edge).
        Configuration::getConfiguration().setWebtoonSourceMapFit(false);
        Configuration::getConfiguration().setWebtoonSourceMapWidth(
                qBound(WebtoonSourceMap::MinimumWidth, width, maxWidth));
        placeWebtoonSourceMap();
    });
    connect(webtoonSourceMap, &WebtoonSourceMap::fitRequested, this, [this] {
        Configuration::getConfiguration().setWebtoonSourceMapFit(true);
        placeWebtoonSourceMap();
    });
    connect(webtoonSourceMap, &WebtoonSourceMap::bandMoved, viewer, &Viewer::moveWebtoonLineFromStrip);
    connect(webtoonSourceMap, &WebtoonSourceMap::bandBoxMoved, viewer, &Viewer::moveWebtoonBoxFromStrip);
    connect(webtoonSourceMap, &WebtoonSourceMap::compressedToggled, viewer, &Viewer::toggleWebtoonKeepFromStrip);
    connect(webtoonSourceMap, &WebtoonSourceMap::discardToggled, viewer, &Viewer::toggleWebtoonRegionFromStrip);
    connect(webtoonSourceMap, &WebtoonSourceMap::regionActivated, viewer, &Viewer::goToWebtoonStripPosition);
    connect(webtoonSourceMap, &WebtoonSourceMap::regionEditRequested, viewer, &Viewer::editWebtoonRegionFromStrip);

    webtoonSourceMapAction = new QAction(tr("Show the source pages beside the page"), this);
    webtoonSourceMapAction->setToolTip(tr("Show the full source page of the page on screen, with its cut lines"));
    webtoonSourceMapAction->setCheckable(true);
    webtoonSourceMapAction->setChecked(Configuration::getConfiguration().getWebtoonSourceMapVisible());
    webtoonSourceMapAction->setEnabled(false);
    connect(webtoonSourceMapAction, &QAction::toggled, this, [this](bool visible) {
        Configuration::getConfiguration().setWebtoonSourceMapVisible(visible);
        updateWebtoonSourceMap();
    });
    connect(viewer, &Viewer::webtoonProcessingChanged, this, [this](bool) {
        scheduleWebtoonSourceMapUpdate();
        updateRotatePageAction();
    });
    connect(viewer, &Viewer::webtoonViewSourceChanged, this, [this](bool) { scheduleWebtoonSourceMapUpdate(); });
    connect(viewer, &Viewer::webtoonCutWholePageChanged, this, [this](bool) {
        syncFitModeActions();
        scheduleWebtoonSourceMapUpdate();
    });
    connect(viewer, &Viewer::webtoonCutPreviewChanged, this, [this](bool) { scheduleWebtoonSourceMapUpdate(); });
    // A session that is discarded, or saved and left, ends with the strip on the
    // page the reader is on: the bands may be the ones the strip already has, so
    // the scroll is forced instead of waiting for the band to move.
    connect(viewer, &Viewer::webtoonStripFollowRequested, this, [this] { scheduleWebtoonSourceMapUpdate(true); });
    // The page flow covers the bottom of the view; the source strip steps out
    // while it is open and comes back when it closes.
    connect(viewer, &Viewer::goToFlowVisibilityChanged, this, [this](bool) { scheduleWebtoonSourceMapUpdate(); });
    connect(viewer, &Viewer::webtoonLineCutChanged, this, [this](bool) { scheduleWebtoonSourceMapUpdate(); });
    connect(viewer, &Viewer::currentPageChanged, this, [this](int) {
        if (viewer->isWebtoonProcessing()) {
            scheduleWebtoonSourceMapUpdate();
        }
    });
    connect(viewer, &Viewer::webtoonStateChanged, this, [this] {
        if (viewer->isWebtoonProcessing()) {
            scheduleWebtoonSourceMapUpdate();
        }
    });
    connect(viewer, &Viewer::webtoonCutDataChanged, this, [this] {
        if (viewer->isWebtoonProcessing()) {
            scheduleWebtoonSourceMapUpdate();
        }
        // The rail survives a visit, but not a changed slice table: the page
        // count can stay the same while every slice is a different picture.
        if (cutFlowPanel != nullptr && !viewer->isMarkMode()) {
            cutRailKey.clear();
            cutRailSlides = -1;
        }
    });
    if (AppearanceConfiguration *appearance = ThemeManager::instance().getAppearanceConfiguration()) {
        connect(appearance, &AppearanceConfiguration::cutColorsChanged, this, [this] {
            if (viewer->isWebtoonProcessing()) {
                scheduleWebtoonSourceMapUpdate();
            }
        });
    }
    // webtoon: a rescan asked for from the panel keeps the layer exactly like the
    // menu action: the reduced state is written, then the measurement restarts.
    connect(viewer, &Viewer::webtoonRescanRequested, this, [this] {
        // The panel asks for the same act as the menu, and it keeps the layer the
        // same way: a rescan writes the reduced state before it starts measuring.
        storeWebtoonRescanState(currentComicPath, isClient ? currentComicDB.info.id.value() : 0, viewer);
        viewer->refreshWebtoonSlicing();
    });

    // webtoon: the background colours are stored as soon as they change, even
    // while the book is still being measured: they are what the next open cuts
    // the pages with, and they do not depend on the sweep being finished.
    connect(viewer, &Viewer::webtoonBackgroundChanged, this, [this] { scheduleWebtoonStateStore(); });

    // webtoon: the state of the open book is stored as soon as it changes. The
    // pages, the seams and the layer are each final when they are measured; only
    // the cut table and the measurement wait for the whole book (0019).
    connect(viewer, &Viewer::webtoonStateChanged, this, [this] {
        updateRotatePageAction();
        scheduleWebtoonStateStore();
    });

    // webtoon: the table of a complete book changed after the state above, so the
    // file next to the comic is written again with the pages the reader will see.
    connect(viewer, &Viewer::webtoonCutDataChanged, this, [this] { scheduleWebtoonStateStore(); });
    // webtoon: the exact slice follows every turn and mode change; the library
    // write is debounced and independent of the measurement store (W135).
    connect(viewer, &Viewer::currentPageChanged, this, [this](int) { scheduleWebtoonPositionStore(); });
    connect(viewer, &Viewer::webtoonProcessingChanged, this, [this](bool) { scheduleWebtoonPositionStore(); });
    connect(viewer, &Viewer::webtoonViewSourceChanged, this, [this](bool) { scheduleWebtoonPositionStore(); });
    connect(viewer, &Viewer::webtoonCutWholePageChanged, this, [this](bool) { scheduleWebtoonPositionStore(); });
    connect(viewer, &Viewer::webtoonLineCutChanged, this, [this](bool) { scheduleWebtoonPositionStore(); });
    connect(viewer, &Viewer::webtoonCutDataChanged, this, [this] { scheduleWebtoonPositionStore(); });

    // webtoon: a page or a seam was measured. The snapshot follows the sweep
    // instead of waiting for its last page, so closing the reader in the middle of
    // a long book no longer loses the work of the session.
    connect(viewer, &Viewer::webtoonMeasurementChanged, this, [this] { scheduleWebtoonStateStore(); });

    // webtoon: the panel's own "save the cut data now" button.
    connect(viewer, &Viewer::webtoonDataSaveRequested, this, [this] {
        const qint64 comicInfoId = isClient ? currentComicDB.info.id.value() : 0;
        const QString written = storeWebtoonState(currentComicPath, comicInfoId, viewer, true);
        if (!written.isEmpty()) {
            const QString where = QDir::toNativeSeparators(written);
            if (viewer->isWebtoonSlicingComplete()) {
                viewer->showNotification(tr("Cut data written to %1").arg(where));
            } else {
                viewer->showNotification(
                        tr("Cut data written to %1; the book is still being measured, so the file is a snapshot")
                                .arg(where));
            }
        } else if (Configuration::getConfiguration().getWebtoonDataDatabase() && comicInfoId > 0) {
            viewer->showNotification(tr("Cut data saved in the library"));
        } else {
            viewer->showNotification(tr("The cut data could not be written"));
        }
    });

    goToPageAction = new QAction(tr("Go To"), this);
    goToPageAction->setToolTip(tr("Go to page..."));
    goToPageAction->setData(GO_TO_PAGE_ACTION_Y);
    goToPageAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(GO_TO_PAGE_ACTION_Y));
    connect(goToPageAction, &QAction::triggered, this, [this] {
        Viewer *pane = activeViewer();
        // The processing mode names a page of the strip differently: the same G
        // opens the window that knows both numbers and the relative jump.
        if (pane->isWebtoonProcessing()) {
            pane->showWebtoonGoToDialog();
        } else {
            pane->showGoToDialog();
        }
    });

    // webtoon: the old window still goes by page of the file; this one offers the
    // page of the file and the page after slicing side by side.
    webtoonGoToAction = new QAction(tr("Go to virtual page..."), this);
    webtoonGoToAction->setToolTip(tr("Go to a page by its number in the file or after slicing"));
    webtoonGoToAction->setEnabled(false);
    connect(webtoonGoToAction, &QAction::triggered, this, [this] { activeViewer()->showWebtoonGoToDialog(); });

    optionsAction = new QAction(tr("Options"), this);
    optionsAction->setToolTip(tr("YACReader options"));
    optionsAction->setData(OPTIONS_ACTION_Y);
    optionsAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(OPTIONS_ACTION_Y));

    connect(optionsAction, &QAction::triggered, optionsDialog, &OptionsDialog::show);

    helpAboutAction = new QAction(tr("Help"), this);
    helpAboutAction->setToolTip(tr("Help, About YACReader"));
    helpAboutAction->setData(HELP_ABOUT_ACTION_Y);
    helpAboutAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(HELP_ABOUT_ACTION_Y));
    connect(helpAboutAction, &QAction::triggered, had, &QWidget::show);

    showMagnifyingGlassAction = new QAction(tr("Magnifying glass"), this);
    showMagnifyingGlassAction->setToolTip(tr("Switch Magnifying glass"));
    showMagnifyingGlassAction->setCheckable(true);
    showMagnifyingGlassAction->setData(SHOW_MAGNIFYING_GLASS_ACTION_Y);
    showMagnifyingGlassAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SHOW_MAGNIFYING_GLASS_ACTION_Y));
    connect(showMagnifyingGlassAction, &QAction::triggered, this, &MainWindowViewer::toggleMagnifyingGlass);

    setBookmarkAction = new QAction(tr("Set bookmark"), this);
    setBookmarkAction->setToolTip(tr("Set a bookmark on the current page"));
    setBookmarkAction->setCheckable(true);
    setBookmarkAction->setData(SET_BOOKMARK_ACTION_Y);
    setBookmarkAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SET_BOOKMARK_ACTION_Y));
    connect(setBookmarkAction, &QAction::triggered, this, [this](bool checked) {
        if (Viewer *pane = activePane().viewer)
            pane->setBookmark(checked);
    });
    // The bookmark switch describes the pane that has the keyboard; pageAvailable and
    // pageIsBookmark are emitted by both panes, so only the window's own reader can drive the
    // action while it is alone.
    connect(viewer, &Viewer::pageAvailable, this, [this](bool available) {
        if (!isComparing())
            setBookmarkAction->setEnabled(available);
        else
            syncPaneActionState();
    });
    connect(viewer, &Viewer::pageIsBookmark, this, [this](bool isBookmark) {
        if (!isComparing())
            setBookmarkAction->setChecked(isBookmark);
        else
            syncPaneActionState();
    });

    showBookmarksAction = new QAction(tr("Show bookmarks"), this);
    showBookmarksAction->setToolTip(tr("Show the bookmarks of the current comic"));
    showBookmarksAction->setData(SHOW_BOOKMARKS_ACTION_Y);
    showBookmarksAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SHOW_BOOKMARKS_ACTION_Y));
    connect(showBookmarksAction, &QAction::triggered, this, [this] {
        if (Viewer *pane = activePane().viewer)
            pane->getBookmarksDialog()->show();
    });

    showShorcutsAction = new QAction(tr("Show keyboard shortcuts"), this);
    showShorcutsAction->setData(SHOW_SHORCUTS_ACTION_Y);
    showShorcutsAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SHOW_SHORCUTS_ACTION_Y));
    connect(showShorcutsAction, &QAction::triggered, editShortcutsDialog, &QWidget::show);

    showInfoAction = new QAction(tr("Show Info"), this);
    showInfoAction->setData(SHOW_INFO_ACTION_Y);
    showInfoAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SHOW_INFO_ACTION_Y));
    connect(showInfoAction, &QAction::triggered, this, [this] {
        if (Viewer *pane = activePane().viewer)
            pane->informationSwitch();
    });

    ocrCaptureAction = addActionWithShortcut(tr("Capture image (OCR)"), OCR_CAPTURE_ACTION_Y);
    ocrCaptureAction->setToolTip(tr("Draw or adjust a rectangle on the page and recognize its text"));
    connect(ocrCaptureAction, &QAction::triggered, this, &MainWindowViewer::startOcrCapture);

    // ocr: the note reads the dialogue of a page the reader turned, of any kind,
    // and starts over on every turn. The switch is the reader's: recognition has
    // a cost, and a page turned just to read a map should not start it.
    ocrNoteAction = addActionWithShortcut(tr("Note on a turned page"), OCR_NOTE_ACTION_Y);
    ocrNoteAction->setObjectName(QStringLiteral("ocrNoteAction"));
    ocrNoteAction->setToolTip(tr("Recognise the dialogue of a page you turned and show it above the page"));
    ocrNoteAction->setCheckable(true);
    ocrNoteAction->setChecked(Configuration::getConfiguration().getOcrNoteOnRotate());
    connect(ocrNoteAction, &QAction::toggled, this, [this](bool enabled) {
        Configuration::getConfiguration().setOcrNoteOnRotate(enabled);
        if (viewer != nullptr) {
            viewer->refreshOcrNote();
        }
    });

    // The save shortcut belongs to the shortcuts settings, so the panel can
    // show the key the user actually has. One action covers every save the
    // reader offers - the current page, the OCR capture, the edited copy, the
    // merge - because Qt cannot give one key to several actions, and the
    // shortcut editor refuses a duplicate. Which save it is depends on the
    // mode, so the handler dispatches and updateSaveActionState() decides
    // whether it can fire at all (the way digikam's saveOrSaveAs does).
    saveAction = addActionWithShortcut(tr("Save"), SAVE_ACTION_Y);
    saveAction->setToolTip(tr("Save the current page"));
    saveAction->setEnabled(false);
    connect(saveAction, &QAction::triggered, this, &MainWindowViewer::saveCurrentContext);
    connect(saveAction, &QAction::changed, this, [this] { pushWebtoonKeys(); });
    // Every keyed webtoon tool exists now: give the panes their first set.
    pushWebtoonKeys();

    // page-edit: the panel is also reachable from a plain read, without entering
    // cut mode: it lists the copies already saved from this book and offers the
    // comparison. No shortcut: Ctrl+S still saves the current page outside cut mode.
    savedCopiesAction = new QAction(tr("Saved copies..."), this);
    savedCopiesAction->setObjectName(QStringLiteral("savedCopiesAction"));
    savedCopiesAction->setToolTip(tr("Open the copies saved from this book, or compare it with one"));
    savedCopiesAction->setEnabled(false);
    connect(savedCopiesAction, &QAction::triggered, this, &MainWindowViewer::saveEditedCopy);

    // page-edit: `Shift+N` opens cut mode, `I` / `O` (or Ctrl+Up / Ctrl+Down) set
    // the in and out points, `Ctrl+Delete` marks the page on screen and `Ctrl+S`
    // writes the copy. The bare arrows keep scrolling the page, inside the mode
    // and out of it.
    markModeAction = addActionWithShortcut(tr("Cut mode"), MARK_MODE_ACTION_Y);
    markModeAction->setToolTip(tr("Pick the pages to keep or remove and save a new file"));
    markModeAction->setCheckable(true);
    markModeAction->setEnabled(false);
    connect(markModeAction, &QAction::triggered, this, &MainWindowViewer::toggleMarkMode);

    markInAction = addActionWithShortcut(tr("Set in point"), MARK_IN_ACTION_Y);
    markInAction->setToolTip(tr("Start a range to keep at the page on screen"));
    markInAction->setEnabled(false);
    connect(markInAction, &QAction::triggered, this, &MainWindowViewer::markInPoint);

    markOutAction = addActionWithShortcut(tr("Set out point"), MARK_OUT_ACTION_Y);
    markOutAction->setToolTip(tr("End the range to keep at the page on screen"));
    markOutAction->setEnabled(false);
    connect(markOutAction, &QAction::triggered, this, &MainWindowViewer::markOutPoint);

    markInArrowAction = addActionWithShortcut(tr("Set in point (Ctrl+Up)"), MARK_IN_ARROW_ACTION_Y);
    markInArrowAction->setToolTip(tr("Start a range to keep at the page on screen (Ctrl+Up)"));
    markInArrowAction->setEnabled(false);
    connect(markInArrowAction, &QAction::triggered, this, &MainWindowViewer::markInPoint);

    markOutArrowAction = addActionWithShortcut(tr("Set out point (Ctrl+Down)"), MARK_OUT_ARROW_ACTION_Y);
    markOutArrowAction->setToolTip(tr("End the range to keep at the page on screen (Ctrl+Down)"));
    markOutArrowAction->setEnabled(false);
    connect(markOutArrowAction, &QAction::triggered, this, &MainWindowViewer::markOutPoint);

    markPageAction = new QAction(tr("Mark this page for removal"), this);
    markPageAction->setData(MARK_PAGE_ACTION_Y);
    markPageAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(MARK_PAGE_ACTION_Y));
    markPageAction->setEnabled(false);
    connect(markPageAction, &QAction::triggered, this, &MainWindowViewer::markCurrentPage);

    previewCutAction = addActionWithShortcut(tr("Preview cut"), PREVIEW_CUT_ACTION_Y);
    previewCutAction->setToolTip(tr("Browse only the pages the cut plan keeps; no file is written"));
    previewCutAction->setCheckable(true);
    previewCutAction->setEnabled(false);
    connect(previewCutAction, &QAction::triggered, this, &MainWindowViewer::togglePreviewCut);

    // page-edit: the segment list's keys. PageUp / PageDown walk the marks; the
    // two Shift keys jump to the ends of the segment the page is on. They are
    // enabled only in cut mode, so the bare PageUp / PageDown keep scrolling the
    // page the rest of the time.
    cutPrevSegmentAction = addActionWithShortcut(tr("Previous cut segment"), CUT_PREV_SEGMENT_ACTION_Y);
    cutPrevSegmentAction->setToolTip(tr("Jump to the first page of the previous cut segment"));
    cutPrevSegmentAction->setEnabled(false);
    connect(cutPrevSegmentAction, &QAction::triggered, this, &MainWindowViewer::goToPreviousCutSegment);

    cutNextSegmentAction = addActionWithShortcut(tr("Next cut segment"), CUT_NEXT_SEGMENT_ACTION_Y);
    cutNextSegmentAction->setToolTip(tr("Jump to the first page of the next cut segment"));
    cutNextSegmentAction->setEnabled(false);
    connect(cutNextSegmentAction, &QAction::triggered, this, &MainWindowViewer::goToNextCutSegment);

    cutSegmentStartAction = addActionWithShortcut(tr("Start of the cut segment"), CUT_SEGMENT_START_ACTION_Y);
    cutSegmentStartAction->setToolTip(tr("Jump to the first page of the segment the page is on"));
    cutSegmentStartAction->setEnabled(false);
    connect(cutSegmentStartAction, &QAction::triggered, this, &MainWindowViewer::jumpToCutSegmentStart);

    cutSegmentEndAction = addActionWithShortcut(tr("End of the cut segment"), CUT_SEGMENT_END_ACTION_Y);
    cutSegmentEndAction->setToolTip(tr("Jump to the last page of the segment the page is on"));
    cutSegmentEndAction->setEnabled(false);
    connect(cutSegmentEndAction, &QAction::triggered, this, &MainWindowViewer::jumpToCutSegmentEnd);

    // page-edit: `Insert` splits the current segment, the key the Split tile of
    // the segment list carries. It is the same call and the same gate; it hangs
    // on the reading area only, so the page number box keeps its own Insert.
    cutSplitRowAction = new QAction(tr("Split the current cut segment"), this);
    cutSplitRowAction->setToolTip(tr("Split the current segment at the page on screen"));
    cutSplitRowAction->setData(CUT_SPLIT_ROW_ACTION_Y);
    cutSplitRowAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(CUT_SPLIT_ROW_ACTION_Y));
    cutSplitRowAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    cutSplitRowAction->setEnabled(false);
    connect(cutSplitRowAction, &QAction::triggered, this, [this] {
        if (cutSegmentPanel != nullptr) {
            cutSegmentPanel->splitCurrentRow();
        }
    });

    // page-edit: the plan's history. Ctrl+Z / Ctrl+Shift+Z are the keys of every
    // editor; the two tiles and the rail's gear menu call the same handlers.
    cutUndoAction = addActionWithShortcut(tr("Undo cut edit"), CUT_UNDO_ACTION_Y);
    cutUndoAction->setToolTip(tr("Walk the cut plan one edit back"));
    cutUndoAction->setEnabled(false);
    connect(cutUndoAction, &QAction::triggered, this, &MainWindowViewer::undoCutPlan);

    cutRedoAction = addActionWithShortcut(tr("Redo cut edit"), CUT_REDO_ACTION_Y);
    cutRedoAction->setToolTip(tr("Walk the cut plan one edit forward"));
    cutRedoAction->setEnabled(false);
    connect(cutRedoAction, &QAction::triggered, this, &MainWindowViewer::redoCutPlan);

    // closeAction owns the Escape key. Depending on the EscapeKeyBehavior setting it either
    // quits (default) or cancels the topmost active mode. The File▸Close menu command lives
    // on exitAction below, which always quits regardless of the setting.
    closeAction = new QAction(tr("Escape"), this);
    // The shortcuts editor lists actions by toolTip(), which otherwise falls back to the
    // action text; name the behaviour rather than the key, which it already shows.
    closeAction->setToolTip(tr("Escape key: quit, or cancel the active mode"));
    closeAction->setData(CLOSE_ACTION_Y);
    closeAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(CLOSE_ACTION_Y));
    connect(closeAction, &QAction::triggered, this, &MainWindowViewer::onEscapePressed);

    exitAction = new QAction(tr("Close"), this);
    connect(exitAction, &QAction::triggered, this, &QWidget::close);

    showDictionaryAction = new QAction(tr("Show Dictionary"), this);
    // showDictionaryAction->setCheckable(true);
    showDictionaryAction->setData(SHOW_DICTIONARY_ACTION_Y);
    showDictionaryAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SHOW_DICTIONARY_ACTION_Y));
    connect(showDictionaryAction, &QAction::triggered, this, [this] {
        if (Viewer *pane = activePane().viewer)
            pane->translatorSwitch();
    });

    showFlowAction = new QAction(tr("Show go to flow"), this);
    showFlowAction->setData(SHOW_FLOW_ACTION_Y);
    showFlowAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SHOW_FLOW_ACTION_Y));
    connect(showFlowAction, &QAction::triggered, this, [this] {
        if (Viewer *pane = activePane().viewer)
            pane->goToFlowSwitch();
    });

    showEditShortcutsAction = new QAction(tr("Edit shortcuts"), this);
    showEditShortcutsAction->setData(SHOW_EDIT_SHORTCUTS_ACTION_Y);
    showEditShortcutsAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(SHOW_EDIT_SHORTCUTS_ACTION_Y));
    connect(showEditShortcutsAction, &QAction::triggered, editShortcutsDialog, &QWidget::show);

    // compare: the two keys of the comparison keep the bindings the shortcut editor gives them.
    // What they do is the layout the reader chose: the default opens the side-by-side view and,
    // pressed again, closes it; the other one gives the keyboard to the other pane. The
    // original layout opens or switches with the first key and leaves with the second.
    const bool toggleCloses = compareKeysLayout == CompareKeysLayout::ToggleAndSwitch;
    compareMarkAction = new QAction(toggleCloses ? tr("Open or close the comparison")
                                                 : tr("Compare / switch controlled pane"),
                                    this);
    compareMarkAction->setToolTip(toggleCloses
                                          ? tr("Open the two panes, or close them and keep the comic of the pane with the keyboard")
                                          : tr("Enter the side-by-side view, or give the keyboard to the other pane"));
    compareMarkAction->setData(COMPARE_MARK_ACTION_Y);
    compareMarkAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(COMPARE_MARK_ACTION_Y));
    // Holding the key must not fire it again and again.
    compareMarkAction->setAutoRepeat(false);
    connect(compareMarkAction, &QAction::triggered, this, &MainWindowViewer::compareMarkCurrentComic);

    compareLinkAction = new QAction(tr("Link pages"), this);
    compareLinkAction->setToolTip(tr("Turn both comics' pages together, keeping the difference they have now; the key turns the link off again"));
    compareLinkAction->setCheckable(true);
    compareLinkAction->setChecked(false);
    compareLinkAction->setEnabled(false);
    compareLinkAction->setData(COMPARE_LINK_ACTION_Y);
    compareLinkAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(COMPARE_LINK_ACTION_Y));
    compareLinkAction->setAutoRepeat(false);
    connect(compareLinkAction, &QAction::toggled, this, &MainWindowViewer::toggleComparisonLink);

    compareSwapAction = new QAction(tr("Swap sides"), this);
    compareSwapAction->setToolTip(tr("Put the left comic on the right and the right one on the left"));
    compareSwapAction->setEnabled(false);
    compareSwapAction->setData(COMPARE_SWAP_ACTION_Y);
    compareSwapAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(COMPARE_SWAP_ACTION_Y));
    compareSwapAction->setAutoRepeat(false);
    connect(compareSwapAction, &QAction::triggered, this, &MainWindowViewer::swapCompareSides);

    compareExitAction = new QAction(toggleCloses ? tr("Switch controlled pane") : tr("Exit comparison"), this);
    compareExitAction->setToolTip(toggleCloses
                                          ? tr("Give the keyboard to the other pane")
                                          : tr("Leave the side-by-side view and keep the active comic"));
    // With the toggle layout this key only walks between the panes, so it is meaningless
    // without a comparison; with the original one it is the way out, and the same holds.
    compareExitAction->setEnabled(false);
    compareExitAction->setData(COMPARE_EXIT_ACTION_Y);
    compareExitAction->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(COMPARE_EXIT_ACTION_Y));
    compareExitAction->setAutoRepeat(false);
    connect(compareExitAction, &QAction::triggered, this, &MainWindowViewer::exitComparison);

    // compare: the tools are the first row of the side panel now, and the switch of the View
    // menu shows or hides that panel. No default key: it is not a reading action.
    showCompareToolsAction = new QAction(tr("Comparison tools"), this);
    showCompareToolsAction->setToolTip(tr("Show or hide the comparison side panel"));
    showCompareToolsAction->setCheckable(true);
    showCompareToolsAction->setChecked(true);
    showCompareToolsAction->setEnabled(false);
    connect(showCompareToolsAction, &QAction::toggled, this, &MainWindowViewer::toggleCompareTools);

    // compare-dupl: the switch of the duplicate page detection. It lives on the panel only, so
    // it has no key and no menu entry; the section draws its own button for it.
    compareDuplAnalyzeAction = new QAction(tr("Analyze"), this);
    compareDuplAnalyzeAction->setToolTip(tr("Compare the pages of both books now"));
    compareDuplAnalyzeAction->setEnabled(false);

    // compare-dupl: the mark keys. They are the keys AntiDupl puts on the same verdicts, on
    // the main row and on the keypad; the reader has no other use for `1`, `2` or `3`. They
    // belong to the window, not to a pane: the panel is what they act on, and a text field
    // with the focus keeps its digits (Qt lets it override the shortcut).
    const auto addMarkKey = [this](const QString &text, int key, Compare::Dupl::MarkAction action) {
        auto *mark = new QAction(text, this);
        // One binding is enough: Qt ignores the keypad modifier when it matches shortcuts, so
        // the digit above the letters and the one on the keypad both run this action. Binding
        // both would make every keypad digit ambiguous with itself.
        mark->setShortcut(QKeySequence(key));
        mark->setEnabled(false);
        connect(mark, &QAction::triggered, this, [this, action] { applyDuplMark(action); });
        addAction(mark);
        return mark;
    };

    duplMarkLeftKeyAction = addMarkKey(tr("Mark the left page for deletion"),
                                       Qt::Key_1, Compare::Dupl::MarkAction::DeleteLeft);
    duplMarkRightKeyAction = addMarkKey(tr("Mark the right page for deletion"),
                                        Qt::Key_2, Compare::Dupl::MarkAction::DeleteRight);
    duplMarkBothKeyAction = addMarkKey(tr("Mark both pages for deletion"),
                                       Qt::Key_3, Compare::Dupl::MarkAction::DeleteBoth);
    duplMarkSaveLeftKeyAction = addMarkKey(tr("Mark the left page to keep"),
                                           Qt::Key_4, Compare::Dupl::MarkAction::SaveLeft);
    duplMarkSaveRightKeyAction = addMarkKey(tr("Mark the right page to keep"),
                                            Qt::Key_5, Compare::Dupl::MarkAction::SaveRight);
    duplMarkSaveBothKeyAction = addMarkKey(tr("Mark both pages to keep"),
                                           Qt::Key_6, Compare::Dupl::MarkAction::SaveBoth);
    duplMarkSaveWholeLeftKeyAction = addMarkKey(tr("Mark the whole left comic to keep"),
                                                Qt::Key_7, Compare::Dupl::MarkAction::SaveWholeLeft);
    duplMarkSaveWholeRightKeyAction = addMarkKey(tr("Mark the whole right comic to keep"),
                                                 Qt::Key_8, Compare::Dupl::MarkAction::SaveWholeRight);
    duplMarkSaveWholeBothKeyAction = addMarkKey(tr("Mark both whole comics to keep"),
                                                Qt::Key_9, Compare::Dupl::MarkAction::SaveWholeBoth);

    // compare-dupl: Up/Down walk the groups when the panel has some to walk. The page keeps
    // them the rest of the time; updateDuplGroupShortcuts() is what decides.
    duplPreviousGroupAction = new QAction(tr("Previous group"), this);
    duplPreviousGroupAction->setShortcut(QKeySequence(Qt::Key_Up));
    duplPreviousGroupAction->setEnabled(false);
    connect(duplPreviousGroupAction, &QAction::triggered, this, [this] { moveDuplGroup(-1); });
    addAction(duplPreviousGroupAction);

    duplNextGroupAction = new QAction(tr("Next group"), this);
    duplNextGroupAction->setShortcut(QKeySequence(Qt::Key_Down));
    duplNextGroupAction->setEnabled(false);
    connect(duplNextGroupAction, &QAction::triggered, this, [this] { moveDuplGroup(1); });
    addAction(duplNextGroupAction);
}

QAction *MainWindowViewer::addActionWithShortcut(const QString &text, const QString &shortcutKey)
{
    auto *const action = new QAction(text, this);
    action->setData(shortcutKey);
    action->setShortcut(ShortcutsManager::getShortcutsManager().getShortcut(shortcutKey));
    addAction(action);
    return action;
}

void MainWindowViewer::createToolBars()
{
#ifdef Y_MAC_UI
    comicToolBar = new YACReaderMacOSXToolbar(this);
    comicToolBar->setIconSize(QSize(18, 18));
#else
    comicToolBar = addToolBar(tr("&File"));
#endif

#ifndef Y_MAC_UI
    comicToolBar->setIconSize(QSize(18, 18));
#endif

#ifdef Y_MAC_UI
    comicToolBar->addAction(wrappedToolbarAction(openAction));
    comicToolBar->addAction(wrappedToolbarAction(openFolderAction));
#else
    auto recentmenu = new QMenu(tr("Open recent"));
    recentmenu->addActions(recentFilesActionList);
    recentmenu->addSeparator();
    recentmenu->addAction(clearRecentFilesAction);
    refreshRecentFilesActionList();

    openToolButton = new QToolButton();
    auto open = wrappedToolbarAction(openAction);
    openToolButton->addAction(open);
    openToolButton->addAction(wrappedToolbarAction(openLatestComicAction));
    openToolButton->addAction(wrappedToolbarAction(openFolderAction));
    openToolButton->addAction(recentmenu->menuAction());
    openToolButton->setPopupMode(QToolButton::MenuButtonPopup);
    openToolButton->setDefaultAction(open);

    comicToolBar->addWidget(openToolButton);
#endif

    comicToolBar->addAction(wrappedToolbarAction(saveImageAction));
    comicToolBar->addAction(wrappedToolbarAction(extractPagesAction));
    comicToolBar->addAction(wrappedToolbarAction(openComicOnTheLeftAction));
    comicToolBar->addAction(wrappedToolbarAction(openComicOnTheRightAction));

    comicToolBar->addSeparator();

    comicToolBar->addAction(wrappedToolbarAction(goToPageOnTheLeftAction));
    comicToolBar->addAction(wrappedToolbarAction(goToPageOnTheRightAction));
    comicToolBar->addAction(wrappedToolbarAction(goToPageAction));

    comicToolBar->addSeparator();

    auto adjustToWidthTBAction = wrappedToolbarAction(adjustWidthAction);
    comicToolBar->addAction(adjustToWidthTBAction);
    auto adjustToHeightTBAction = wrappedToolbarAction(adjustHeightAction);
    comicToolBar->addAction(adjustToHeightTBAction);
    auto adjustToFullSizeTBAction = wrappedToolbarAction(adjustToFullSizeAction);
    comicToolBar->addAction(adjustToFullSizeAction);
    auto fitToPageTBAction = wrappedToolbarAction(fitToPageAction);
    comicToolBar->addAction(fitToPageTBAction);
    auto continuousScroollTBAction = wrappedToolbarAction(continuousScrollAction);
    comicToolBar->addAction(continuousScroollTBAction);

    comicToolBar->addSeparator();

    auto fitModes = new QActionGroup(this);
    fitModes->addAction(adjustToWidthTBAction);
    fitModes->addAction(adjustToHeightTBAction);
    fitModes->addAction(adjustToFullSizeTBAction);
    fitModes->addAction(fitToPageTBAction);
    fitModes->addAction(continuousScroollTBAction);

    zoomSliderAction = new YACReaderSlider(this);
    zoomSliderAction->hide();

    comicToolBar->addAction(wrappedToolbarAction(showZoomSliderlAction));

    connect(showZoomSliderlAction, &QAction::triggered, this, &MainWindowViewer::toggleFitToWidthSlider);
    connect(zoomSliderAction, &YACReaderSlider::zoomRatioChanged, viewer, &Viewer::updateZoomRatio);
    connect(viewer, &Viewer::zoomUpdated, zoomSliderAction, &YACReaderSlider::updateZoomRatio);

    comicToolBar->addAction(wrappedToolbarAction(leftRotationAction));
    comicToolBar->addAction(wrappedToolbarAction(rightRotationAction));
    comicToolBar->addAction(wrappedToolbarAction(doublePageAction));
    comicToolBar->addAction(wrappedToolbarAction(doubleMangaPageAction));

    comicToolBar->addSeparator();

    comicToolBar->addAction(wrappedToolbarAction(showMagnifyingGlassAction));

    comicToolBar->addSeparator();

    comicToolBar->addAction(wrappedToolbarAction(setBookmarkAction));
    comicToolBar->addAction(wrappedToolbarAction(showBookmarksAction));

    comicToolBar->addSeparator();

    comicToolBar->addAction(wrappedToolbarAction(showDictionaryAction));
    comicToolBar->addAction(wrappedToolbarAction(showFlowAction));
    comicToolBar->addAction(wrappedToolbarAction(showInfoAction));

#ifdef Y_MAC_UI
    comicToolBar->addStretch();
#else
    comicToolBar->addWidget(new YACReaderToolBarStretch());
#endif

    comicToolBar->addAction(wrappedToolbarAction(showShorcutsAction));
    comicToolBar->addAction(wrappedToolbarAction(optionsAction));
    comicToolBar->addAction(wrappedToolbarAction(helpAboutAction));

#ifndef Y_MAC_UI
    comicToolBar->setMovable(false);
#endif

    // webtoon: Tab reaches the toolbar, but the arrow keys are window shortcuts
    // for the previous/next page, so they never move between the tool buttons.
    // Claim the arrows back while the focus is among them: they move the focus,
    // Space and Return still press the button.
    comicToolBar->installEventFilter(this);
    const QList<QWidget *> toolbarWidgets = comicToolBar->findChildren<QWidget *>();
    for (QWidget *widget : toolbarWidgets) {
        widget->installEventFilter(this);
    }

    // MacOSX app menus
#ifdef Q_OS_MACOS
    auto menuBar = this->menuBar();
    // about / preferences
    // TODO

    // file
    auto fileMenu = new QMenu(tr("File"));

    fileMenu->addAction(newInstanceAction);
    fileMenu->addSeparator();
    fileMenu->addAction(openAction);
    fileMenu->addAction(openLatestComicAction);
    fileMenu->addAction(showHistoryPanelAction);
    fileMenu->addAction(openPreviousComicInNewWindowAction);
    fileMenu->addAction(openNextComicInNewWindowAction);
    fileMenu->addAction(openRandomComicAction);
    fileMenu->addAction(openRandomComicInNewWindowAction);
    fileMenu->addAction(openFolderAction);
    fileMenu->addAction(openContainingFolderAction);
    fileMenu->addAction(locateInLibraryAction);
    fileMenu->addSeparator();
    fileMenu->addAction(saveImageAction);
    fileMenu->addAction(savedCopiesAction);
    fileMenu->addAction(extractPagesAction);
    fileMenu->addSeparator();
    fileMenu->addAction(deleteComicAction);
    fileMenu->addAction(permanentlyDeleteComicAction);
    fileMenu->addSeparator();

    auto recentmenu = new QMenu(tr("Open recent"));
    recentmenu->addActions(recentFilesActionList);
    recentmenu->addSeparator();
    recentmenu->addAction(clearRecentFilesAction);
    refreshRecentFilesActionList();
    fileMenu->addMenu(recentmenu);

    fileMenu->addSeparator();
    fileMenu->addAction(exitAction);

    auto editMenu = new QMenu(tr("Edit"));
    editMenu->addAction(leftRotationAction);
    editMenu->addAction(rightRotationAction);

    auto viewMenu = new QMenu(tr("View"));
    viewMenu->addAction(adjustHeightAction);
    viewMenu->addAction(adjustWidthAction);
    viewMenu->addAction(fitToPageAction);
    viewMenu->addAction(adjustToFullSizeAction);
    // compare: the tools of the side-by-side view, independent from the toolbars.
    viewMenu->addAction(showCompareToolsAction);
    viewMenu->addSeparator();
    viewMenu->addAction(increasePageZoomAction);
    viewMenu->addAction(decreasePageZoomAction);
    viewMenu->addAction(resetZoomAction);
    viewMenu->addAction(showZoomSliderlAction);
    viewMenu->addSeparator();
    viewMenu->addAction(doublePageAction);
    viewMenu->addAction(doubleMangaPageAction);
    viewMenu->addAction(spreadJoinAction);
    viewMenu->addAction(spreadRescanAction);
    viewMenu->addAction(spreadPanelAction);
    viewMenu->addAction(webtoonSlicingAction);
    viewMenu->addAction(rescanWebtoonAction);
    viewMenu->addAction(rotatePageAction);
    viewMenu->addAction(webtoonProcessingAction);
    viewMenu->addAction(webtoonSourceMapAction);
    viewMenu->addAction(unjoinAction);
    viewMenu->addAction(drawLineAction);
    viewMenu->addAction(webtoonUndoAction);
    viewMenu->addAction(webtoonRedoAction);
    viewMenu->addAction(backgroundAction);
    viewMenu->addAction(ocrNoteAction);
    viewMenu->addMenu(panelsMenu);
    viewMenu->addAction(continuousScrollAction);
    viewMenu->addSeparator();
    viewMenu->addAction(showMagnifyingGlassAction);

    auto goMenu = new QMenu(tr("Go"));
    goMenu->addAction(goToPageOnTheLeftAction);
    goMenu->addAction(goToPageOnTheRightAction);
    goMenu->addAction(goToPageAction);
    goMenu->addAction(webtoonGoToAction);
    goMenu->addSeparator();
    // compare: two comics side by side, the page keys following the marked pages
    goMenu->addAction(compareMarkAction);
    goMenu->addAction(compareLinkAction);
    goMenu->addAction(compareSwapAction);
    goMenu->addAction(compareExitAction);
    goMenu->addSeparator();
    goMenu->addAction(setBookmarkAction);
    goMenu->addAction(showBookmarksAction);

    auto windowMenu = new QMenu(tr("Window"));
    windowMenu->addAction(optionsAction); // this action goes to MacOS's Preference menu by Qt
    windowMenu->addAction(showShorcutsAction);
    windowMenu->addAction(showFlowAction);
    windowMenu->addAction(showInfoAction);
    windowMenu->addAction(showDictionaryAction);

    auto helpMenu = new QMenu(tr("Help"));
    helpMenu->addAction(helpAboutAction);

    menuBar->addMenu(fileMenu);
    menuBar->addMenu(editMenu);
    menuBar->addMenu(viewMenu);
    menuBar->addMenu(goMenu);
    menuBar->addMenu(windowMenu);
    menuBar->addMenu(helpMenu);

    // tool bar
    // QMenu * toolbarMenu = new QMenu(tr("Toolbar"));
    // toolbarMenu->addAction();
    // TODO

    // menu->addMenu(toolbarMenu);

    // attach toolbar

    comicToolBar->attachToWindow(this);

#endif
}

// compare: everything a pane needs to be a reader of its own, applied the same way to both.
// A pane used to be created on the first comparison and only got the page keys, which is why
// the right one had no page menu at all.
void MainWindowViewer::setupPane(Viewer *pane)
{
    if (pane == nullptr)
        return;

    addPaneActions(pane);
    // The keys of the webtoon tools belong to the window; a pane created later
    // (the right one of a comparison) gets the current ones when it is set up.
    pane->setWebtoonKeyHints(webtoonKeyHints());
    // page-edit: the split key is scoped to the pane, not to the window, so the
    // page number box keeps its own Insert. It is not one of the menu entries:
    // the segment list already offers Split, and the pane's own action table is
    // what makes a shortcut fire outside macOS.
    pane->addAction(cutSplitRowAction);
    updateContextMenuPolicy();

    // The menu is built on demand: the comparison adds an entry the plain action list cannot
    // carry, because it belongs to the pane the click landed on.
    connect(pane, &QWidget::customContextMenuRequested, this, [this, pane](const QPoint &pos) {
        QMenu *menu = buildPaneContextMenu(pane);
        if (menu != nullptr)
            menu->popup(pane->mapToGlobal(pos));
    });
    // The manual cut's overlays cover the page, so their own right click is the
    // one that has to reach this menu. They report the row under the pointer and
    // the window builds the same page menu there, with the session's commands.
    connect(pane, &Viewer::webtoonCutContextMenuRequested, this,
            [this, pane](const Webtoon::MenuContext &context, const QPoint &globalPos) {
                QMenu *menu = buildPaneContextMenu(pane, &context);
                if (menu != nullptr)
                    menu->popup(globalPos);
            });
}

void MainWindowViewer::addPaneActions(Viewer *pane)
{
    pane->addAction(openAction);
    pane->addAction(openFolderAction);
    pane->addAction(openContainingFolderAction);
    // locate-in-library: right below the folder entry, where the reader asks where the
    // comic is; this one answers with the library window.
    pane->addAction(locateInLibraryAction);
    pane->addAction(saveImageAction);
    pane->addAction(savedCopiesAction);
    pane->addAction(extractPagesAction);
    pane->addAction(openComicOnTheLeftAction);
    pane->addAction(openComicOnTheRightAction);
    pane->addAction(openPreviousComicInNewWindowAction);
    pane->addAction(openNextComicInNewWindowAction);
    YACReader::addSperator(pane);
    pane->addAction(openRandomComicAction);
    pane->addAction(openRandomComicInNewWindowAction);
    YACReader::addSperator(pane);
    pane->addAction(deleteComicAction);
    pane->addAction(permanentlyDeleteComicAction);
    pane->addAction(markPageAction);
    YACReader::addSperator(pane);

    pane->addAction(goToPageOnTheLeftAction);
    pane->addAction(goToPageOnTheRightAction);
    pane->addAction(goToPageAction);
    pane->addAction(webtoonGoToAction);
    YACReader::addSperator(pane);
    // compare: the window has no menu bar outside macOS, so the page's own menu is what
    // associates these actions with the window and makes their shortcuts fire.
    pane->addAction(compareMarkAction);
    pane->addAction(compareLinkAction);
    pane->addAction(compareSwapAction);
    pane->addAction(compareExitAction);
    YACReader::addSperator(pane);
    // page-edit: the mode itself, so the right-click menu offers it next to the
    // compare tools.
    pane->addAction(markModeAction);
    pane->addAction(markInAction);
    pane->addAction(markOutAction);
    pane->addAction(markInArrowAction);
    pane->addAction(markOutArrowAction);
    pane->addAction(previewCutAction);
    pane->addAction(adjustHeightAction);
    pane->addAction(adjustWidthAction);
    pane->addAction(adjustToFullSizeAction);
    pane->addAction(fitToPageAction);
    pane->addAction(continuousScrollAction);
    YACReader::addSperator(pane);
    pane->addAction(leftRotationAction);
    pane->addAction(rightRotationAction);
    pane->addAction(doublePageAction);
    pane->addAction(doubleMangaPageAction);
    pane->addAction(spreadJoinAction);
    pane->addAction(spreadPanelAction);
    pane->addAction(webtoonSlicingAction);
    pane->addAction(rescanWebtoonAction);
    pane->addAction(rotatePageAction);
    pane->addAction(webtoonProcessingAction);
    pane->addAction(webtoonSourceMapAction);
    pane->addAction(unjoinAction);
    pane->addAction(drawLineAction);
    pane->addAction(webtoonUndoAction);
    pane->addAction(webtoonRedoAction);
    pane->addAction(backgroundAction);
    YACReader::addSperator(pane);

    pane->addAction(showMagnifyingGlassAction);
    pane->addAction(increasePageZoomAction);
    pane->addAction(decreasePageZoomAction);
    pane->addAction(resetZoomAction);
    pane->addAction(showZoomSliderlAction);
    YACReader::addSperator(pane);

    pane->addAction(setBookmarkAction);
    pane->addAction(showBookmarksAction);
    YACReader::addSperator(pane);

    pane->addAction(showDictionaryAction);
    pane->addAction(showFlowAction);
    pane->addAction(showInfoAction);
    pane->addAction(ocrCaptureAction);
    pane->addAction(ocrNoteAction);
    YACReader::addSperator(pane);

    pane->addAction(showHistoryPanelAction);
    YACReader::addSperator(pane);

    pane->addAction(toggleFullScreenAction);
    pane->addAction(toggleToolBarsAction);
    YACReader::addSperator(pane);

    pane->addAction(showShorcutsAction);
    pane->addAction(showEditShortcutsAction);
    pane->addAction(optionsAction);
    pane->addAction(helpAboutAction);
    YACReader::addSperator(pane);

    pane->addAction(closeAction);
}

// compare: the right pane and everything that only makes sense while two comics are on
// screen. It is built once with the window and hidden until the comparison starts.
void MainWindowViewer::setupComparePane()
{
    compareRightViewer = new Viewer(compareSplitter);
    compareRightViewer->setObjectName(QStringLiteral("compareRightViewer"));
    compareRightViewer->setFocusPolicy(Qt::StrongFocus);
    auto *rightDialogueProvider = new Ocr::NoteProvider(
            ocrService,
            [this](int page) { return compareRightViewer->webtoonSourcePageImage(page); },
            compareRightViewer);
    compareRightViewer->setDialogueProvider(rightDialogueProvider);
    connect(compareRightViewer, &Viewer::pageTransformsChanged, this,
            [this] { savePageTransformsFor(compareRightViewer); });
    // A programmatic setSizes(), such as the 1:1 of a swap, moves the divider without a drag:
    // the pane's own resize is what reports it to the shared title.
    compareRightViewer->installEventFilter(this);
    compareSplitter->addWidget(compareRightViewer);
    compareSplitter->setStretchFactor(0, 1);
    compareSplitter->setStretchFactor(1, 1);
    compareRightViewer->hide();

    compareLeftOverlay = new Compare::ComparePaneOverlay(viewer, Compare::Side::Left);
    compareRightOverlay = new Compare::ComparePaneOverlay(compareRightViewer, Compare::Side::Right);
    // compare: the frame of the pair is a window child, because a same-comic frame has to cross
    // the divider; its geometry is kept over the splitter so it never covers the side panel.
    compareFrameOverlay = new Compare::CompareFrameOverlay(this);
    compareFrameOverlay->setObjectName(QStringLiteral("comparePageFrame"));
    connect(compareLeftOverlay, &Compare::ComparePaneOverlay::activateRequested, this, [this] {
        setCompareActiveSide(Compare::Side::Left);
    });
    connect(compareRightOverlay, &Compare::ComparePaneOverlay::activateRequested, this, [this] {
        setCompareActiveSide(Compare::Side::Right);
    });
    // A click on the overlay of a pane also gives that pane the focus, because the overlay is
    // part of it. That is not a request for the keyboard: the rings and the page mark belong to
    // the page, not to the pane that drives. The focus goes back to the pane the bulb marks as
    // soon as the click has done its work, so the panel keys and the widget-scoped Delete always
    // agree with the bulb.
    const auto keepTheKeyboardOnTheActivePane = [this] {
        if (!isComparing())
            return;
        if (Viewer *pane = activeViewer(); pane != nullptr)
            pane->setFocus(Qt::OtherFocusReason);
    };

    // The two rings of the pane that is not controlled are the link switch: they go through
    // the action so Shift+L, the toolbar button and the link icon all say the same thing.
    const auto toggleLinkFromOverlay = [this, keepTheKeyboardOnTheActivePane] {
        compareLinkAction->toggle();
        keepTheKeyboardOnTheActivePane();
    };
    connect(compareLeftOverlay, &Compare::ComparePaneOverlay::linkToggleRequested, this, toggleLinkFromOverlay);
    connect(compareRightOverlay, &Compare::ComparePaneOverlay::linkToggleRequested, this, toggleLinkFromOverlay);

    // The picture under the bulb marks the page of its own pane, as `1` and `2` do: the pane
    // decides which page, so the left picture is always the left key whatever book is on that
    // side.
    connect(compareLeftOverlay, &Compare::ComparePaneOverlay::deleteMarkRequested, this, [this, keepTheKeyboardOnTheActivePane] {
        applyDuplMark(Compare::Dupl::MarkAction::DeleteLeft);
        keepTheKeyboardOnTheActivePane();
    });
    connect(compareRightOverlay, &Compare::ComparePaneOverlay::deleteMarkRequested, this, [this, keepTheKeyboardOnTheActivePane] {
        applyDuplMark(Compare::Dupl::MarkAction::DeleteRight);
        keepTheKeyboardOnTheActivePane();
    });

    // compare-dupl: the red boxes are drawn over each page, not into it: one overlay per pane,
    // a child of the label that holds the page, so scrolling and zooming carry them along.
    duplLeftOverlay = new Compare::Dupl::Overlay(viewer->pageWidget());
    duplLeftOverlay->setObjectName(QStringLiteral("duplLeftOverlay"));
    duplRightOverlay = new Compare::Dupl::Overlay(compareRightViewer->pageWidget());
    duplRightOverlay->setObjectName(QStringLiteral("duplRightOverlay"));
    duplAnalyzer = new Compare::Dupl::Analyzer(this);
    connect(duplAnalyzer, &Compare::Dupl::Analyzer::finished, this, [this] {
        // A run that was stopped on purpose only says so; the window already forgot about it.
        const Compare::Dupl::AnalysisResult &result = duplAnalyzer->result();
        if (result.cancelled)
            return;

        // The window may have changed books after the run finished but before this delivery
        // reached the event loop. The pairs belong to the books of the run, never to the pair
        // on screen now: the merge writes from the session, and a wrong pair can delete files.
        if (result.leftPath.isEmpty() || result.rightPath.isEmpty() ||
            !duplSession.namesBothBooks(result.leftPath, result.rightPath)) {
            if (duplPanelSection != nullptr)
                duplPanelSection->setRunning(false);
            return;
        }

        duplResult = result;
        // The pairs belong to the two books of the run, not to the panes: they go into the
        // session, which is what the strip, the boxes and the marks read from now on.
        duplSession.setRows(duplResult.set.matches, duplResult.settings, duplResult.skippedPages);
        duplSession.setStale(!Compare::Dupl::sameDetection(duplResult.settings, duplSettings));
        if (duplPanelSection != nullptr) {
            duplPanelSection->setRunning(false);
            updateDuplPanelRows();
        }
        saveDuplSession();
        updateDuplDifferences();
        updateSaveActionState();

        // A run that came from the library is also the one that moves the panes to its first
        // pair. A run the user asked for leaves them where they are.
        if (duplLibraryAutoJump)
            jumpToFirstDuplPair();
    });
    // The page number changes before the page is decoded, and the boxes belong to the image
    // that is on screen: they are redrawn when a pane says its page is there.
    for (Viewer *pane : { viewer, compareRightViewer }) {
        connect(pane, &Viewer::pageAvailable, this, [this](bool available) {
            if (available)
                updateDuplDifferences();
            // A page that went away has no rectangle: the frame has to be
            // cleared, not left on the placeholder.
            placeCompareFrames();
        });
        // A zoom or a scroll moves the page under the frame without turning it; the frame
        // follows the page instead of the pane.
        connect(pane, &Viewer::zoomUpdated, this, [this](int) { placeCompareFrames(); });
        connect(pane->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int) { placeCompareFrames(); });
        connect(pane->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this](int) { placeCompareFrames(); });
    }

    // compare-dupl: the run and the section of the floating strip.
    connect(compareDuplAnalyzeAction, &QAction::triggered, this, [this] {
        // A run the reader asks for leaves the panes where they are, even when it replaces
        // the one the library started.
        duplLibraryAutoJump = false;
        startDuplAnalysis(true);
    });
    connect(duplPanelSection, &Compare::Dupl::PanelSection::settingsChanged, this,
            &MainWindowViewer::applyDuplSettings);
    connect(duplPanelSection, &Compare::Dupl::PanelSection::compareKeysChanged, this,
            &MainWindowViewer::setCompareKeysLayout);
    connect(duplPanelSection, &Compare::Dupl::PanelSection::autoAnalyseChanged, this,
            &MainWindowViewer::setDuplAutoAnalyseFromLibrary);
    duplPanelSection->setAnalyzeAction(compareDuplAnalyzeAction);
    connect(duplAnalyzer, &Compare::Dupl::Analyzer::progressed, this, [this](int decoded, int totalPages) {
        if (duplPanelSection != nullptr)
            duplPanelSection->setProgress(decoded, totalPages);
    });
    connect(duplResultsView, &Compare::Dupl::ResultsView::pairChosen, this, [this](int leftPage, int rightPage) {
        if (compareController == nullptr)
            return;

        // A row of the results moves the panes: from now on the user is browsing that pair,
        // not sitting at their own page, and the own page stays where they left it.
        const bool leftIsA = duplLeftIsBookA();
        duplBrowsedPageA = leftIsA ? leftPage : rightPage;
        duplBrowsedPageB = leftIsA ? rightPage : leftPage;
        duplSession.setBrowsing(true);
        compareController->showPair(leftPage, rightPage);
    });
    // The button above the table is the way out of a pair, not another pair: the
    // pages on screen become the reader's own before the panes move, so the
    // refresh records them as such and no row stays chosen.
    connect(duplResultsView, &Compare::Dupl::ResultsView::ownPageChosen, this,
            [this](int leftPage, int rightPage) {
                if (compareController == nullptr)
                    return;

                duplSession.setBrowsing(false);
                duplBrowsedPageA = -1;
                duplBrowsedPageB = -1;
                compareController->showPair(leftPage, rightPage);
            });
    // The chosen row is what the mark tiles describe: the same page pair the panes show.
    connect(duplResultsView, &Compare::Dupl::ResultsView::selectionChanged, this,
            [this](int) { updateDuplMarkStates(); });
    connect(duplPanelSection, &Compare::Dupl::PanelSection::cancelRequested, this, &MainWindowViewer::cancelDuplAnalysis);
    connect(duplPanelSection, &Compare::Dupl::PanelSection::markRequested, this, &MainWindowViewer::applyDuplMark);
    connect(duplPanelSection, &Compare::Dupl::PanelSection::undoRequested, this, &MainWindowViewer::undoDuplMark);
    connect(duplPanelSection, &Compare::Dupl::PanelSection::redoRequested, this, &MainWindowViewer::redoDuplMark);
    connect(duplPanelSection, &Compare::Dupl::PanelSection::exportRequested, this, &MainWindowViewer::showDuplExport);
    connect(duplPanelSection, &Compare::Dupl::PanelSection::exportLocationRequested, this,
            &MainWindowViewer::showDuplExportLocation);

    compareController = new Compare::CompareController(viewer, compareRightViewer, this);
    connect(compareController, &Compare::CompareController::stateChanged, this, &MainWindowViewer::updateCompareTools);
    connect(compareController, &Compare::CompareController::activeSideChanged, this, &MainWindowViewer::updateCompareTools);
    // Page turns arrive through the controller, so this is also where the bookmark switch of
    // the pane that has the keyboard is refreshed.
    connect(compareController, &Compare::CompareController::stateChanged, this, &MainWindowViewer::syncPaneActionState);
    connect(compareController, &Compare::CompareController::activeSideChanged, this, &MainWindowViewer::syncPaneActionState);
    // The keys that move through the list belong to the pane with the keyboard: a click or a
    // wheel that changes the pane has to refresh their enabled state too.
    connect(compareController, &Compare::CompareController::activeSideChanged, this, &MainWindowViewer::updateCompareActions);
    connect(compareController, &Compare::CompareController::linkChanged, compareLinkAction, &QAction::setChecked);

    // The right pane is a second reader; its magnifier and its end-of-comic signals belong to
    // it, not to the window's left pane. The loupe itself is shared: both panes show it.
    connect(compareRightViewer, &Viewer::magnifyingGlassVisibilityChanged, this, [this](bool) {
        updateMagnifyingGlassAction();
    });
    connect(compareRightViewer, &Viewer::magnifyingGlassMoved, this, [this](const QPoint &point) {
        mirrorMagnifyingGlass(compareRightViewer, point);
    });
    connect(compareRightViewer, &Viewer::comicLoaded, this, [this] {
        updateCompareOverlays();
        // The pane-scoped actions belong to whichever pane has the keyboard.
        syncPaneActionState();
        // A loupe that was already open follows the comic that has just finished loading.
        if (isComparing()) {
            if (viewer->magnifyingGlassIsVisible())
                mirrorMagnifyingGlass(viewer, viewer->magnifyingGlassPoint());
            else if (compareRightViewer->magnifyingGlassIsVisible())
                mirrorMagnifyingGlass(compareRightViewer, compareRightViewer->magnifyingGlassPoint());
        }
    });
    connect(compareRightViewer, &Viewer::pageAvailable, this, [this](bool) { syncPaneActionState(); });
    connect(compareRightViewer, &Viewer::pageIsBookmark, this, [this](bool) { syncPaneActionState(); });
    connect(compareRightViewer, &Viewer::openNextComic, this, &MainWindowViewer::openNextComic);
    connect(compareRightViewer, &Viewer::openPreviousComic, this, &MainWindowViewer::openPreviousComic);

    setupPane(compareRightViewer);
}

void MainWindowViewer::refreshRecentFilesActionList()
{
    QStringList recentFilePaths = Configuration::getConfiguration().openRecentList();

    // TODO: Replace limit with something configurable
    int iteration = (recentFilePaths.size() < Configuration::getConfiguration().getOpenRecentSize())
            ? recentFilePaths.size()
            : Configuration::getConfiguration().getOpenRecentSize();
    for (int i = 0; i < iteration; i++) {
        QString strippedName = QFileInfo(recentFilePaths.at(i)).fileName();
        recentFilesActionList.at(i)->setText(strippedName);
        recentFilesActionList.at(i)->setData(recentFilePaths.at(i));
        recentFilesActionList.at(i)->setVisible(true);
    }

    for (int i = iteration; i < Configuration::getConfiguration().getOpenRecentSize(); i++) {
        recentFilesActionList.at(i)->setVisible(false);
    }
}

void MainWindowViewer::clearRecentFiles()
{
    Configuration::getConfiguration().clearOpenRecentList();
    refreshRecentFilesActionList();
}

void MainWindowViewer::openRecent()
{
    auto action = qobject_cast<QAction *>(sender());

    openComicFromRecentAction(action);
}

void MainWindowViewer::openLatestComic()
{
    const auto last = Configuration::getConfiguration().lastComic();
    const QFileInfo file(last.path);

    if (!last.path.isEmpty() && file.exists()) {
        // A comic of a library is asked for again with that library and the list it was
        // being read with, so the previous and next keys still work; without the library it
        // is still a file that can be opened on its own.
        if (last.comicId > 0 && last.libraryId > 0 && libraryIsRunning()) {
            open(last.path, last.comicId, last.libraryId, last.source);
            return;
        }

        if (file.isDir()) {
            openFolderFromPath(last.path);
            return;
        }

        openComicFromPath(last.path);
        return;
    }

    // No record to use: the recent files list is the fallback, and an entry whose file is
    // gone is skipped instead of being reported as a comic that cannot be opened.
    for (auto *action : std::as_const(recentFilesActionList)) {
        if (QFileInfo(action->data().toString()).exists()) {
            openComicFromRecentAction(action);
            return;
        }
    }

    QMessageBox::information(this, tr("Open latest comic"),
                             last.path.isEmpty()
                                     ? tr("Open a comic once and it can be opened again from here.")
                                     : tr("The comic that was open last is not there any more."));
}

void MainWindowViewer::rememberCurrentComic()
{
    Configuration::LastComic last;
    last.path = currentComicPath;

    if (isClient) {
        // the library, the comic and the list it is read with, so the same window can be
        // opened again later
        last.libraryId = currentLibraryId();
        last.comicId = currentComicDB.file.id.value();
        last.source = source;
    }

    Configuration::getConfiguration().setLastComic(last);
}

void MainWindowViewer::openComicFromRecentAction(QAction *action)
{
    if (action == nullptr) {
        return;
    }

    QFileInfo info1(action->data().toString());
    if (info1.exists()) {
        if (info1.isFile()) {
            openComicFromPath(action->data().toString());
        } else if (info1.isDir()) {
            openFolderFromPath(action->data().toString());
        }
    } else {
        // these neighbours belong to the comic shown before, so the reset must not use them
        previousComicPath = nextComicPath = "";
        viewer->resetContent();
        viewer->showMessageErrorOpening();
    }
}

void MainWindowViewer::reloadOptions()
{
    updateContextMenuPolicy();
    viewer->updateConfig(settings);
    if (compareRightViewer != nullptr)
        compareRightViewer->updateConfig(settings);
    // ocr: the note lists the mouse mode and the shortcut, so it is rewritten
    // when the options that own them change.
    if (ocrPanel != nullptr) {
        ocrPanel->setCaptureNotes(ocrCaptureNotes());
    }

    // history: the side of the panel is an option, so it moves while it is open
    if (historyPanel != nullptr && historyPanel->isVisible())
        placeHistoryPanel();

    // page-edit: the cut rail is as wide as the page flow's thumbnails, so a
    // change of that size reaches it without reopening the mode.
    if (cutFlowPanel != nullptr)
        cutFlowPanel->refreshConfig();
}

void MainWindowViewer::restartApplication()
{
    // Start the same comic again, with the same order and the same library: without those
    // the reader would fall back to the folder of the file and lose the unified siblings.
    QStringList arguments;
    if (!currentComicPath.isEmpty())
        arguments << currentComicPath;

    if (isClient) {
        // The current comic can be a sibling from another library than the one the viewer
        // was started with.
        const auto currentLibraryId = siblingComics.isEmpty() ? libraryId : siblingLibraryId(currentSiblingIndex);
        arguments << QStringLiteral("--comicId=%1").arg(currentComicDB.file.id.value())
                  << QStringLiteral("--libraryId=%1").arg(currentLibraryId);

        switch (source.source) {
        case OpenComicSource::ReadingList:
            arguments << QStringLiteral("--readingListId=%1").arg(source.sourceId);
            if (source.entryId != 0)
                arguments << QStringLiteral("--readingListEntryId=%1").arg(source.entryId);
            break;
        case OpenComicSource::Unified:
            arguments << QStringLiteral("--unifiedOrder");
            break;
        case OpenComicSource::UnifiedSearch:
            arguments << QStringLiteral("--unifiedSearchOrder");
            break;
        case OpenComicSource::Trash:
            arguments << QStringLiteral("--trashOrder");
            break;
        case OpenComicSource::History:
            arguments << QStringLiteral("--historyOrder");
            if (source.historyOffset != 0)
                arguments << QStringLiteral("--historyOffset=%1").arg(source.historyOffset);
            if (source.historyEveryLibrary)
                arguments << QStringLiteral("--historyEveryLibrary");
            break;
        case OpenComicSource::Folder:
            break;
        }
    }

    // The restart starts a second process that reads the progress back from the library,
    // so the page on screen has to be sent first: the `closeEvent` that normally does it
    // runs after this function has already asked the application to quit.
    if (isClient)
        sendComic();

    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments, QCoreApplication::applicationDirPath())) {
        QMessageBox::warning(this, tr("Restart"), tr("YACReader could not be started again."));
        // Nothing has been torn down: the comic and the window stay as they are.
        return;
    }

    qApp->quit();
}

void MainWindowViewer::updateContextMenuPolicy()
{
    // Both panes carry the same actions, so both menus are the same. The right pane used to be
    // left with Qt's default policy, which is why right-clicking it showed nothing.
    const Qt::ContextMenuPolicy policy = Configuration::getConfiguration().getMouseMode() == LeftRightNavigation
            ? Qt::NoContextMenu
            : Qt::CustomContextMenu;

    for (Viewer *pane : { viewer, compareRightViewer }) {
        if (pane != nullptr)
            pane->setContextMenuPolicy(policy);
    }
}

namespace {

// A separator is only worth adding between two blocks, never at the top or next
// to another one. The empty tail of a group is stripped when it is finished.
void addMenuSeparator(QMenu *menu)
{
    if (!menu->isEmpty() && !menu->actions().last()->isSeparator()) {
        menu->addSeparator();
    }
}

// The first level of a mode is a short, explicit list. An entry that exists but
// cannot run now keeps its place and goes grey; an entry the state hides is not
// in the list at all.
void addPageMenuAction(QMenu *menu, QAction *action)
{
    if (action != nullptr && action->isVisible() && !action->isSeparator()) {
        menu->addAction(action);
    }
}

} // namespace

MainWindowViewer::PageMenuState MainWindowViewer::pageMenuState(Viewer *pane) const
{
    PageMenuState state;
    if (pane == nullptr) {
        return state;
    }
    state.loaded = pane->numPages() > 0;
    state.webtoonBook = pane->isWebtoonComic();
    state.sliced = pane->isWebtoonSlicingActive();
    state.processing = pane->isWebtoonProcessing();
    state.manualCut = pane->isWebtoonLineCutActive();
    state.markMode = pane->isMarkMode();
    state.ocrMode = pane->isOcrMode();
    state.comparing = isComparing();
    return state;
}

MainWindowViewer::PageMenuMode MainWindowViewer::pageMenuMode(const PageMenuState &state) const
{
    // One mode owns the pointer, so one mode owns the menu. The manual cut is the
    // narrowest surface and comes first; cut mode, the comparison and OCR are
    // mutually exclusive with it and with each other. OCR may sit over a strip,
    // and then capture is what the pointer is for, so it wins over the strip.
    if (state.manualCut) {
        return PageMenuMode::ManualCut;
    }
    if (state.markMode) {
        return PageMenuMode::CutMode;
    }
    if (state.comparing) {
        return PageMenuMode::Compare;
    }
    if (state.ocrMode) {
        return PageMenuMode::OcrCapture;
    }
    if (state.sliced || state.processing) {
        return PageMenuMode::WebtoonBrowse;
    }
    return PageMenuMode::Reading;
}

MainWindowViewer::MenuGroup MainWindowViewer::menuGroupOf(QAction *action) const
{
    if (action == nullptr) {
        return MenuGroup::Generic;
    }

    // The page plan: the way in and the preview. A sliced webtoon shows virtual
    // pages the plan cannot name, so the plan is not offered while it is cut.
    if (action == markModeAction || action == previewCutAction) {
        return MenuGroup::PagePlan;
    }
    if (action == markInAction || action == markOutAction || action == markInArrowAction ||
        action == markOutArrowAction || action == markPageAction) {
        return MenuGroup::Plan;
    }

    // The page itself: navigation, fit, zoom, the turn and the cut switches.
    if (action == goToPageAction || action == goToPageOnTheLeftAction ||
        action == goToPageOnTheRightAction || action == webtoonGoToAction ||
        action == adjustHeightAction || action == adjustWidthAction ||
        action == adjustToFullSizeAction || action == fitToPageAction ||
        action == continuousScrollAction || action == leftRotationAction ||
        action == rightRotationAction || action == rotatePageAction ||
        action == doublePageAction || action == doubleMangaPageAction ||
        action == spreadJoinAction || action == spreadPanelAction ||
        action == showMagnifyingGlassAction || action == increasePageZoomAction ||
        action == decreasePageZoomAction || action == resetZoomAction ||
        action == showZoomSliderlAction || action == savedCopiesAction ||
        action == webtoonSlicingAction || action == rescanWebtoonAction) {
        return MenuGroup::Reading;
    }

    // The webtoon modes: the processing switch stays reachable even when the
    // slicing switch is off, because it is what turns the strip on for the book.
    if (action == webtoonProcessingAction) {
        return MenuGroup::WebtoonBook;
    }

    // The commands of the strip on screen: the line editor, the joins, the
    // layer's history, the source map and the background.
    if (action == drawLineAction || action == unjoinAction ||
        action == webtoonUndoAction || action == webtoonRedoAction ||
        action == webtoonSourceMapAction || action == backgroundAction) {
        return MenuGroup::WebtoonView;
    }

    if (action == compareMarkAction || action == compareLinkAction ||
        action == compareSwapAction || action == compareExitAction) {
        return MenuGroup::Compare;
    }

    // The book itself: the file commands and the comics next to it. A mode keeps
    // them one level down under `File`, so `Open…` does not sit among its verbs.
    if (action == openAction || action == openFolderAction || action == openContainingFolderAction ||
        action == locateInLibraryAction ||
        action == saveImageAction || action == extractPagesAction ||
        action == openComicOnTheLeftAction || action == openComicOnTheRightAction ||
        action == openPreviousComicInNewWindowAction || action == openNextComicInNewWindowAction ||
        action == openRandomComicAction || action == openRandomComicInNewWindowAction ||
        action == deleteComicAction || action == permanentlyDeleteComicAction) {
        return MenuGroup::File;
    }

    // Tools, bookmarks, the window and help: no comic and no mode owns them. In
    // a mode they are the rare commands of the `More` submenu.
    return MenuGroup::Generic;
}

bool MainWindowViewer::readingMenuShows(MenuGroup group, const PageMenuState &state) const
{
    switch (group) {
    case MenuGroup::File:
        return true;
    case MenuGroup::Generic:
        return true;
    case MenuGroup::Reading:
        return state.loaded && !state.manualCut;
    case MenuGroup::PagePlan:
        return state.loaded && !state.sliced && !state.manualCut;
    case MenuGroup::Plan:
        return false;
    case MenuGroup::WebtoonBook:
        return state.webtoonBook && !state.manualCut;
    case MenuGroup::WebtoonView:
        return false;
    case MenuGroup::Compare:
        return false;
    }
    return false;
}

QMenu *MainWindowViewer::buildPaneContextMenu(Viewer *pane, const Webtoon::MenuContext *context)
{
    if (pane == nullptr)
        return nullptr;

    const PageMenuState state = pageMenuState(pane);
    auto *menu = new QMenu(pane);
    menu->setObjectName(QStringLiteral("pageContextMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    // Qt shows the key of a menu entry in the context menu unless the application
    // sets AA_DontShowShortcutsInContextMenus, and this reader does not: no extra
    // flag is needed for an action to spell its key out here.
    switch (pageMenuMode(state)) {
    case PageMenuMode::Reading:
        addReadingEntries(menu, pane, state);
        break;
    case PageMenuMode::CutMode:
        addCutModeEntries(menu, pane);
        break;
    case PageMenuMode::WebtoonBrowse:
        addWebtoonBrowseEntries(menu, pane);
        break;
    case PageMenuMode::ManualCut:
        addSessionBlock(menu, pane, context);
        addRareSubmenus(menu, pane, { }, false, true);
        break;
    case PageMenuMode::Compare:
        addCompareEntries(menu, pane);
        break;
    case PageMenuMode::OcrCapture:
        addOcrEntries(menu, pane);
        break;
    }

    while (!menu->isEmpty() && menu->actions().last()->isSeparator()) {
        menu->removeAction(menu->actions().last());
    }
    if (menu->isEmpty()) {
        delete menu;
        return nullptr;
    }
    return menu;
}

void MainWindowViewer::addReadingEntries(QMenu *menu, Viewer *pane, const PageMenuState &state)
{
    // The one mode that keeps the pane's whole list, in the order the pane
    // registers it. The state hides the commands of a mode the reader is not in.
    QList<QAction *> paneActions = pane->actions();
    paneActions.removeAll(cutSplitRowAction);
    for (QAction *action : std::as_const(paneActions)) {
        if (action == nullptr || !readingMenuShows(menuGroupOf(action), state)) {
            continue;
        }
        if (!action->isVisible()) {
            continue;
        }
        if (action->isSeparator()) {
            addMenuSeparator(menu);
            continue;
        }
        menu->addAction(action);
    }
}

void MainWindowViewer::addCutModeEntries(QMenu *menu, Viewer *pane)
{
    // Cut mode: the plan, its history and the way from one page or segment to the
    // next. The preview belongs to the browsing state (the rail's Preview leaves
    // the mode first), and the split lives in the segment panel and its key.
    addPageMenuAction(menu, markModeAction);
    addPageMenuAction(menu, markInAction);
    addPageMenuAction(menu, markOutAction);
    addPageMenuAction(menu, markPageAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, cutPrevSegmentAction);
    addPageMenuAction(menu, cutNextSegmentAction);
    addPageMenuAction(menu, cutSegmentStartAction);
    addPageMenuAction(menu, cutSegmentEndAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, cutUndoAction);
    addPageMenuAction(menu, cutRedoAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, goToPageOnTheLeftAction);
    addPageMenuAction(menu, goToPageOnTheRightAction);
    addPageMenuAction(menu, goToPageAction);
    addRareSubmenus(menu, pane, { }, false, true);
}

void MainWindowViewer::addWebtoonBrowseEntries(QMenu *menu, Viewer *pane)
{
    // The strip: `Manual cut` first, because a right click on a strip usually
    // starts one; then the joins, the layer's history, the processing surfaces
    // and the page itself. Turning the strip off is the way back to the normal
    // list, so it stays on the first level.
    addPageMenuAction(menu, drawLineAction);
    addMenuSeparator(menu);
    addJoinVerbs(menu, pane);
    addPageMenuAction(menu, unjoinAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, webtoonUndoAction);
    addPageMenuAction(menu, webtoonRedoAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, webtoonProcessingAction);
    addPageMenuAction(menu, webtoonSourceMapAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, goToPageOnTheLeftAction);
    addPageMenuAction(menu, goToPageOnTheRightAction);
    addPageMenuAction(menu, webtoonGoToAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, adjustWidthAction);
    addPageMenuAction(menu, adjustHeightAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, webtoonSlicingAction);
    addRareSubmenus(menu, pane,
                    { backgroundAction,
                      rescanWebtoonAction,
                      rotatePageAction,
                      fitToPageAction,
                      adjustToFullSizeAction,
                      increasePageZoomAction,
                      decreasePageZoomAction,
                      resetZoomAction,
                      savedCopiesAction },
                    true, true);
}

void MainWindowViewer::addCompareEntries(QMenu *menu, Viewer *pane)
{
    // The comparison's own verbs, in one block, then the keyboard hand-over that
    // belongs to the pane the menu was opened on.
    addPageMenuAction(menu, showCompareToolsAction);

    // The marks of the page and the book under the pointer. They target the pane the menu was
    // opened on, not the pane that happens to have the keyboard.
    Compare::Dupl::Book markedBook = Compare::Dupl::Book::A;
    int markedPage = -1;
    if (duplPaneTarget(pane, markedBook, markedPage)) {
        const Compare::Dupl::PageRef markedRef { markedBook, markedPage };
        addMenuSeparator(menu);

        QAction *wholeSave = menu->addAction(tr("Mark the whole comic to keep"));
        wholeSave->setObjectName(QStringLiteral("duplPageMarkWholeSaved"));
        wholeSave->setCheckable(true);
        wholeSave->setChecked(duplBookFullySaved(markedBook));
        connect(wholeSave, &QAction::triggered, this, [this, markedBook] {
            applyDuplWholeBookMark({ markedBook }, true);
        });

        QAction *pageSave = menu->addAction(tr("Mark this page to keep"));
        pageSave->setObjectName(QStringLiteral("duplPageMarkSaved"));
        pageSave->setCheckable(true);
        pageSave->setChecked(duplSession.isSaved(markedRef));
        connect(pageSave, &QAction::triggered, this, [this, markedRef] {
            applyDuplPageMark(markedRef, true);
        });

        QAction *pageDelete = menu->addAction(tr("Mark this page for deletion"));
        pageDelete->setObjectName(QStringLiteral("duplPageMarkDeleted"));
        pageDelete->setCheckable(true);
        pageDelete->setChecked(duplSession.isDeleted(markedRef));
        connect(pageDelete, &QAction::triggered, this, [this, markedRef] {
            applyDuplPageMark(markedRef, false);
        });
    }

    addMenuSeparator(menu);
    addPageMenuAction(menu, compareLinkAction);
    addPageMenuAction(menu, compareSwapAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, compareMarkAction);
    addPageMenuAction(menu, compareExitAction);
    addMenuSeparator(menu);
    QAction *giveKeyboard = menu->addAction(tr("Give the keyboard to this pane"));
    giveKeyboard->setObjectName(QStringLiteral("compareGiveKeyboard"));
    ShortcutsManager &shortcuts = ShortcutsManager::getShortcutsManager();
    giveKeyboard->setToolTip(
            tr("The keys go to this pane; %1 switches back to the other one")
                    .arg(shortcuts.getShortcut(COMPARE_MARK_ACTION_Y)));
    connect(giveKeyboard, &QAction::triggered, this, [this, pane] {
        switchCompareControlFromPane(pane);
    });
    addRareSubmenus(menu, pane, { }, false, false);
}

void MainWindowViewer::addOcrEntries(QMenu *menu, Viewer *pane)
{
    // Capture owns the pointer; the panel's close button and this entry are the
    // two ways out. The capture action itself is the way in, so it is not
    // repeated as a command that would silently close the panel.
    QAction *leave = menu->addAction(tr("Leave OCR capture"));
    leave->setObjectName(QStringLiteral("ocrLeaveCapture"));
    leave->setToolTip(tr("Close the capture panel and go back to reading"));
    connect(leave, &QAction::triggered, this, &MainWindowViewer::closeOcrPanel);
    addPageMenuAction(menu, ocrNoteAction);
    addMenuSeparator(menu);
    addPageMenuAction(menu, goToPageOnTheLeftAction);
    addPageMenuAction(menu, goToPageOnTheRightAction);
    addPageMenuAction(menu, goToPageAction);
    addRareSubmenus(menu, pane, { }, false, false);
}

void MainWindowViewer::addRareSubmenus(QMenu *menu, Viewer *pane, const QList<QAction *> &extra, bool includeOcr,
                                       bool includeFile)
{
    if (menu == nullptr || pane == nullptr) {
        return;
    }

    // The rare commands keep the pane's own order, separators included; a mode
    // only chooses which of them are not rare. `extra` is the mode's own rare
    // set and comes first; the generic block follows it.
    const QList<QAction *> paneActions = pane->actions();
    const auto fillFromPane = [&](QMenu *target, bool fileGroup, bool genericGroup, bool separateFirst) {
        bool pendingSeparator = separateFirst;
        bool any = false;
        for (QAction *action : paneActions) {
            if (action == nullptr) {
                continue;
            }
            if (action->isSeparator()) {
                if (any) {
                    pendingSeparator = true;
                }
                continue;
            }
            const MenuGroup group = menuGroupOf(action);
            if (!((fileGroup && group == MenuGroup::File) || (genericGroup && group == MenuGroup::Generic))) {
                continue;
            }
            if (!includeOcr && (action == ocrCaptureAction || action == ocrNoteAction)) {
                continue;
            }
            if (!action->isVisible()) {
                continue;
            }
            if (pendingSeparator && !target->isEmpty()) {
                addMenuSeparator(target);
            }
            pendingSeparator = false;
            target->addAction(action);
            any = true;
        }
        while (!target->isEmpty() && target->actions().last()->isSeparator()) {
            target->removeAction(target->actions().last());
        }
    };

    QMenu *file = nullptr;
    if (includeFile) {
        file = new QMenu(tr("File"), menu);
        file->setObjectName(QStringLiteral("pageContextFileMenu"));
        fillFromPane(file, true, false, false);
        if (file->isEmpty()) {
            delete file;
            file = nullptr;
        }
    }

    auto *more = new QMenu(tr("More"), menu);
    more->setObjectName(QStringLiteral("pageContextMoreMenu"));
    // The mode's own rare commands first, in the order the mode gave them.
    for (QAction *action : extra) {
        if (action == nullptr || action->isSeparator() || !action->isVisible()) {
            continue;
        }
        if (more->actions().contains(action)) {
            continue;
        }
        more->addAction(action);
    }
    // Then the generic block; a mode without a `File` door keeps the book
    // commands here, where the only submenu used to hold them.
    fillFromPane(more, !includeFile, true, !more->isEmpty());
    if (more->isEmpty()) {
        delete more;
        more = nullptr;
    }

    if (file != nullptr) {
        addMenuSeparator(menu);
        menu->addMenu(file);
    }
    if (more != nullptr) {
        if (file == nullptr) {
            addMenuSeparator(menu);
        }
        menu->addMenu(more);
    }
}

void MainWindowViewer::addSessionBlock(QMenu *menu, Viewer *pane, const Webtoon::MenuContext *context)
{
    // The manual cut's session. The action of the thing under the pointer comes
    // first: while drawing, the region's show/hide is the most used command.
    // Then the save block, then the session's history. Joining, turning and
    // previewing belong to the browsing state, not to the frozen page, so they
    // are not invented here.
    if (context != nullptr && (context->drawable || context->onCompressedBand || context->onRegion) &&
        (context->lineKind >= 0 || context->onCompressedBand || context->onRegion)) {
        addManualCutContext(menu, pane, *context);
        addMenuSeparator(menu);
    }

    QAction *saveExit = menu->addAction(tr("Save and exit"));
    saveExit->setObjectName(QStringLiteral("webtoonSessionSaveExit"));
    connect(saveExit, &QAction::triggered, pane, [pane] { pane->finishWebtoonLineCut(true); });

    QAction *save = menu->addAction(tr("Save and stay"));
    save->setObjectName(QStringLiteral("webtoonSessionSave"));
    save->setEnabled(pane->webtoonUserMarksDirty());
    connect(save, &QAction::triggered, pane, &Viewer::saveWebtoonUserMarks);

    QAction *discard = menu->addAction(tr("Discard"));
    discard->setObjectName(QStringLiteral("webtoonSessionDiscard"));
    connect(discard, &QAction::triggered, pane, &Viewer::cancelWebtoonLineCut);

    if ((webtoonUndoAction != nullptr && webtoonUndoAction->isEnabled()) ||
        (webtoonRedoAction != nullptr && webtoonRedoAction->isEnabled())) {
        addMenuSeparator(menu);
        menu->addAction(webtoonUndoAction);
        menu->addAction(webtoonRedoAction);
    }
}

void MainWindowViewer::addJoinVerbs(QMenu *menu, Viewer *pane)
{
    // The two verbs the tool window offers, flat. A verb the page cannot take
    // is not shown, exactly as the tool window hides it.
    if (pane->canJoinPreviousPage()) {
        QAction *above = menu->addAction(tr("Join above"));
        above->setObjectName(QStringLiteral("webtoonJoinAbove"));
        connect(above, &QAction::triggered, pane, [pane] { pane->joinCurrentPageWithPrevious(); });
    }
    if (pane->canJoinNextPage()) {
        QAction *below = menu->addAction(tr("Join below"));
        below->setObjectName(QStringLiteral("webtoonJoinBelow"));
        connect(below, &QAction::triggered, pane, [pane] { pane->joinCurrentPageWithNext(); });
    }
}

void MainWindowViewer::addManualCutContext(QMenu *menu, Viewer *pane, const Webtoon::MenuContext &context)
{
    if (context.lineKind >= 0) {
        const QString text = context.lineKind == 2 ? tr("Delete this line")
                : context.lineKind == 1            ? tr("Use this cut again")
                                                   : tr("Disable this cut");
        QAction *action = menu->addAction(text);
        action->setObjectName(QStringLiteral("webtoonLineAction"));
        connect(action, &QAction::triggered, pane, [pane, kind = context.lineKind] {
            if (kind == 2) {
                pane->deleteSelectedWebtoonLine();
            } else {
                pane->setSelectedWebtoonLineEnabled(kind == 1);
            }
        });
        return;
    }

    if (context.onCompressedBand) {
        QAction *action = menu->addAction(tr("Show this band"));
        action->setObjectName(QStringLiteral("webtoonShowBand"));
        connect(action, &QAction::triggered, pane,
                [pane, page = context.page, top = context.compressedTop, bottom = context.compressedBottom] {
                    pane->toggleWebtoonKeep(int(page), top, bottom);
                });
        return;
    }

    if (context.onRegion) {
        QAction *toggle = menu->addAction(context.regionDiscarded ? tr("Mark as shown") : tr("Mark as compressed"));
        toggle->setObjectName(QStringLiteral("webtoonRegionToggle"));
        connect(toggle, &QAction::triggered, pane,
                [pane, page = context.page, top = context.regionTop, bottom = context.regionBottom] {
                    pane->toggleWebtoonRegionFromStrip(int(page), top, bottom);
                });
        if (context.canSetCurrentRegion) {
            QAction *pick = menu->addAction(tr("Set as the current cut region"));
            pick->setObjectName(QStringLiteral("webtoonCurrentRegion"));
            connect(pick, &QAction::triggered, pane, [pane, page = context.page, top = context.regionTop] {
                pane->setWebtoonCurrentRegion(int(page), top);
            });
        }
    }
}

void MainWindowViewer::open()
{
    if (isComparing()) {
        viewer->showNotification(tr("Leave the comparison before opening another comic"));
        return;
    }

    QFileDialog openDialog;
    const QString fileFilter = tr("Comic files") + " (" + Comic::comicExtensions.join(' ') + ')';
    QString pathFile = openDialog.getOpenFileName(this, tr("Open Comic"), currentDirectory, fileFilter);
    if (!pathFile.isEmpty()) {
        openComicFromPath(pathFile);
    }
}

QString MainWindowViewer::siblingPath(qint32 index) const
{
    if (index < 0 || index >= siblingComics.size())
        return { };

    const auto &comic = siblingComics.at(index);
    // An older library sends no roots, and then the list is one folder of the library that
    // was opened.
    const auto root = siblingRoots.value(index);
    return root.isEmpty() ? currentDirectory + comic.file.path : QDir::cleanPath(root + comic.file.path);
}

quint64 MainWindowViewer::siblingLibraryId(qint32 index) const
{
    return siblingLibraryIds.value(index, libraryId);
}

namespace {
YACReader::PageOps::PageTransformKey pageTransformKeyFor(const QString &path, qint64 comicInfoId);
}

void MainWindowViewer::open(QString path, ComicDB &comic, QList<ComicDB> &siblings)
{
    // Opening another comic replaces the left pane, so the comparison has no meaning any
    // more. The window reloads a pane itself while staging or swapping, and that must not
    // tear the comparison down.
    if (compareMode != Compare::CompareMode::Off && !adjustingCompare)
        leaveComparison();

    QFileInfo fi(path);
    currentComicPath = fi.absoluteFilePath();

    setWindowTitle("YACReader - " + fullTitleOrFileName(comic.info, fi.fileName()));

    applyLibraryReaderMode(readerTypeOverride.value_or(comic.info.type.value<YACReader::FileType>()));

    // webtoon: what the reader measured about this comic last time, and the
    // exact slice it was reading, are stored with the library record or next to
    // the comic.
    viewer->setStoredWebtoonState(storedWebtoonState(currentComicPath, comic.info.id.value()));
    bool storedPosition = false;
    viewer->setStoredWebtoonPosition(storedWebtoonPosition(currentComicPath, comic.info.id.value(), &storedPosition));
    webtoonPositionStored = storedPosition;
    viewer->setStoredPageTransforms(YACReader::PageOps::PageTransformStore::load(
            pageTransformKeyFor(currentComicPath, comic.info.id.value())));

    viewer->open(path, comic);
    ensureWebtoonCutData(currentComicPath, comic.info.id.value(), viewer);
    enableActions();
    updatePrevNextActions(currentSiblingIndex > 0, currentSiblingIndex >= 0 && currentSiblingIndex + 1 < siblings.count());

    // ocr: the capture session follows the comic on screen, so it starts empty
    // for the new one instead of naming its captures after the old one.
    resetOcrSessionForNewComic();

    optionsDialog->setFilters(currentComicDB.info.brightness, currentComicDB.info.contrast, currentComicDB.info.gamma);

    // "Open latest comic" brings this one back, with the library and the list it came from
    rememberCurrentComic();

    // history: the panel follows the comic on screen
    updateHistoryPanelComic();
}

void MainWindowViewer::open(QString path, qint64 comicId, qint64 libraryId, YACReader::OpenComicSource source)
{
    currentDirectory = path;

    this->libraryId = libraryId;
    this->source = source;

    enableActions();

    currentComicDB.file.id = ComicId(comicId);
    YACReaderLocalClient client;
    int tries = 1;
    bool success = false;
    while (!(success = client.requestComicInfo(libraryId, currentComicDB, siblingComics, currentSiblingIndex, source, &siblingRoots, &siblingLibraryIds, &readerTypeOverride)) && tries != 0)
        tries--;

    if (success) {
        isClient = true;
        // The comic asked for is not always part of the list the library answered with.
        const auto resolved = currentSiblingIndex >= 0 ? siblingPath(currentSiblingIndex)
                                                       : QDir::cleanPath(path + currentComicDB.file.path);
        open(resolved, currentComicDB, siblingComics);
    } else {
        isClient = false;
        // a failed request must not keep the type of an earlier page
        readerTypeOverride.reset();
        QMessageBox::information(this, "Connection Error", "Unable to connect to YACReaderLibrary");
        // error
    }

    optionsDialog->setFilters(currentComicDB.info.brightness, currentComicDB.info.contrast, currentComicDB.info.gamma);
}

void MainWindowViewer::openComicFromPath(QString pathFile)
{
    // compare: the two comics are locked while the panes are open, so opening a file would
    // silently replace one of them.
    if (isComparing()) {
        viewer->showNotification(tr("Leave the comparison with Shift+K before opening another comic"));
        return;
    }

    openComic(pathFile);
    isClient = false; // this method is used for direct openings
    updatePrevNextActions(!previousComicPath.isEmpty(), !nextComicPath.isEmpty());
}

// isClient shouldn't be modified when a siblinig comic is opened
void MainWindowViewer::openSiblingComic(QString pathFile)
{
    openComic(pathFile, -1, true);
}

void MainWindowViewer::openComic(QString pathFile, int atPage, bool libraryComic)
{
    if (compareMode != Compare::CompareMode::Off && !adjustingCompare)
        leaveComparison();

    QFileInfo fi(pathFile);
    currentDirectory = fi.dir().absolutePath();
    currentComicPath = fi.absoluteFilePath();
    webtoonPositionStored = false;
    getSiblingComics(fi.absolutePath(), fi.fileName());

    setWindowTitle("YACReader - " + fi.fileName());

    // a file opened on its own has no library page behind it
    readerTypeOverride.reset();
    enableActions();
    applySavedReaderMode();

    // webtoon: a comic opened on its own has no library record; its cut data is
    // the file next to it, when there is one. A library comic already had its
    // state set by open().
    if (!libraryComic) {
        viewer->setStoredWebtoonState(storedWebtoonState(currentComicPath, 0));
        viewer->setStoredWebtoonPosition(Webtoon::ReadingPosition());
    }
    const qint64 pageTransformId = libraryComic ? currentComicDB.info.id.value() : 0;
    viewer->setStoredPageTransforms(
            YACReader::PageOps::PageTransformStore::load(pageTransformKeyFor(currentComicPath, pageTransformId)));

    viewer->open(pathFile, atPage);
    // page-edit: a new book starts with the preview off; the key asks again.
    ensureWebtoonCutData(currentComicPath, 0, viewer);
    Configuration::getConfiguration().updateOpenRecentList(fi.absoluteFilePath());
    refreshRecentFilesActionList();

    // ocr: the last page of the previous comic is not part of this one.
    resetOcrSessionForNewComic();

    // A file opened on its own has no library behind it, whatever was on screen before.
    Configuration::LastComic last;
    last.path = fi.absoluteFilePath();
    Configuration::getConfiguration().setLastComic(last);
}

void MainWindowViewer::savePageTransformsFor(Viewer *pane)
{
    if (pane == nullptr) {
        return;
    }
    const bool right = isComparing() && pane == compareRightViewer;
    const QString path = right ? compareRight.path : currentComicPath;
    if (path.isEmpty()) {
        return;
    }
    // A file or a folder opened on its own has no comic_info row, even when the
    // last library comic is still in the window's record.
    const bool library = right ? compareRight.isClient : isClient;
    const qint64 comicInfoId = library ? (right ? compareRight.comic.info.id.value() : currentComicDB.info.id.value()) : 0;
    YACReader::PageOps::PageTransformStore::save(pageTransformKeyFor(path, comicInfoId), pane->pageTransforms());
}

void MainWindowViewer::openContainingFolder()
{
    const QString path = activePane().path;
    if (path.isEmpty())
        return;

    YACReader::revealInFileManager(path);
}

quint64 MainWindowViewer::currentLibraryId() const
{
    return siblingComics.isEmpty() ? libraryId : siblingLibraryId(currentSiblingIndex);
}

namespace {
// Walks up from a comic file until the folder that owns the metadata of a library is found. A
// comic opened from a library still has one when the library itself is not running. Uni uses
// `.yacreaderunilibrary` and an official YACReader `.yacreaderlibrary`, and both are accepted.
QString libraryRootForFile(const QString &filePath)
{
    return YACReader::LibraryPaths::libraryRootContaining(filePath);
}

// page-edit: the record a plan belongs to. A comic opened on its own has no row,
// and its plan stays in the reader's settings folder.
YACReader::PageEdit::PlanKey cutPlanKeyFor(const QString &path, qint64 comicInfoId)
{
    YACReader::PageEdit::PlanKey key;
    key.comicPath = path;
    key.comicInfoId = comicInfoId;
    key.libraryRoot = comicInfoId > 0 ? libraryRootForFile(path) : QString();
    return key;
}

// page-ops: the record a page's orientation belongs to. A comic opened on its
// own has no row, and its orientation stays in the reader's settings folder.
YACReader::PageOps::PageTransformKey pageTransformKeyFor(const QString &path, qint64 comicInfoId)
{
    YACReader::PageOps::PageTransformKey key;
    key.comicPath = path;
    key.comicInfoId = comicInfoId;
    key.libraryRoot = comicInfoId > 0 ? libraryRootForFile(path) : QString();
    return key;
}

// page-edit: the library the reader starts when a new file has to be added and no
// library is running. It sits next to the reader, which is how the portable and
// the installed layouts both ship it. locate-in-library also passes the comic to show,
// because the request has to travel before there is a window that could answer it.
bool launchLibraryApplication(const QStringList &arguments = { })
{
#ifdef Q_OS_MACOS
    QStringList openArguments {
        QFileInfo(QDir(QCoreApplication::applicationDirPath())
                          .filePath(QStringLiteral("../../YACReaderLibrary.app")))
                .absoluteFilePath()
    };
    if (!arguments.isEmpty()) {
        openArguments << QStringLiteral("--args") << arguments;
    }
    return QProcess::startDetached(QStringLiteral("open"), openArguments);
#else
#ifdef Q_OS_WIN
    const QString name = QStringLiteral("YACReaderLibrary.exe");
#else
    const QString name = QStringLiteral("YACReaderLibrary");
#endif
    const QString executable = QFileInfo(QDir(QCoreApplication::applicationDirPath()).filePath(name)).absoluteFilePath();
    if (!QFileInfo::exists(executable)) {
        return false;
    }
    return QProcess::startDetached(executable, arguments, QFileInfo(executable).absolutePath());
#endif
}

} // namespace

void MainWindowViewer::locateInLibrary()
{
    const Compare::Side side = isComparing() ? activePane().side : Compare::Side::Left;
    const PaneState pane = snapshotPane(side);
    if (!pane.isClient || pane.path.isEmpty() || pane.comic.file.id.value() == 0) {
        return;
    }

    const quint64 libraryId = pane.libraryIds.value(pane.siblingIndex, pane.libraryId);
    QString root = pane.roots.value(pane.siblingIndex);
    if (root.isEmpty()) {
        // A library older than the unified page sends no roots; the library folder above
        // the comic is still the one that identifies it.
        root = libraryRootForFile(pane.path);
    }
    const auto comicId = pane.comic.file.id.value();

    if (libraryIsRunning()) {
        YACReaderLocalClient client;
        QString error;
        if (client.locateComic(libraryId, root, comicId, pane.path, &error))
            return;

        QMessageBox::warning(this, tr("Locate in library"), error);
        return;
    }

    // No library is listening: start one on this comic. The command line is the request,
    // because the window that would answer does not exist yet.
    const QStringList arguments {
        QStringLiteral("--locate-library-root=%1").arg(root),
        QStringLiteral("--locate-comic=%1").arg(comicId)
    };
    if (launchLibraryApplication(arguments))
        return;

    QMessageBox::warning(this, tr("Locate in library"),
                         tr("YACReader Library is not running and could not be started."));
}

Webtoon::State MainWindowViewer::storedWebtoonState(const QString &path, qint64 comicInfoId)
{
    const auto readFile = [&path](Webtoon::State *state) {
        Webtoon::Sidecar::Document document;
        QString error;
        switch (Webtoon::Sidecar::read(path, &document, &error)) {
        case Webtoon::Sidecar::Status::Valid:
            *state = Webtoon::Sidecar::stateFrom(document);
            return true;
        case Webtoon::Sidecar::Status::Stale: {
            // The comic was replaced: the file describes another book. It is kept
            // under a name no reader picks up, because it may still be what its
            // owner wants for the old file.
            const QString sidecar = Webtoon::Sidecar::pathFor(path);
            QFile::rename(sidecar, sidecar + QStringLiteral(".stale"));
            return false;
        }
        case Webtoon::Sidecar::Status::Missing:
        case Webtoon::Sidecar::Status::Unreadable:
            return false;
        }
        return false;
    };

    // The place new data is written is read first: a reader who chose the database
    // must not get an older file that shadows it. The other place is still a
    // fallback, so switching storage never hides a book that was already measured.
    const bool fileWins = Configuration::getConfiguration().getWebtoonDataSidecar();
    Webtoon::State state;
    if (fileWins && readFile(&state)) {
        return state;
    }
    if (comicInfoId > 0) {
        const Webtoon::State stored = WebtoonStore::load(libraryRootForFile(path), comicInfoId);
        if (stored.decided && !stored.sizes.isEmpty()) {
            return stored;
        }
    }
    if (!fileWins && readFile(&state)) {
        return state;
    }
    return Webtoon::State();
}

Webtoon::ReadingPosition MainWindowViewer::storedWebtoonPosition(const QString &path, qint64 comicInfoId, bool *stored)
{
    Webtoon::ReadingPosition position;
    bool found = false;
    if (comicInfoId > 0) {
        const QString root = libraryRootForFile(path);
        if (!root.isEmpty()) {
            found = WebtoonStore::loadPosition(root, comicInfoId, &position);
        }
    }
    if (stored != nullptr) {
        *stored = found;
    }
    return position;
}

void MainWindowViewer::storeWebtoonPosition(const QString &path, qint64 comicInfoId, Viewer *pane)
{
    if (pane == nullptr || path.isEmpty() || comicInfoId <= 0) {
        return;
    }
    // The book is still being classified: leave the stored place alone.
    if (!pane->isWebtoonClassificationDecided()) {
        return;
    }
    const QString root = libraryRootForFile(path);
    if (root.isEmpty()) {
        return;
    }
    // A provisional page has no stored reading position yet: leave the one
    // storage already holds alone until the formal table reaches it.
    if (pane->isWebtoonProvisionalView()) {
        return;
    }
    Webtoon::ReadingPosition position;
    if (pane->isWebtoonDetected() && pane->webtoonReadingPosition(&position)) {
        if (WebtoonStore::savePosition(root, comicInfoId, position)) {
            webtoonPositionStored = true;
        }
    } else if (webtoonPositionStored) {
        // A page manga opened with no stored slice has nothing to clear: its
        // turn must not open the library database for a delete that matches no
        // row. Only a book that had one clears it, once.
        WebtoonStore::clearPosition(root, comicInfoId);
        webtoonPositionStored = false;
    }
}

void MainWindowViewer::scheduleWebtoonPositionStore()
{
    if (webtoonPositionStoreTimer == nullptr) {
        webtoonPositionStoreTimer = new QTimer(this);
        webtoonPositionStoreTimer->setSingleShot(true);
        webtoonPositionStoreTimer->setInterval(1000);
        connect(webtoonPositionStoreTimer, &QTimer::timeout, this, [this] {
            storeWebtoonPosition(currentComicPath, isClient ? currentComicDB.info.id.value() : 0, viewer);
        });
    }
    if (!webtoonPositionStoreTimer->isActive()) {
        webtoonPositionStoreTimer->start();
    }
}

QString MainWindowViewer::storeWebtoonState(const QString &path, qint64 comicInfoId, Viewer *pane, bool force)
{
    if (pane == nullptr || path.isEmpty()) {
        return QString();
    }
    const Webtoon::State state = pane->webtoonState();
    if (!state.decided) {
        return QString();
    }

    // A page turn, a panel refresh or the end of a comparison asks for a store
    // without anything new to say. The table of a finished book is megabytes, so
    // an unchanged revision is not written again.
    const quint64 revision = pane->webtoonStateRevision();
    if (!force && path == webtoonStateStoredPath && revision == webtoonStateStoredRevision) {
        return QString();
    }
    // The manual cut is a draft: its lines reach the store when the reader saves
    // them, not when a measurement happens to land beside them. Writing the draft
    // from a background store would make `Discard` unable to take it back.
    if (!force && pane->webtoonUserMarksDirty()) {
        return QString();
    }
    // Nothing has changed since the state on screen was read from storage: an open
    // does not rewrite the file of a finished book (I22).
    if (!force && pane->isWebtoonStateFromStorage()) {
        return QString();
    }

    Configuration &configuration = Configuration::getConfiguration();
    const bool inLibrary = comicInfoId > 0;
    // The measurement goes to the append log before the snapshot is written: a
    // page measured in this burst must be on disk even if the book is closed
    // right after, and even if the cache evicts it (I26).
    pane->flushWebtoonMeasurementLog();
    if (inLibrary && configuration.getWebtoonDataDatabase()) {
        WebtoonStore::save(libraryRootForFile(path), comicInfoId, state);
    }

    // A comic opened on its own has no library record, so its data goes next to
    // the file whatever the boxes say: the alternative would be to keep nothing.
    if (!configuration.getWebtoonDataSidecar() && inLibrary) {
        webtoonStateStoredPath = path;
        webtoonStateStoredRevision = revision;
        return QString();
    }

    Webtoon::Sidecar::Document document;
    if (!pane->webtoonSliceDocument(&document, configuration.getWebtoonDataMeasurement())) {
        // Not a webtoon, or no book: there is nothing the file could describe.
        return QString();
    }
    QString error;
    if (!Webtoon::Sidecar::write(path, document, &error)) {
        if (webtoonSidecarFailedPath != path) {
            webtoonSidecarFailedPath = path;
            pane->showNotification(tr("The cut data could not be written next to the comic: %1").arg(error));
        }
        return QString();
    }
    webtoonSidecarFailedPath.clear();
    if (!inLibrary && !configuration.getWebtoonDataSidecar() && webtoonSidecarToldPath != path) {
        webtoonSidecarToldPath = path;
        pane->showNotification(tr("This comic was not opened from a library, so its cut data is saved next to the "
                                  "file"));
    }
    webtoonStateStoredPath = path;
    webtoonStateStoredRevision = revision;
    return Webtoon::Sidecar::pathFor(path);
}

QString MainWindowViewer::storeWebtoonRescanState(const QString &path, qint64 comicInfoId, Viewer *pane)
{
    if (pane == nullptr || path.isEmpty()) {
        return QString();
    }

    // The reduced state and the document are built together: the database takes
    // the state, the sidecar the document, and both have dropped the measurement.
    Webtoon::State state;
    Webtoon::Sidecar::Document document;
    if (!pane->webtoonRescanDocument(&state, &document)) {
        return QString();
    }

    Configuration &configuration = Configuration::getConfiguration();
    const bool inLibrary = comicInfoId > 0;
    if (inLibrary) {
        // The position is not part of a re-measure: the virtual page it named is
        // about to be rebuilt, and the reader's place is `comic_info.currentPage`.
        WebtoonStore::clearPosition(libraryRootForFile(path), comicInfoId);
    }
    if (inLibrary && configuration.getWebtoonDataDatabase()) {
        WebtoonStore::save(libraryRootForFile(path), comicInfoId, state);
    }
    if (!inLibrary || configuration.getWebtoonDataSidecar()) {
        QString error;
        if (!Webtoon::Sidecar::write(path, document, &error)) {
            if (webtoonSidecarFailedPath != path) {
                webtoonSidecarFailedPath = path;
                pane->showNotification(tr("The cut data could not be written next to the comic: %1").arg(error));
            }
            return QString();
        }
        webtoonSidecarFailedPath.clear();
        return Webtoon::Sidecar::pathFor(path);
    }
    return QString();
}

void MainWindowViewer::ensureWebtoonCutData(const QString &path, qint64 comicInfoId, Viewer *pane)
{
    // Opening an old library is enough to collect the cut data of its books: a
    // book measured before the file existed gets one now. A book whose file is
    // already there is left alone, so opening it does not rewrite the file (the
    // measurement can be 15 MB).
    if (path.isEmpty() || QFileInfo::exists(Webtoon::Sidecar::pathFor(path))) {
        return;
    }
    // The reader is open on a state read from storage; this file was missing, so
    // it is written once here even though nothing changed this session.
    storeWebtoonState(path, comicInfoId, pane, true);
}

void MainWindowViewer::scheduleWebtoonStateStore()
{
    if (webtoonStateStoreTimer == nullptr) {
        // A sweep measures pages and seams in bursts; the snapshot is written once
        // the burst has settled, not once per page. An explicit save does not come
        // through here: it writes the file on the spot.
        webtoonStateStoreTimer = new QTimer(this);
        webtoonStateStoreTimer->setSingleShot(true);
        webtoonStateStoreTimer->setInterval(1500);
        connect(webtoonStateStoreTimer, &QTimer::timeout, this, [this] {
            if (currentComicPath.isEmpty()) {
                return;
            }
            storeWebtoonState(currentComicPath, isClient ? currentComicDB.info.id.value() : 0, viewer);
        });
    }
    // A burst is one write, but a sweep that never pauses must still be written:
    // the timer is not restarted while it waits, so the delay is at most one
    // interval from the first change of the burst.
    if (!webtoonStateStoreTimer->isActive()) {
        webtoonStateStoreTimer->start();
    }
}

void MainWindowViewer::deleteCurrentComic()
{
    deletePaneComic(activePane().side, false);
}

void MainWindowViewer::permanentlyDeleteCurrentComic()
{
    deletePaneComic(activePane().side, true);
}

int MainWindowViewer::removeComicFromPaneList(Compare::Side side, const PaneState &removed)
{
    // A file opened on its own keeps no list here: its order is the folder it lives in.
    if (!removed.isClient)
        return -1;

    const bool right = side == Compare::Side::Right;
    QList<ComicDB> &siblings = right ? compareRight.siblings : siblingComics;
    QStringList &roots = right ? compareRight.roots : siblingRoots;
    QList<quint64> &libraryIds = right ? compareRight.libraryIds : siblingLibraryIds;
    qint32 &index = right ? compareRight.siblingIndex : currentSiblingIndex;

    int at = -1;
    for (int i = 0; i < siblings.size(); ++i) {
        if (siblings.at(i).file.id.value() != removed.comic.file.id.value())
            continue;
        // A comic id is only unique inside one library, and a unified list mixes them.
        if (libraryIds.value(i) != 0 && removed.libraryId != 0 && libraryIds.at(i) != removed.libraryId)
            continue;
        at = i;
        break;
    }

    if (at < 0)
        return -1;

    siblings.removeAt(at);
    if (at < roots.size())
        roots.removeAt(at);
    if (at < libraryIds.size())
        libraryIds.removeAt(at);
    // Everything after the removed comic moved one place up.
    if (index > at)
        --index;

    return at;
}

void MainWindowViewer::loadAfterPaneDeletion(Compare::Side side, int removedIndex)
{
    const PaneState state = snapshotPane(side);
    if (state.siblings.isEmpty()) {
        if (!isComparing()) {
            // The list is exhausted and there is no second pane: the reader has nothing left
            // to show. The progress was sent already, so the close event must not send the
            // deleted comic a second time.
            isClient = false;
            close();
            return;
        }

        emptyPane(side);
        return;
    }

    // The comic that took the deleted one's place, or the last one if the end of the list was
    // deleted.
    PaneState next = state;
    const qint32 at = qBound<qint32>(0, removedIndex, static_cast<qint32>(state.siblings.size()) - 1);
    next.siblingIndex = at;
    next.comic = state.siblings.at(at);
    next.path = panePathFor(state, at);
    next.page = qMax(0, next.comic.info.currentPage - 1);
    next.comic.info.currentPage = next.page + 1;
    next.isClient = true;

    loadPane(side, next);
}

void MainWindowViewer::deletePaneComic(Compare::Side side, bool permanent)
{
    const PaneState removed = snapshotPane(side);
    if (!removed.valid())
        return;

    // A comic of the Trash page is already out of the library: only Shift+Delete applies.
    if (!permanent && removed.source.source == OpenComicSource::Trash) {
        YACReader::showTrashComicWarning(this, QStringList { removed.path });
        return;
    }

    // Mirror of the hidden action: without the Trash page the code path has to
    // refuse too, in case the shortcut is invoked underneath.
    if (permanent && removed.source.source != OpenComicSource::Trash)
        return;

    auto preferences = YACReader::deletePreferences();
    // The merge dialog is the one that asked whether the originals are to go; asking the
    // reader's own question as well would ask the same thing twice.
    if (!duplDeleteWithoutConfirmation) {
        const bool confirmed = permanent
                ? YACReader::confirmPermanentComicDeletion(this, QStringList { removed.path })
                : YACReader::confirmComicDeletion(this, preferences);
        if (!confirmed)
            return;
    }

    Viewer *pane = paneViewer(side);
    if (pane == nullptr)
        return;

    // A plain file has no list to move through: its folder order is the list, and it has to be
    // read before the file goes away.
    PaneState successor;
    if (!removed.isClient) {
        successor = adjacentPaneState(removed, 1);
        if (!successor.valid())
            successor = adjacentPaneState(removed, -1);
    }

    const Compare::Side otherSide = Compare::CompareSession::other(side);
    const PaneState otherBefore = snapshotPane(otherSide);
    const bool otherHeldIt = !removed.path.isEmpty() && QFileInfo(otherBefore.path).absoluteFilePath() == QFileInfo(removed.path).absoluteFilePath();

    // The progress and the bookmarks can only be saved while the comic is still there.
    sendPaneComic(side);
    pane->save();

    const quint64 library = side == Compare::Side::Left
            ? currentLibraryId()
            : compareRight.libraryIds.value(compareRight.siblingIndex, compareRight.libraryId);

    // Windows may still hold the archive open: let go of it before asking anyone to delete.
    ScopedPaneLoad guard(this);
    pane->releaseCurrentComic();

    QString error;
    bool deleted = false;

    if (removed.isClient) {
        YACReaderLocalClient client;
        deleted = client.deleteComic(library, removed.comic.file.id.value(), permanent, &error);
    } else {
        // Opened from a library that is no longer running: delete through the library when its
        // root can be found, so the comic goes to `trash` as it would with the library.
        const QString root = libraryRootForFile(removed.path);
        if (library != 0 && !root.isEmpty()) {
            if (permanent) {
                deleted = YACReader::deleteTrashComicFromLibrary(root, removed.comic.file.id.value(), YACReader::DeleteMode::Permanent, &error);
            } else {
                deleted = YACReader::deleteComicFromLibrary(root, removed.comic.file.id.value(), preferences.policy, YACReader::DeleteMode::Normal, &error);
            }
        } else {
            if (library != 0 && QMessageBox::question(this, tr("Delete comic"), tr("YACReader Library is not running. The file will be deleted, and the comic will "
                                                                                   "stay in the library as a missing comic until it is refreshed.\n\nDelete the file anyway?"),
                                                      QMessageBox::Yes, QMessageBox::No) != QMessageBox::Yes) {
                loadPane(side, removed);
                return;
            }

            deleted = permanent ? QFile::remove(removed.path) : QFile::moveToTrash(removed.path);
        }
    }

    if (!deleted) {
        if (!error.isEmpty())
            QMessageBox::warning(this, tr("Delete comic"), tr("The comic could not be deleted: %1").arg(error));
        else
            QMessageBox::warning(this, tr("Delete comic"), tr("The file could not be deleted. Close any program using it and try again."));
        loadPane(side, removed);
        return;
    }

    // The comic leaves both lists before either pane moves on, or the other pane would step
    // onto a comic that no longer exists. A pane that holds no list has nothing to remove.
    const int removedAt = removeComicFromPaneList(side, removed);
    const int otherAt = otherBefore.isClient ? removeComicFromPaneList(otherSide, removed) : -1;

    if (removed.isClient)
        loadAfterPaneDeletion(side, removedAt);
    else if (successor.valid())
        loadPane(side, successor);
    else
        emptyPane(side);

    // Two panes can browse the same list; the one that was showing the deleted comic moves on
    // too.
    if (otherHeldIt && otherAt >= 0) {
        if (removed.isClient)
            loadAfterPaneDeletion(otherSide, otherAt);
        else
            emptyPane(otherSide);
    }

    // The reader asked the side panel to end the comparison on the comic that is left. The
    // originals a merge removes are not this deletion: the merge runs its own two cleanup
    // deletions and must not be stopped by the first one.
    if (isComparing() && compareLeaveOnDelete && !duplDeleteWithoutConfirmation) {
        leaveComparisonAfterDeletion(side);
        return;
    }

    if (isComparing() && compareController != nullptr)
        compareController->refreshAnchoredTo(otherSide);
}

void MainWindowViewer::openFolder()
{
    QFileDialog openDialog;
    QString pathDir = openDialog.getExistingDirectory(this, tr("Open folder"), currentDirectory);
    if (!pathDir.isEmpty()) {
        openFolderFromPath(pathDir);
        isClient = false;
    }
}

void MainWindowViewer::openFolderFromPath(QString pathDir, int atPage)
{
    if (compareMode != Compare::CompareMode::Off && !adjustingCompare)
        leaveComparison();

    currentDirectory = pathDir; // TODO ??
    QFileInfo fi(pathDir);
    currentComicPath = fi.absoluteFilePath();
    webtoonPositionStored = false;
    getSiblingComics(fi.absolutePath(), fi.fileName());

    setWindowTitle("YACReader - " + fi.fileName());

    // a folder opened on its own has no library page behind it
    readerTypeOverride.reset();
    enableActions();
    applySavedReaderMode();

    // webtoon: the cut data of the folder comic, next to the folder.
    viewer->setStoredWebtoonState(storedWebtoonState(currentComicPath, 0));
    viewer->setStoredWebtoonPosition(Webtoon::ReadingPosition());
    viewer->setStoredPageTransforms(
            YACReader::PageOps::PageTransformStore::load(pageTransformKeyFor(currentComicPath, 0)));
    viewer->open(pathDir, atPage);
    ensureWebtoonCutData(currentComicPath, 0, viewer);
    Configuration::getConfiguration().updateOpenRecentList(fi.absoluteFilePath());
    refreshRecentFilesActionList();

    // ocr: the folder is a new comic as far as the capture names are concerned.
    resetOcrSessionForNewComic();

    Configuration::LastComic last;
    last.path = fi.absoluteFilePath();
    Configuration::getConfiguration().setLastComic(last);
}

void MainWindowViewer::openFolderFromPath(QString pathDir, QString atFileName)
{
    if (compareMode != Compare::CompareMode::Off && !adjustingCompare)
        leaveComparison();

    currentDirectory = pathDir; // TODO ??
    QFileInfo fi(pathDir);
    currentComicPath = fi.absoluteFilePath();
    webtoonPositionStored = false;
    getSiblingComics(fi.absolutePath(), fi.fileName());

    setWindowTitle("YACReader - " + fi.fileName());

    // a folder opened on its own has no library page behind it
    readerTypeOverride.reset();
    enableActions();
    applySavedReaderMode();

    QDir d(pathDir);
    d.setFilter(QDir::Files | QDir::NoDotAndDotDot);
    d.setNameFilters(Comic::getSupportedImageFormats());
    d.setSorting(QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    QStringList list = d.entryList();

    std::sort(list.begin(), list.end(), naturalSortLessThanCI);
    int i = 0;
    for (const QString &path : std::as_const(list)) {
        if (path.endsWith(atFileName))
            break;
        i++;
    }

    int index = 0;
    if (i < list.count())
        index = i;

    viewer->setStoredWebtoonState(storedWebtoonState(currentComicPath, 0));
    viewer->setStoredWebtoonPosition(Webtoon::ReadingPosition());
    viewer->setStoredPageTransforms(
            YACReader::PageOps::PageTransformStore::load(pageTransformKeyFor(currentComicPath, 0)));
    viewer->open(pathDir, index);
    ensureWebtoonCutData(currentComicPath, 0, viewer);

    // ocr: the folder is a new comic as far as the capture names are concerned.
    resetOcrSessionForNewComic();
}

void MainWindowViewer::saveImage()
{
    const QString outputDir = QFileDialog::getExistingDirectory(this, tr("Save current page"), pageExportDirectory(settings, SAVE_RENDERED_PAGE_DIRECTORY));
    if (outputDir.isEmpty())
        return;

    settings->setValue(SAVE_RENDERED_PAGE_DIRECTORY, outputDir);

    const ActivePane pane = activePane();
    const QString baseName = comicBaseName(pane.path);
    const QList<int> pages = pane.viewer->currentRenderedPages();
    const QString pathFile = QDir(outputDir).filePath(QString("%1-%2.jpg").arg(baseName).arg(pageSuffix(pages)));
    const QPixmap p = pane.viewer->pixmap();
    if (p.isNull()) {
        QMessageBox::warning(this, tr("Save current page"), tr("The current page is not ready. Please try again later."));
        return;
    }

    if (QFileInfo::exists(pathFile)) {
        const auto answer = QMessageBox::question(this, tr("Overwrite file?"), tr("The file already exists. Do you want to overwrite it?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return;
    }

    if (!p.save(pathFile))
        QMessageBox::warning(this, tr("Save current page"), tr("The current page could not be saved."));
}

void MainWindowViewer::extractPages()
{
    const QString outputDir = QFileDialog::getExistingDirectory(this, tr("Extract page(s)"), pageExportDirectory(settings, EXTRACT_PAGE_DIRECTORY));
    if (outputDir.isEmpty())
        return;

    settings->setValue(EXTRACT_PAGE_DIRECTORY, outputDir);

    const ActivePane pane = activePane();
    const QString baseName = comicBaseName(pane.path);
    const QList<int> pages = pane.viewer->currentVisiblePages();
    QList<PageExtraction> pageExtractions;
    QStringList existingPaths;

    for (const int page : pages) {
        const QByteArray rawPage = pane.viewer->rawPage(page);
        if (rawPage.isEmpty()) {
            QMessageBox::warning(this, tr("Extract page(s)"), tr("The selected pages are not ready. Please try again later."));
            return;
        }

        const QString path = QDir(outputDir).filePath(QString("%1-%2.%3").arg(baseName).arg(page + 1).arg(imageExtension(rawPage)));
        pageExtractions.append({ rawPage, path });
        if (QFileInfo::exists(path))
            existingPaths << path;
    }

    if (pageExtractions.isEmpty()) {
        QMessageBox::warning(this, tr("Extract page(s)"), tr("The current page could not be extracted."));
        return;
    }

    if (!existingPaths.isEmpty()) {
        const auto answer = QMessageBox::question(this, tr("Overwrite files?"), tr("Some files already exist. Do you want to overwrite them?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return;
    }

    QStringList failedPaths;
    for (const auto &pageExtraction : pageExtractions) {
        QFile file(pageExtraction.outputPath);
        if (!file.open(QIODevice::WriteOnly) || file.write(pageExtraction.rawPage) != pageExtraction.rawPage.size())
            failedPaths << pageExtraction.outputPath;
    }

    if (!failedPaths.isEmpty())
        QMessageBox::warning(this, tr("Extract page(s)"), tr("Some pages could not be extracted."));
}

void MainWindowViewer::enableActions()
{
    setActionsEnabled(true);
    updatePermanentDeleteAction();
#ifdef Q_OS_MACOS
    activateWindow();
    raise();
#endif
}
void MainWindowViewer::disableActions()
{
    setActionsEnabled(false);
    setMglassActionsEnabled(false);
    setLoadedComicActionsEnabled(false);
    setBookmarkAction->setEnabled(false);
    permanentlyDeleteComicAction->setVisible(false);
}

void MainWindowViewer::updatePermanentDeleteAction()
{
    if (permanentlyDeleteComicAction == nullptr)
        return;

    // In a comparison each pane has its own source: the action follows the pane
    // that has the keyboard, like the other pane-scoped actions.
    const bool inTrash = isComparing() ? snapshotPane(activePane().side).source.source == OpenComicSource::Trash : source.source == OpenComicSource::Trash;
    permanentlyDeleteComicAction->setVisible(inTrash);
}

void MainWindowViewer::disablePreviousNextComicActions()
{
    for (auto *a : { openComicOnTheLeftAction,
                     openComicOnTheRightAction,
                     openPreviousComicInNewWindowAction,
                     openNextComicInNewWindowAction })
        a->setEnabled(false);
}

void MainWindowViewer::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (Configuration::getConfiguration().getMouseMode() == MouseMode::Normal) {
        if (event->button() == Qt::LeftButton) {
            toggleFullScreen();
            event->accept();
        }
    }
}

void MainWindowViewer::toggleHistoryPanel()
{
    if (historyPanel != nullptr && historyPanel->isVisible())
        closeHistoryPanel();
    else
        openHistoryPanel();
}

void MainWindowViewer::openHistoryPanel()
{
    if (historyPanel == nullptr)
        return;

    updateHistoryPanelComic();
    historyPanel->show();
    placeHistoryPanel();
    historyPanel->reload();
    if (showHistoryPanelAction != nullptr)
        showHistoryPanelAction->setChecked(true);

    // the page keeps the keyboard: the panel is a playlist, not a dialog, and the reader turns
    // pages while it is open
    viewer->setFocus();
}

void MainWindowViewer::closeHistoryPanel()
{
    if (historyPanel == nullptr)
        return;

    historyPanel->hide();
    if (showHistoryPanelAction != nullptr)
        showHistoryPanelAction->setChecked(false);

    viewer->setFocus();
}

void MainWindowViewer::placeWebtoonSourceMap()
{
    if (webtoonSourceMap == nullptr || viewer == nullptr) {
        return;
    }

    // The strip lies over the reader area, not over the menus: it follows the
    // view when the window or the history splitter moves it, and the page keeps
    // the whole window to centre itself in.
    const QPoint topLeft = viewer->mapTo(this, QPoint(0, 0));
    const int margin = 8;
    const int maxWidth = qMax(WebtoonSourceMap::MinimumWidth, qMin(int(width() * 0.4), 900));
    const int availableHeight = qMax(0, viewer->height() - 2 * margin);
    int wanted = Configuration::getConfiguration().getWebtoonSourceMapWidth();
    if (Configuration::getConfiguration().getWebtoonSourceMapFit()) {
        // A tall page is seen whole beside the reading page: the strip gives up
        // width until the page fits its height.
        wanted = webtoonSourceMap->fittedWidth(availableHeight, wanted);
    }
    wanted = qBound(WebtoonSourceMap::MinimumWidth, wanted, maxWidth);
    webtoonSourceMap->setFixedWidth(wanted);
    webtoonSourceMap->setGeometry(topLeft.x() + margin, topLeft.y() + margin, wanted, availableHeight);
    webtoonSourceMap->raise();
}

void MainWindowViewer::feedWebtoonSourceImages()
{
    if (webtoonSourceMap == nullptr || viewer == nullptr || !webtoonSourceMap->isVisible()) {
        return;
    }
    const QPair<int, int> range = webtoonSourceMap->visiblePageRange();
    for (int page = range.first; page >= 0 && page <= range.second; ++page) {
        if (webtoonSourceMap->hasPageImage(page)) {
            continue;
        }
        const QImage image = viewer->webtoonPageImage(page);
        if (!image.isNull()) {
            webtoonSourceMap->setPageImage(page, image);
        }
    }
    // The page of the band is needed even before the viewport settles on it.
    for (const Webtoon::Slice &band : viewer->currentWebtoonBands()) {
        if (webtoonSourceMap->hasPageImage(band.sourcePage)) {
            continue;
        }
        const QImage image = viewer->webtoonPageImage(band.sourcePage);
        if (!image.isNull()) {
            webtoonSourceMap->setPageImage(band.sourcePage, image);
        }
    }
    // A strip that never lets a decoded page go keeps every page the reader
    // scrolled past, at full resolution: a long webtoon is gigabytes. Only what
    // the viewport shows survives, plus the band's own pages (W129).
    if (range.first >= 0) {
        webtoonSourceMap->retainPageImages(range.first, range.second);
    }
}

void MainWindowViewer::scheduleWebtoonSourceMapUpdate(bool follow)
{
    if (follow) {
        // The follow is the end of a step: run the one rebuild now, so the strip
        // lands on the restored band before the step returns (W52, W131), and
        // let the queued rebuild of the same step stand down.
        webtoonSourceMapUpdatePending = false;
        updateWebtoonSourceMap();
        if (webtoonSourceMap != nullptr && !webtoonSourceMap->isHidden()) {
            webtoonSourceMap->followCurrentBand();
        }
        return;
    }
    if (webtoonSourceMapUpdatePending) {
        return;
    }
    webtoonSourceMapUpdatePending = true;
    // One step of a session or a page turn emits several signals describing the
    // same state: the strip is rebuilt once, after the step has settled (W131).
    QTimer::singleShot(0, this, [this] {
        if (!webtoonSourceMapUpdatePending) {
            return; // a follow already flushed the step's one rebuild
        }
        webtoonSourceMapUpdatePending = false;
        updateWebtoonSourceMap();
    });
}

void MainWindowViewer::updateWebtoonSourceMap()
{
    if (webtoonSourceMap == nullptr || viewer == nullptr) {
        return;
    }
    ++webtoonSourceMapRefreshes;

    const bool visible = viewer->isWebtoonProcessing() && !viewer->isWebtoonViewSource() &&
            !viewer->goToFlowIsVisible() && Configuration::getConfiguration().getWebtoonSourceMapVisible();
    if (!visible) {
        webtoonSourceMap->hide();
        return;
    }

    // The strip is the whole book: every file page is laid out by its stored
    // size, and only the pages the viewport shows are decoded.
    if (webtoonSourceMapBookPath != currentComicPath) {
        // A page number means another drawing in another book: its rows, its
        // bands and its decoded pages are not this book's.
        webtoonSourceMapBookPath = currentComicPath;
        webtoonSourceMap->resetPageData();
    }
    const int pageCount = viewer->numPages();
    QVector<QSize> sizes;
    sizes.reserve(pageCount);
    for (int page = 0; page < pageCount; ++page) {
        sizes.append(viewer->webtoonPageSize(page));
    }
    webtoonSourceMap->setSourcePages(pageCount, sizes);
    webtoonSourceMap->setBandsEditable(viewer->isWebtoonLineCutActive() && !viewer->isWebtoonCutPreview() &&
                                       !viewer->isWebtoonProvisionalView());

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    if (bands.isEmpty()) {
        webtoonSourceMap->hide();
        return;
    }
    webtoonSourceMap->setBands(bands);
    const Webtoon::UserMarks marks = viewer->webtoonUserMarks();
    webtoonSourceMap->setUserCuts(marks.cuts);
    webtoonSourceMap->setDiscards(marks.discards);
    webtoonSourceMap->setDisabledCuts(marks.disabledCuts);

    if (AppearanceConfiguration *appearance = ThemeManager::instance().getAppearanceConfiguration()) {
        webtoonSourceMap->setBoxColor(appearance->cutInOutColor());
        webtoonSourceMap->setCutColor(appearance->cutInOutColor());
        webtoonSourceMap->setRemovalColor(appearance->cutRemovalColor());
    }
    webtoonSourceMap->setAutomaticColor(QColor(238, 238, 242));
    webtoonSourceMap->setDisabledColor(QColor(140, 140, 148));

    placeWebtoonSourceMap();
    webtoonSourceMap->show();
    webtoonSourceMap->raise();
    feedWebtoonSourceMarks();
    feedWebtoonSourceImages();
}

void MainWindowViewer::feedWebtoonSourceMarks()
{
    if (webtoonSourceMap == nullptr || viewer == nullptr || !webtoonSourceMap->isVisible()) {
        return;
    }
    // The strip is the whole book, so each page it paints carries its own marks.
    // Feeding only the pages of the current slice left every other page without
    // its machine lines and its grey bands, and a right click on one of them
    // built one region out of the whole page.
    QVector<int> pages;
    const QPair<int, int> range = webtoonSourceMap->visiblePageRange();
    for (int page = range.first; page >= 0 && page <= range.second; ++page) {
        pages.append(page);
    }
    for (const Webtoon::Slice &band : viewer->currentWebtoonBands()) {
        if (!pages.contains(band.sourcePage)) {
            pages.append(band.sourcePage);
        }
    }
    for (const int page : std::as_const(pages)) {
        webtoonSourceMap->setBoundaries(page, viewer->webtoonBoundariesForPage(page));
        webtoonSourceMap->setAutomaticBoundaries(page, viewer->webtoonAutomaticBoundariesForPage(page));
        webtoonSourceMap->setCompressedRanges(page, viewer->webtoonCompressedRangesForPage(page));
    }
}

void MainWindowViewer::updateWebtoonUndoActions()
{
    if (webtoonUndoAction == nullptr || webtoonRedoAction == nullptr || viewer == nullptr) {
        return;
    }
    // The layer has a history whenever a sliced webtoon is on screen: the
    // processing mode is a view of that book, not the condition for undoing it.
    const bool canUseLayer = viewer->isWebtoonProcessing() || viewer->isWebtoonSlicingActive();
    webtoonUndoAction->setEnabled(canUseLayer && viewer->canUndoWebtoonLayer());
    webtoonRedoAction->setEnabled(canUseLayer && viewer->canRedoWebtoonLayer());
}

void MainWindowViewer::placeHistoryPanel()
{
    if (historyPanel == nullptr || !historyPanel->isVisible())
        return;

    const bool onTheLeft = Configuration::getConfiguration().getHistoryPanelSide() == YACReader::HistoryPanelOnTheLeft;

    if (!isFullScreen()) {
        // beside the page, in the splitter, taking space: the page narrows instead of being
        // covered
        const bool wasFloating = historyPanel->parentWidget() != historySplitter;
        const int side = onTheLeft ? 0 : 1;
        const auto sizes = historySplitter->sizes();

        // insertWidget also moves a widget that is already in the splitter, which is how the
        // panel changes sides
        historySplitter->insertWidget(side, historyPanel);

        if (!wasFloating && sizes.size() == 2) {
            // keep the width the user dragged it to
            const int width = sizes.at(side);
            const int total = sizes.at(0) + sizes.at(1);
            const int clamped = qBound(180, width, qMax(180, total - 200));
            historySplitter->setSizes(onTheLeft ? QList<int> { clamped, total - clamped }
                                                : QList<int> { total - clamped, clamped });
        } else if (const auto current = historySplitter->sizes(); current.size() == 2) {
            const int width = qBound(180, 320, qMax(180, this->width() - 200));
            const int total = qMax(width + 200, this->width());
            historySplitter->setSizes(onTheLeft ? QList<int> { width, total - width }
                                                : QList<int> { total - width, width });
        }

        historyPanel->show();
        return;
    }

    // fullscreen: the page keeps the whole screen and the panel floats over one side of it
    if (historyPanel->parentWidget() != this)
        historyPanel->setParent(this);

    const int margin = 12;
    const int width = qBound(220, historyPanel->width() > 0 ? historyPanel->width() : 320, qMax(220, this->width() / 2));
    const int x = onTheLeft ? margin : this->width() - margin - width;
    historyPanel->setGeometry(x, margin, width, qMax(1, this->height() - 2 * margin));
    historyPanel->raise();
    historyPanel->show();
}

void MainWindowViewer::updateHistoryPanelComic()
{
    if (historyPanel == nullptr)
        return;

    // The unified list has no library of its own, and a file opened on its own has none
    // either: both only offer the history of every library.
    const bool unified = source.source == OpenComicSource::Unified || source.source == OpenComicSource::UnifiedSearch;
    const quint64 library = (isClient && !unified) ? currentLibraryId() : 0;
    historyPanel->setCurrentComic(library, isClient ? currentComicDB.file.id.value() : 0);
}

void MainWindowViewer::toggleFullScreen()
{
    applyFullScreen(!fullscreen);
}

void MainWindowViewer::applyFullScreen(bool enabled)
{
    if (fullscreen == enabled)
        return;

    if (enabled)
        toFullScreen();
    else
        toNormal();

    fullscreen = enabled;
    Configuration::getConfiguration().setFullScreen(enabled);
    if (toggleFullScreenAction != nullptr)
        toggleFullScreenAction->setChecked(enabled);
}

void MainWindowViewer::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);

    // history: in fullscreen the panel floats, so it has to follow the size of the screen
    if (historyPanel != nullptr && historyPanel->isVisible() && isFullScreen())
        placeHistoryPanel();

    // compare: the title shared by two panes showing the same comic spans the splitter, and
    // the frame of the pair follows the pages.
    placeCompareFrames();
    placeCompareSharedTitle();

    // webtoon: the source strip floats over the reader area, so it follows it.
    placeWebtoonSourceMap();
}

QMenu *MainWindowViewer::createPopupMenu()
{
    QMenu *menu = QMainWindow::createPopupMenu();
    if (menu == nullptr)
        return nullptr;

    // compare: the tools of the comparison are not a toolbar, so the window cannot list them
    // by itself. This is where a right click on the toolbar finds them again once hidden.
    menu->addSeparator();
    menu->addAction(showCompareToolsAction);
    return menu;
}

void MainWindowViewer::onEscapePressed()
{
    // A note over a turned page owns Escape while it is on screen. Otherwise the
    // window-level close action takes the key first and, with the default
    // setting, quits the reader instead of putting the note away.
    if (viewer != nullptr && viewer->isDialogueNoteVisible()) {
        viewer->dismissDialogueNote();
        return;
    }

    // OCR mode owns Escape while it is active: the first press drops the
    // rectangle, the next leaves the mode. Only then does the configured
    // Escape behaviour apply.
    if (viewer != nullptr && viewer->isOcrMode()) {
        cancelActiveMode();
        return;
    }

    // webtoon: the manual cut owns Escape while it is open. It leaves the cut,
    // asking about unsaved work, instead of closing the reader, whatever the
    // Escape option says; the option applies again once the cut is gone.
    if (viewer != nullptr && viewer->isWebtoonLineCutActive()) {
        viewer->requestLeaveWebtoonLineCut();
        return;
    }

    if (Configuration::getConfiguration().getEscapeKeyBehavior() == EscapeCancelsMode) {
        // Cancel the topmost active mode; if none is active this is a no-op (does not quit).
        cancelActiveMode();
        return;
    }

    close();
}

bool MainWindowViewer::cancelActiveMode()
{
    // This order is documented to users in the Options ▸ General ▸ "Escape key" tooltip;
    // keep the two in sync when adding or reordering modes.
    // compare: the comparison view is deliberately not part of this list. Escape keeps the
    // meaning it had before the two panes existed; Shift+K is the way out of a comparison.
    if (viewer->isOcrMode()) {
        if (viewer->isOcrSelecting() || !viewer->ocrSelection().isEmpty()) {
            viewer->cancelOcrSelection();
            return true;
        }
        closeOcrPanel();
        return true;
    }

    if (viewer->isWebtoonLineCutActive()) {
        // The cut asks before it goes; a Cancel keeps the reader in it.
        viewer->requestLeaveWebtoonLineCut();
        return true;
    }

    // page-edit: mark mode is a mode of the reader, so Escape leaves it before
    // closing the window. The marks stay: they are kept per book and stay on the
    // pages they were put on.
    if (viewer->isMarkMode()) {
        toggleMarkMode();
        return true;
    }

    // compare: the loupe is shared by the two panes, so cancelling it closes it on both.
    if (viewer->magnifyingGlassIsVisible() || (compareRightViewer != nullptr && compareRightViewer->magnifyingGlassIsVisible())) {
        viewer->hideMagnifyingGlass();
        if (compareRightViewer != nullptr)
            compareRightViewer->hideMagnifyingGlass();
        updateMagnifyingGlassAction();
        return true;
    }

    if (viewer->translatorIsVisible()) {
        viewer->animateHideTranslator();
        return true;
    }

    if (viewer->goToFlowIsVisible()) {
        viewer->animateHideGoToFlow();
        return true;
    }

    if (historyPanel != nullptr && historyPanel->isVisible()) {
        closeHistoryPanel();
        return true;
    }

    if (fullscreen) {
        toggleFullScreen();
        return true;
    }

    return false;
}

void MainWindowViewer::toFullScreen()
{
    fromMaximized = this->isMaximized();

    hideToolBars();
    viewer->hide();
    viewer->fullscreen = true; // TODO, change by the right use of windowState();
    geometryBeforeFullScreen = saveGeometry();
    setWindowState(Qt::WindowFullScreen);
    viewer->show();
    if (viewer->magnifyingGlassIsVisible())
        viewer->showMagnifyingGlass();
    placeHistoryPanel();
}

void MainWindowViewer::toNormal()
{
    // show all
    viewer->hide();
    viewer->fullscreen = false; // TODO, change by the right use of windowState();
    // viewer->hideMagnifyingGlass();
    if (fromMaximized)
        showMaximized();
    else
        showNormal();

    if (Configuration::getConfiguration().getShowToolbars())
        showToolBars();
    viewer->show();
    if (viewer->magnifyingGlassIsVisible())
        viewer->showMagnifyingGlass();
    placeHistoryPanel();
}

void MainWindowViewer::toggleToolBars()
{
    toolbars ? hideToolBars() : showToolBars();

    Configuration::getConfiguration().setShowToolbars(toolbars);
#ifndef Y_MAC_UI
    comicToolBar->setMovable(false);
#endif
}
void MainWindowViewer::hideToolBars()
{
    // hide all
    this->comicToolBar->hide();
    toolbars = false;
    if (toggleToolBarsAction != nullptr)
        toggleToolBarsAction->setChecked(false);
}

void MainWindowViewer::showToolBars()
{
    this->comicToolBar->show();
    toolbars = true;
    if (toggleToolBarsAction != nullptr)
        toggleToolBarsAction->setChecked(true);
}
void MainWindowViewer::fitToWidth()
{
    if (fitWebtoonDisplay(YACReader::FitMode::ToWidth))
        return;
    Configuration::getConfiguration().setFitMode(YACReader::FitMode::ToWidth);
    refreshPaneScales();
}
void MainWindowViewer::fitToHeight()
{
    if (fitWebtoonDisplay(YACReader::FitMode::ToHeight))
        return;
    Configuration::getConfiguration().setFitMode(YACReader::FitMode::ToHeight);
    refreshPaneScales();
}

void MainWindowViewer::toggleWidthHeight()
{
    // Only switch to "Fit to height" when we're in "Fit to width", in whichever
    // view owns the fit now.
    Viewer *pane = activePane().viewer;
    const int fit = pane != nullptr ? pane->currentDisplayFit()
                                    : int(Configuration::getConfiguration().getFitMode());
    if (fit == int(YACReader::FitMode::ToWidth)) {
        adjustHeightAction->trigger();
    }
    // Default to "Fit to width" in all other cases
    else {
        adjustWidthAction->trigger();
    }
}
void MainWindowViewer::checkNewVersion()
{
    Configuration &conf = Configuration::getConfiguration();
    QDate lastCheck = conf.getLastVersionCheck();
    QDate current = QDate::currentDate();
    if (lastCheck.isNull() || lastCheck.daysTo(current) >= conf.getNumDaysBetweenVersionChecks()) {
        versionChecker = new HttpVersionChecker();

        connect(versionChecker, &HttpVersionChecker::newVersionDetected,
                this, &MainWindowViewer::newVersion);

        QTimer::singleShot(100, versionChecker, &HttpVersionChecker::get);

        conf.setLastVersionCheck(current);
    }
}

void MainWindowViewer::processReset()
{
    closeOcrPanel();

    // page-edit: mark mode belongs to the comic on screen, and there is none.
    if (viewer != nullptr && viewer->isMarkMode()) {
        viewer->setMarkMode(false);
    }
    updatePreviewPanel();

    // The window itself unloading a pane (a swap, a comic change, a deletion) is not the user
    // closing the left comic: leaveComparison() would end the comparison under their feet.
    if (adjustingCompare)
        return;

    // A comic the user closed: there is nothing to compare it with any more.
    if (isComparing()) {
        leaveComparison();
        return;
    }

    disableActions();
    refreshPrevNextActions();
}

QString MainWindowViewer::ocrCaptureNotes() const
{
    QString mouseLine;
    switch (Configuration::getConfiguration().getMouseMode()) {
    case LeftRightNavigation:
        mouseLine = tr("Left click: used to turn to the next page, right click to the previous one. "
                       "Now the left button draws the rectangle, and a click does nothing.");
        break;
    case HotAreas:
        mouseLine = tr("Click on a half of the page: used to turn the page. "
                       "Now the left button draws the rectangle, and a click does nothing.");
        break;
    case Normal:
    default:
        mouseLine = tr("Left drag: used to move the page. "
                       "Now it draws the rectangle, and a click does nothing.");
        break;
    }

    const QString captureKey = ShortcutsManager::getShortcutsManager()
                                       .getShortcut(QStringLiteral(OCR_CAPTURE_ACTION_Y));
    const QString saveKey = ShortcutsManager::getShortcutsManager()
                                    .getShortcut(QStringLiteral(SAVE_ACTION_Y));

    QStringList lines;
    // Three short paragraphs instead of five: the panel is narrow and every extra
    // wrapped line pushed the recognized text into the filename row.
    lines.append(mouseLine);
    lines.append(tr("%1 saves the capture. Esc drops the rectangle first, then leaves the mode "
                    "(it used to close the reader).")
                         .arg(saveKey.isEmpty() ? tr("no key") : saveKey));
    lines.append(tr("Still available: page turns, wheel, side buttons, go-to window, Ctrl+wheel zoom. "
                    "Leave capture mode (%1) to use the old action.")
                         .arg(captureKey));
    return lines.join(QLatin1Char('\n'));
}

void MainWindowViewer::startOcrCapture()
{
    if (viewer == nullptr || viewer->isInComparisonMode() || viewer->numPages() == 0) {
        return;
    }
    // page-edit: one mode at a time; the capture would draw over the marks.
    if (viewer->isMarkMode()) {
        viewer->showNotification(tr("Leave mark mode before capturing a page (%1)")
                                         .arg(ShortcutsManager::getShortcutsManager().getShortcut(MARK_MODE_ACTION_Y)));
        return;
    }
    if (viewer->isOcrMode()) {
        closeOcrPanel();
        return;
    }

    if (ocrPanel == nullptr) {
        ocrPanel = new Ocr::Panel(this);
    }
    ocrPanel->setCaptureNotes(ocrCaptureNotes());
    if (ocrController == nullptr) {
        ocrController = new Ocr::Controller(viewer, ocrPanel, ocrService, this);
        connect(ocrController, &Ocr::Controller::modelManagerRequested, this, &MainWindowViewer::openOcrModelManager);
        connect(ocrController, &Ocr::Controller::saveConfirmationRequested,
                this, &MainWindowViewer::showOcrSaveConfirmation);
        // When the capture left after the save, the workspace and its card are
        // already gone: this notice is the only confirmation of the written file.
        connect(ocrController, &Ocr::Controller::saved, this, [this](const QString &path) {
            if (ocrPanel != nullptr && !ocrPanel->isVisible() && viewer != nullptr)
                viewer->showNotification(tr("Saved %1").arg(QFileInfo(path).fileName()));
        });
    }

    refreshOcrSaveContext();

    viewer->setOcrMode(true);
    if (!viewer->isOcrMode()) {
        return;
    }
    ocrController->activate();
    updateSaveActionState();
    ocrPanel->refreshSaveButtonText();
    ocrPanel->setDrawing(false);
}

void MainWindowViewer::refreshOcrSaveContext()
{
    if (ocrController == nullptr) {
        return;
    }

    Ocr::Controller::SaveContext context;
    context.comic = comicBaseName(currentComicPath);
    if (context.comic.isEmpty()) {
        context.comic = QFileInfo(currentComicPath).fileName();
    }

    const QString libraryRoot = libraryRootForFile(currentComicPath);
    // An official-library folder must not be upgraded or touched. Give it
    // a hidden capture folder of its own instead of creating
    // .yacreaderunilibrary next to its database.
    context.outputDirectory = YACReader::OcrCapture::defaultOutputDirectory(libraryRoot);

    const auto &info = currentComicDB.info;
    context.metadata.insert(QStringLiteral("series"), info.series.toString());
    context.metadata.insert(QStringLiteral("number"), info.number.toString());
    context.metadata.insert(QStringLiteral("title"), info.title.toString());
    context.metadata.insert(QStringLiteral("volume"), info.volume.toString());
    context.metadata.insert(QStringLiteral("writer"), info.getWriters().join(QStringLiteral(", ")));
    context.metadata.insert(QStringLiteral("penciller"), info.getPencillers().join(QStringLiteral(", ")));
    context.metadata.insert(QStringLiteral("publisher"), info.publisher.toString());
    context.metadata.insert(QStringLiteral("tags"), info.getTags().join(QStringLiteral(", ")));
    context.metadata.insert(QStringLiteral("genre"), info.genere.toString());
    ocrController->setSaveContext(context);
}

void MainWindowViewer::resetOcrSessionForNewComic()
{
    if (ocrController == nullptr || viewer == nullptr || !viewer->isOcrMode()) {
        return;
    }

    // Capture mode stays on across comics - that is how a page-by-page run
    // works - but the rectangle, the text and the last saved file named the
    // comic that just left. The panel settings and the folder stay: they are the
    // user's, not the comic's.
    ocrController->resetForComic();
    refreshOcrSaveContext();
}

void MainWindowViewer::showOcrSaveConfirmation(const QString &message, const QString &confirmText)
{
    if (ocrSaveConfirmDialog != nullptr) {
        ocrSaveConfirmDialog->close();
    }

    auto *dialog = new Ocr::SaveConfirmDialog(message, confirmText, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    ocrSaveConfirmDialog = dialog;
    connect(dialog, &QDialog::accepted, this, [this] {
        if (ocrController != nullptr) {
            ocrController->confirmPendingSave();
        }
    });
    connect(dialog, &QDialog::rejected, this, [this] {
        if (ocrController != nullptr) {
            ocrController->cancelPendingSave();
        }
    });
    // open(), not exec(): the reader stays blocked by the window modality but the
    // question does not own a nested event loop. Its own Ctrl+S answers it.
    dialog->open();
    // QDialog usually centres itself on the parent, but that depends on the
    // platform plugin; the save prompt is expected in the middle of the reader.
    dialog->adjustSize();
    dialog->move(geometry().center() - dialog->rect().center());
}

void MainWindowViewer::closeOcrPanel()
{
    // A question about a save belongs to the capture session it was asked for.
    if (ocrSaveConfirmDialog != nullptr) {
        ocrSaveConfirmDialog->close();
    }
    if (ocrController != nullptr) {
        ocrController->cancel();
    }
    if (ocrPanel != nullptr) {
        ocrPanel->hide();
    }
    if (viewer != nullptr && viewer->isOcrMode()) {
        viewer->setOcrMode(false);
    }
}

// page-edit: the reader's own page removal. `Shift+N` opens the mode, Backspace
// marks the page on screen, and the one save key writes a new file without the
// marked pages. The original is only ever read.
void MainWindowViewer::toggleMarkMode()
{
    if (viewer == nullptr) {
        return;
    }
    if (viewer->numPages() <= 0 && viewer->virtualPageCount() <= 0) {
        viewer->showNotification(tr("Open a comic before marking pages"));
        return;
    }
    if (!viewer->isMarkMode()) {
        // One mode at a time, and each one says where to leave the other.
        if (viewer->isInComparisonMode()) {
            viewer->showNotification(tr("Leave the comparison before marking pages (%1)")
                                             .arg(ShortcutsManager::getShortcutsManager().getShortcut(COMPARE_EXIT_ACTION_Y)));
            return;
        }
        if (viewer->isOcrMode()) {
            viewer->showNotification(tr("Leave OCR capture before marking pages (%1)")
                                             .arg(ShortcutsManager::getShortcutsManager().getShortcut(OCR_CAPTURE_ACTION_Y)));
            return;
        }
        if (viewer->isWebtoonSlicingActive() && !viewer->isWebtoonSlicingComplete()) {
            viewer->showNotification(tr("Wait until the cut table is ready before marking the sliced pages"));
            return;
        }
    }

    viewer->toggleMarkMode();

    // setMarkMode() refuses too; the menu entry follows the reader it refused on.
    if (markModeAction != nullptr) {
        const QSignalBlocker blocker(markModeAction);
        markModeAction->setChecked(viewer->isMarkMode());
    }

    // Everything else happens where the mode changes: `markModeChanged` lays the
    // rail and the plan out, hands the keys over and gives the save action its
    // state again, entering and leaving alike. Doing it here as well would build
    // the two panels twice for one key press. The preview switch is the one thing
    // the window keeps: it stays off on the way out until the key asks for its
    // rule again.
    if (!viewer->isMarkMode()) {
        updatePreviewCutState();
    }
}

void MainWindowViewer::markInPoint()
{
    if (viewer == nullptr || !viewer->isMarkMode()) {
        return;
    }
    const int page = viewer->markInPoint();
    if (page < 0) {
        viewer->showNotification(tr("No page on screen to mark"));
    } else {
        viewer->showNotification(tr("In point at page %1").arg(page + 1));
    }
    updateSaveActionState();
}

void MainWindowViewer::markOutPoint()
{
    if (viewer == nullptr || !viewer->isMarkMode()) {
        return;
    }
    const int page = viewer->markOutPoint();
    if (page < 0) {
        viewer->showNotification(tr("The out point must not be before the in point"));
    } else {
        viewer->showNotification(tr("Out point at page %1").arg(page + 1));
    }
    updateSaveActionState();
}

void MainWindowViewer::undoCutPlan()
{
    if (viewer == nullptr || !viewer->isMarkMode()) {
        return;
    }
    if (viewer->undoCutPlan()) {
        viewer->showNotification(tr("Cut plan: one step back"));
    }
}

void MainWindowViewer::redoCutPlan()
{
    if (viewer == nullptr || !viewer->isMarkMode()) {
        return;
    }
    if (viewer->redoCutPlan()) {
        viewer->showNotification(tr("Cut plan: one step forward"));
    }
}

void MainWindowViewer::jumpToCutPlanStep(int index)
{
    if (viewer == nullptr || !viewer->isMarkMode()) {
        return;
    }
    if (viewer->jumpToCutPlanStep(index)) {
        viewer->showNotification(tr("Cut plan: step %1").arg(index + 1));
    }
}

void MainWindowViewer::goToPreviousCutSegment()
{
    goToCutSegment(-1);
}

void MainWindowViewer::goToNextCutSegment()
{
    goToCutSegment(1);
}

void MainWindowViewer::goToCutSegment(int direction)
{
    if (viewer == nullptr || cutSegmentPanel == nullptr || !viewer->isMarkMode()) {
        return;
    }
    const int page = viewer->markTargetPage();
    if (page < 0) {
        return;
    }
    const int target = direction > 0 ? cutSegmentPanel->pageAfter(page) : cutSegmentPanel->pageBefore(page);
    if (target >= 0) {
        viewer->goTo(static_cast<unsigned int>(target));
    }
}

void MainWindowViewer::jumpToCutSegmentStart()
{
    if (viewer == nullptr || cutSegmentPanel == nullptr || !viewer->isMarkMode()) {
        return;
    }
    const int page = viewer->markTargetPage();
    if (page < 0) {
        return;
    }
    const int row = cutSegmentPanel->rowAtOrBefore(page);
    if (row >= 0) {
        viewer->goTo(static_cast<unsigned int>(cutSegmentPanel->segment(row).range.first));
    }
}

void MainWindowViewer::jumpToCutSegmentEnd()
{
    if (viewer == nullptr || cutSegmentPanel == nullptr || !viewer->isMarkMode()) {
        return;
    }
    const int page = viewer->markTargetPage();
    if (page < 0) {
        return;
    }
    const int row = cutSegmentPanel->rowAtOrBefore(page);
    if (row < 0) {
        return;
    }
    const PageEdit::CutSegment segment = cutSegmentPanel->segment(row);
    const int target = segment.range.closed() ? segment.range.last : segment.range.first;
    viewer->goTo(static_cast<unsigned int>(target));
}

void MainWindowViewer::syncCutModeKeys()
{
    if (viewer == nullptr) {
        return;
    }
    const bool cut = viewer->isMarkMode();
    const bool loaded = cut ? viewer->cutPageCount() > 0 : viewer->numPages() > 0;
    for (auto *action : { markInAction, markOutAction, markInArrowAction, markOutArrowAction }) {
        if (action != nullptr) {
            action->setEnabled(cut && loaded);
        }
    }
    if (markPageAction != nullptr) {
        markPageAction->setEnabled(cut && loaded);
    }
    // The segment list's keys belong to the marks: with nothing to walk they
    // stay off, and outside the mode PageUp / PageDown keep scrolling the page.
    const bool hasSegments = !viewer->cutRanges().isEmpty() || viewer->markedPageCount() > 0;
    for (auto *action : { cutPrevSegmentAction, cutNextSegmentAction, cutSegmentStartAction, cutSegmentEndAction }) {
        if (action != nullptr) {
            action->setEnabled(cut && loaded && hasSegments);
        }
    }
    if (previewCutAction != nullptr) {
        previewCutAction->setEnabled(!cut && loaded && viewer != nullptr && !isComparing() && !viewer->isWebtoonSlicingActive());
        previewCutAction->setChecked(viewer != nullptr && viewer->isPreviewCutActive());
    }
    // The undo history belongs to the plan of the book on screen, so it is only
    // walkable in cut mode and only where there is somewhere to go. The two
    // tiles and the rail's gear menu are told the same two answers.
    const bool canUndo = cut && viewer->canUndoCutPlan();
    const bool canRedo = cut && viewer->canRedoCutPlan();
    if (cutUndoAction != nullptr) {
        cutUndoAction->setEnabled(canUndo);
    }
    if (cutRedoAction != nullptr) {
        cutRedoAction->setEnabled(canRedo);
    }
    if (cutSegmentPanel != nullptr) {
        cutSegmentPanel->setHistoryState(canUndo, canRedo);
    }
    if (cutFlowPanel != nullptr) {
        cutFlowPanel->setHistoryState(canUndo, canRedo);
    }
    updateCutSplitActionState();
    if (!cut) {
        // These are not in setActionsEnabled()'s list, so leaving the mode has
        // to give them back here. The move keys belong to an open comic.
        const bool loaded = viewer->numPages() > 0;
        if (openAction != nullptr) {
            openAction->setEnabled(true);
        }
        if (permanentlyDeleteComicAction != nullptr) {
            permanentlyDeleteComicAction->setEnabled(true);
        }
        if (moveUpAction != nullptr) {
            moveUpAction->setEnabled(loaded);
        }
        if (moveDownAction != nullptr) {
            moveDownAction->setEnabled(loaded);
        }
        return;
    }
    // The reader keeps these keys outside the mode; inside it they belong to the
    // cut actions. The whole-comic deletion keys are off so a slip cannot delete
    // the book being edited. The bare arrows are not borrowed: they keep
    // scrolling the page, which is what a reader expects from them.
    for (auto *action : { static_cast<QAction *>(showInfoAction),
                          static_cast<QAction *>(openAction),
                          static_cast<QAction *>(deleteComicAction),
                          static_cast<QAction *>(permanentlyDeleteComicAction) }) {
        if (action != nullptr) {
            action->setEnabled(false);
        }
    }
}

void MainWindowViewer::updateCutSplitActionState()
{
    if (cutSplitRowAction == nullptr) {
        return;
    }
    cutSplitRowAction->setEnabled(viewer != nullptr && viewer->isMarkMode() && viewer->cutPageCount() > 0 && cutSegmentPanel != nullptr && cutSegmentPanel->canSplitCurrentRow());
}

void MainWindowViewer::updatePreviewPanel()
{
    if (previewCutPanel == nullptr || viewer == nullptr) {
        return;
    }
    const bool show = viewer->isPreviewCutActive() && viewer->numPages() > 0 && !viewer->isMarkMode() && !isComparing() && !viewer->isWebtoonSlicingActive();
    previewCutPanel->setVisible(show);
    if (!show) {
        return;
    }

    previewCutPanel->setRule(viewer->previewCutRule());
    const PageEdit::Selection selection = viewer->selectionForRule(viewer->previewCutRule());
    previewCutPanel->setCounts(selection.valid ? selection.keep.size() : viewer->numPages(), viewer->numPages());
    previewCutPanel->setKeyText(ShortcutsManager::getShortcutsManager().getShortcut(PREVIEW_CUT_ACTION_Y));
    // The place belongs to the panel: it reads the shared store the first time it
    // is shown and keeps following the page area from then on.
}

void MainWindowViewer::updateCutFlowPlan()
{
    if (viewer == nullptr || !viewer->isMarkMode()) {
        return;
    }
    if (cutFlowPanel != nullptr) {
        cutFlowPanel->setPlan(viewer->segments(), viewer->removedPages(), viewer->cutPathKey(), viewer->cutPageCount());
    }
    updateCutSegmentPanel();
}

void MainWindowViewer::feedCutRailThumbnails()
{
    if (viewer == nullptr || cutFlowPanel == nullptr || !viewer->isMarkMode()) {
        return;
    }
    const int current = viewer->cutPageIndex();
    cutFlowPanel->setCurrentPage(current);
    if (!viewer->cutModeUsesSlicedPages() || current < 0) {
        return;
    }

    // The rail decodes the bytes it already has and asks for none; a window
    // around the page is enough for the cells the reader can see, and the
    // source page is decoded once for all of its slices.
    const int count = viewer->cutPageCount();
    const int first = qMax(0, current - 12);
    const int last = qMin(count - 1, current + 12);
    for (int page = first; page <= last; ++page) {
        if (!cutFlowPanel->railIcon(page).isNull()) {
            continue;
        }
        const QImage image = viewer->cutPageImage(page);
        if (image.isNull()) {
            continue;
        }
        QByteArray bytes;
        QBuffer buffer(&bytes);
        if (!buffer.open(QIODevice::WriteOnly)) {
            continue;
        }
        if (image.save(&buffer, "PNG")) {
            cutFlowPanel->setImageReady(page, bytes);
        }
    }
}

void MainWindowViewer::updateCutSegmentPanel()
{
    if (cutSegmentPanel == nullptr || viewer == nullptr) {
        return;
    }
    ShortcutsManager &shortcuts = ShortcutsManager::getShortcutsManager();
    cutSegmentPanel->setKeyHints(shortcuts.getShortcut(MARK_IN_ACTION_Y),
                                 shortcuts.getShortcut(MARK_OUT_ACTION_Y),
                                 shortcuts.getShortcut(MARK_PAGE_ACTION_Y),
                                 shortcuts.getShortcut(CUT_PREV_SEGMENT_ACTION_Y),
                                 shortcuts.getShortcut(CUT_NEXT_SEGMENT_ACTION_Y),
                                 shortcuts.getShortcut(CUT_SEGMENT_START_ACTION_Y),
                                 shortcuts.getShortcut(CUT_SEGMENT_END_ACTION_Y),
                                 shortcuts.getShortcut(CUT_SPLIT_ROW_ACTION_Y));
    cutSegmentPanel->setPlan(viewer->cutRanges(), viewer->markedPages(), viewer->cutPageCount());
    const int page = viewer->cutPageIndex();
    cutSegmentPanel->setCurrentPage(page >= 0 ? page : viewer->getCurrentPageNumber());

    // The steps are named here, not in the model: the panel holds the plan, the
    // window holds the words, and only the window can translate them.
    const YACReader::PageEdit::PlanHistory &history = viewer->cutPlanHistory();
    QStringList labels;
    labels.reserve(history.count());
    for (int index = 0; index < history.count(); ++index) {
        const YACReader::PageEdit::PlanStep &step = history.step(index);
        switch (step.kind) {
        case YACReader::PageEdit::PlanEditKind::Open:
            labels << tr("Opened");
            break;
        case YACReader::PageEdit::PlanEditKind::SetIn:
            labels << tr("In point: page %1").arg(step.page + 1);
            break;
        case YACReader::PageEdit::PlanEditKind::SetOut:
            labels << tr("Out point: page %1").arg(step.page + 1);
            break;
        case YACReader::PageEdit::PlanEditKind::MarkPage:
            labels << tr("Marked page %1 for removal").arg(step.page + 1);
            break;
        case YACReader::PageEdit::PlanEditKind::UnmarkPage:
            labels << tr("Unmarked page %1").arg(step.page + 1);
            break;
        case YACReader::PageEdit::PlanEditKind::UnmarkRun:
            labels << tr("Removal marks cleared: pages %1–%2").arg(step.range.first + 1).arg(step.range.last + 1);
            break;
        case YACReader::PageEdit::PlanEditKind::RemoveRange:
            labels << tr("Segment removed: pages %1–%2").arg(step.range.first + 1).arg(step.range.last + 1);
            break;
        case YACReader::PageEdit::PlanEditKind::RemoveSegments:
            labels << (step.count > 1 ? tr("Removed %1 segments").arg(step.count) : tr("Segment removed"));
            break;
        case YACReader::PageEdit::PlanEditKind::SplitRange:
            labels << tr("Split at page %1").arg(step.page + 1);
            break;
        case YACReader::PageEdit::PlanEditKind::ClearAll:
            labels << tr("All cut marks cleared");
            break;
        }
    }
    cutSegmentPanel->setHistory(labels, history.currentIndex());
    // The split key is the Split tile's: its enabled state followed the plan.
    updateCutSplitActionState();
    updateCutSegmentRule();
}

void MainWindowViewer::updateCutSegmentRule()
{
    if (cutSegmentPanel == nullptr || viewer == nullptr) {
        return;
    }
    const PageEdit::Selection selection = viewer->selectionForRule(viewer->previewCutRule());
    cutSegmentPanel->setRuleSummary(viewer->previewCutRule(),
                                    selection.keep.size(),
                                    viewer->cutPageCount(),
                                    !viewer->cutRanges().isEmpty() || viewer->markedPageCount() > 0);
}

void MainWindowViewer::saveCutSegmentWidth()
{
    if (settings == nullptr || comparisonSplitter == nullptr || cutSegmentSlot == nullptr) {
        return;
    }
    // Only while the slot is one of the splitter's columns: leaving cut mode
    // hands it back to the window, and that width says nothing about the plan.
    if (cutSegmentSlot->parentWidget() != comparisonSplitter) {
        return;
    }
    const int width = cutSegmentSlot->width();
    if (width <= 0) {
        return;
    }
    settings->setValue(QStringLiteral("cutSegmentWidth"),
                       qBound(PageEdit::CutSegmentPanel::MinWidth, width, PageEdit::CutSegmentPanel::MaxWidth));
}

void MainWindowViewer::restoreCutSegmentWidth()
{
    if (settings == nullptr || comparisonSplitter == nullptr || cutSegmentSlot == nullptr) {
        return;
    }
    const int index = comparisonSplitter->indexOf(cutSegmentSlot);
    if (index < 0) {
        return;
    }
    const QList<int> sizes = comparisonSplitter->sizes();
    if (index >= sizes.size() || sizes.at(index) <= 0) {
        // The splitter has not laid its columns out yet; the panel's size hint
        // gives it DefaultWidth until the first drag or the next entry.
        return;
    }
    const int stored = qBound(PageEdit::CutSegmentPanel::MinWidth,
                              settings->value(QStringLiteral("cutSegmentWidth"),
                                              PageEdit::CutSegmentPanel::DefaultWidth)
                                      .toInt(),
                              PageEdit::CutSegmentPanel::MaxWidth);
    const int delta = stored - sizes.at(index);
    if (delta == 0) {
        return;
    }
    // The page column gives or takes the difference: it is the one that can
    // afford it, and the segment column never steals the page's minimum.
    int widest = -1;
    for (int column = 0; column < sizes.size(); ++column) {
        if (column != index && (widest < 0 || sizes.at(column) > sizes.at(widest))) {
            widest = column;
        }
    }
    if (widest < 0) {
        return;
    }
    QList<int> restored = sizes;
    restored[index] = stored;
    restored[widest] = qMax(1, sizes.at(widest) - delta);
    // Restoring is not a drag: it must not write the value back as if it were.
    const QSignalBlocker blocker(comparisonSplitter);
    comparisonSplitter->setSizes(restored);
}

void MainWindowViewer::showCutFlow(bool visible)
{
    if (comparisonSplitter == nullptr || cutFlowSlot == nullptr || cutSegmentSlot == nullptr) {
        return;
    }
    // The rail and the segment list are splitter children only while the mode is
    // on: with the mode off the window keeps the three columns the comparison and
    // the history panel expect, and no extra splitter handles.
    if (visible) {
        if (comparisonSplitter->indexOf(cutFlowSlot) < 0) {
            comparisonSplitter->insertWidget(1, cutFlowSlot);
            comparisonSplitter->setStretchFactor(1, 0);
        }
        if (comparisonSplitter->indexOf(cutSegmentSlot) < 0) {
            comparisonSplitter->addWidget(cutSegmentSlot);
            comparisonSplitter->setStretchFactor(comparisonSplitter->indexOf(cutSegmentSlot), 0);
        }
        cutFlowSlot->show();
        cutSegmentSlot->show();
        // The splitter has no sizes for the slot until it has laid the new
        // column out, so the stored width is applied once more when it has.
        restoreCutSegmentWidth();
        QTimer::singleShot(0, this, [this] { restoreCutSegmentWidth(); });
        comparisonSplitter->setStretchFactor(comparisonSplitter->indexOf(historySplitter), 1);
    } else {
        // The width belongs to the mode: remember it before the slot leaves the
        // splitter, then hand the slot back to the window.
        saveCutSegmentWidth();
        // QSplitter has no removeWidget(): handing a slot back to the window
        // takes it out of the splitter without deleting it.
        if (comparisonSplitter->indexOf(cutFlowSlot) >= 0) {
            cutFlowSlot->setParent(this);
        }
        if (comparisonSplitter->indexOf(cutSegmentSlot) >= 0) {
            cutSegmentSlot->setParent(this);
        }
        cutFlowSlot->hide();
        cutSegmentSlot->hide();
        // A choice belongs to the list it was made in; the next mode starts
        // with nothing chosen.
        if (cutSegmentPanel != nullptr) {
            cutSegmentPanel->clearSelection();
        }
        comparisonSplitter->setStretchFactor(comparisonSplitter->indexOf(historySplitter), 1);
    }
}

void MainWindowViewer::togglePreviewCut(bool enabled)
{
    if (viewer == nullptr) {
        return;
    }

    // Turning it off, or asking again while it is on: the key is a toggle, and
    // only the way in asks for a rule.
    if (!enabled || viewer->isPreviewCutActive()) {
        if (previewCutAction != nullptr) {
            previewCutAction->setChecked(false);
        }
        viewer->setPreviewCutActive(false);
        updatePreviewCutState();
        updatePreviewPanel();
        return;
    }

    if (viewer->numPages() <= 0) {
        viewer->showNotification(tr("Open a comic before previewing a cut"));
        previewCutAction->setChecked(false);
        return;
    }
    if (viewer->isMarkMode()) {
        viewer->showNotification(tr("Leave cut mode before previewing (%1)")
                                         .arg(ShortcutsManager::getShortcutsManager().getShortcut(MARK_MODE_ACTION_Y)));
        previewCutAction->setChecked(false);
        return;
    }
    if (isComparing()) {
        viewer->showNotification(tr("Leave the comparison before previewing"));
        previewCutAction->setChecked(false);
        return;
    }
    if (viewer->isWebtoonSlicingActive()) {
        viewer->showNotification(tr("Turn off webtoon slicing before previewing"));
        previewCutAction->setChecked(false);
        return;
    }

    // Nothing to ask when the book has no marks at all: the three rules would
    // all show the same pages.
    if (viewer->cutRanges().isEmpty() && viewer->markedPageCount() == 0) {
        viewer->showNotification(tr("No cut plan to preview yet; mark pages in cut mode first"));
        previewCutAction->setChecked(false);
        return;
    }

    if (previewRuleDialog != nullptr) {
        previewRuleDialog->raise();
        previewRuleDialog->activateWindow();
        return;
    }

    auto *dialog = new PageEdit::PreviewRuleDialog(viewer->previewCutRule(), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    previewRuleDialog = dialog;

    connect(dialog, &QDialog::accepted, this, [this, dialog] {
        // The rule is remembered per comic by the plan store: setPreviewCutRule()
        // writes it back to this book, so the next question defaults to it.
        viewer->setPreviewCutRule(dialog->rule());
        viewer->setPreviewCutActive(true);
        if (previewCutAction != nullptr) {
            previewCutAction->setChecked(true);
        }
        updatePreviewCutState();
        updatePreviewPanel();
        const PageEdit::Selection choice = viewer->selectionForRule(viewer->previewCutRule());
        if (choice.valid && choice.noOp) {
            viewer->showNotification(tr("Preview: this rule keeps every page. The panel on the page switches the rule."),
                                     5000);
        } else if (choice.valid) {
            viewer->showNotification(tr("Preview: showing %1 of %2 pages. The panel on the page switches the rule.")
                                             .arg(choice.keep.size())
                                             .arg(viewer->numPages()),
                                     5000);
        }
    });
    connect(dialog, &QDialog::rejected, this, [this] {
        if (previewCutAction != nullptr) {
            previewCutAction->setChecked(false);
        }
        updatePreviewCutState();
        updatePreviewPanel();
    });

    dialog->open();
}

void MainWindowViewer::updatePreviewCutState()
{
    if (previewCutAction == nullptr || viewer == nullptr) {
        return;
    }
    previewCutAction->setChecked(viewer->isPreviewCutActive());
    previewCutAction->setEnabled(viewer->numPages() > 0 && !viewer->isMarkMode() && !isComparing() && !viewer->isWebtoonSlicingActive());
    updatePreviewPanel();
}

void MainWindowViewer::markCurrentPage()
{
    if (viewer == nullptr || !viewer->isMarkMode()) {
        return;
    }
    // One mark names one page. A double page (or a joined spread) shows two, so
    // the reader is asked to read single pages instead of the reader guessing
    // which half was meant; the rail still marks either page on its own.
    if (viewer->currentViewShowsTwoPages()) {
        viewer->showNotification(tr("Two pages are on screen: press %1 for single pages, then mark")
                                         .arg(ShortcutsManager::getShortcutsManager().getShortcut(DOUBLE_PAGE_ACTION_Y)),
                                 4000);
        return;
    }
    if (viewer->toggleCurrentPageMark() < 0) {
        viewer->showNotification(tr("No page on screen to mark"));
    }
}

// One key, four saves. digikam does the same with its standard save action: the
// concept is one, the mode decides what it does, and the action is disabled when
// the mode has nothing to save.
QHash<QString, QString> MainWindowViewer::webtoonKeyHints() const
{
    // The key each tool is run by, as the reader sees it. The action is the
    // source, so a rebind is shown before it is written back, and a tool that
    // has none shows an empty line instead of "unbound".
    const auto native = [](const QAction *action) {
        return action != nullptr ? action->shortcut().toString(QKeySequence::NativeText) : QString();
    };

    QHash<QString, QString> keys;
    keys.insert(QStringLiteral("webtoonDrawLine"), native(drawLineAction));
    keys.insert(QStringLiteral("webtoonUndo"), native(webtoonUndoAction));
    keys.insert(QStringLiteral("webtoonRedo"), native(webtoonRedoAction));
    // One save key, printed on the button it will actually run: Ctrl+S saves and
    // stays, or saves and exits, by the setting. The other button keeps its name
    // and loses the key, so the same key never appears twice.
    const bool saveAndExit = Configuration::getConfiguration().getWebtoonCutSaveAndExit();
    keys.insert(QStringLiteral("webtoonSave"), saveAndExit ? QString() : native(saveAction));
    keys.insert(QStringLiteral("webtoonSaveExit"), saveAndExit ? native(saveAction) : QString());
    // The two delete keys are not remappable: they exist only while the manual
    // cut is open, and the tooltip names both.
    keys.insert(QStringLiteral("webtoonDeleteLine"),
                QKeySequence(Qt::Key_Delete).toString(QKeySequence::NativeText));
    return keys;
}

void MainWindowViewer::pushWebtoonKeys()
{
    const QHash<QString, QString> keys = webtoonKeyHints();
    if (viewer != nullptr) {
        viewer->setWebtoonKeyHints(keys);
    }
    if (compareRightViewer != nullptr) {
        compareRightViewer->setWebtoonKeyHints(keys);
    }
}

void MainWindowViewer::updateSaveActionState()
{
    if (saveAction == nullptr || viewer == nullptr) {
        return;
    }

    bool enabled = false;
    QString toolTip;
    // Cut mode and the preview both save the same plan; only the way in differs.
    const auto cutRuleUsable = [this] {
        for (const PageEdit::CutRule rule : { PageEdit::CutRule::KeepRanges, PageEdit::CutRule::KeepRangesMinusRemoved, PageEdit::CutRule::RemoveOnly }) {
            const PageEdit::Selection selection = viewer->selectionForRule(rule);
            if (selection.valid && !selection.noOp) {
                return true;
            }
        }
        return false;
    };
    if (viewer->isOcrMode()) {
        enabled = true;
        toolTip = tr("Save the current OCR capture as a PNG");
    } else if (viewer->isMarkMode() || viewer->isPreviewCutActive()) {
        // The panel also holds the way back to the copies already saved from this
        // book, so it opens even with nothing marked; the dialog explains why the
        // save itself is off then.
        enabled = true;
        toolTip = cutRuleUsable() ? tr("Save the cut as a new file")
                                  : tr("Save the cut as a new file, or compare with a copy already saved");
        if (editedCopyInProgress) {
            enabled = false;
            toolTip = tr("Writing the copy...");
        }
    } else if (viewer->isWebtoonLineCutActive()) {
        // The line editor writes the reader's own layer: Ctrl+S follows the
        // setting, either the same save as the panel's save-and-stay button or
        // the save-and-exit one. A clean session can still leave when the key is
        // set to exit, so the dirty flag is not the only condition.
        const bool saveAndExit = Configuration::getConfiguration().getWebtoonCutSaveAndExit();
        enabled = viewer->webtoonUserMarksDirty() || saveAndExit;
        if (saveAndExit) {
            toolTip = enabled ? tr("Save the cuts and leave the manual cut")
                              : tr("The cuts are saved; leave the manual cut");
        } else {
            toolTip = enabled ? tr("Save the cuts of this webtoon") : tr("The cuts are already saved");
        }
    } else if (isComparing()) {
        // The export dialog writes from the marks alone, so the key follows the same rule as
        // the export tile: two books and at least one page not marked for deletion.
        enabled = !duplSameBook && duplSession.hasBooks() && duplKeptPageCount() > 0;
        toolTip = tr("Export the marked pages");
    } else {
        enabled = saveImageAction->isEnabled();
        toolTip = tr("Save the current page as an image");
    }

    saveAction->setEnabled(enabled);
    saveAction->setToolTip(toolTip);
    // The save key sits on a different panel button when the setting changes.
    pushWebtoonKeys();
    // page-edit: the panel from a plain read. It needs a book on screen, and it
    // stays out of the modes that already own the page: comparison, OCR and the
    // webtoon slicer.
    if (savedCopiesAction != nullptr) {
        savedCopiesAction->setEnabled(viewer->numPages() > 0 && !isComparing() && !viewer->isOcrMode() && !viewer->isWebtoonSlicingActive());
    }
}

void MainWindowViewer::saveCurrentContext()
{
    if (viewer == nullptr) {
        return;
    }
    if (viewer->isOcrMode()) {
        if (ocrController != nullptr) {
            ocrController->saveCrop();
        }
        return;
    }
    if (viewer->isMarkMode()) {
        saveEditedCopy();
        return;
    }
    // webtoon: while the line editor is open, the key does what its setting says:
    // write the layer and stay, or write it and leave. The panel has a button for
    // each, so the key is never the only way.
    if (viewer->isWebtoonLineCutActive()) {
        if (Configuration::getConfiguration().getWebtoonCutSaveAndExit()) {
            viewer->finishWebtoonLineCut(true);
        } else {
            viewer->saveWebtoonUserMarks();
        }
        updateSaveActionState();
        return;
    }
    // preview: the pages on screen are the ones the cut plan keeps, so the save
    // key belongs to that plan, not to "save the current page as an image".
    if (viewer->isPreviewCutActive() && !isComparing()) {
        openSaveEditedCopy(viewer->previewCutRule());
        return;
    }
    if (isComparing()) {
        showDuplExport();
        return;
    }
    saveImageAction->trigger();
}

QString MainWindowViewer::describeWriteFailure(PageEdit::WriteResult result, const QString &detail) const
{
    switch (result) {
    case PageEdit::WriteResult::Ok:
        return tr("The copy was written.");
    case PageEdit::WriteResult::UnsupportedSource:
        return tr("This file cannot be saved as an edited copy: a folder comic, a PDF and an EPUB keep their "
                  "pages in a form this reader cannot write.");
    case PageEdit::WriteResult::SourceUnreadable:
        return tr("The pages of the original file could not be read: %1").arg(detail);
    case PageEdit::WriteResult::NoPagesKept:
        return tr("Every page is marked, so there is nothing left to write.");
    case PageEdit::WriteResult::PageUnreadable:
        return tr("A page that should be kept could not be read: %1").arg(detail);
    case PageEdit::WriteResult::TooManyEntries:
        return tr("The copy would hold more than 65535 pages, which the zip format cannot store here.");
    case PageEdit::WriteResult::TooLarge:
        return tr("The copy would be larger than 4 GB.");
    case PageEdit::WriteResult::WriteFailed:
        return tr("The copy could not be written: %1").arg(detail);
    case PageEdit::WriteResult::VerifyFailed:
        return tr("The copy was written but does not read back with the expected pages, so it was removed.");
    case PageEdit::WriteResult::RenameFailed:
        return tr("The copy was written but could not be given its final name: %1").arg(detail);
    case PageEdit::WriteResult::Cancelled:
        return tr("The copy was not written.");
    }
    return QString();
}

void MainWindowViewer::openSaveEditedCopy(YACReader::PageEdit::CutRule rule)
{
    pendingSaveRule = rule;
    saveEditedCopy();
}

void MainWindowViewer::saveEditedCopy()
{
    if (viewer == nullptr || editedCopyInProgress) {
        return;
    }

    const QString source = viewer->currentComicPath();
    const bool sliced = viewer->cutModeUsesSlicedPages();
    const QList<int> removed = viewer->markedPages();
    const std::optional<PageEdit::CutRule> requestedRule = pendingSaveRule;
    pendingSaveRule.reset();
    if (source.isEmpty()) {
        return;
    }

    // page-edit: the state of the pane is read here, so a reader who turns to
    // another comic before the worker finishes still gets the copy recorded on
    // this book and this book moved to the trash.
    const PaneState copySource = snapshotPane(Compare::Side::Left);

    PageEdit::SaveEditedCopyRequest request;
    request.sourcePath = source;
    request.planPath = viewer->cutPathKey();
    request.slicedPages = sliced;
    request.directory = QFileInfo(source).absolutePath();
    request.pattern = settings->value(QStringLiteral("pageEditNamePattern"), PageEdit::defaultNamePattern()).toString();
    request.totalPages = viewer->cutPageCount();
    request.segments = viewer->segments();
    request.removed = viewer->removedPages();
    request.initialRule = requestedRule.value_or(viewer->previewCutRule());
    // The note that explains how the copy is written stays unfolded if the
    // reader unfolded it the last time.
    request.formatNotesExpanded = settings->value(QStringLiteral("pageEditFormatNotesExpanded"), false).toBool();
    // The panel is also the way to the copies already saved from this book, so it
    // opens with nothing marked; the save button explains itself then.
    const PageEdit::PlanKey planKey = cutPlanKeyFor(source, qint64(copySource.comic.info.id.value()));
    // A sliced plan is not stored, so it has no saved-copy list of its own; the
    // file-page copies would not describe these pages anyway.
    request.copies = sliced ? QList<PageEdit::SavedCopy>() : PageEdit::PlanStore::copies(planKey);
    request.exitAfterSave = settings->value(QStringLiteral("pageEditExitAfterSave"), false).toBool();
    // The choice of what happens to the two files comes back; the destructive
    // one never does, so a stored 2 reads as "keep both".
    request.afterSaveChoice = settings->value(QStringLiteral("pageEditAfterSave"),
                                              int(PageEdit::SavedCopyChoice::KeepBoth))
                                      .toInt();
    // page-edit: a copy made from a book the library knows can take the record
    // of that book. A book opened outside every library has nothing to inherit.
    request.copyInLibrary = copySource.comic.info.id.value() > 0 && !libraryRootForFile(source).isEmpty();
    request.inheritMetadata = settings->value(QStringLiteral("pageEditInheritMetadata"), true).toBool();
    request.inheritLists = settings->value(QStringLiteral("pageEditInheritLists"), false).toBool();
    // The same tags the OCR capture can put in a name: the reader knows the
    // record of the book on screen.
    const auto &info = currentComicDB.info;
    request.metadata.insert(QStringLiteral("series"), info.series.toString());
    request.metadata.insert(QStringLiteral("number"), info.number.toString());
    request.metadata.insert(QStringLiteral("title"), info.title.toString());
    request.metadata.insert(QStringLiteral("volume"), info.volume.toString());
    request.metadata.insert(QStringLiteral("writer"), info.getWriters().join(QStringLiteral(", ")));
    request.metadata.insert(QStringLiteral("penciller"), info.getPencillers().join(QStringLiteral(", ")));
    request.metadata.insert(QStringLiteral("publisher"), info.publisher.toString());
    request.metadata.insert(QStringLiteral("tags"), info.getTags().join(QStringLiteral(", ")));
    request.metadata.insert(QStringLiteral("genre"), info.genere.toString());

    // A handful of the removed pages, so the question shows what leaves the book.
    constexpr int maxThumbnails = 24;
    for (const int page : removed) {
        if (request.thumbnails.size() >= maxThumbnails) {
            break;
        }
        QImage image = sliced ? viewer->cutPageImage(page) : QImage();
        if (image.isNull() && !sliced) {
            const QByteArray bytes = viewer->rawPage(page);
            if (!bytes.isEmpty()) {
                image.loadFromData(bytes);
            }
        }
        if (!image.isNull()) {
            request.thumbnails.append({ page, QPixmap::fromImage(image).scaled(QSize(64, 88), Qt::KeepAspectRatio, Qt::SmoothTransformation) });
        }
    }

    // The archive entry name of each page, so the dialog can name the page that
    // leaves the book and not only number it. Listing the archive reads its
    // directory, not its pages, and only happens for a file the writer accepts.
    // A sliced page has no entry of its own: it is composed from bands.
    if (!sliced && PageEdit::sourceKindIsWritable(PageEdit::sourceKindFor(source))) {
        CompressedArchive archive(source);
        if (archive.isValid()) {
            const QList<QString> names = archive.getFileNames();
            const QVector<quint32> indexes = FileComic::pageArchiveIndexes(names);
            request.pageNames.reserve(indexes.size());
            for (const quint32 index : indexes) {
                request.pageNames.append(index < quint32(names.size()) ? names.at(int(index)) : QString());
            }
        }
    }

    PageEdit::SaveEditedCopyDialog dialog(request, this);
    const int result = dialog.exec();
    if (dialog.compareRequested()) {
        // The panel asked for the comparison instead of a save: nothing is
        // written, and the reader keeps its book and its marks.
        openPairCompareWindow(source, dialog.comparePath(), viewer->markTargetPage());
        return;
    }
    if (result != QDialog::Accepted) {
        return;
    }

    const QString output = dialog.outputPath();
    if (output.isEmpty() || !dialog.canWrite()) {
        return;
    }
    const QList<int> keep = dialog.keepPages();
    if (keep.isEmpty()) {
        return;
    }
    // The page set must still be the one the dialog was opened for. A sliced
    // plan read as file pages would write one-pixel bands, so refuse rather
    // than mix the two sets. The check runs before the remembered settings are
    // stored: a refused save must not change the next dialog.
    if (sliced != viewer->cutModeUsesSlicedPages()) {
        return;
    }

    settings->setValue(QStringLiteral("pageEditNamePattern"), dialog.pattern());
    settings->setValue(QStringLiteral("pageEditFormatNotesExpanded"), dialog.formatNotesExpanded());
    settings->setValue(QStringLiteral("pageEditExitAfterSave"), dialog.exitAfterSave());
    // A sliced copy only offers "keep both"; storing that forced answer would
    // overwrite what the reader chose for their normal copies.
    if (!sliced) {
        settings->setValue(QStringLiteral("pageEditAfterSave"),
                           PageEdit::SaveEditedCopyDialog::rememberedAfterSaveChoice(dialog.choice()));
    }
    settings->setValue(QStringLiteral("pageEditInheritMetadata"), dialog.inheritMetadata());
    settings->setValue(QStringLiteral("pageEditInheritLists"), dialog.inheritLists());
    viewer->setPreviewCutRule(dialog.rule());

    // The page the reader is on, in the copy: the kept pages before it. A page
    // the rule drops maps to the first kept page after it.
    const int current = viewer->cutPageIndex();
    int mappedPage = 0;
    for (const int page : keep) {
        if (page >= current) {
            break;
        }
        ++mappedPage;
    }
    mappedPage = qBound(0, mappedPage, qMax(0, keep.size() - 1));

    if (sliced) {
        PageEdit::SliceWriteRequest write;
        write.sourcePath = source;
        write.outputPath = output;
        write.units = viewer->cutUnitsFor(keep);
        if (write.units.isEmpty()) {
            return;
        }
        startSlicedCopyWrite(write, output, request.totalPages, mappedPage, current, int(dialog.choice()),
                             copySource, dialog.inheritMetadata(), dialog.inheritLists());
        return;
    }

    PageEdit::WriteRequest write;
    write.sourcePath = source;
    write.outputPath = output;
    write.keepPages = keep;

    startEditedCopyWrite(write, output, request.totalPages, mappedPage, current, int(dialog.choice()), int(dialog.rule()),
                         copySource, dialog.inheritMetadata(), dialog.inheritLists());
}

// The write runs on a worker: the window stays alive, the progress is real and
// the reader can stop it. Everything the result needs is captured by value,
// because the writer may finish after the reader has moved on.
void MainWindowViewer::startEditedCopyWrite(const PageEdit::WriteRequest &request,
                                            const QString &outputPath,
                                            int totalPages,
                                            int mappedPage,
                                            int sourcePage,
                                            int afterSaveChoice,
                                            int rule,
                                            const PaneState &source,
                                            bool inheritMetadata,
                                            bool inheritLists)
{
    editedCopyInProgress = true;
    updateSaveActionState();

    const int pages = qMax(1, request.keepPages.size());
    auto *progress = new QProgressDialog(tr("Preparing the copy..."), tr("Cancel"), 0, pages, this);
    progress->setObjectName(QStringLiteral("editedCopyProgress"));
    progress->setWindowTitle(tr("Save the cut copy"));
    progress->setWindowModality(Qt::WindowModal);
    // A four-page comic finishes before the dialog would be worth showing; a
    // real book gets it as soon as the first page lands.
    progress->setMinimumDuration(250);
    progress->setAutoClose(false);
    progress->setAutoReset(false);

    auto cancelled = std::make_shared<std::atomic_bool>(false);
    connect(progress, &QProgressDialog::canceled, this, [cancelled, progress] {
        cancelled->store(true);
        progress->setLabelText(tr("Stopping after the page being written..."));
    });

    QPointer<QProgressDialog> progressGuard(progress);
    PageEdit::WriteRequest job = request;
    job.cancelled = cancelled;
    job.progress = [progressGuard](int done, int total) {
        if (progressGuard.isNull()) {
            return;
        }
        // The writer reports from its own thread; the bar belongs to the window.
        QMetaObject::invokeMethod(
                progressGuard, [progressGuard, done, total] {
                    if (progressGuard.isNull()) {
                        return;
                    }
                    progressGuard->setMaximum(qMax(1, total));
                    progressGuard->setValue(done);
                    progressGuard->setLabelText(tr("Writing page %1 of %2...").arg(done).arg(total));
                },
                Qt::QueuedConnection);
    };

    auto *watcher = new QFutureWatcher<PageEdit::WriteOutcome>(this);
    connect(watcher, &QFutureWatcher<PageEdit::WriteOutcome>::finished, this, [this, watcher, progressGuard, source, outputPath, totalPages, mappedPage, sourcePage, afterSaveChoice, rule, inheritMetadata, inheritLists] {
        const PageEdit::WriteOutcome outcome = watcher->result();
        watcher->deleteLater();
        if (!progressGuard.isNull()) {
            progressGuard->close();
            progressGuard->deleteLater();
        }
        finishEditedCopy(outcome, source, outputPath, totalPages, mappedPage, sourcePage, afterSaveChoice, rule,
                         inheritMetadata, inheritLists, false);
    });
    watcher->setFuture(QtConcurrent::run([job] {
        return PageEdit::writeEditedCopy(job);
    }));
}

// The sliced-page write: the same progress and cancel shell, but every page is
// composed by the worker from the bands of the source archive.
void MainWindowViewer::startSlicedCopyWrite(const PageEdit::SliceWriteRequest &request,
                                            const QString &outputPath,
                                            int totalPages,
                                            int mappedPage,
                                            int sourcePage,
                                            int afterSaveChoice,
                                            const PaneState &source,
                                            bool inheritMetadata,
                                            bool inheritLists)
{
    editedCopyInProgress = true;
    updateSaveActionState();

    const int pages = qMax(1, request.units.size());
    auto *progress = new QProgressDialog(tr("Preparing the copy..."), tr("Cancel"), 0, pages, this);
    progress->setObjectName(QStringLiteral("editedCopyProgress"));
    progress->setWindowTitle(tr("Save the sliced copy"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(250);
    progress->setAutoClose(false);
    progress->setAutoReset(false);

    auto cancelled = std::make_shared<std::atomic_bool>(false);
    connect(progress, &QProgressDialog::canceled, this, [cancelled, progress] {
        cancelled->store(true);
        progress->setLabelText(tr("Stopping after the page being written..."));
    });

    QPointer<QProgressDialog> progressGuard(progress);
    PageEdit::SliceWriteRequest job = request;
    job.cancelled = cancelled;
    job.progress = [progressGuard](int done, int total) {
        if (progressGuard.isNull()) {
            return;
        }
        QMetaObject::invokeMethod(
                progressGuard, [progressGuard, done, total] {
                    if (progressGuard.isNull()) {
                        return;
                    }
                    progressGuard->setMaximum(qMax(1, total));
                    progressGuard->setValue(done);
                    progressGuard->setLabelText(tr("Composing page %1 of %2...").arg(done).arg(total));
                },
                Qt::QueuedConnection);
    };

    auto *watcher = new QFutureWatcher<PageEdit::WriteOutcome>(this);
    connect(watcher, &QFutureWatcher<PageEdit::WriteOutcome>::finished, this, [this, watcher, progressGuard, source, outputPath, totalPages, mappedPage, sourcePage, afterSaveChoice, inheritMetadata, inheritLists] {
        const PageEdit::WriteOutcome outcome = watcher->result();
        watcher->deleteLater();
        if (!progressGuard.isNull()) {
            progressGuard->close();
            progressGuard->deleteLater();
        }
        finishEditedCopy(outcome, source, outputPath, totalPages, mappedPage, sourcePage, afterSaveChoice, 0,
                         inheritMetadata, inheritLists, true);
    });
    watcher->setFuture(QtConcurrent::run([job] {
        return PageEdit::writeSlicedCopy(job);
    }));
}

// The one place that reports what happened. A cancelled write just says so and
// keeps the marks; a failure keeps them too. A success keeps them as well, so
// another rule can be saved as another copy; it registers the file and then
// either opens the comparison or shows the report, depending on what the reader
// asked for in the save panel.
void MainWindowViewer::finishEditedCopy(const PageEdit::WriteOutcome &outcome,
                                        const PaneState &source,
                                        const QString &outputPath,
                                        int totalPages,
                                        int mappedPage,
                                        int sourcePage,
                                        int afterSaveChoice,
                                        int rule,
                                        bool inheritMetadata,
                                        bool inheritLists,
                                        bool slicedPages)
{
    editedCopyInProgress = false;
    updateSaveActionState();

    if (viewer == nullptr) {
        return;
    }

    const QString sourcePath = source.path;
    const qint64 sourceComicInfoId = qint64(source.comic.info.id.value());

    if (outcome.result == PageEdit::WriteResult::Cancelled) {
        viewer->showNotification(tr("The copy was not written; the pages are still marked."), 4000);
        return;
    }

    if (!outcome.ok()) {
        PageEdit::SavedCopyReport report;
        report.ok = false;
        report.sourcePath = sourcePath;
        report.failure = describeWriteFailure(outcome.result, outcome.detail);
        PageEdit::SavedCopyResultDialog dialog(report, this);
        dialog.exec();
        // The marks stay: the pages still have to go somewhere.
        return;
    }

    // page-edit: the copy is remembered with the book. The list is what the save
    // panel offers for comparison later, and it survives a restart because it
    // lives in the database of the library. A sliced plan is a session plan, so
    // there is no row to append to.
    if (!slicedPages) {
        PageEdit::SavedCopy savedCopy;
        savedCopy.path = QFileInfo(outcome.outputPath).absoluteFilePath();
        savedCopy.rule = rule;
        savedCopy.keptPages = outcome.writtenPages;
        savedCopy.sourcePages = totalPages;
        savedCopy.savedAt = QDateTime::currentSecsSinceEpoch();
        PageEdit::PlanStore::addCopy(cutPlanKeyFor(sourcePath, sourceComicInfoId), savedCopy);
    }

    const QString libraryNote = registerEditedCopy(outputPath, source, inheritMetadata, inheritLists);

    // The marks and cut mode stay, so the reader can change the rule, save another
    // copy and compare the two from the panel. Leaving the mode is a choice, and
    // the dialog remembers it.
    if (settings->value(QStringLiteral("pageEditExitAfterSave"), false).toBool()) {
        viewer->setMarkMode(false);
    }

    const auto choice = static_cast<PageEdit::SavedCopyChoice>(afterSaveChoice);
    // The destructive choice is a promise made in the dialog, so it happens
    // before the report; it reopens the copy on the mapped page.
    const bool originalGone = choice == PageEdit::SavedCopyChoice::DeleteOriginal;
    if (originalGone) {
        // The book that was being cut is about to be closed: cut mode has nothing
        // left to mark, whatever the setting says.
        viewer->setMarkMode(false);
        deleteEditedOriginal(source, outputPath, mappedPage);
    }

    // A reader who asked for the comparison does not get a report in between: the
    // report used to sit there with "Open copy" as its default button, so pressing
    // Enter opened the copy and the comparison never came. The comparison is the
    // point of the choice, so it opens at once, on the page the save started from.
    if (choice == PageEdit::SavedCopyChoice::Compare && !slicedPages) {
        openPairCompareWindow(sourcePath, outcome.outputPath, sourcePage);
        viewer->showNotification(tr("Saved %1").arg(QFileInfo(outcome.outputPath).fileName()), 6000);
        return;
    }

    PageEdit::SavedCopyReport report;
    report.sourcePath = sourcePath;
    report.outputPath = outputPath;
    report.keptPages = outcome.writtenPages;
    report.sourcePages = totalPages;
    report.bytes = outcome.writtenBytes;
    report.libraryNote = libraryNote;
    report.slicedPages = slicedPages;
    // Nothing to compare with once the original has been moved to the trash, and
    // a sliced copy has no entries to match page by page in the first place.
    report.canCompare = !originalGone && !slicedPages;

    PageEdit::SavedCopyResultDialog dialog(report, this);
    dialog.exec();
    const PageEdit::SavedCopyAction action = dialog.chosenAction();

    switch (action) {
    case PageEdit::SavedCopyAction::OpenCopy:
        openComic(outcome.outputPath, mappedPage);
        break;
    case PageEdit::SavedCopyAction::RevealInFolder:
        YACReader::revealInFileManager(outcome.outputPath);
        break;
    case PageEdit::SavedCopyAction::Compare:
        if (!slicedPages) {
            openPairCompareWindow(sourcePath, outcome.outputPath, sourcePage);
        }
        break;
    case PageEdit::SavedCopyAction::None:
        break;
    }

    // The report is a dialog the reader closes; this keeps the file name
    // readable once it is gone, instead of the half-second flash that used to be
    // the only feedback.
    viewer->showNotification(tr("Saved %1").arg(QFileInfo(outcome.outputPath).fileName()), 6000);
}

void MainWindowViewer::deleteEditedOriginal(const PaneState &original, const QString &copyPath, int copyPage)
{
    const Compare::Side side = Compare::Side::Left;
    const QString originalPath = original.path;
    const quint64 library = original.libraryId;

    bool deleted = false;
    QString error;
    {
        // Windows may still hold the archive open: let go of it before asking
        // anyone to delete. Only the original is holding the file; a book the
        // reader turned to while the copy was written is left alone.
        ScopedPaneLoad guard(this);
        const QString openPath = viewer->currentComicPath();
        if (!originalPath.isEmpty() && !openPath.isEmpty() &&
            QFileInfo(openPath).absoluteFilePath() == originalPath) {
            viewer->releaseCurrentComic();
        }

        if (original.isClient) {
            YACReaderLocalClient client;
            deleted = client.deleteComic(library, original.comic.file.id.value(), false, &error);
        } else {
            const QString root = libraryRootForFile(originalPath);
            if (library != 0 && !root.isEmpty()) {
                deleted = YACReader::deleteComicFromLibrary(root, original.comic.file.id.value(),
                                                            YACReader::deletePreferences().policy,
                                                            YACReader::DeleteMode::Normal, &error);
            } else {
                deleted = QFile::moveToTrash(originalPath);
            }
        }
    }

    if (!deleted) {
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Save the edited copy"),
                                 tr("The copy was saved, but the original could not be deleted: %1").arg(error));
        } else {
            QMessageBox::warning(this, tr("Save the edited copy"),
                                 tr("The copy was saved, but the original could not be deleted. "
                                    "Close any program using it and try again."));
        }
        openComicFromPath(originalPath);
        return;
    }

    if (original.isClient) {
        removeComicFromPaneList(side, original);
    }
    // The copy replaces the original on screen, on the page the reader was on.
    openComic(copyPath, copyPage);
    isClient = false;
    updatePrevNextActions(!previousComicPath.isEmpty(), !nextComicPath.isEmpty());
}

// page-edit: the comparison of a book with one of its copies, in a window of its
// own. The reader keeps the book on screen, in cut mode if it was; asking again
// retargets the same window instead of stacking a second one.
void MainWindowViewer::openPairCompareWindow(const QString &leftPath, const QString &rightPath, int leftPage)
{
    if (leftPath.isEmpty() || rightPath.isEmpty()) {
        return;
    }

    if (pairCompareWindow == nullptr) {
        pairCompareWindow = new PageEdit::PairCompareWindow(this);
        connect(pairCompareWindow, &PageEdit::PairCompareWindow::closed, this, [this] {
            pairCompareWindow = nullptr;
        });
        connect(pairCompareWindow, &QObject::destroyed, this, [this] {
            pairCompareWindow = nullptr;
        });
    }
    pairCompareWindow->compare(leftPath, rightPath, leftPage);
}

void MainWindowViewer::openCutCompareWindow(const QString &leftPath, const QString &rightPath, int page)
{
    openPairCompareWindow(leftPath, rightPath, page);
}

QString MainWindowViewer::registerEditedCopy(const QString &path, const PaneState &source,
                                             bool inheritMetadata, bool inheritLists)
{
    const QString root = libraryRootForFile(path);
    if (root.isEmpty()) {
        // Not inside a library: there is nothing to register the file with, and
        // the report says so instead of staying silent.
        return tr("The copy sits outside every library, so no folder was rescanned.");
    }

    // The folder and the library are the ones the save started on, not the ones
    // of whatever comic the reader turned to while the worker was writing.
    const qint64 sourceComicInfoId = qint64(source.comic.info.id.value());
    const qulonglong folderId = source.isClient ? source.comic.file.folderId.value() : 0;
    if (folderId == 0 || source.libraryId == 0) {
        return tr("The library will pick the new file up on its next scan.");
    }

    const quint64 library = source.libraryId;
    {
        YACReaderLocalClient client;
        QString error;
        if (client.registerComicFile(library, root, folderId, path, sourceComicInfoId, inheritMetadata, inheritLists, &error)) {
            return tr("The library is updating its folder.");
        }
    }

    // Nothing answered: the library is not running. Start it instead of asking:
    // a modal question over a full-screen page is what the design ruled out, and
    // the copy is saved either way.
    if (!launchLibraryApplication()) {
        return tr("YACReader Library is not running; the folder will be scanned next time it opens.");
    }

    // Poll the socket instead of blocking the window: the library takes a moment
    // to listen, and the reader stays usable meanwhile.
    auto *timer = new QTimer(this);
    auto attempts = std::make_shared<int>(0);
    timer->setInterval(500);
    connect(timer, &QTimer::timeout, this, [this, timer, attempts, library, root, folderId, path, sourceComicInfoId, inheritMetadata, inheritLists] {
        ++*attempts;
        YACReaderLocalClient client;
        QString error;
        if (client.registerComicFile(library, root, folderId, path, sourceComicInfoId, inheritMetadata, inheritLists, &error)) {
            timer->stop();
            timer->deleteLater();
            if (viewer != nullptr) {
                viewer->showNotification(tr("The library is updating its folder"), 3000);
            }
            return;
        }
        if (*attempts >= 20) {
            timer->stop();
            timer->deleteLater();
            if (viewer != nullptr) {
                const QString note = inheritMetadata
                        ? tr("Saved. The library will pick the new file up on its next scan; the copy keeps no metadata yet.")
                        : tr("Saved. The library will pick the new file up on its next scan.");
                viewer->showNotification(note, 5000);
            }
        }
    });
    timer->start();
    return tr("YACReader Library was started to add the copy.");
}

void MainWindowViewer::openOcrModelManager()
{
    Ocr::ModelStore *modelStore = ocrService->models();

    // The Options dialog is modal. A model manager opened from it has to be a
    // child of that dialog; opened from the capture panel it belongs to the
    // reader window.
    QWidget *parent = (optionsDialog != nullptr && optionsDialog->isVisible())
            ? static_cast<QWidget *>(optionsDialog)
            : this;

    if (ocrModelManagerDialog == nullptr) {
        auto *dialog = new Ocr::ModelManagerDialog(modelStore, parent);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &Ocr::ModelManagerDialog::workerStopRequested, this, [this] {
            // The capture panel and the turned-page dialogue share one worker.
            ocrService->stopWorker();
        });
        ocrModelManagerDialog = dialog;
    } else if (ocrModelManagerDialog->parentWidget() != parent) {
        ocrModelManagerDialog->setParent(parent);
        ocrModelManagerDialog->setWindowFlag(Qt::Dialog, true);
    }

    ocrModelManagerDialog->show();
    ocrModelManagerDialog->raise();
    ocrModelManagerDialog->activateWindow();
}

void MainWindowViewer::setUpShortcutsManagement()
{
    // Set up icon mapping for theme changes
    QMap<QString, std::function<QIcon(const Theme &)>> iconMapping;
    iconMapping[tr("Comics")] = [](const Theme &t) { return t.shortcutsIcons.comicsIcon; };
    iconMapping[tr("General")] = [](const Theme &t) { return t.shortcutsIcons.generalIcon; };
    iconMapping[tr("Magnifying glass")] = [](const Theme &t) { return t.shortcutsIcons.magnifyingGlassIcon; };
    iconMapping[tr("Page adjustment")] = [](const Theme &t) { return t.shortcutsIcons.pageIcon; };
    iconMapping[tr("Reading")] = [](const Theme &t) { return t.shortcutsIcons.readingIcon; };
    editShortcutsDialog->setGroupIconMapping(iconMapping);

    QList<QAction *> allActions;
    QList<QAction *> tmpList;

    // Get current theme for initial icons
    const auto &theme = ThemeManager::instance().getCurrentTheme();

    editShortcutsDialog->addActionsGroup(tr("Comics"), theme.shortcutsIcons.comicsIcon,
                                         tmpList = { openAction,
                                                     openLatestComicAction,
                                                     showHistoryPanelAction,
                                                     openFolderAction,
                                                     openContainingFolderAction,
                                                     deleteComicAction,
                                                     saveImageAction,
                                                     extractPagesAction,
                                                     compareMarkAction,
                                                     compareLinkAction,
                                                     compareSwapAction,
                                                     compareExitAction,
                                                     openComicOnTheLeftAction,
                                                     openComicOnTheRightAction,
                                                     openPreviousComicInNewWindowAction,
                                                     openNextComicInNewWindowAction,
                                                     openRandomComicAction,
                                                     openRandomComicInNewWindowAction });

    allActions << tmpList;

    toggleFullScreenAction = addActionWithShortcut(tr("Toggle fullscreen mode"), TOGGLE_FULL_SCREEN_ACTION_Y);
    toggleFullScreenAction->setCheckable(true);
    toggleFullScreenAction->setChecked(fullscreen);
    connect(toggleFullScreenAction, &QAction::triggered, this, &MainWindowViewer::toggleFullScreen);

    toggleToolBarsAction = addActionWithShortcut(tr("Hide/show toolbar"), TOGGLE_TOOL_BARS_ACTION_Y);
    toggleToolBarsAction->setCheckable(true);
    toggleToolBarsAction->setChecked(toolbars);
    connect(toggleToolBarsAction, &QAction::triggered, this, &MainWindowViewer::toggleToolBars);

    editShortcutsDialog->addActionsGroup(tr("General"), theme.shortcutsIcons.generalIcon,
                                         tmpList = QList<QAction *>()
                                                 << optionsAction
                                                 << helpAboutAction
                                                 << showShorcutsAction
                                                 << showInfoAction
                                                 << closeAction
                                                 << showDictionaryAction
                                                 << showFlowAction
                                                 << toggleFullScreenAction
                                                 << toggleToolBarsAction
                                                 << showEditShortcutsAction
#ifdef Q_OS_MACOS
                                                 << newInstanceAction
#endif
    );

    allActions << tmpList;

    auto *const sizeUpMglassAction = addActionWithShortcut(tr("Size up magnifying glass"), SIZE_UP_MGLASS_ACTION_Y);
    connect(sizeUpMglassAction, &QAction::triggered, this, [this] { applyToViewerPanes([](Viewer *pane) { pane->magnifyingGlassSizeUp(); }); });

    auto *const sizeDownMglassAction = addActionWithShortcut(tr("Size down magnifying glass"), SIZE_DOWN_MGLASS_ACTION_Y);
    connect(sizeDownMglassAction, &QAction::triggered, this, [this] { applyToViewerPanes([](Viewer *pane) { pane->magnifyingGlassSizeDown(); }); });

    auto *const zoomInMglassAction = addActionWithShortcut(tr("Zoom in magnifying glass"), ZOOM_IN_MGLASS_ACTION_Y);
    connect(zoomInMglassAction, &QAction::triggered, this, [this] { applyToViewerPanes([](Viewer *pane) { pane->magnifyingGlassZoomIn(); }); });

    auto *const zoomOutMglassAction = addActionWithShortcut(tr("Zoom out magnifying glass"), ZOOM_OUT_MGLASS_ACTION_Y);
    connect(zoomOutMglassAction, &QAction::triggered, this, [this] { applyToViewerPanes([](Viewer *pane) { pane->magnifyingGlassZoomOut(); }); });

    auto *const resetMglassAction = addActionWithShortcut(tr("Reset magnifying glass"), RESET_MGLASS_ACTION_Y);
    connect(resetMglassAction, &QAction::triggered, this, [this] { applyToViewerPanes([](Viewer *pane) { pane->resetMagnifyingGlass(); }); });

    mglassActions = { sizeUpMglassAction, sizeDownMglassAction,
                      zoomInMglassAction, zoomOutMglassAction,
                      resetMglassAction };

    editShortcutsDialog->addActionsGroup(tr("Magnifying glass"), theme.shortcutsIcons.magnifyingGlassIcon,
                                         tmpList = QList<QAction *>()
                                                 << showMagnifyingGlassAction
                                                 << mglassActions);

    allActions << tmpList;

    auto *const toggleFitToScreenAction = addActionWithShortcut(tr("Toggle between fit to width and fit to height"),
                                                                CHANGE_FIT_ACTION_Y);
    connect(toggleFitToScreenAction, &QAction::triggered, this, &MainWindowViewer::toggleWidthHeight);

    editShortcutsDialog->addActionsGroup(tr("Page adjustment"), theme.shortcutsIcons.pageIcon,
                                         tmpList = QList<QAction *>()
                                                 << adjustHeightAction
                                                 << adjustWidthAction
                                                 << toggleFitToScreenAction
                                                 << leftRotationAction
                                                 << rightRotationAction
                                                 << doublePageAction
                                                 << doubleMangaPageAction
                                                 << continuousScrollAction
                                                 << adjustToFullSizeAction
                                                 << fitToPageAction
                                                 << increasePageZoomAction
                                                 << decreasePageZoomAction
                                                 << resetZoomAction);

    allActions << tmpList;

    auto *const autoScrollForwardAction = addActionWithShortcut(tr("Autoscroll down"), AUTO_SCROLL_FORWARD_ACTION_Y);
    connect(autoScrollForwardAction, &QAction::triggered, this, [this] { activeViewer()->scrollForward(); });

    auto *const autoScrollBackwardAction = addActionWithShortcut(tr("Autoscroll up"), AUTO_SCROLL_BACKWARD_ACTION_Y);
    connect(autoScrollBackwardAction, &QAction::triggered, this, [this] { activeViewer()->scrollBackward(); });

    auto *const autoScrollForwardHorizontalFirstAction = addActionWithShortcut(tr("Autoscroll forward, horizontal first"),
                                                                               AUTO_SCROLL_FORWARD_HORIZONTAL_FIRST_ACTION_Y);
    connect(autoScrollForwardHorizontalFirstAction, &QAction::triggered, this, [this] { activeViewer()->scrollForwardHorizontalFirst(); });

    auto *const autoScrollBackwardHorizontalFirstAction = addActionWithShortcut(tr("Autoscroll backward, horizontal first"),
                                                                                AUTO_SCROLL_BACKWARD_HORIZONTAL_FIRST_ACTION_Y);
    connect(autoScrollBackwardHorizontalFirstAction, &QAction::triggered, this, [this] { activeViewer()->scrollBackwardHorizontalFirst(); });

    auto *const autoScrollForwardVerticalFirstAction = addActionWithShortcut(tr("Autoscroll forward, vertical first"),
                                                                             AUTO_SCROLL_FORWARD_VERTICAL_FIRST_ACTION_Y);
    connect(autoScrollForwardVerticalFirstAction, &QAction::triggered, this, [this] { activeViewer()->scrollForwardVerticalFirst(); });

    auto *const autoScrollBackwardVerticalFirstAction = addActionWithShortcut(tr("Autoscroll backward, vertical first"),
                                                                              AUTO_SCROLL_BACKWARD_VERTICAL_FIRST_ACTION_Y);
    connect(autoScrollBackwardVerticalFirstAction, &QAction::triggered, this, [this] { activeViewer()->scrollBackwardVerticalFirst(); });

    moveDownAction = addActionWithShortcut(tr("Move down"), MOVE_DOWN_ACTION_Y);
    connect(moveDownAction, &QAction::triggered, this, [this] { activeViewer()->moveView(Qt::Key_Down); });

    moveUpAction = addActionWithShortcut(tr("Move up"), MOVE_UP_ACTION_Y);
    connect(moveUpAction, &QAction::triggered, this, [this] { activeViewer()->moveView(Qt::Key_Up); });

    auto *const moveLeftAction = addActionWithShortcut(tr("Move left"), MOVE_LEFT_ACTION_Y);
    connect(moveLeftAction, &QAction::triggered, this, [this] { activeViewer()->moveView(Qt::Key_Left); });

    auto *const moveRightAction = addActionWithShortcut(tr("Move right"), MOVE_RIGHT_ACTION_Y);
    connect(moveRightAction, &QAction::triggered, this, [this] { activeViewer()->moveView(Qt::Key_Right); });

    auto *const goToFirstPageAction = addActionWithShortcut(tr("Go to the first page"), GO_TO_FIRST_PAGE_ACTION_Y);
    connect(goToFirstPageAction, &QAction::triggered, this, [this] { activeViewer()->goToFirstPage(); });

    auto *const goToLastPageAction = addActionWithShortcut(tr("Go to the last page"), GO_TO_LAST_PAGE_ACTION_Y);
    connect(goToLastPageAction, &QAction::triggered, this, [this] { activeViewer()->goToLastPage(); });

    auto *const offsetDoublePageToTheLeft = addActionWithShortcut(tr("Offset double page to the left"), OFFSET_DOUBLE_PAGE_TO_THE_LEFT_Y);
    connect(offsetDoublePageToTheLeft, &QAction::triggered, viewer, &Viewer::offsetDoublePageToTheLeft);
    auto *const offsetDoublePageToTheRight = addActionWithShortcut(tr("Offset double page to the right"), OFFSET_DOUBLE_PAGE_TO_THE_RIGHT_Y);
    connect(offsetDoublePageToTheRight, &QAction::triggered, viewer, &Viewer::offsetDoublePageToTheRight);

    loadedComicActions = { ocrCaptureAction,
                           ocrNoteAction,
                           autoScrollForwardAction,
                           autoScrollBackwardAction,
                           autoScrollForwardHorizontalFirstAction,
                           autoScrollBackwardHorizontalFirstAction,
                           autoScrollForwardVerticalFirstAction,
                           autoScrollBackwardVerticalFirstAction,
                           moveDownAction,
                           moveUpAction,
                           moveLeftAction,
                           moveRightAction,
                           goToFirstPageAction,
                           goToLastPageAction,
                           offsetDoublePageToTheLeft,
                           offsetDoublePageToTheRight };

    editShortcutsDialog->addActionsGroup(tr("Reading"), theme.shortcutsIcons.readingIcon,
                                         tmpList = QList<QAction *>()
                                                 << ocrCaptureAction
                                                 << ocrNoteAction
                                                 << saveAction
                                                 << markModeAction
                                                 << markInAction
                                                 << markOutAction
                                                 << markInArrowAction
                                                 << markOutArrowAction
                                                 << markPageAction
                                                 << previewCutAction
                                                 << drawLineAction
                                                 << cutPrevSegmentAction
                                                 << cutNextSegmentAction
                                                 << cutSegmentStartAction
                                                 << cutSegmentEndAction
                                                 << cutSplitRowAction
                                                 << cutUndoAction
                                                 << cutRedoAction
                                                 << goToPageOnTheRightAction
                                                 << goToPageOnTheLeftAction
                                                 << setBookmarkAction
                                                 << showBookmarksAction
                                                 << loadedComicActions
                                                 << goToPageAction);

    allActions << tmpList;

    // spread-join: only the panel has a key. Joining is a setting, offered by the
    // panel and the options, so it has nothing to bind here.
    editShortcutsDialog->addActionsGroup(tr("Page spreads"), theme.shortcutsIcons.readingIcon,
                                         tmpList = QList<QAction *>()
                                                 << spreadPanelAction);

    allActions << tmpList;

    ShortcutsManager::getShortcutsManager().registerActions(allActions);
}

void MainWindowViewer::refreshPrevNextActions()
{
    if (isClient) {
        updatePrevNextActions(currentSiblingIndex > 0, currentSiblingIndex >= 0 && currentSiblingIndex + 1 < siblingComics.size());
    } else {
        updatePrevNextActions(!previousComicPath.isEmpty(), !nextComicPath.isEmpty());
    }
}

void MainWindowViewer::toggleFitToWidthSlider()
{
    int y;

#ifdef Y_MAC_UI
    y = 0;
#else
    y = this->comicToolBar->frameSize().height();
#endif

    if (zoomSliderAction->isVisible()) {
        zoomSliderAction->hide();
        showZoomSliderlAction->setChecked(false);
    } else {
#ifdef Y_MAC_UI
        zoomSliderAction->move((this->width() - zoomSliderAction->width()) / 2, y);
#else
        zoomSliderAction->move(250, y);
#endif
        zoomSliderAction->show();
        showZoomSliderlAction->setChecked(true);
    }
}

void MainWindowViewer::newVersion()
{
    QMessageBox msgBox;
    msgBox.setText(tr("There is a new version available"));
    msgBox.setInformativeText(tr("Do you want to download the new version?"));
    msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::Ignore | QMessageBox::No);
    msgBox.setDefaultButton(QMessageBox::Yes);
    msgBox.button(QMessageBox::Ignore)->setText(tr("Remind me in 14 days"));
    msgBox.button(QMessageBox::No)->setText(tr("Not now"));
    msgBox.setWindowFlags(Qt::WindowStaysOnTopHint);
    msgBox.setModal(true);
    int ret = msgBox.exec();

    switch (ret) {
    case QMessageBox::Yes:
        QDesktopServices::openUrl(QUrl("http://www.yacreader.com"));
        break;
    case QMessageBox::No:
        Configuration::getConfiguration().setNumDaysBetweenVersionChecks(1);
        break;
    case QMessageBox::Ignore:
        Configuration::getConfiguration().setNumDaysBetweenVersionChecks(14);
        break;
    }
}

void MainWindowViewer::closeEvent(QCloseEvent *event)
{
    // webtoon: closing the window is an implicit exit of the manual cut. The cut
    // asks about unsaved work first; Cancel keeps the window open.
    if (viewer != nullptr && viewer->isWebtoonLineCutActive() && !viewer->requestLeaveWebtoonLineCut()) {
        event->ignore();
        return;
    }

    if (compareMode != Compare::CompareMode::Off)
        leaveComparison();

    if (isClient)
        sendComic();

    viewer->save();
    Configuration &conf = Configuration::getConfiguration();
    // In full screen, save the geometry from before it: it keeps the maximized state, which
    // showFullScreen() clears. Full screen at start comes from the FULLSCREEN setting.
    conf.setGeometry(fullscreen ? geometryBeforeFullScreen : saveGeometry());

    event->accept();
}

void MainWindowViewer::openPreviousComic()
{
    // compare: while the panes are open the previous comic is the one beside the controlled
    // one, and it replaces only that pane. Linked pages have to be unlinked first.
    if (isComparing()) {
        changeCompareComic(-1);
        return;
    }

    if (!siblingComics.isEmpty() && isClient) {
        sendComic();

        if (currentSiblingIndex - 1 >= 0 && currentSiblingIndex - 1 < siblingComics.count()) {
            storeCurrentComicInSiblings();
            currentComicDB = siblingComics.at(--currentSiblingIndex);
            open(siblingPath(currentSiblingIndex), currentComicDB, siblingComics);
        }
        return;
    }
    if (!previousComicPath.isEmpty()) {
        openSiblingComic(previousComicPath);
    }
}

void MainWindowViewer::openNextComic()
{
    if (isComparing()) {
        changeCompareComic(1);
        return;
    }

    if (!siblingComics.isEmpty() && isClient) {
        sendComic();

        if (currentSiblingIndex + 1 > 0 && currentSiblingIndex + 1 < siblingComics.count()) {
            storeCurrentComicInSiblings();
            currentComicDB = siblingComics.at(++currentSiblingIndex);
            open(siblingPath(currentSiblingIndex), currentComicDB, siblingComics);
        }

        return;
    }
    if (!nextComicPath.isEmpty()) {
        openSiblingComic(nextComicPath);
    }
}

int MainWindowViewer::comicStepForKey(bool leftKey, bool mangaMode)
{
    const int step = leftKey ? -1 : 1;
    // Right to left, the comic before is the one on the right: the same key keeps its side
    // of the screen, not its place in the list.
    return mangaMode ? -step : step;
}

void MainWindowViewer::openLeftComic()
{
    // compare: Ctrl+Left is still "previous comics" in a comparison, but it now applies to
    // the controlled pane and follows that pane's reading direction.
    const int step = comicStepForKey(true, activeViewer() != nullptr && activeViewer()->getIsMangaMode());
    if (isComparing()) {
        changeCompareComic(step);
        return;
    }

    if (step < 0)
        openPreviousComic();
    else
        openNextComic();
}

void MainWindowViewer::openRightComic()
{
    const int step = comicStepForKey(false, activeViewer() != nullptr && activeViewer()->getIsMangaMode());
    if (isComparing()) {
        changeCompareComic(step);
        return;
    }

    if (step < 0)
        openPreviousComic();
    else
        openNextComic();
}

std::optional<MainWindowViewer::ComicTarget> MainWindowViewer::comicInDirection(qint32 step) const
{
    if (isClient && !siblingComics.isEmpty() && currentSiblingIndex >= 0) {
        const auto index = currentSiblingIndex + step;
        if (index < 0 || index >= siblingComics.size())
            return std::nullopt;

        ComicTarget target;
        target.siblingIndex = index;
        target.comicId = siblingComics.at(index).file.id.value();
        target.libraryId = siblingLibraryId(index);
        target.root = siblingRoots.value(index);
        if (target.root.isEmpty())
            target.root = currentDirectory;
        target.path = siblingPath(index);
        return target;
    }

    // a file opened on its own: the folder of the file is its order
    const auto &path = step < 0 ? previousComicPath : nextComicPath;
    if (path.isEmpty())
        return std::nullopt;

    ComicTarget target;
    target.path = path;
    return target;
}

namespace {

void recordRandomPickChoice(quint64 libraryId, qint64 comicId, const QString &path)
{
    const auto preferences = YACReader::randomComicPreferences();
    if (libraryId > 0 && comicId >= 0) {
        YACReader::recordRandomComic(YACReader::randomHistoryKeyForLibrary(libraryId, comicId), preferences.historyLimit);
    } else if (!path.isEmpty()) {
        YACReader::recordRandomComic(YACReader::randomHistoryKeyForFile(path), preferences.historyLimit);
    }
}

}

std::optional<MainWindowViewer::ComicTarget> MainWindowViewer::randomComicTarget()
{
    const bool unifiedOrder = source.source == OpenComicSource::Unified || source.source == OpenComicSource::UnifiedSearch || source.source == OpenComicSource::Trash;

    // The unified order is much longer than the window the reader holds, so the library is
    // the one that picks. A folder or a reading list is already in the reader.
    if (isClient && unifiedOrder) {
        YACReaderLocalClient client;
        RandomComicTarget picked;
        QString error;
        if (client.requestRandomComic(currentLibraryId(), currentComicDB.file.id.value(), source, &picked, &error)) {
            ComicTarget target;
            target.comicId = picked.comicId;
            target.libraryId = picked.libraryId;
            target.root = picked.rootPath;
            recordRandomPickChoice(target.libraryId, target.comicId, { });
            return target;
        }
        // The order is gone (the library left the unified page) or has no other comic: the
        // list the reader already holds is the next best thing.
    }

    if (isClient) {
        if (siblingComics.size() <= 1 || currentSiblingIndex < 0)
            return std::nullopt;

        QList<qint32> indices;
        indices.reserve(siblingComics.size());
        for (qint32 i = 0; i < siblingComics.size(); ++i)
            indices.append(i);
        const auto preferences = YACReader::randomComicPreferences();
        const auto history = YACReader::loadRandomComicHistory(preferences.historyLimit);
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const auto picked = YACReader::pickWeightedRandom<qint32>(
                indices,
                [this](qint32 index) { return index != currentSiblingIndex; },
                [this, &preferences, &history, now](qint32 index) {
                    const auto &comic = siblingComics.at(index);
                    const double stateWeight = YACReader::randomComicWeight(YACReader::comicRandomState(comic.info), preferences);
                    const double updateWeight = YACReader::randomUpdateMultiplier(comic.info.added.toLongLong(), now, preferences);
                    const QString key = YACReader::randomHistoryKeyForLibrary(siblingLibraryId(index), comic.file.id.value());
                    return stateWeight * updateWeight * history.multiplier(key, preferences);
                },
                preferences, *QRandomGenerator::global());
        if (!picked)
            return std::nullopt;

        const qint32 index = *picked;
        ComicTarget target;
        target.siblingIndex = index;
        target.comicId = siblingComics.at(index).file.id.value();
        target.libraryId = siblingLibraryId(index);
        target.root = siblingRoots.value(index);
        if (target.root.isEmpty())
            target.root = currentDirectory;
        target.path = siblingPath(index);
        recordRandomPickChoice(target.libraryId, target.comicId, target.path);
        return target;
    }

    if (currentComicPath.isEmpty())
        return std::nullopt;

    const QFileInfo file(currentComicPath);
    QStringList others = comicFilesInFolder(file.absolutePath());
    others.removeAll(file.fileName());
    if (others.isEmpty())
        return std::nullopt;

    ComicTarget target;
    target.path = QDir(file.absolutePath()).filePath(others.at(QRandomGenerator::global()->bounded(static_cast<int>(others.size()))));
    recordRandomPickChoice(0, -1, target.path);
    return target;
}

MainWindowViewer::ComicTarget MainWindowViewer::targetFromPane(const PaneState &pane) const
{
    ComicTarget target;
    // A zero id would look like a library comic to launchArgumentsFor(); a plain file has none.
    target.comicId = pane.isClient ? pane.comic.file.id.value() : -1;
    target.libraryId = pane.libraryIds.value(pane.siblingIndex, pane.libraryId);
    target.root = pane.roots.value(pane.siblingIndex, pane.directory);
    target.path = pane.path;
    return target;
}

void MainWindowViewer::openTarget(const ComicTarget &target)
{
    if (isComparing()) {
        viewer->showNotification(tr("Leave the comparison with Shift+K before opening another comic"));
        return;
    }

    if (target.siblingIndex >= 0 && isClient) {
        // the steps of the previous/next actions, so the list keeps the reading state of the
        // comic that leaves the screen
        sendComic();
        storeCurrentComicInSiblings();
        currentSiblingIndex = target.siblingIndex;
        currentComicDB = siblingComics.at(target.siblingIndex);
        open(siblingPath(target.siblingIndex), currentComicDB, siblingComics);
        return;
    }

    if (target.comicId >= 0) {
        // a row the library picked: the comic is not part of the list on screen
        sendComic();
        open(target.root, target.comicId, target.libraryId, source);
        return;
    }

    openComicFromPath(target.path);
}

QStringList MainWindowViewer::launchArgumentsFor(const ComicTarget &target) const
{
    return launchArgumentsFor(target, source);
}

QStringList MainWindowViewer::launchArgumentsFor(const ComicTarget &target, const YACReader::OpenComicSource &comicSource) const
{
    QStringList arguments;

    if (target.comicId >= 0) {
        // the shape the library uses to start the reader: the root, the ids and the order, so
        // the new window shows the same list and the same kind of navigation
        arguments << target.root
                  << QStringLiteral("--comicId=%1").arg(target.comicId)
                  << QStringLiteral("--libraryId=%1").arg(target.libraryId);

        switch (comicSource.source) {
        case OpenComicSource::ReadingList:
            // the entry of the reading list identifies the comic that was opened, not this one
            arguments << QStringLiteral("--readingListId=%1").arg(comicSource.sourceId);
            break;
        case OpenComicSource::Unified:
            arguments << QStringLiteral("--unifiedOrder");
            break;
        case OpenComicSource::UnifiedSearch:
            arguments << QStringLiteral("--unifiedSearchOrder");
            break;
        case OpenComicSource::Trash:
            arguments << QStringLiteral("--trashOrder");
            break;
        case OpenComicSource::History:
            arguments << QStringLiteral("--historyOrder");
            if (comicSource.historyOffset != 0)
                arguments << QStringLiteral("--historyOffset=%1").arg(comicSource.historyOffset);
            if (comicSource.historyEveryLibrary)
                arguments << QStringLiteral("--historyEveryLibrary");
            break;
        case OpenComicSource::Folder:
            break;
        }

        return arguments;
    }

    arguments << target.path;
    return arguments;
}

void MainWindowViewer::startNewViewer(const QStringList &arguments)
{
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments, QCoreApplication::applicationDirPath()))
        QMessageBox::warning(this, tr("Open comic"), tr("YACReader could not be started."));
}

void MainWindowViewer::openPreviousComicInNewWindow()
{
    // `,` sits on `<`, the comic on the left; a manga comic reads that as the next one,
    // exactly like Ctrl+Left. The new window follows the same list as the main one.
    const int step = comicStepForKey(true, viewer != nullptr && viewer->getIsMangaMode());
    if (const auto target = comicInDirection(step))
        startNewViewer(launchArgumentsFor(*target));
}

void MainWindowViewer::openNextComicInNewWindow()
{
    const int step = comicStepForKey(false, viewer != nullptr && viewer->getIsMangaMode());
    if (const auto target = comicInDirection(step))
        startNewViewer(launchArgumentsFor(*target));
}

void MainWindowViewer::openRandomComic()
{
    // compare: the random comic lands in the pane that has the keyboard, the way every other
    // comic action does.
    if (isComparing()) {
        const Compare::Side side = activePane().side;
        if (!snapshotPane(side).valid())
            return;

        // Linked pages mean the same page number on both sides: replacing one comic would
        // throw the counterpart away. Same rule as the previous/next keys.
        if (compareController != nullptr && compareController->isLinked()) {
            if (Viewer *pane = activePane().viewer)
                pane->showNotification(tr("Unlink the pages before changing comics (Shift+L)"));
            return;
        }

        const PaneState picked = randomPaneState(side);
        if (!picked.valid()) {
            showOnlyOneComicNotice();
            return;
        }

        loadPane(side, picked);
        if (compareController != nullptr)
            compareController->refreshAnchoredTo(Compare::CompareSession::other(side));
        return;
    }

    const auto target = randomComicTarget();
    if (!target) {
        // without a comic on screen there is no list to jump around in
        if (!currentComicPath.isEmpty())
            showOnlyOneComicNotice();
        return;
    }

    openTarget(*target);
}

void MainWindowViewer::openRandomComicInNewWindow()
{
    // compare: a window of its own, following the order of the pane that has the keyboard.
    if (isComparing()) {
        const PaneState pane = snapshotPane(activePane().side);
        if (!pane.valid())
            return;

        const PaneState picked = randomPaneState(activePane().side);
        if (!picked.valid()) {
            showOnlyOneComicNotice();
            return;
        }

        startNewViewer(launchArgumentsFor(targetFromPane(picked), pane.source));
        return;
    }

    const auto target = randomComicTarget();
    if (!target) {
        if (!currentComicPath.isEmpty())
            showOnlyOneComicNotice();
        return;
    }

    startNewViewer(launchArgumentsFor(*target));
}

void MainWindowViewer::showOnlyOneComicNotice()
{
    NoticeClosedByAnyKey box(this);
    box.setWindowTitle(tr("Random comic"));
    box.setIcon(QMessageBox::Information);
    box.setStandardButtons(QMessageBox::NoButton);
    box.setText(tr("This list has only one comic, so there is nothing to jump to."));
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

void MainWindowViewer::getSiblingComics(QString path, QString currentComic)
{
    const QStringList list = comicFilesInFolder(path);
    int index = list.indexOf(currentComic);
    if (index == -1) // comic not found
    {
        /*QFile f(QCoreApplication::applicationDirPath()+"/errorLog.txt");
                        if(!f.open(QIODevice::WriteOnly))
                        {
                                QMessageBox::critical(NULL,tr("Saving error log file...."),tr("There was a problem saving YACReader error log file. Please, check if you have enough permissions in the YACReader root folder."));
                        }
                        else
                        {
                        QTextStream txtS(&f);
                        txtS << "METHOD : MainWindowViewer::getSiblingComics" << '\n';
                        txtS << "ERROR : current comic not found in its own path" << '\n';
                        txtS << path << '\n';
                        txtS << currentComic << '\n';
                        txtS << "Comic list count : " + list.count() << '\n';
                        for (const QString &s : std::as_const(list)) {
                                txtS << s << '\n';
                        }
                        f.close();
                }*/
    }

    previousComicPath = nextComicPath = "";
    if (index > 0) {
        previousComicPath = path + "/" + list.at(index - 1);
    }

    if (index + 1 < list.count()) {
        nextComicPath = path + "/" + list.at(index + 1);
    }

    updatePrevNextActions(index > 0, index + 1 < list.count());
}

void MainWindowViewer::setActionsEnabled(bool enabled)
{
    // TODO enable goTo and showInfo (or update) when numPages emited
    const auto actions = { saveImageAction,
                           extractPagesAction,
                           openContainingFolderAction,
                           locateInLibraryAction,
                           deleteComicAction,
                           markModeAction,
                           compareMarkAction,
                           goToPageOnTheLeftAction,
                           goToPageOnTheRightAction,
                           adjustHeightAction,
                           adjustWidthAction,
                           goToPageAction,
                           webtoonGoToAction,
                           leftRotationAction,
                           rightRotationAction,
                           showMagnifyingGlassAction,
                           doublePageAction,
                           doubleMangaPageAction,
                           spreadJoinAction,
                           webtoonSlicingAction,
                           rescanWebtoonAction,
                           rotatePageAction,
                           backgroundAction,
                           continuousScrollAction,
                           adjustToFullSizeAction,
                           fitToPageAction,
                           showZoomSliderlAction,
                           increasePageZoomAction,
                           decreasePageZoomAction,
                           resetZoomAction,
                           showBookmarksAction,
                           showInfoAction,
                           showDictionaryAction,
                           showFlowAction };
    for (auto *a : actions)
        a->setEnabled(enabled);
    // spread-join: the option covers single page mode too, so only the comic is
    // needed, not double page mode. page-edit: cut mode owns the view while it
    // is on, so both switches stay off until it ends.
    spreadJoinAction->setEnabled(enabled && viewer->numPages() > 0 && !viewer->isMarkMode());
    if (spreadRescanAction != nullptr) {
        spreadRescanAction->setEnabled(enabled && viewer->numPages() > 0);
    }
    if (doublePageAction != nullptr) {
        doublePageAction->setEnabled(enabled && viewer->numPages() > 0 && !viewer->isMarkMode());
    }
    if (spreadPanelAction != nullptr) {
        spreadPanelAction->setEnabled(enabled);
    }
    // webtoon: measuring again needs an open comic.
    rescanWebtoonAction->setEnabled(enabled && viewer->numPages() > 0);
    updateRotatePageAction();
    // page-edit: the mode needs an open comic, and the save key follows the mode.
    if (markModeAction != nullptr) {
        markModeAction->setEnabled(enabled && !viewer->isInComparisonMode() && !viewer->isOcrMode());
    }
    if (markPageAction != nullptr) {
        markPageAction->setEnabled(enabled && viewer->isMarkMode());
    }
    // cut mode's own keys, and the preview toggle, follow the mode.
    syncCutModeKeys();
    updatePreviewCutState();
    updateSaveActionState();
    // A disabled page stays disabled: the entry is enabled only with the action table.
    if (enabled)
        updateLocateInLibraryAction();
}

void MainWindowViewer::updateLocateInLibraryAction()
{
    if (locateInLibraryAction == nullptr)
        return;

    const bool fromLibrary = isComparing() ? snapshotPane(activePane().side).isClient : isClient;
    const bool hasComic = !activePane().path.isEmpty();

    locateInLibraryAction->setEnabled(fromLibrary && hasComic);
    locateInLibraryAction->setToolTip(fromLibrary
                                              ? tr("Show this comic in its folder of YACReader Library")
                                              : tr("Only a comic opened from YACReader Library can be located in it"));
}

void MainWindowViewer::setMglassActionsEnabled(bool enabled)
{
    for (auto *a : std::as_const(mglassActions))
        a->setEnabled(enabled);
}

void MainWindowViewer::setLoadedComicActionsEnabled(bool enabled)
{
    for (auto *a : std::as_const(loadedComicActions))
        a->setEnabled(enabled);
}

void MainWindowViewer::updateRotatePageAction()
{
    if (rotatePageAction == nullptr) {
        return;
    }
    const QSignalBlocker blocker(rotatePageAction);
    rotatePageAction->setChecked(viewer != nullptr && viewer->isCurrentPageRotated());
    // The orientation belongs to any page now, not only to a webtoon slice.
    rotatePageAction->setEnabled(viewer != nullptr && viewer->numPages() > 0);
    if (unjoinAction != nullptr) {
        const int unjoin = viewer != nullptr && viewer->isWebtoonSlicingActive()
                ? viewer->webtoonUnjoinAction()
                : int(WebtoonTools::UnjoinAction::None);
        // A session edits one frozen page: a join edit would rebuild the run
        // under it, so the action is off while the manual cut is open.
        const bool available = unjoin != int(WebtoonTools::UnjoinAction::None) &&
                !(viewer != nullptr && viewer->isWebtoonLineCutActive());
        unjoinAction->setVisible(available);
        unjoinAction->setEnabled(available);
    }
    if (backgroundAction != nullptr) {
        backgroundAction->setEnabled(viewer != nullptr && viewer->isWebtoonSlicingActive());
    }
    if (webtoonPanelAction != nullptr) {
        const bool slicing = viewer != nullptr && viewer->isWebtoonSlicingActive();
        webtoonPanelAction->setEnabled(slicing);
        for (QAction *action : webtoonSectionActions) {
            action->setEnabled(slicing);
        }
        if (resetPanelLayoutAction != nullptr) {
            resetPanelLayoutAction->setEnabled(slicing);
        }
    }
    if (drawLineAction != nullptr) {
        const bool slicing = viewer != nullptr && viewer->isWebtoonSlicingActive();
        drawLineAction->setEnabled(slicing);
        if (!slicing && drawLineAction->isChecked()) {
            const QSignalBlocker blocker(drawLineAction);
            drawLineAction->setChecked(false);
        }
    }
    if (webtoonProcessingAction != nullptr) {
        webtoonProcessingAction->setEnabled(viewer != nullptr && viewer->isWebtoonComic() &&
                                            !viewer->isInComparisonMode() && !viewer->isOcrMode());
    }
    if (webtoonSourceMapAction != nullptr) {
        webtoonSourceMapAction->setEnabled(viewer != nullptr && viewer->isWebtoonProcessing());
    }
}

bool MainWindowViewer::eventFilter(QObject *watched, QEvent *event)
{
    // The title of a same-comic comparison spans the two panes: it follows the splitter when
    // the window or the history panel resizes it, and the right pane when setSizes() moves the
    // divider. Both arrive before the splitter has moved the handle, so the pill is placed
    // once the layout has settled instead of reading the old divider.
    if (event->type() == QEvent::Resize && (watched == compareSplitter || watched == compareRightViewer)) {
        QTimer::singleShot(0, this, [this] {
            placeCompareFrames();
            placeCompareSharedTitle();
        });
    }

    // compare-dupl: the dock opens at its own width. A comparison started from the command
    // line opens before the window is on screen, when the splitter has no width yet.
    if (watched == comparisonSplitter && event->type() == QEvent::Resize && duplDockPlacePending) {
        placeDuplDock();
    }

    QWidget *widget = qobject_cast<QWidget *>(watched);
    const bool inToolBar = comicToolBar != nullptr &&
            (watched == comicToolBar || (widget != nullptr && comicToolBar->isAncestorOf(widget)));
    if (inToolBar) {
        if (event->type() == QEvent::ShortcutOverride) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Left || key->key() == Qt::Key_Up ||
                key->key() == Qt::Key_Right || key->key() == Qt::Key_Down) {
                // Let the key reach the toolbar instead of the window shortcut
                // that turns the page.
                event->accept();
                return true;
            }
        } else if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            const int step = (key->key() == Qt::Key_Right || key->key() == Qt::Key_Down) ? 1
                                                                                         : ((key->key() == Qt::Key_Left || key->key() == Qt::Key_Up) ? -1 : 0);
            if (step != 0) {
                moveToolBarFocus(step);
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindowViewer::moveToolBarFocus(int step)
{
    if (comicToolBar == nullptr || step == 0) {
        return;
    }

    QWidget *focus = QApplication::focusWidget();
    QVector<QWidget *> buttons;
    for (QToolButton *button : comicToolBar->findChildren<QToolButton *>()) {
        if (button->isVisible() && button->isEnabled() && button->focusPolicy() != Qt::NoFocus) {
            buttons.append(button);
        }
    }
    if (buttons.isEmpty() || focus == nullptr) {
        return;
    }

    int index = -1;
    for (int position = 0; position < buttons.size(); ++position) {
        if (buttons.at(position) == focus || buttons.at(position)->isAncestorOf(focus)) {
            index = position;
            break;
        }
    }
    int next = index < 0 ? (step > 0 ? 0 : buttons.size() - 1) : index + step;
    next %= buttons.size();
    if (next < 0) {
        next += buttons.size();
    }
    buttons.at(next)->setFocus(Qt::ShortcutFocusReason);
}

void MainWindowViewer::applyTheme(const Theme &theme)
{
    const auto toolbarTheme = theme.toolbar;

    if (comicToolBar) {
        comicToolBar->setStyleSheet(toolbarTheme.toolbarQSS);
    }

    auto setIcon = [](QAction *action, const QIcon &icon, const QIcon &icon18x18) {
        if (action) {
            action->setIcon(icon);

            auto action18x18 = action->property("wrappedToolbarAction").value<QAction *>();
            if (action18x18) {

                action18x18->setIcon(icon18x18);
            }
        }
    };

    setIcon(openAction, toolbarTheme.openAction, toolbarTheme.openAction18x18);
    setIcon(openFolderAction, toolbarTheme.openFolderAction, toolbarTheme.openFolderAction18x18);
    setIcon(openLatestComicAction, toolbarTheme.openLatestComicAction, toolbarTheme.openLatestComicAction18x18);
    setIcon(saveImageAction, toolbarTheme.saveImageAction, toolbarTheme.saveImageAction18x18);
    setIcon(extractPagesAction, toolbarTheme.extractPagesAction, toolbarTheme.extractPagesAction18x18);
    setIcon(openComicOnTheLeftAction, toolbarTheme.openComicOnTheLeftAction, toolbarTheme.openComicOnTheLeftAction18x18);
    setIcon(openComicOnTheRightAction, toolbarTheme.openComicOnTheRightAction, toolbarTheme.openComicOnTheRightAction18x18);
    setIcon(goToPageOnTheLeftAction, toolbarTheme.goToPageOnTheLeftAction, toolbarTheme.goToPageOnTheLeftAction18x18);
    setIcon(goToPageOnTheRightAction, toolbarTheme.goToPageOnTheRightAction, toolbarTheme.goToPageOnTheRightAction18x18);
    setIcon(adjustHeightAction, toolbarTheme.adjustHeightAction, toolbarTheme.adjustHeightAction18x18);
    setIcon(adjustWidthAction, toolbarTheme.adjustWidthAction, toolbarTheme.adjustWidthAction18x18);
    setIcon(leftRotationAction, toolbarTheme.leftRotationAction, toolbarTheme.leftRotationAction18x18);
    setIcon(rightRotationAction, toolbarTheme.rightRotationAction, toolbarTheme.rightRotationAction18x18);
    setIcon(doublePageAction, toolbarTheme.doublePageAction, toolbarTheme.doublePageAction18x18);
    setIcon(doubleMangaPageAction, toolbarTheme.doubleMangaPageAction, toolbarTheme.doubleMangaPageAction18x18);
    setIcon(showZoomSliderlAction, toolbarTheme.showZoomSliderlAction, toolbarTheme.showZoomSliderlAction18x18);
    setIcon(goToPageAction, toolbarTheme.goToPageAction, toolbarTheme.goToPageAction18x18);
    setIcon(optionsAction, toolbarTheme.optionsAction, toolbarTheme.optionsAction18x18);
    setIcon(helpAboutAction, toolbarTheme.helpAboutAction, toolbarTheme.helpAboutAction18x18);
    setIcon(showMagnifyingGlassAction, toolbarTheme.showMagnifyingGlassAction, toolbarTheme.showMagnifyingGlassAction18x18);
    setIcon(setBookmarkAction, toolbarTheme.setBookmarkAction, toolbarTheme.setBookmarkAction18x18);
    setIcon(showBookmarksAction, toolbarTheme.showBookmarksAction, toolbarTheme.showBookmarksAction18x18);
    setIcon(showShorcutsAction, toolbarTheme.showShorcutsAction, toolbarTheme.showShorcutsAction18x18);
    setIcon(showInfoAction, toolbarTheme.showInfoAction, toolbarTheme.showInfoAction18x18);
    setIcon(closeAction, toolbarTheme.closeAction, toolbarTheme.closeAction18x18);
    setIcon(exitAction, toolbarTheme.closeAction, toolbarTheme.closeAction18x18);
    setIcon(showDictionaryAction, toolbarTheme.showDictionaryAction, toolbarTheme.showDictionaryAction18x18);
    setIcon(adjustToFullSizeAction, toolbarTheme.adjustToFullSizeAction, toolbarTheme.adjustToFullSizeAction18x18);
    setIcon(fitToPageAction, toolbarTheme.fitToPageAction, toolbarTheme.fitToPageAction18x18);
    setIcon(continuousScrollAction, toolbarTheme.continuousScrollAction, toolbarTheme.continuousScrollAction18x18);
    setIcon(showFlowAction, toolbarTheme.showFlowAction, toolbarTheme.showFlowAction18x18);

    // compare: the title of a same-comic comparison is a window-level label, not a pane
    // overlay, so it takes the theme here. It is styled like the pane titles.
    if (compareSharedTitle != nullptr) {
        const int sharedTitleFontPx = Compare::ComparePaneOverlay::titleFontPixelSize(this);
        compareSharedTitle->setStyleSheet(Compare::ComparePaneOverlay::titleStyleSheet(theme, sharedTitleFontPx));
        QFont sharedTitleFont = compareSharedTitle->font();
        sharedTitleFont.setPixelSize(sharedTitleFontPx);
        compareSharedTitle->setFont(sharedTitleFont);
        placeCompareSharedTitle();
    }
}

void MainWindowViewer::dropEvent(QDropEvent *event)
{
    QList<QUrl> urlList;
    QString fName;
    QFileInfo info;

    if (event->mimeData()->hasUrls()) {
        urlList = event->mimeData()->urls();

        if (urlList.size() > 0) {
            fName = urlList[0].toLocalFile(); // convert first QUrl to local path
            info.setFile(fName); // information about file
            if (info.isFile()) {
                QStringList imageSuffixs = Comic::getSupportedImageLiteralFormats();
                if (imageSuffixs.contains(info.suffix())) // image dropped
                    openFolderFromPath(info.absoluteDir().absolutePath(), info.fileName());
                else
                    openComicFromPath(fName); // if is file, setText
            } else if (info.isDir())
                openFolderFromPath(fName);

            isClient = false;
        }
    }

    event->acceptProposedAction();
}
void MainWindowViewer::dragEnterEvent(QDragEnterEvent *event)
{
    // accept just text/uri-list mime format
    if (event->mimeData()->hasFormat("text/uri-list")) {
        event->acceptProposedAction();
    }
}

void MainWindowViewer::adjustToFullSizeSwitch()
{
    if (fitWebtoonDisplay(YACReader::FitMode::FullRes))
        return;
    Configuration::getConfiguration().setFitMode(YACReader::FitMode::FullRes);
    refreshPaneScales();
}

void MainWindowViewer::fitToPageSwitch()
{
    if (fitWebtoonDisplay(YACReader::FitMode::FullPage))
        return;
    Configuration::getConfiguration().setFitMode(YACReader::FitMode::FullPage);
    refreshPaneScales();
}

void MainWindowViewer::refreshPaneScales()
{
    // The zoom of the pane that holds the keyboard follows it to the other one, but the mirror
    // skips an unchanged zoom: with both panes at 100% the other one would keep the old fit
    // until its next page. Redraw every pane from the shared mode instead.
    Viewer *active = activePane().viewer;
    if (active == nullptr)
        return;
    if (active->isWebtoonManualWholePage())
        return;

    active->setZoomFactor(100);
    // The browsing source page follows the reader's fit; the manual cut's whole
    // page keeps its own.
    active->refreshWebtoonSourceFit();
    applyToViewerPanes([](Viewer *pane) {
        if (pane->numPages() > 0)
            pane->updatePage();
    });
}

void MainWindowViewer::resetZoomLevel()
{
    Viewer *pane = activePane().viewer;
    if (pane == nullptr)
        return;
    // Ctrl+0 resets the width of the view on screen: the strip, the original
    // pages, the cut's sliced page, or the reading page.
    if (pane->resetWebtoonDisplayZoom()) {
        return;
    }
    pane->setZoomFactor(100);
    pane->updatePage();
}

void MainWindowViewer::increasePageZoomLevel()
{
    if (Viewer *pane = activePane().viewer)
        pane->increaseZoomFactor();
}

void MainWindowViewer::decreasePageZoomLevel()
{
    if (Viewer *pane = activePane().viewer)
        pane->decreaseZoomFactor();
}

void MainWindowViewer::sendComic()
{
    auto client = new YACReaderLocalClient;

    connect(client, &YACReaderLocalClient::finished, client, &YACReaderLocalClient::deleteLater);
    currentComicDB.info.lastTimeOpened = QDateTime::currentSecsSinceEpoch();

    viewer->updateComic(currentComicDB);

    // webtoon: the exact slice is written with the reading progress, directly to
    // the library database, whether or not the local socket answers below.
    if (webtoonPositionStoreTimer != nullptr) {
        webtoonPositionStoreTimer->stop();
    }
    storeWebtoonPosition(currentComicPath, isClient ? currentComicDB.info.id.value() : 0, viewer);

    // webtoon: the measurement of the comic and the slice it was on belong to the
    // library record too, so the next open does not measure the book again.
    if (isClient && currentComicDB.info.id.value() > 0) {
        storeWebtoonState(currentComicPath, currentComicDB.info.id.value(), viewer);
    }

    bool sendNextComicInfo = (currentComicDB.info.currentPage == currentComicDB.info.numPages) && (currentSiblingIndex + 1 > 0 && currentSiblingIndex + 1 < siblingComics.count());

    // unified-library: the comic on screen and the next one can belong to different
    // libraries, and the reading state has to be written to each one's own library.
    const auto currentLibrary = siblingLibraryId(currentSiblingIndex);

    if (sendNextComicInfo) {
        ComicDB &nextComic = siblingComics[currentSiblingIndex + 1];
        nextComic.info.hasBeenOpened = true;
        int retries = 1;
        while (!client->sendComicInfo(currentLibrary, currentComicDB, nextComic.file.id.value(), siblingLibraryId(currentSiblingIndex + 1)) && retries != 0)
            retries--;
    } else {
        int retries = 1;
        while (!client->sendComicInfo(currentLibrary, currentComicDB) && retries != 0)
            retries--;
    }
}

// ---------------------------------------------------------------- compare: dual-pane view

Viewer *MainWindowViewer::activeViewer() const
{
    if (compareMode != Compare::CompareMode::Off && compareController != nullptr && compareController->activeSide() == Compare::Side::Right && compareRightViewer != nullptr && compareRightViewer->isVisible())
        return compareRightViewer;
    return viewer;
}

MainWindowViewer::ActivePane MainWindowViewer::activePane() const
{
    const bool right = isComparing() && compareController != nullptr && compareController->activeSide() == Compare::Side::Right;
    if (right)
        return ActivePane { Compare::Side::Right, compareRightViewer, compareRightOverlay, compareRight.path };

    return ActivePane { Compare::Side::Left, viewer, compareLeftOverlay, currentComicPath };
}

void MainWindowViewer::syncPaneActionState()
{
    // Outside the comparison the window's own enable/disable paths own these actions.
    if (!isComparing())
        return;

    const ActivePane pane = activePane();
    const bool hasComic = pane.viewer != nullptr && pane.viewer->numPages() > 0;

    updatePermanentDeleteAction();

    for (QAction *action : { saveImageAction,
                             extractPagesAction,
                             openContainingFolderAction,
                             locateInLibraryAction,
                             deleteComicAction,
                             permanentlyDeleteComicAction,
                             goToPageAction,
                             webtoonGoToAction,
                             increasePageZoomAction,
                             decreasePageZoomAction,
                             resetZoomAction,
                             showZoomSliderlAction,
                             adjustToFullSizeAction,
                             fitToPageAction,
                             showBookmarksAction,
                             showInfoAction,
                             showDictionaryAction,
                             showFlowAction,
                             setBookmarkAction }) {
        action->setEnabled(hasComic);
    }

    if (hasComic)
        setBookmarkAction->setChecked(pane.viewer->currentPageIsBookmarked());

    // The comparison shows one page per pane, so the modes that would change that stay off,
    // even after a pane has finished opening a comic and called enableActions().
    for (QAction *action : { doublePageAction,
                             doubleMangaPageAction,
                             spreadJoinAction,
                             spreadPanelAction,
                             webtoonSlicingAction,
                             rescanWebtoonAction,
                             backgroundAction,
                             continuousScrollAction }) {
        action->setEnabled(false);
    }

    // locate-in-library follows the active pane, which can be the plain file of a comparison.
    updateLocateInLibraryAction();
}

Viewer *MainWindowViewer::paneViewer(Compare::Side side) const
{
    return side == Compare::Side::Right ? compareRightViewer : viewer;
}

Compare::ComparePaneOverlay *MainWindowViewer::paneOverlay(Compare::Side side) const
{
    return side == Compare::Side::Right ? compareRightOverlay : compareLeftOverlay;
}

void MainWindowViewer::emptyPane(Compare::Side side)
{
    // Unloading a pane is something the window does, not the user closing the comic.
    ScopedPaneLoad guard(this);

    // compare-dupl: the pages that were analysed are leaving, whatever the new state is.
    cancelDuplAnalysis();

    if (Viewer *pane = paneViewer(side)) {
        pane->releaseCurrentComic();
        // releaseCurrentComic() leaves "Press 'O' to open comic.", which would read as an
        // error inside a comparison; a single reader is exactly in that state, though.
        if (isComparing()) {
            // An empty pane has no list left to change comics from, so the way out is the only
            // thing the placeholder can offer. The key is read from the shortcut manager: the
            // user may have rebound it.
            ShortcutsManager &shortcuts = ShortcutsManager::getShortcutsManager();
            pane->configureContent(tr("No comic\nThis pane is empty. %1 leaves the comparison.")
                                           .arg(shortcuts.getShortcut(COMPARE_EXIT_ACTION_Y)));
        }
    }

    if (side == Compare::Side::Right) {
        compareRight = PaneState();
    } else {
        isClient = false;
        currentComicPath.clear();
        currentComicDB = ComicDB();
        siblingComics.clear();
        siblingRoots.clear();
        siblingLibraryIds.clear();
        currentSiblingIndex = -1;
        libraryId = 0;
        source = OpenComicSource { OpenComicSource::Folder, 0 };
        previousComicPath.clear();
        nextComicPath.clear();
        setWindowTitle("YACReader");
    }

    if (!isComparing()) {
        // The reader has no comic at all: the same state as deleting the last comic of a list.
        disableActions();
        disablePreviousNextComicActions();
        return;
    }

    // The bar still showed the page count of the comic that has just gone.
    if (compareController != nullptr)
        compareController->refresh();

    updateCompareTools();
    updateCompareActions();
    updateCompareOverlays();
    syncPaneActionState();

    // configureContent() took the focus for the placeholder; the keyboard belongs to the pane.
    if (Viewer *active = activePane().viewer)
        active->setFocus(Qt::OtherFocusReason);
}

MainWindowViewer::PaneState MainWindowViewer::snapshotPane(Compare::Side side) const
{
    if (side == Compare::Side::Right)
        return compareRight;

    PaneState pane;
    if (currentComicPath.isEmpty())
        return pane;

    pane.path = QFileInfo(currentComicPath).absoluteFilePath();
    pane.comic = currentComicDB;
    pane.siblings = siblingComics;
    pane.roots = siblingRoots;
    pane.libraryIds = siblingLibraryIds;
    pane.siblingIndex = currentSiblingIndex;
    pane.libraryId = isClient ? siblingLibraryId(currentSiblingIndex) : 0;
    pane.isClient = isClient;
    pane.source = source;
    pane.previousComicPath = previousComicPath;
    pane.nextComicPath = nextComicPath;
    pane.directory = currentDirectory;

    // While the comic is still loading the render does not know a page yet; the database
    // holds the page the reader was opened at.
    pane.page = viewer->numPages() > 0 ? viewer->getCurrentPageNumber()
                                       : qMax(0, currentComicDB.info.currentPage - 1);

    if (!pane.isClient) {
        // A file opened on its own keeps the settings-driven filters; the empty comic record
        // would otherwise reset them to 0.
        pane.comic.info.brightness = -1;
        pane.comic.info.contrast = -1;
        pane.comic.info.gamma = -1;
    }
    pane.comic.info.currentPage = pane.page + 1;
    return pane;
}

void MainWindowViewer::loadPane(Compare::Side side, const PaneState &pane)
{
    // compare-dupl: the pages that are about to be replaced must not be read by a run that is
    // still going, and its pairs must not be drawn over the new ones. A swap reloads both panes
    // without changing the pair of books, and keeps the result.
    if (!duplKeepResult)
        cancelDuplAnalysis();

    if (side == Compare::Side::Right) {
        openRightPane(pane);
        return;
    }

    openMainPane(pane);
}

// compare: a file or a folder opened on its own, with no library record behind it.
MainWindowViewer::PaneState MainWindowViewer::paneStateForFile(const QString &path) const
{
    PaneState pane;
    if (path.isEmpty())
        return pane;

    pane.path = QFileInfo(path).absoluteFilePath();
    // A file opened on its own keeps the settings-driven filters; the empty comic record
    // would otherwise reset them to 0.
    pane.comic.info.brightness = -1;
    pane.comic.info.contrast = -1;
    pane.comic.info.gamma = -1;
    pane.comic.info.currentPage = 1;
    pane.page = 0;
    return pane;
}

QString MainWindowViewer::panePathFor(const PaneState &pane, qint32 index) const
{
    if (index < 0 || index >= pane.siblings.size())
        return { };

    const ComicDB &comic = pane.siblings.at(index);
    const QString root = pane.roots.value(index);
    return root.isEmpty() ? QDir::cleanPath(pane.directory + comic.file.path)
                          : QDir::cleanPath(root + comic.file.path);
}

// compare: one entry of the list the pane's comic was opened with.
MainWindowViewer::PaneState MainWindowViewer::paneStateFromSibling(const PaneState &from, qint32 index) const
{
    PaneState pane;
    if (index < 0 || index >= from.siblings.size())
        return pane;

    const ComicDB &comic = from.siblings.at(index);
    pane.path = panePathFor(from, index);
    pane.comic = comic;
    pane.siblings = from.siblings;
    pane.roots = from.roots;
    pane.libraryIds = from.libraryIds;
    pane.siblingIndex = index;
    pane.libraryId = from.libraryIds.value(index, from.libraryId);
    pane.isClient = true;
    pane.source = from.source;
    pane.previousComicPath = from.previousComicPath;
    pane.nextComicPath = from.nextComicPath;
    pane.directory = from.directory;
    pane.page = qMax(0, comic.info.currentPage - 1);
    pane.comic.info.currentPage = pane.page + 1;
    return pane;
}

// compare: the comic before/after `from` in the list it belongs to, so Shift+P starts the
// right pane on a neighbour.
MainWindowViewer::PaneState MainWindowViewer::adjacentPaneState(const PaneState &from, int step) const
{
    if (from.isClient) {
        if (from.siblings.isEmpty() || from.siblingIndex < 0)
            return PaneState();
        return paneStateFromSibling(from, from.siblingIndex + step);
    }

    // A file opened on its own: the rest of its folder is the order.
    if (from.path.isEmpty())
        return PaneState();

    const QFileInfo file(from.path);
    if (!file.isFile())
        return PaneState();

    const QStringList names = comicFilesInFolder(file.absolutePath());
    int index = names.indexOf(file.fileName());
    if (index < 0)
        return PaneState();

    index += step;
    if (index < 0 || index >= names.size())
        return PaneState();

    return paneStateForFile(QDir(file.absolutePath()).filePath(names.at(index)));
}

MainWindowViewer::PaneState MainWindowViewer::paneStateFromComicId(quint64 libraryId, qint64 comicId, YACReader::OpenComicSource source, const QString &rootPath)
{
    PaneState pane;
    if (comicId <= 0 || libraryId == 0)
        return pane;

    // The library knows how the comic was being read, and which list it belongs to.
    ComicDB comic;
    comic.file.id = ComicId(comicId);
    QList<ComicDB> siblings;
    qint32 position = -1;
    QStringList roots;
    QList<quint64> libraryIds;
    YACReaderLocalClient client;
    if (!client.requestComicInfo(libraryId, comic, siblings, position, source, &roots, &libraryIds, nullptr))
        return pane;

    pane.comic = comic;
    pane.siblings = siblings;
    pane.roots = roots;
    pane.libraryIds = libraryIds;
    pane.siblingIndex = position;
    pane.libraryId = libraryIds.value(position, libraryId);
    pane.isClient = true;
    pane.source = source;
    pane.directory = rootPath;

    const QString root = roots.value(position, rootPath);
    pane.path = QDir::cleanPath(root + comic.file.path);
    pane.page = qMax(0, comic.info.currentPage - 1);
    pane.comic.info.currentPage = pane.page + 1;
    return pane;
}

// compare: a random comic of the order the pane is following. A unified order is much longer
// than the list the pane holds, so the library is the one that picks; the pane's own list
// answers the rest.
MainWindowViewer::PaneState MainWindowViewer::randomPaneState(Compare::Side side)
{
    const PaneState state = snapshotPane(side);
    if (!state.valid())
        return PaneState();

    const quint64 library = state.libraryIds.value(state.siblingIndex, state.libraryId);
    const bool unifiedOrder = state.source.source == OpenComicSource::Unified || state.source.source == OpenComicSource::UnifiedSearch || state.source.source == OpenComicSource::Trash;

    if (state.isClient && unifiedOrder) {
        YACReaderLocalClient client;
        RandomComicTarget picked;
        QString error;
        if (client.requestRandomComic(library, state.comic.file.id.value(), state.source, &picked, &error)) {
            const PaneState next = paneStateFromComicId(picked.libraryId, picked.comicId, state.source, picked.rootPath);
            if (next.valid()) {
                recordRandomPickChoice(next.libraryId, next.comic.file.id.value(), next.path);
                return next;
            }
        }
        // The order is gone (the library left the unified page) or has no other comic: the
        // list the pane already holds is the next best thing.
    }

    if (state.isClient) {
        if (state.siblings.size() <= 1 || state.siblingIndex < 0)
            return PaneState();

        QList<qint32> indices;
        indices.reserve(state.siblings.size());
        for (qint32 i = 0; i < state.siblings.size(); ++i)
            indices.append(i);
        const auto preferences = YACReader::randomComicPreferences();
        const auto history = YACReader::loadRandomComicHistory(preferences.historyLimit);
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const auto picked = YACReader::pickWeightedRandom<qint32>(
                indices,
                [&state](qint32 index) { return index != state.siblingIndex; },
                [&state, &preferences, &history, now](qint32 index) {
                    const auto &comic = state.siblings.at(index);
                    const double stateWeight = YACReader::randomComicWeight(YACReader::comicRandomState(comic.info), preferences);
                    const double updateWeight = YACReader::randomUpdateMultiplier(comic.info.added.toLongLong(), now, preferences);
                    const quint64 libraryId = state.libraryIds.value(index, state.libraryId);
                    const QString key = YACReader::randomHistoryKeyForLibrary(libraryId, comic.file.id.value());
                    return stateWeight * updateWeight * history.multiplier(key, preferences);
                },
                preferences, *QRandomGenerator::global());
        if (!picked)
            return PaneState();

        const PaneState next = paneStateFromSibling(state, *picked);
        if (next.valid())
            recordRandomPickChoice(next.libraryId, next.comic.file.id.value(), next.path);
        return next;
    }

    // A file opened on its own: the rest of its folder is the order.
    const QFileInfo file(state.path);
    QStringList others = comicFilesInFolder(file.absolutePath());
    others.removeAll(file.fileName());
    if (others.isEmpty())
        return PaneState();

    const QString path = QDir(file.absolutePath()).filePath(others.at(QRandomGenerator::global()->bounded(static_cast<int>(others.size()))));
    const PaneState next = paneStateForFile(path);
    if (next.valid())
        recordRandomPickChoice(0, -1, path);
    return next;
}

bool MainWindowViewer::isComparing() const
{
    return compareMode == Compare::CompareMode::Comparing;
}

void MainWindowViewer::storePanePage(Compare::Side side)
{
    if (side == Compare::Side::Left) {
        if (viewer->numPages() <= 0)
            return;

        currentComicDB.info.currentPage = viewer->getCurrentPageNumber() + 1;
        storeCurrentComicInSiblings();
        return;
    }

    if (!compareRight.valid() || compareRightViewer == nullptr || compareRightViewer->numPages() <= 0)
        return;

    compareRight.page = compareRightViewer->getCurrentPageNumber();
    compareRight.comic.info.currentPage = compareRight.page + 1;
    if (compareRight.siblingIndex >= 0 && compareRight.siblingIndex < compareRight.siblings.size())
        compareRight.siblings[compareRight.siblingIndex] = compareRight.comic;
}

void MainWindowViewer::sendPaneComic(Compare::Side side)
{
    if (side == Compare::Side::Right) {
        sendCompareComic();
        return;
    }

    if (isClient)
        sendComic();
}

void MainWindowViewer::startComparison(const PaneState &left, const PaneState &right, bool startLinked)
{
    if (!left.valid() || !right.valid()) {
        // The library's flag is for the comparison that is opening; a refusal must not leave it
        // behind for the next one.
        compareFromLibrary = false;
        return;
    }

    // Capture is defined for the normal reader; close the panel before two
    // panes appear.
    closeOcrPanel();

    // Page marks belong to the normal reader. Refusing the whole comparison here, before any
    // state moves, keeps the right pane from opening while the left viewer stays in mark mode:
    // that half-entered state left compareMode on without two working panes.
    if (viewer->isMarkMode() || compareRightViewer->isMarkMode()) {
        compareFromLibrary = false;
        viewer->showNotification(tr("Leave the page edit before comparing"), 4000);
        return;
    }

    compareRight = right;
    compareMode = Compare::CompareMode::Comparing;

    // compare-dupl: a comparison starts with no result; the auto run (if it is on) starts
    // once both panes have their comic. Only the library's own entry asks for it: the flag is
    // taken here so a later Shift+P comparison does not inherit it.
    cancelDuplAnalysis();
    duplLibraryAutoPending = compareFromLibrary;
    compareFromLibrary = false;
    duplLibraryAutoJump = false;

    // Two panes are on screen: each one shows a single page, so a page number means the same
    // thing on both sides.
    viewer->setComparisonMode(true);
    compareRightViewer->setComparisonMode(true);
    // The left page/time information moves to the outer corner, away from the divider.
    viewer->setInformationOnLeft(true);

    doublePageAction->setEnabled(false);
    doubleMangaPageAction->setEnabled(false);
    spreadJoinAction->setEnabled(false);
    if (spreadPanelAction != nullptr) {
        spreadPanelAction->setEnabled(false);
    }
    webtoonSlicingAction->setEnabled(false);
    rescanWebtoonAction->setEnabled(false);
    rotatePageAction->setEnabled(false);
    backgroundAction->setEnabled(false);
    if (webtoonPanelAction != nullptr) {
        webtoonPanelAction->setEnabled(false);
        for (QAction *action : webtoonSectionActions) {
            action->setEnabled(false);
        }
        if (resetPanelLayoutAction != nullptr) {
            resetPanelLayoutAction->setEnabled(false);
        }
    }
    continuousScrollAction->setEnabled(false);

    // Shift+P opens the two panes so that the second comic can be changed before the reading
    // starts: with the link on, Ctrl+Left/Right would only ask to unlink first. The library
    // entry names both comics itself, so it keeps them linked from the start.
    {
        const QSignalBlocker blocker(compareLinkAction);
        compareLinkAction->setChecked(startLinked);
    }
    if (compareController != nullptr)
        compareController->begin(startLinked);

    if (compareTools != nullptr) {
        // The switch mirrors the panel, not the other way round: nothing to toggle here.
        const QSignalBlocker blocker(showCompareToolsAction);
        showCompareToolsAction->setChecked(compareToolsWanted);
    }

    openRightPane(right);

    // The reader was already showing the left comic, so the keyboard goes to the other pane.
    setCompareActiveSide(Compare::Side::Right);

    // A loupe that was open on the single page stays open, now on both panes. The right one
    // opens as soon as it knows its comic (mirrorMagnifyingGlass is also called there).
    if (viewer->magnifyingGlassIsVisible())
        mirrorMagnifyingGlass(viewer, viewer->magnifyingGlassPoint());

    showDuplResults(compareToolsWanted);

    updateCompareTools();
    updateCompareActions();
    updateCompareOverlays();

    // A comparison opened from the command line starts before the window is on screen: the
    // panel is laid out once the window exists, so the tools and the rows are filled in then.
    QTimer::singleShot(0, this, [this] {
        if (!isComparing())
            return;
        updateCompareTools();
    });
}

void MainWindowViewer::switchCompareControl()
{
    if (!isComparing() || compareController == nullptr)
        return;

    setCompareActiveSide(Compare::CompareSession::other(compareController->activeSide()));
}

void MainWindowViewer::switchCompareControlFromPane(Viewer *pane)
{
    if (!isComparing() || compareController == nullptr || pane == nullptr)
        return;

    setCompareActiveSide(pane == compareRightViewer ? Compare::Side::Right : Compare::Side::Left);
}

void MainWindowViewer::setCompareActiveSide(Compare::Side side)
{
    if (!isComparing() || compareController == nullptr)
        return;

    compareController->setActiveSide(side);

    Viewer *pane = activeViewer();
    if (pane == nullptr)
        return;

    // The magnifier belongs to the pair, not to one pane: it stays open on both of them and
    // only the control moves.
    pane->setFocus(Qt::OtherFocusReason);

    updateMagnifyingGlassAction();
    updateCompareTools();
    updateCompareOverlays();
    // Ctrl+Left/Right now act on this pane's list, and the pane-scoped actions follow the
    // keyboard.
    updateCompareActions();
    syncPaneActionState();
}

void MainWindowViewer::changeCompareComic(int step)
{
    if (!isComparing() || compareController == nullptr)
        return;

    Viewer *pane = activeViewer();
    if (pane == nullptr)
        return;

    // Linked pages mean the same page number on both sides; replacing one comic would throw
    // the counterpart away, so the link has to be turned off first.
    if (compareController->isLinked()) {
        pane->showNotification(tr("Unlink the pages before changing comics (Shift+L)"));
        return;
    }

    const Compare::Side side = compareController->activeSide();

    // Remember where the comic that is leaving was left, both in the pane and in the list it
    // is browsed through, so coming back to it resumes on that page.
    storePanePage(side);

    const PaneState next = adjacentPaneState(snapshotPane(side), step);
    if (!next.valid()) {
        pane->showNotification(tr("No other comic in this list to compare with"));
        return;
    }

    // Write the reading position of the comic that leaves to its library before it goes.
    sendPaneComic(side);

    // Only the controlled pane reloads; the other one keeps its comic, page and zoom. The
    // controller stops following the pages while the reload happens, so the page the new
    // comic opens on is not taken for a page turn.
    compareController->beginReload();

    loadPane(side, next);

    compareController->endReload();

    // A comic may still be loading: only refresh when both panes know their page count,
    // otherwise the comicLoaded signal does it. The page comes from the pane that did not
    // change, so its reader is not moved to the new comic's saved page.
    if (viewer->numPages() > 0 && compareRightViewer != nullptr && compareRightViewer->numPages() > 0) {
        compareController->refreshAnchoredTo(Compare::CompareSession::other(side));
    }

    updateCompareTools();
    updateCompareActions();
    updateCompareOverlays();
    if (Viewer *active = activeViewer())
        active->setFocus(Qt::OtherFocusReason);
}

void MainWindowViewer::updateCompareNavigationActions()
{
    if (!isComparing())
        return;

    // While linked the keys stay usable on purpose: pressing one explains that Shift+L has to
    // turn the link off first, which is clearer than a key that does nothing.
    if (compareController == nullptr || compareController->isLinked()) {
        openComicOnTheLeftAction->setEnabled(true);
        openComicOnTheRightAction->setEnabled(true);
        return;
    }

    const PaneState paneState = snapshotPane(compareController->activeSide());
    Viewer *pane = activeViewer();
    const bool manga = pane != nullptr && pane->getIsMangaMode();

    const bool hasPrevious = adjacentPaneState(paneState, -1).valid();
    const bool hasNext = adjacentPaneState(paneState, 1).valid();

    // The left key is "previous comic", except in manga order where the list reads backwards.
    openComicOnTheLeftAction->setEnabled(manga ? hasNext : hasPrevious);
    openComicOnTheRightAction->setEnabled(manga ? hasPrevious : hasNext);
}

void MainWindowViewer::toggleMagnifyingGlass()
{
    if (!isComparing()) {
        activeViewer()->magnifyingGlassSwitch();
        return;
    }

    // Both panes show the loupe or neither does; the pane that has the keys opens it and the
    // mirror opens the other one on the same spot.
    if (viewer->magnifyingGlassIsVisible() || (compareRightViewer != nullptr && compareRightViewer->magnifyingGlassIsVisible())) {
        viewer->hideMagnifyingGlass();
        if (compareRightViewer != nullptr)
            compareRightViewer->hideMagnifyingGlass();
        updateMagnifyingGlassAction();
        return;
    }

    Viewer *source = activeViewer();
    if (source == nullptr)
        return;

    source->showMagnifyingGlass();
    updateMagnifyingGlassAction();
}

void MainWindowViewer::mirrorMagnifyingGlass(Viewer *from, const QPoint &point)
{
    if (magnifierMirroring || from == nullptr || !isComparing())
        return;

    Viewer *to = from == viewer ? compareRightViewer : viewer;
    if (to == nullptr || !to->isVisible() || to->numPages() == 0)
        return;

    // The percentages are taken over the visible page area, not the viewport: two comics with
    // different page sizes or aspect ratios still line up on the same part of the page, and
    // the cursor's point is kept inside what is actually on screen.
    const QRect fromPage = from->visiblePageRect();
    const QRect toPage = to->visiblePageRect();

    QPoint mirrored;
    if (!fromPage.isEmpty() && !toPage.isEmpty()) {
        const qreal fx = qBound(0.0, qreal(point.x() - fromPage.x()) / fromPage.width(), 1.0);
        const qreal fy = qBound(0.0, qreal(point.y() - fromPage.y()) / fromPage.height(), 1.0);
        mirrored = QPoint(toPage.x() + qRound(fx * toPage.width()),
                          toPage.y() + qRound(fy * toPage.height()));
    } else {
        // No page rectangle to work with (for example while it is still loading): fall back
        // to the old viewport ratio.
        const QSize fromSize = from->viewport()->size();
        const QSize toSize = to->viewport()->size();
        if (fromSize.isEmpty() || toSize.isEmpty())
            return;
        mirrored = QPoint(qRound(point.x() * qreal(toSize.width()) / fromSize.width()),
                          qRound(point.y() * qreal(toSize.height()) / fromSize.height()));
    }

    magnifierMirroring = true;
    to->placeMagnifyingGlass(mirrored);
    magnifierMirroring = false;
}

void MainWindowViewer::updateMagnifyingGlassAction()
{
    if (showMagnifyingGlassAction == nullptr || viewer == nullptr)
        return;

    const bool visible = viewer->magnifyingGlassIsVisible() || (isComparing() && compareRightViewer != nullptr && compareRightViewer->magnifyingGlassIsVisible());
    showMagnifyingGlassAction->setChecked(visible);
    setMglassActionsEnabled(visible);
}

void MainWindowViewer::applyToViewerPanes(const std::function<void(Viewer *)> &action)
{
    if (viewer == nullptr)
        return;

    action(viewer);
    if (isComparing() && compareRightViewer != nullptr && compareRightViewer->isVisible())
        action(compareRightViewer);
}

void MainWindowViewer::openRightPane(const PaneState &pane)
{
    compareRight = pane;
    if (!compareRight.valid()) {
        // The end of a list is not a reason to close the comparison: the pane stays, empty.
        emptyPane(Compare::Side::Right);
        return;
    }

    if (!compareRightViewer->isVisible()) {
        compareRightViewer->show();
        compareSplitter->setSizes(QList<int> { 1, 1 });
    }

    // The right pane is a reader of its own: the record's mode (manga order, a webtoon's
    // continuous scroll) is applied before comparison mode forces the single page, so the pane
    // goes back to that mode when the comparison closes. It is re-read on every comic change,
    // not only on the first one.
    applyReaderModeTo(compareRightViewer,
                      readerModeFor(compareRight.comic.info.type.value<YACReader::FileType>()));
    compareRightViewer->rememberReadingModeForComparison();
    compareRightViewer->setComparisonMode(true);
    compareRightViewer->reapplyComparisonMode();
    // webtoon: what the reader measured about this comic last time, and the exact slice it was
    // reading, are stored with the library record or next to the comic.
    compareRightViewer->setStoredWebtoonState(
            storedWebtoonState(compareRight.path, compareRight.comic.info.id.value()));
    compareRightViewer->setStoredWebtoonPosition(
            storedWebtoonPosition(compareRight.path, compareRight.comic.info.id.value()));
    compareRightViewer->setStoredPageTransforms(YACReader::PageOps::PageTransformStore::load(
            pageTransformKeyFor(compareRight.path, compareRight.comic.info.id.value())));
    // The comic record routes a folder through the folder reader; a plain file keeps the
    // settings-driven filters its record asks for.
    compareRightViewer->open(compareRight.path, compareRight.comic);
    ensureWebtoonCutData(compareRight.path, compareRight.comic.info.id.value(), compareRightViewer);

    updateCompareTools();
    updateCompareActions();
    updateCompareOverlays();
    updatePermanentDeleteAction();
}

void MainWindowViewer::openMainPane(const PaneState &pane)
{
    if (!pane.valid()) {
        emptyPane(Compare::Side::Left);
        return;
    }

    ScopedPaneLoad guard(this);

    if (pane.isClient) {
        currentComicDB = pane.comic;
        siblingComics = pane.siblings;
        siblingRoots = pane.roots;
        siblingLibraryIds = pane.libraryIds;
        currentSiblingIndex = pane.siblingIndex;
        libraryId = pane.libraryId;
        isClient = true;
        source = pane.source;
        open(pane.path, currentComicDB, siblingComics);
    } else {
        // A folder and a plain file have no library behind them: the previous list must not
        // survive.
        isClient = false;
        siblingComics.clear();
        siblingRoots.clear();
        siblingLibraryIds.clear();
        currentSiblingIndex = -1;
        libraryId = 0;
        source = pane.source;

        // Both carry the page in the pane, not in a comic record.
        const int atPage = pane.page > 0 ? pane.page : -1;
        if (QFileInfo(pane.path).isDir())
            openFolderFromPath(pane.path, atPage);
        else
            openComic(pane.path, atPage);
    }

    // A library pane keeps no folder-derived order, so the paths travel with it. A plain file
    // recomputes them from its folder above.
    if (pane.isClient) {
        previousComicPath = pane.previousComicPath;
        nextComicPath = pane.nextComicPath;
        if (!pane.directory.isEmpty())
            currentDirectory = pane.directory;
    }

    // open() applies the comic's own reading mode again (continuous scroll, manga, spread
    // joining); the comparison still needs one page per pane.
    if (compareMode != Compare::CompareMode::Off) {
        viewer->reapplyComparisonMode();
    }
}

void MainWindowViewer::compareMarkCurrentComic()
{
    // page-edit: the comparison is a reader of its own, and the marks belong to
    // the pages of this one.
    if (viewer != nullptr && viewer->isMarkMode()) {
        viewer->showNotification(tr("Leave mark mode before comparing (%1)")
                                         .arg(ShortcutsManager::getShortcutsManager().getShortcut(MARK_MODE_ACTION_Y)));
        return;
    }
    // In the layout where this key opens and closes the comparison, a second press closes it:
    // the two panes are already there, so "compare" can only mean the other direction. The
    // comic of the pane with the keyboard stays on screen.
    if (isComparing() && compareKeysLayout == CompareKeysLayout::ToggleAndSwitch) {
        leaveComparison(true);
        return;
    }

    // Pressed again while comparing, the same key only changes which pane has the keyboard.
    if (isComparing()) {
        switchCompareControl();
        return;
    }

    if (currentComicPath.isEmpty() || viewer->numPages() <= 0) {
        viewer->showNotification(tr("Open a comic before comparing it"));
        return;
    }

    const PaneState left = snapshotPane(Compare::Side::Left);
    if (!left.valid())
        return;

    // The next comic of the list is the one to read beside this one; at the end of the list
    // the previous one is.
    PaneState right = adjacentPaneState(left, 1);
    if (!right.valid())
        right = adjacentPaneState(left, -1);

    if (!right.valid() || QFileInfo(right.path).absoluteFilePath() == QFileInfo(left.path).absoluteFilePath()) {
        viewer->showNotification(tr("No other comic in this list to compare with"));
        return;
    }

    // Both panes start on the page the reader was showing, unlinked: the second comic can be
    // changed before the pages are tied together.
    right.page = left.page;
    right.comic.info.currentPage = right.page + 1;

    startComparison(left, right);
}

void MainWindowViewer::toggleComparisonLink(bool linked)
{
    if (compareController != nullptr) {
        compareController->setLinked(linked);
        updateCompareNavigationActions();
    }
}

void MainWindowViewer::exitComparison()
{
    // In the layout that gives this key the panes, the same key walks to the other pane while
    // the comparison is open; the action is disabled when there is nothing to compare, so the
    // exit it used to be has no state left to act on.
    if (isComparing() && compareKeysLayout == CompareKeysLayout::ToggleAndSwitch) {
        switchCompareControl();
        return;
    }

    leaveComparison(true);
}

void MainWindowViewer::setCompareKeysLayout(CompareKeysLayout layout)
{
    if (compareKeysLayout == layout)
        return;

    compareKeysLayout = layout;
    ShortcutsManager::getShortcutsManager().setCompareKeysLayout(layout);
    applyCompareKeyLayout();
}

// The keys of the comparison are the user's: the shortcut editor still binds them, and the
// menus and the tool tiles read them from the actions. What changes here is what the two of
// them do and what the tiles call them, never a key.
void MainWindowViewer::applyCompareKeyLayout()
{
    const bool toggleCloses = compareKeysLayout == CompareKeysLayout::ToggleAndSwitch;

    if (compareMarkAction != nullptr) {
        compareMarkAction->setText(toggleCloses ? tr("Open or close the comparison")
                                                : tr("Compare / switch controlled pane"));
        compareMarkAction->setToolTip(toggleCloses
                                              ? tr("Open the two panes, or close them and keep the comic of the pane with the keyboard")
                                              : tr("Enter the side-by-side view, or give the keyboard to the other pane"));
    }
    if (compareExitAction != nullptr) {
        compareExitAction->setText(toggleCloses ? tr("Switch controlled pane")
                                                : tr("Exit comparison"));
        compareExitAction->setToolTip(toggleCloses
                                              ? tr("Give the keyboard to the other pane")
                                              : tr("Leave the side-by-side view and keep the active comic"));
    }
    if (compareTools != nullptr) {
        compareTools->setKeyLayout(toggleCloses ? Compare::CompareToolsPanel::KeyLayout::ToggleAndSwitch
                                                : Compare::CompareToolsPanel::KeyLayout::SwitchAndExit);
    }
}

void MainWindowViewer::swapCompareSides()
{
    if (!isComparing())
        return;

    storePanePage(Compare::Side::Left);
    storePanePage(Compare::Side::Right);

    const PaneState left = snapshotPane(Compare::Side::Left);
    const PaneState right = snapshotPane(Compare::Side::Right);
    // One side can be empty (the end of its list); swapping then just moves the comic to the
    // other half.
    if (!left.valid() && !right.valid())
        return;

    if (compareController != nullptr) {
        compareController->swap();
        // Both panes are reloaded by the window below, so the pages those loads set must not
        // be read as page turns.
        compareController->beginReload();
    }

    // Each comic keeps its own page and its own library while changing sides.
    // compare-dupl: the pair of books is the same one, so the result, the marks and the own
    // page survive the two reloads; only the sides they are shown on change.
    duplKeepResult = true;
    {
        const auto keepResult = qScopeGuard([this] { duplKeepResult = false; });
        loadPane(Compare::Side::Left, right);
        loadPane(Compare::Side::Right, left);
    }

    if (compareController != nullptr) {
        compareController->endReload();
        // A folder comic can finish loading while the controller is suspended, so the
        // load's comicLoaded signal never refreshed the bar. Do it now that both panes know
        // how many pages they have.
        if (viewer->numPages() > 0 && compareRightViewer != nullptr && compareRightViewer->numPages() > 0)
            compareController->refresh();
    }

    // The rows of the strip were built in the old order: the same pairs, other columns.
    updateDuplPanelRows(true);

    // The control follows the active comic: it has just moved to the other pane, so the bulb
    // and the keyboard go with it instead of staying on the same half of the window.
    if (Viewer *pane = activeViewer(); pane != nullptr)
        pane->setFocus(Qt::OtherFocusReason);

    updateCompareTools();
    updateCompareActions();
    updateCompareOverlays();
}

void MainWindowViewer::compareWithPath(const QString &path, qint64 comicId, quint64 libraryId,
                                       const QString &compareRoot, bool fromLibrary, int rightPage)
{
    if (compareMode != Compare::CompareMode::Off)
        leaveComparison();

    if (path.isEmpty() || currentComicPath.isEmpty())
        return;

    // The page edit is a mode of the single reader; a comparison ends it instead of starting
    // on top of it. Checking here avoids leaving an existing comparison only to be refused.
    if (viewer->isMarkMode()) {
        viewer->showNotification(tr("Leave the page edit before comparing"), 4000);
        return;
    }

    const PaneState left = snapshotPane(Compare::Side::Left);
    if (!left.valid())
        return;

    PaneState right;
    if (comicId > 0 && libraryId > 0) {
        // The library knows how the comic was being read and which list it belongs to; a
        // failure only means the right pane opens it as a plain file. The root is the one the
        // library sent: a folder page sends none, and then the folder of the file is the best
        // guess there is.
        right = paneStateFromComicId(libraryId, comicId, OpenComicSource { OpenComicSource::Folder, 0 },
                                     compareRoot.isEmpty() ? QFileInfo(path).absolutePath() : compareRoot);
    }

    if (!right.valid()) {
        right = paneStateForFile(path);
        right.libraryId = libraryId;
        right.isClient = false;
    }

    // An older library sends no root, and then the pane has taken the folder of the comic for
    // the root of its library: the path it built is only right when the comic sits at the top
    // of the library. The path the library sent is the one that exists, so it wins, and the
    // root is what remains of it once the comic's own relative path is taken off.
    if (compareRoot.isEmpty() && !QFileInfo::exists(right.path) && QFileInfo::exists(path)) {
        const QString relativePath = right.comic.file.path;
        right.path = QDir::cleanPath(path);
        if (!relativePath.isEmpty() && right.path.endsWith(relativePath))
            right.directory = QDir::cleanPath(right.path.chopped(relativePath.size()));
        else
            right.directory = QFileInfo(path).absolutePath();
    }

    // The command line already names both comics, so the right pane starts on the page the
    // left one is showing instead of the page the right comic was saved at, and the two stay
    // linked: there is no second comic left to pick.
    // compare-dupl: the page each book was last read at is kept before the link aligns the two
    // panes, so a comparison opened from the library can still return each side to its own page.
    compareFromLibrary = fromLibrary;
    duplLibraryOwnPageA = left.page;
    duplLibraryOwnPageB = right.page;
    duplLibraryStartLeft = -1;
    duplLibraryStartRight = -1;
    // page-edit: a comparison against an edited copy starts both panes on the
    // same picture, which is not the same page number when pages were removed.
    right.page = rightPage >= 0 ? rightPage : left.page;
    right.comic.info.currentPage = right.page + 1;

    startComparison(left, right, true);
}

void MainWindowViewer::leaveComparison(bool keepComic)
{
    if (compareMode == Compare::CompareMode::Off)
        return;

    // compare-dupl: nothing of the pair on screen outlives the comparison.
    cancelDuplAnalysis();
    showDuplResults(false);
    duplLibraryAutoPending = false;
    duplLibraryAutoJump = false;
    compareFromLibrary = false;

    // The comic the window keeps is the one in the pane that has the keyboard - the active
    // comic, which after a swap is not necessarily the one on the left.
    Compare::Side keptSide = Compare::Side::Left;
    if (compareController != nullptr)
        keptSide = compareController->activeSide();

    storePanePage(Compare::Side::Left);
    storePanePage(Compare::Side::Right);

    PaneState kept = snapshotPane(keptSide);
    // The controlled pane can be the empty one (a deletion emptied it): the other one is the
    // comic the window can keep.
    if (!kept.valid())
        kept = snapshotPane(Compare::CompareSession::other(keptSide));

    // Both panes are readers of their own: each position belongs to its own comic. The left one
    // is the main pane's current comic, written back before anything is replaced.
    sendPaneComic(Compare::Side::Right);
    sendPaneComic(Compare::Side::Left);

    compareMode = Compare::CompareMode::Off;
    compareRight = PaneState();

    if (compareController != nullptr)
        compareController->leave();

    // The loupe was shared by the two panes; the one of the pane that goes away must not stay
    // on screen over an empty reader.
    viewer->hideMagnifyingGlass();
    if (compareRightViewer != nullptr) {
        compareRightViewer->hideMagnifyingGlass();
        compareRightViewer->releaseCurrentComic();
        compareRightViewer->setComparisonMode(false);
        compareRightViewer->hide();
    }

    viewer->setComparisonMode(false);
    viewer->setInformationOnLeft(false);

    updateCompareOverlays();

    doublePageAction->setEnabled(!viewer->isMarkMode());
    doubleMangaPageAction->setEnabled(true);
    spreadJoinAction->setEnabled(viewer->numPages() > 0 && !viewer->isMarkMode());
    spreadRescanAction->setEnabled(viewer->numPages() > 0);
    webtoonSlicingAction->setEnabled(viewer->numPages() > 0);
    rescanWebtoonAction->setEnabled(viewer->numPages() > 0);
    updateRotatePageAction();
    continuousScrollAction->setEnabled(true);
    compareLinkAction->setChecked(false);
    updateCompareActions();

    if (isClient)
        updatePrevNextActions(currentSiblingIndex > 0, currentSiblingIndex >= 0 && currentSiblingIndex + 1 < siblingComics.size());
    else
        updatePrevNextActions(!previousComicPath.isEmpty(), !nextComicPath.isEmpty());

    if (keepComic) {
        if (!kept.valid()) {
            // Both panes were empty: leaving the comparison leaves nothing to read, the same
            // way deleting every comic of a list closes the reader.
            close();
            return;
        }

        if (QFileInfo(kept.path).absoluteFilePath() != QFileInfo(currentComicPath).absoluteFilePath())
            loadPane(Compare::Side::Left, kept);
    }

    // Back to a single page: the magnifier actions describe the main pane again.
    updateMagnifyingGlassAction();

    // The mark keys belong to the comparison: outside it they have nothing to act on, and Up
    // and Down are the page's again.
    updateDuplMarkStates();
    updateDuplGroupShortcuts();

    viewer->setFocus();
}

void MainWindowViewer::leaveComparisonAfterDeletion(Compare::Side deletedSide)
{
    if (!isComparing())
        return;

    // The comic that is left is the one of the pane that did not show the deleted file. When
    // both panes showed it, that pane moved on to the next comic of its list; when it has none,
    // the pane the deletion came from is the only one left, and two empty panes close the
    // reader the same way leaving always does.
    Compare::Side survivor = Compare::CompareSession::other(deletedSide);
    if (!snapshotPane(survivor).valid())
        survivor = deletedSide;

    // The window keeps the comic of the pane that has the keyboard, so the survivor has to be
    // the controlled one before the comparison is left.
    setCompareActiveSide(survivor);
    leaveComparison(true);
}

void MainWindowViewer::toggleCompareTools(bool shown)
{
    // The switch only exists while the two panes are open; outside the comparison the tools
    // are hidden for their own reason, not because of this preference.
    if (!isComparing())
        return;

    compareToolsWanted = shown;
    showDuplResults(shown);
}

void MainWindowViewer::updateCompareTools()
{
    if (compareTools == nullptr)
        return;

    if (!isComparing() || compareController == nullptr) {
        compareTools->setState(0, 0, 0, 0);
        refreshDuplPanel();
        return;
    }

    compareTools->setState(compareController->page(Compare::Side::Left),
                           compareController->pageCount(Compare::Side::Left),
                           compareController->page(Compare::Side::Right),
                           compareController->pageCount(Compare::Side::Right));
    compareTools->setActiveSide(compareController->activeSide());

    updateCompareOverlays();
    refreshDuplPanel();
    // The pages on screen are the user's own group while they are turning them; a pair the
    // results moved them to keeps the own pages where they were.
    refreshDuplOwnPages();
}

void MainWindowViewer::updateCompareOverlays()
{
    if (compareLeftOverlay == nullptr || compareRightOverlay == nullptr)
        return;

    if (!isComparing()) {
        compareLeftOverlay->hide();
        compareRightOverlay->hide();
        if (compareFrameOverlay != nullptr)
            compareFrameOverlay->clear();
        if (compareSharedTitle != nullptr)
            compareSharedTitle->hide();
        updateDuplDifferences();
        refreshDuplPanel();
        return;
    }

    const bool rightVisible = compareRightViewer->isVisible();
    const bool rightReady = rightVisible && compareRight.valid() && compareRightViewer->numPages() > 0;
    const bool rightActive = compareController != nullptr && compareController->activeSide() == Compare::Side::Right;
    const bool leftActive = !rightActive;
    const bool linked = compareController == nullptr || compareController->isLinked();

    const QString leftName = currentComicPath.isEmpty() ? tr("No comic") : QFileInfo(currentComicPath).fileName();
    const QString rightName = rightReady ? QFileInfo(compareRight.path).fileName() : tr("No comic");
    // One comic opened in both panes is one file, not two comics with the same name: the paths
    // have to name the same file, and the right pane has to be done loading to say so.
    const bool sameComic = rightReady && pathsNameTheSameComic(currentComicPath, compareRight.path);
    duplSameBook = sameComic;

    // An empty pane keeps its overlay (the title says "No comic") but shows no link icon: there
    // is no comic whose pages could be linked. The bulb still shows when it has the keyboard.
    // A same-comic comparison clears both titles: one title over the divider replaces them,
    // and the row keeps its height so the bulb and the link do not jump up.
    compareLeftOverlay->setTitle(sameComic ? QString() : leftName);
    compareLeftOverlay->setState(leftActive, linked);
    compareLeftOverlay->setSlotVisible(!currentComicPath.isEmpty() || leftActive);
    compareLeftOverlay->show();
    compareLeftOverlay->reposition();

    compareRightOverlay->setTitle(sameComic ? QString() : rightName);
    compareRightOverlay->setState(rightActive, linked);
    compareRightOverlay->setSlotVisible(rightReady || rightActive);
    compareRightOverlay->setVisible(rightVisible);
    if (rightVisible)
        compareRightOverlay->reposition();

    compareSharedTitleText = sameComic
            ? QStringLiteral("\u25c0 ") + tr("Same comic %1 Same comic").arg(leftName) + QStringLiteral(" \u25b6")
            : QString();
    if (compareSharedTitle != nullptr) {
        if (sameComic)
            compareSharedTitle->show();
        else
            compareSharedTitle->hide();
    }
    // The frame first, then the title: the pill covers the line where it crosses it.
    placeCompareFrames();
    placeCompareSharedTitle();

    // compare-dupl: the boxes belong to the pair on screen, so they follow every refresh of
    // the pane header (page turns arrive through the controller and end up here).
    updateDuplDifferences();
    refreshDuplPanel();
}

void MainWindowViewer::placeCompareFrames()
{
    if (compareFrameOverlay == nullptr || compareSplitter == nullptr || viewer == nullptr)
        return;

    if (!isComparing() || compareRightViewer == nullptr || !compareRightViewer->isVisible() || compareController == nullptr) {
        compareFrameOverlay->clear();
        return;
    }

    // The frame covers the splitter and nothing else, so it never reaches the side panel even
    // though it is a window child: a same-comic frame has to cross the divider.
    const QRect area(compareSplitter->mapTo(this, QPoint(0, 0)), compareSplitter->size());
    compareFrameOverlay->setGeometry(area);

    const bool rightReady = compareRight.valid() && compareRightViewer->numPages() > 0;
    const bool sameComic = rightReady && pathsNameTheSameComic(currentComicPath, compareRight.path);
    const QRect leftPage = viewer->visiblePageRect();
    const QRect rightPage = rightReady ? compareRightViewer->visiblePageRect() : QRect();

    const auto frameOf = [this](Viewer *pane, const QRect &page) {
        // The overlay is a window child, not a parent of the pane: the page goes through the
        // window coordinates both of them share.
        const QPoint windowPoint = pane->mapTo(this, page.topLeft());
        return QRect(compareFrameOverlay->mapFrom(this, windowPoint), page.size());
    };

    // A few pixels of air between the paper and the line, so the frame reads as a frame and
    // not as part of the page.
    constexpr int padding = 6;
    QRect frame;
    Compare::CompareFrameOverlay::Kind kind = Compare::CompareFrameOverlay::Kind::None;

    if (sameComic && !leftPage.isEmpty() && !rightPage.isEmpty()) {
        frame = frameOf(viewer, leftPage).united(frameOf(compareRightViewer, rightPage));
        kind = Compare::CompareFrameOverlay::Kind::SameComic;
    } else if (!sameComic) {
        const bool rightActive = compareController->activeSide() == Compare::Side::Right;
        const QRect page = rightActive ? rightPage : leftPage;
        if (!page.isEmpty()) {
            frame = frameOf(rightActive ? compareRightViewer : viewer, page);
            kind = Compare::CompareFrameOverlay::Kind::ActivePane;
        }
    }

    if (frame.isEmpty() || kind == Compare::CompareFrameOverlay::Kind::None) {
        compareFrameOverlay->clear();
        return;
    }

    frame.adjust(-padding, -padding, padding, padding);
    frame = frame.intersected(compareFrameOverlay->rect());
    compareFrameOverlay->setFrame(frame, kind);
    compareFrameOverlay->raise();
    // The title pill owns its background: the frame is below it wherever the two meet.
    if (compareSharedTitle != nullptr && compareSharedTitle->isVisible())
        compareSharedTitle->raise();
}

void MainWindowViewer::startDuplAnalysis(bool force)
{
    if (!isComparing() || duplAnalyzer == nullptr || viewer == nullptr || compareRightViewer == nullptr)
        return;

    // The two panes are both busy with a comic that is still loading, or with a reload the
    // window itself started (a swap, a comic change): there is nothing stable to snapshot yet.
    if (viewer->numPages() <= 0 || compareRightViewer->numPages() <= 0)
        return;
    if (compareController != nullptr && !compareController->isActive())
        return;

    const QString leftPath = QFileInfo(currentComicPath).absoluteFilePath();
    const QString rightPath = QFileInfo(compareRight.path).absoluteFilePath();
    duplSameBook = !leftPath.isEmpty() && !rightPath.isEmpty() && pathsNameTheSameComic(leftPath, rightPath);
    if (duplSameBook)
        return;

    // These two books were analysed already, or a run for them is in flight: page turns must
    // not start it again. Only the user's own request starts a new run over the old pairs.
    const bool samePair = duplSession.namesBothBooks(leftPath, rightPath);
    if (!force) {
        if (duplAnalyzer->isRunning())
            return;
        if (samePair && duplSession.isAnalysed())
            return;
    }

    if (duplAnalyzer->isRunning())
        duplAnalyzer->cancel();

    // Another pair of books: the analysis session and the runtime export plan of the pair
    // leaving are saved, then the session starts over. The same pair keeps them.
    if (!samePair) {
        saveDuplSession();
        duplSession.clearBooks();
        duplBrowsedPageA = -1;
        duplBrowsedPageB = -1;
        clearDuplMarkHistory();
    }
    duplSession.setBooks(leftPath, viewer->numPages(), rightPath, compareRightViewer->numPages());
    duplSession.clearRows();

    // The analyzer decodes off the GUI thread, so the pages are copied here first: it never
    // reads a comic the reader is showing or replacing. A page that is not encoded yet (a PDF
    // page the reader has not rendered) goes in empty and is reported as skipped.
    QVector<QByteArray> leftPages;
    leftPages.reserve(viewer->numPages());
    for (int page = 0; page < viewer->numPages(); ++page)
        leftPages.append(viewer->rawPage(page));

    QVector<QByteArray> rightPages;
    rightPages.reserve(compareRightViewer->numPages());
    for (int page = 0; page < compareRightViewer->numPages(); ++page)
        rightPages.append(compareRightViewer->rawPage(page));

    duplResult = Compare::Dupl::AnalysisResult();
    if (duplPanelSection != nullptr) {
        duplPanelSection->clearResult();
        duplPanelSection->setNotice(QString());
        duplPanelSection->setRunning(true);
        duplPanelSection->setProgress(0, viewer->numPages() + compareRightViewer->numPages());
    }
    updateDuplDifferences();

    duplAnalyzer->start(std::make_unique<Compare::Dupl::SnapshotPageSource>(std::move(leftPages)),
                        std::make_unique<Compare::Dupl::SnapshotPageSource>(std::move(rightPages)),
                        duplSettings, leftPath, rightPath);
}

// compare-dupl: the library's comparison runs the detection by itself. There is no window for
// it: the panel already shows the run, its progress and the way to stop it, and the reader can
// keep reading meanwhile. A pair that was analysed before is not run again; it goes straight to
// the pair it found.
void MainWindowViewer::beginLibraryDuplAnalysis()
{
    if (!isComparing() || compareController == nullptr)
        return;

    // The two pages the comparison opened at. The first pair replaces them only if the reader
    // has not turned a page by then.
    duplLibraryStartLeft = compareController->page(Compare::Side::Left);
    duplLibraryStartRight = compareController->page(Compare::Side::Right);

    if (!duplAutoAnalyseFromLibrary) {
        duplLibraryAutoJump = false;
        return;
    }

    if (duplSession.isAnalysed()) {
        // The pairs of an earlier visit are already in the panel and the table: there is
        // nothing to compute, only somewhere to land.
        duplLibraryAutoJump = true;
        jumpToFirstDuplPair();
        return;
    }

    duplLibraryAutoJump = true;
    startDuplAnalysis(false);
    // Nothing was started (a page that cannot be read yet, two panes that are not both ready):
    // the run would never finish, so the panes stay where they are.
    if (duplAnalyzer == nullptr || !duplAnalyzer->isRunning())
        duplLibraryAutoJump = false;
}

// compare-dupl: the run of the library's comparison has ended and found its pairs. The panes
// move to the first one, in the order the table shows them, unless the reader already moved.
// The own page of each side is the page its book was last read at, so the way back from the
// pairs is the way back to reading, not to the page the other book happens to show.
void MainWindowViewer::jumpToFirstDuplPair()
{
    duplLibraryAutoJump = false;
    if (!isComparing() || compareController == nullptr || duplResultsView == nullptr)
        return;
    if (!duplSession.isAnalysed() || duplSession.rows().isEmpty())
        return;
    if (compareController->page(Compare::Side::Left) != duplLibraryStartLeft || compareController->page(Compare::Side::Right) != duplLibraryStartRight) {
        // The reader turned a page while the run was going: the first pair is not where they
        // are any more. The list is there whenever they want it.
        return;
    }

    const auto ownPage = [this](Compare::Dupl::Book book, int page) {
        const int pages = duplSession.pageCount(book);
        return pages > 0 ? qBound(0, page, pages - 1) : page;
    };
    const int ownA = ownPage(Compare::Dupl::Book::A, duplLibraryOwnPageA);
    const int ownB = ownPage(Compare::Dupl::Book::B, duplLibraryOwnPageB);
    duplSession.setOwnPage(Compare::Dupl::Book::A, ownA);
    duplSession.setOwnPage(Compare::Dupl::Book::B, ownB);

    const bool leftIsA = duplLeftIsBookA();
    const Compare::Dupl::Book leftBook = leftIsA ? Compare::Dupl::Book::A : Compare::Dupl::Book::B;
    const Compare::Dupl::Book rightBook = leftIsA ? Compare::Dupl::Book::B : Compare::Dupl::Book::A;
    const int ownLeft = leftIsA ? ownA : ownB;
    const int ownRight = leftIsA ? ownB : ownA;
    duplResultsView->setOwnPage(ownLeft, ownRight,
                                duplSession.isDeleted({ leftBook, ownLeft }),
                                duplSession.isDeleted({ rightBook, ownRight }),
                                duplSession.isSaved({ leftBook, ownLeft }),
                                duplSession.isSaved({ rightBook, ownRight }));

    duplResultsView->chooseRow(0);
}

void MainWindowViewer::setDuplAutoAnalyseFromLibrary(bool enabled)
{
    duplAutoAnalyseFromLibrary = enabled;
    if (settings != nullptr)
        settings->setValue(Compare::Dupl::Keys::AutoAnalyseFromLibrary, enabled);
    if (duplPanelSection != nullptr)
        duplPanelSection->setAutoAnalyseFromLibrary(enabled);
}

void MainWindowViewer::cancelDuplAnalysis()
{
    // A run that is stopped on purpose never moves the panes, even when it was the library's.
    duplLibraryAutoJump = false;

    // What the run found belongs to the pair of books on screen: it is written to its file
    // before the window forgets it, and the runtime export plan keeps the marks and order for
    // the rest of this application run.
    saveDuplSession();

    if (duplAnalyzer != nullptr)
        duplAnalyzer->cancel();

    // The run that was stopped still reports, with `cancelled` set; the window no longer
    // knows the books it was about.
    duplSession.clearBooks();
    duplBrowsedPageA = -1;
    duplBrowsedPageB = -1;
    clearDuplMarkHistory();
    duplResult = Compare::Dupl::AnalysisResult();
    if (duplPanelSection != nullptr) {
        duplPanelSection->setRunning(false);
        duplPanelSection->clearResult();
    }
    refreshDuplMergePreview();
    if (duplLeftOverlay != nullptr)
        duplLeftOverlay->clear();
    if (duplRightOverlay != nullptr)
        duplRightOverlay->clear();
}

void MainWindowViewer::refreshDuplPanel()
{
    if (duplPanelSection == nullptr)
        return;

    const bool loaded = isComparing() && viewer != nullptr && compareRightViewer != nullptr && viewer->numPages() > 0 && compareRightViewer->numPages() > 0;

    // A run needs two comics; the same book in both panes has nothing to pair.
    if (compareDuplAnalyzeAction != nullptr)
        compareDuplAnalyzeAction->setEnabled(loaded && !duplSameBook);

    if (!isComparing())
        return;

    if (duplSameBook) {
        duplLibraryAutoPending = false;
        duplPanelSection->clearResult();
        duplPanelSection->setNotice(tr("The same comic in both panes is not compared"));
        duplPanelSection->setExportedFiles(QStringList());
        duplPanelSection->setExportFolderAvailable(false);
        refreshDuplMergePreview();
        updateSaveActionState();
        return;
    }
    if (!loaded) {
        duplPanelSection->clearResult();
        duplPanelSection->setNotice(tr("Both panes need a comic"));
        duplPanelSection->setExportedFiles(QStringList());
        duplPanelSection->setExportFolderAvailable(false);
        refreshDuplMergePreview();
        updateSaveActionState();
        return;
    }

    refreshDuplBooks();
    duplPanelSection->setExportedFiles(duplSession.exportedFiles());
    duplPanelSection->setExportFolderAvailable(true);
    duplPanelSection->setNotice(QString());
    updateDuplPanelRows();
    updateSaveActionState();

    // compare-dupl: the library's own comparison starts its detection here, once both panes
    // really have a comic and the window has had a turn to draw them. Nothing waits for it:
    // the panel shows the run and the reader stays on the pages it opened at until it ends.
    if (duplLibraryAutoPending) {
        duplLibraryAutoPending = false;
        QTimer::singleShot(0, this, &MainWindowViewer::beginLibraryDuplAnalysis);
    }
}

// The session belongs to a pair of books, not to the panes: the two paths on screen decide
// whether it is still the same session (a swap leaves it alone) or a new one (a comic changed).
void MainWindowViewer::refreshDuplBooks()
{
    const QString leftPath = QFileInfo(currentComicPath).absoluteFilePath();
    const QString rightPath = QFileInfo(compareRight.path).absoluteFilePath();

    if (!duplSession.namesBothBooks(leftPath, rightPath)) {
        saveDuplSession();
        duplSession.clearBooks();
        duplSession.setBooks(leftPath, viewer->numPages(), rightPath, compareRightViewer->numPages());
        duplBrowsedPageA = -1;
        duplBrowsedPageB = -1;
        clearDuplMarkHistory();
        loadDuplSession();
        return;
    }

    // The same pair, possibly on the other sides: only the page counts can change (a reload).
    const Compare::Dupl::Book leftBook = duplSession.bookOfPath(leftPath);
    const Compare::Dupl::Book rightBook = leftBook == Compare::Dupl::Book::A ? Compare::Dupl::Book::B
                                                                             : Compare::Dupl::Book::A;
    duplSession.setPageCount(leftBook, viewer->numPages());
    if (compareRightViewer != nullptr)
        duplSession.setPageCount(rightBook, compareRightViewer->numPages());
}

bool MainWindowViewer::duplLeftIsBookA() const
{
    if (!duplSession.hasBooks())
        return true;

    return duplSession.bookOfPath(QFileInfo(currentComicPath).absoluteFilePath()) == Compare::Dupl::Book::A;
}

// The own group: where the user is reading. Moving to a pair from the results is browsing, and
// the own page stays where it was; turning a page by hand ends the browsing and becomes the own
// page again.
void MainWindowViewer::refreshDuplOwnPages()
{
    if (!isComparing() || !duplSession.hasBooks() || compareController == nullptr)
        return;

    const bool leftIsA = duplLeftIsBookA();
    const int leftPage = compareController->page(Compare::Side::Left);
    const int rightPage = compareController->page(Compare::Side::Right);
    const int pageA = leftIsA ? leftPage : rightPage;
    const int pageB = leftIsA ? rightPage : leftPage;

    if (duplSession.isBrowsing()) {
        if (pageA == duplBrowsedPageA && pageB == duplBrowsedPageB)
            return;

        // Moving to a pair sets the two panes one at a time, so a refresh can see half of it.
        // Look again once the event loop has applied both before calling it a page turn.
        if (!duplBrowseCheckQueued) {
            duplBrowseCheckQueued = true;
            QTimer::singleShot(0, this, [this] {
                duplBrowseCheckQueued = false;
                if (!duplSession.isBrowsing() || compareController == nullptr)
                    return;

                const bool leftIsA = duplLeftIsBookA();
                const int leftPage = compareController->page(Compare::Side::Left);
                const int rightPage = compareController->page(Compare::Side::Right);
                const int pageA = leftIsA ? leftPage : rightPage;
                const int pageB = leftIsA ? rightPage : leftPage;
                if (pageA == duplBrowsedPageA && pageB == duplBrowsedPageB)
                    return;

                // The user turned a page: the pages on screen are their own again.
                duplSession.setBrowsing(false);
                duplBrowsedPageA = -1;
                duplBrowsedPageB = -1;
                refreshDuplOwnPages();
            });
        }
        return;
    }

    duplSession.setOwnPage(Compare::Dupl::Book::A, pageA);
    duplSession.setOwnPage(Compare::Dupl::Book::B, pageB);
    // The user turned the pages by hand: no row is chosen any more, so the next mark acts on
    // what is on screen, and the button above the table follows the new own page.
    if (duplResultsView != nullptr) {
        duplResultsView->clearSelection();
        const Compare::Dupl::Book leftBook = leftIsA ? Compare::Dupl::Book::A : Compare::Dupl::Book::B;
        const Compare::Dupl::Book rightBook = leftIsA ? Compare::Dupl::Book::B : Compare::Dupl::Book::A;
        duplResultsView->setOwnPage(leftPage, rightPage,
                                    duplSession.isDeleted({ leftBook, leftPage }),
                                    duplSession.isDeleted({ rightBook, rightPage }),
                                    duplSession.isSaved({ leftBook, leftPage }),
                                    duplSession.isSaved({ rightBook, rightPage }));
    }
    // The own pages are the target now that no row is chosen: the tiles follow them.
    updateDuplMarkStates();
}

void MainWindowViewer::updateDuplPanelRows(bool force)
{
    if (duplPanelSection == nullptr)
        return;

    const bool leftIsA = duplLeftIsBookA();
    if (!force && duplPanelRevision == duplSession.rowsRevision() && duplPanelLeftIsA == leftIsA)
        return;

    duplPanelRevision = duplSession.rowsRevision();
    duplPanelLeftIsA = leftIsA;

    QVector<Compare::Dupl::PanelRow> rows;
    rows.reserve(duplSession.rows().size());
    for (const Compare::Dupl::MatchRow &row : duplSession.rows()) {
        Compare::Dupl::PanelRow line;
        line.leftPage = leftIsA ? row.pageA : row.pageB;
        line.rightPage = leftIsA ? row.pageB : row.pageA;
        line.difference = row.difference;
        line.locked = row.locked;
        rows.append(line);
    }

    if (duplPanelSection != nullptr) {
        if (duplSession.isAnalysed() || duplAnalyzer->isRunning()) {
            duplPanelSection->setRows(rows, duplSettings.viewMode, duplSession.skippedPages(),
                                      duplSession.isStale(), duplSession.deletedCount(),
                                      duplSession.savedCount());
        } else {
            // No run for this pair yet: the panel says so instead of counting zero pairs.
            duplPanelSection->clearResult();
        }
    }
    if (duplResultsView != nullptr) {
        duplResultsView->setSession(duplSession, leftIsA, duplSettings.viewMode);
        // No row is chosen by the new session: with nothing chosen, a mark acts on the own page.
        if (!duplSession.isAnalysed())
            duplResultsView->setEmptyText(tr("Not analysed yet"));
        else if (duplSession.rows().isEmpty())
            duplResultsView->setEmptyText(tr("No duplicate pages \u00b7 try Manga"));
        else
            duplResultsView->setEmptyText(QString());
        duplResultsView->clearSelection();
    }
    // The rows just changed, so the target of the mark buttons and the owner of Up/Down may
    // have changed with them.
    updateDuplMarkStates();
    updateDuplGroupShortcuts();
    refreshDuplMergePreview();
}

void MainWindowViewer::showDuplResults(bool show)
{
    if (duplResultsView == nullptr || comparisonSplitter == nullptr || duplDock == nullptr || duplPanelSlotLeft == nullptr || duplPanelSlotRight == nullptr) {
        return;
    }

    const bool onLeft = settings != nullptr && settings->value(Compare::Dupl::Keys::PanelSide, 0).toInt() == 1;
    QWidget *slot = onLeft ? duplPanelSlotLeft : duplPanelSlotRight;
    QWidget *other = onLeft ? duplPanelSlotRight : duplPanelSlotLeft;

    // The slot the panel is not in is always empty and always closed: only one side is ever
    // in the window.
    other->hide();

    if (!show) {
        slot->hide();
        const int total = comparisonSplitter->width();
        if (total > 0)
            comparisonSplitter->setSizes({ 0, total, 0 });
        // The keys of the panel follow its visibility: hidden, the pages have Up/Down back,
        // and the mark keys have nothing to act on.
        updateDuplGroupShortcuts();
        updateDuplMarkStates();
        return;
    }

    // The panel is moved, never rebuilt: it keeps its controls, its rows and its scroll.
    if (duplDock->parentWidget() != slot)
        static_cast<QVBoxLayout *>(slot->layout())->addWidget(duplDock);
    duplResultsView->show();
    slot->show();
    duplDock->show();
    duplDockPlacePending = true;
    QTimer::singleShot(0, this, [this] {
        if (duplDockPlacePending)
            placeDuplDock();
    });
    updateDuplGroupShortcuts();
    updateDuplMarkStates();
}

void MainWindowViewer::placeDuplDock()
{
    if (comparisonSplitter == nullptr || duplDock == nullptr || !duplDock->isVisible())
        return;

    const int total = comparisonSplitter->width();
    if (total <= 0)
        return;

    duplDockPlacePending = false;
    int width = settings != nullptr ? settings->value(Compare::Dupl::Keys::PanelWidth, 0).toInt() : 0;
    if (width <= 0)
        width = 320;
    width = qBound(duplDock->minimumWidth(), width, duplDock->maximumWidth());
    width = qMin(width, qMax(0, total - 200));
    if (width <= 0)
        return;

    const bool onLeft = settings != nullptr && settings->value(Compare::Dupl::Keys::PanelSide, 0).toInt() == 1;
    const int handles = 2 * comparisonSplitter->handleWidth();
    const int middle = qMax(0, total - width - handles);
    comparisonSplitter->setSizes(onLeft ? QList<int> { width, middle, 0 }
                                        : QList<int> { 0, middle, width });
    // A first install gets its default width written down, so a dragging of the handle and a
    // move to the other side both start from the width that is on screen.
    if (settings != nullptr)
        settings->setValue(Compare::Dupl::Keys::PanelWidth, width);
}

void MainWindowViewer::selectDuplResultRow(int row)
{
    if (duplResultsView == nullptr)
        return;

    duplResultsView->selectRow(row);
}

// compare-dupl: the mark actions of the panel act on the row selected in the table, because a
// row is the only place where a page of each book is named together. Each action is a toggle:
// the same button marks a page and takes the mark back, like AntiDupl's keys. The verdicts
// themselves are recorded in book pages, so they follow the page through a swap and a new run.
bool MainWindowViewer::duplPaneTarget(Viewer *pane, Compare::Dupl::Book &book, int &page) const
{
    using Compare::Side;
    using Compare::Dupl::Book;

    page = -1;
    if (!isComparing() || duplSameBook || !duplSession.hasBooks() || compareController == nullptr || viewer == nullptr || compareRightViewer == nullptr) {
        return false;
    }

    Side side = Side::Left;
    QString path;
    if (pane == viewer) {
        side = Side::Left;
        path = currentComicPath;
    } else if (pane == compareRightViewer) {
        side = Side::Right;
        path = compareRight.path;
    } else {
        return false;
    }

    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (absolute.isEmpty() || !duplSession.namesBook(absolute))
        return false;
    book = duplSession.bookOfPath(absolute);
    page = compareController->page(side);
    return page >= 0 && page < duplSession.pageCount(book);
}

bool MainWindowViewer::duplBookFullySaved(Compare::Dupl::Book book) const
{
    const int pages = duplSession.pageCount(book);
    if (pages <= 0)
        return false;
    for (int page = 0; page < pages; ++page) {
        if (!duplSession.isSaved({ book, page }))
            return false;
    }
    return true;
}

int MainWindowViewer::duplKeptPageCount() const
{
    int kept = 0;
    for (Compare::Dupl::Book book : { Compare::Dupl::Book::A, Compare::Dupl::Book::B }) {
        const int pages = duplSession.pageCount(book);
        for (int page = 0; page < pages; ++page) {
            if (!duplSession.isDeleted({ book, page }))
                ++kept;
        }
    }
    return kept;
}

void MainWindowViewer::commitDuplMarkCommand(const MarkCommand &command)
{
    if (command.changes.isEmpty() && !command.orderChanged)
        return;

    applyDuplMarkCommand(command);

    // A new mark is a new branch: what was undone is no longer ahead of it.
    duplRedo.clear();
    duplUndo.append(command);
    // A runaway click finger must not grow the history without a bound. The oldest step is the
    // one that goes first; the marks themselves stay, only their undo goes away.
    if (duplUndo.size() > 100)
        duplUndo.removeFirst();

    refreshDuplAfterMarks();
}

void MainWindowViewer::applyDuplPageMark(const Compare::Dupl::PageRef &page, bool keep)
{
    if (!duplSession.hasBooks())
        return;

    const bool wasDeleted = duplSession.isDeleted(page);
    const bool wasSaved = duplSession.isSaved(page);
    bool deleted = false;
    bool saved = false;
    if (keep) {
        // Saving a marked page clears that mark; a deleted page turns into a saved page.
        if (wasSaved && !wasDeleted) {
            deleted = false;
            saved = false;
        } else {
            deleted = false;
            saved = true;
        }
    } else {
        if (wasDeleted) {
            deleted = false;
            saved = false;
        } else {
            deleted = true;
            saved = false;
        }
    }

    if (deleted == wasDeleted && saved == wasSaved)
        return;

    MarkCommand command;
    command.changes.append({ page, wasDeleted, wasSaved, deleted, saved });
    commitDuplMarkCommand(command);
}

void MainWindowViewer::applyDuplWholeBookMark(const QVector<Compare::Dupl::Book> &books, bool keep)
{
    if (!duplSession.hasBooks())
        return;

    QSet<int> seen;
    QVector<Compare::Dupl::Book> unique;
    for (Compare::Dupl::Book book : books) {
        if (!seen.contains(int(book))) {
            seen.insert(int(book));
            unique.append(book);
        }
    }

    // Pressing the same whole-book key again clears the save marks when every target book is
    // already fully saved; otherwise every target book becomes fully saved and its deletion
    // marks are cleared.
    bool allSaved = !unique.isEmpty();
    for (Compare::Dupl::Book book : unique)
        allSaved = allSaved && duplBookFullySaved(book);

    MarkCommand command;
    for (Compare::Dupl::Book book : unique) {
        const int pages = duplSession.pageCount(book);
        for (int page = 0; page < pages; ++page) {
            const Compare::Dupl::PageRef ref { book, page };
            const bool wasDeleted = duplSession.isDeleted(ref);
            const bool wasSaved = duplSession.isSaved(ref);
            const bool deleted = keep && !allSaved ? false : (keep ? false : wasDeleted);
            const bool saved = keep && !allSaved;
            if (deleted != wasDeleted || saved != wasSaved)
                command.changes.append({ ref, wasDeleted, wasSaved, deleted, saved });
        }
    }
    commitDuplMarkCommand(command);
}

void MainWindowViewer::applyDuplMark(Compare::Dupl::MarkAction action)
{
    using Compare::Dupl::Book;
    using Compare::Dupl::MarkAction;
    using Compare::Dupl::PageRef;

    if (!isComparing() || duplResultsView == nullptr || !duplSession.hasBooks())
        return;

    const bool leftIsA = duplLeftIsBookA();
    const Book leftBook = leftIsA ? Book::A : Book::B;
    const Book rightBook = leftIsA ? Book::B : Book::A;

    // The whole-book keys do not depend on a selected row.
    switch (action) {
    case MarkAction::SaveWholeLeft:
        applyDuplWholeBookMark({ leftBook }, true);
        return;
    case MarkAction::SaveWholeRight:
        applyDuplWholeBookMark({ rightBook }, true);
        return;
    case MarkAction::SaveWholeBoth:
        applyDuplWholeBookMark({ leftBook, rightBook }, true);
        return;
    default:
        break;
    }

    // A chosen row names a page of each book together. With no row chosen, the pages on screen
    // are the pair: opening the comparison is enough to mark, without a run.
    int leftPage = -1;
    int rightPage = -1;
    if (!duplMarkTarget(leftPage, rightPage))
        return;

    const PageRef leftRef { leftBook, leftPage };
    const PageRef rightRef { rightBook, rightPage };
    const bool leftDeleted = duplSession.isDeleted(leftRef);
    const bool rightDeleted = duplSession.isDeleted(rightRef);
    const bool leftSaved = duplSession.isSaved(leftRef);
    const bool rightSaved = duplSession.isSaved(rightRef);

    MarkCommand command;
    const auto appendDesired = [this, &command](const PageRef &page, bool deleted, bool saved) {
        const bool wasDeleted = duplSession.isDeleted(page);
        const bool wasSaved = duplSession.isSaved(page);
        if (wasDeleted == deleted && wasSaved == saved)
            return;
        command.changes.append({ page, wasDeleted, wasSaved, deleted, saved });
    };

    switch (action) {
    case MarkAction::DeleteLeft:
        appendDesired(leftRef, !leftDeleted, false);
        break;
    case MarkAction::DeleteRight:
        appendDesired(rightRef, !rightDeleted, false);
        break;
    case MarkAction::DeleteBoth: {
        const bool both = leftDeleted && rightDeleted;
        appendDesired(leftRef, !both, false);
        appendDesired(rightRef, !both, false);
        break;
    }
    case MarkAction::SaveLeft:
        appendDesired(leftRef, false, !leftSaved);
        break;
    case MarkAction::SaveRight:
        appendDesired(rightRef, false, !rightSaved);
        break;
    case MarkAction::SaveBoth: {
        const bool both = leftSaved && rightSaved;
        appendDesired(leftRef, false, !both);
        appendDesired(rightRef, false, !both);
        break;
    }
    default:
        return;
    }

    commitDuplMarkCommand(command);
}

bool MainWindowViewer::duplMarkTarget(int &leftPage, int &rightPage) const
{
    using Compare::Dupl::Book;

    leftPage = -1;
    rightPage = -1;
    if (duplResultsView == nullptr || !duplSession.hasBooks())
        return false;

    const int row = duplResultsView->currentRow();
    if (row >= 0) {
        const QPair<int, int> pair = duplResultsView->model()->pairForRow(row);
        leftPage = pair.first;
        rightPage = pair.second;
    } else {
        const bool leftIsA = duplLeftIsBookA();
        leftPage = duplSession.ownPage(leftIsA ? Book::A : Book::B);
        rightPage = duplSession.ownPage(leftIsA ? Book::B : Book::A);
    }

    return leftPage >= 0 && rightPage >= 0;
}

void MainWindowViewer::updateDuplMarkStates()
{
    using Compare::Dupl::Book;

    if (duplPanelSection == nullptr)
        return;

    int leftPage = -1;
    int rightPage = -1;
    const bool hasTarget = isComparing() && !duplSameBook && duplMarkTarget(leftPage, rightPage);

    const bool leftIsA = duplLeftIsBookA();
    const Book leftBook = leftIsA ? Book::A : Book::B;
    const Book rightBook = leftIsA ? Book::B : Book::A;

    bool leftDeleted = false;
    bool rightDeleted = false;
    bool leftSaved = false;
    bool rightSaved = false;
    if (hasTarget) {
        leftDeleted = duplSession.isDeleted({ leftBook, leftPage });
        rightDeleted = duplSession.isDeleted({ rightBook, rightPage });
        leftSaved = duplSession.isSaved({ leftBook, leftPage });
        rightSaved = duplSession.isSaved({ rightBook, rightPage });
    }
    const bool leftWholeSaved = duplSession.hasBooks() && duplBookFullySaved(leftBook);
    const bool rightWholeSaved = duplSession.hasBooks() && duplBookFullySaved(rightBook);

    duplPanelSection->setMarkStates(hasTarget,
                                    leftDeleted, rightDeleted, leftDeleted && rightDeleted,
                                    leftSaved, rightSaved, leftSaved && rightSaved,
                                    leftWholeSaved, rightWholeSaved, leftWholeSaved && rightWholeSaved,
                                    !duplUndo.isEmpty(), !duplRedo.isEmpty());

    // The export depends on the marks, not on an analysed run: two books and at least one page
    // that is not marked for deletion are enough to open its dialog.
    duplPanelSection->setExportEnabled(isComparing() && !duplSameBook && duplSession.hasBooks() && duplKeptPageCount() > 0);

    // The keys go with the buttons: without a pair there is nothing for them to mark, and a
    // disabled action leaves the digits to whatever has the focus. The whole-book keys only
    // need the two books and their page counts.
    for (QAction *action : { duplMarkLeftKeyAction, duplMarkRightKeyAction, duplMarkBothKeyAction,
                             duplMarkSaveLeftKeyAction, duplMarkSaveRightKeyAction, duplMarkSaveBothKeyAction }) {
        if (action != nullptr)
            action->setEnabled(hasTarget);
    }
    const bool canWholeBook = isComparing() && !duplSameBook && duplSession.hasBooks() && (duplSession.pageCount(Book::A) > 0 || duplSession.pageCount(Book::B) > 0);
    for (QAction *action : { duplMarkSaveWholeLeftKeyAction, duplMarkSaveWholeRightKeyAction,
                             duplMarkSaveWholeBothKeyAction }) {
        if (action != nullptr)
            action->setEnabled(canWholeBook);
    }

    // The picture on each page is the mark of the page under it. It follows the page each pane
    // really shows, not the results row that happens to be selected for the panel keys.
    const bool canMark = isComparing() && duplDock != nullptr && duplDock->isVisible() && duplSession.hasBooks();
    if (compareLeftOverlay != nullptr) {
        compareLeftOverlay->setDeleteVisible(canMark);
        compareLeftOverlay->setDeleteMarked(canMark && compareController != nullptr && duplSession.isDeleted({ leftBook, compareController->page(Compare::Side::Left) }));
        compareLeftOverlay->setSavedMarked(canMark && compareController != nullptr && duplSession.isSaved({ leftBook, compareController->page(Compare::Side::Left) }));
    }
    if (compareRightOverlay != nullptr) {
        compareRightOverlay->setDeleteVisible(canMark);
        compareRightOverlay->setDeleteMarked(canMark && compareController != nullptr && duplSession.isDeleted({ rightBook, compareController->page(Compare::Side::Right) }));
        compareRightOverlay->setSavedMarked(canMark && compareController != nullptr && duplSession.isSaved({ rightBook, compareController->page(Compare::Side::Right) }));
    }
}

void MainWindowViewer::updateDuplGroupShortcuts()
{
    if (duplPreviousGroupAction == nullptr || duplNextGroupAction == nullptr || moveUpAction == nullptr || moveDownAction == nullptr) {
        return;
    }

    // The panel takes Up and Down only while it really has groups to walk: with no run, or
    // with the panel hidden, the pages keep the keys and scroll like they always did.
    const bool panelWalks = isComparing() && duplDock != nullptr && duplDock->isVisible() && duplSession.isAnalysed() && duplSession.hasRows() && duplResultsView != nullptr && duplResultsView->model()->rowCount() > 0;

    if (duplPreviousGroupAction->isEnabled() != panelWalks) {
        duplPreviousGroupAction->setEnabled(panelWalks);
        duplNextGroupAction->setEnabled(panelWalks);
    }

    ShortcutsManager &shortcuts = ShortcutsManager::getShortcutsManager();
    const QString up = panelWalks ? QString() : shortcuts.getShortcut(MOVE_UP_ACTION_Y);
    const QString down = panelWalks ? QString() : shortcuts.getShortcut(MOVE_DOWN_ACTION_Y);
    if (moveUpAction->shortcut().toString() != up)
        moveUpAction->setShortcut(QKeySequence(up));
    if (moveDownAction->shortcut().toString() != down)
        moveDownAction->setShortcut(QKeySequence(down));
}

void MainWindowViewer::moveDuplGroup(int delta)
{
    if (duplResultsView == nullptr || !isComparing())
        return;

    duplResultsView->moveSelection(delta);
}

void MainWindowViewer::undoDuplMark()
{
    if (duplUndo.isEmpty())
        return;

    const MarkCommand command = duplUndo.takeLast();
    for (const MarkChange &change : command.changes)
        duplSession.setMark(change.page, change.wasDeleted, change.wasSaved);
    if (command.orderChanged)
        duplSession.setExportOrder(command.orderBefore);
    duplRedo.append(command);
    refreshDuplAfterMarks();
}

void MainWindowViewer::redoDuplMark()
{
    if (duplRedo.isEmpty())
        return;

    const MarkCommand command = duplRedo.takeLast();
    applyDuplMarkCommand(command);
    duplUndo.append(command);
    refreshDuplAfterMarks();
}

void MainWindowViewer::applyDuplMarkCommand(const MarkCommand &command)
{
    for (const MarkChange &change : command.changes)
        duplSession.setMark(change.page, change.deleted, change.saved);
    if (command.orderChanged)
        duplSession.setExportOrder(command.orderAfter);
}

void MainWindowViewer::clearDuplMarkHistory()
{
    duplUndo.clear();
    duplRedo.clear();
}

// The table shows the marks, so it is rebuilt after every step; the pair the user was on is put
// back, or marking twice in a row would lose it. The pair is found again by the pages it shows
// and not by its line, because the list can be sorted. With no row chosen, none is put back:
// the next mark goes on the own page again.
void MainWindowViewer::refreshDuplAfterMarks()
{
    int leftPage = -1;
    int rightPage = -1;
    if (duplResultsView != nullptr) {
        const int row = duplResultsView->currentRow();
        if (row >= 0) {
            const QPair<int, int> pair = duplResultsView->model()->pairForRow(row);
            leftPage = pair.first;
            rightPage = pair.second;
        }
    }

    saveDuplSession();
    updateDuplPanelRows(true);

    if (duplResultsView != nullptr && leftPage >= 0 && rightPage >= 0) {
        const int count = duplResultsView->model()->rowCount();
        for (int row = 0; row < count; ++row) {
            if (duplResultsView->model()->pairForRow(row) == qMakePair(leftPage, rightPage)) {
                selectDuplResultRow(row);
                break;
            }
        }
    }
    updateDuplDifferences();
    updateDuplMarkStates();
    updateSaveActionState();
}

void MainWindowViewer::refreshDuplMergePreview()
{
    if (duplMergePreviewModel == nullptr)
        return;
    duplMergePreviewModel->setContext(&duplSession, duplLeftIsBookA(), duplMergePreviewModel->exportContent(),
                                      [this](const Compare::Dupl::PageRef &page) -> QByteArray {
                                          if (!isComparing() || viewer == nullptr || compareRightViewer == nullptr)
                                              return { };
                                          const Compare::Dupl::Book leftBook = duplLeftIsBookA() ? Compare::Dupl::Book::A : Compare::Dupl::Book::B;
                                          Viewer *pane = page.book == leftBook ? viewer : compareRightViewer;
                                          if (pane == nullptr || page.page < 0 || page.page >= pane->numPages())
                                              return { };
                                          return pane->rawPage(page.page);
                                      });
}

void MainWindowViewer::moveDuplPreviewRow(int fromRow, int targetRow)
{
    if (!duplSession.hasBooks())
        return;
    const QVector<Compare::Dupl::PageRef> before = duplSession.exportOrder();
    const int count = before.size();
    if (fromRow < 0 || fromRow >= count)
        return;
    targetRow = qBound(0, targetRow, count - 1);
    if (fromRow == targetRow)
        return;

    QVector<Compare::Dupl::PageRef> after = before;
    const Compare::Dupl::PageRef page = after.takeAt(fromRow);
    after.insert(targetRow, page);
    if (after == before)
        return;

    MarkCommand command;
    command.orderChanged = true;
    command.orderBefore = before;
    command.orderAfter = after;
    commitDuplMarkCommand(command);
}

void MainWindowViewer::updateDuplPreviewOrderEditing()
{
    // The side panel's merge preview and the export dialog share the model, but
    // only the dialog used to hear about the separate layout. Keep the panel's
    // order controls locked too while separate archives fix each book's order.
    if (duplMergePreviewView != nullptr) {
        duplMergePreviewView->setOrderEditingEnabled(
                duplExportPreferences.layout == Compare::Dupl::ExportLayout::Merged);
    }
}

void MainWindowViewer::resetDuplPreviewOrder()
{
    if (!duplSession.hasBooks())
        return;
    const Compare::Dupl::Book leftBook = duplLeftIsBookA() ? Compare::Dupl::Book::A : Compare::Dupl::Book::B;
    const QVector<Compare::Dupl::PageRef> before = duplSession.exportOrder();
    const QVector<Compare::Dupl::PageRef> after = Compare::Dupl::defaultMergedPageOrder(duplSession, leftBook);
    if (before == after)
        return;

    MarkCommand command;
    command.orderChanged = true;
    command.orderBefore = before;
    command.orderAfter = after;
    commitDuplMarkCommand(command);
}

// compare-dupl: one new comic out of the two books, without the pages the user marked. The
// pages are copied as they are, so nothing is re-encoded and a PNG stays a PNG; the only
// metadata is the ComicInfo.xml of the first book, when it has one. The file is written next
// to A unless the user chose the other comic's folder, never over an existing one, and only a
// file that can be opened again is renamed into place.
bool MainWindowViewer::exportDuplComparison(const Compare::Dupl::ExportPreferences &preferences,
                                            QStringList *files, QString *error)
{
    using Compare::Dupl::Book;
    using Compare::Dupl::ExportContent;
    using Compare::Dupl::ExportLayout;
    using Compare::Dupl::ExportSlot;
    using Compare::Dupl::PageRef;

    if (error != nullptr)
        error->clear();
    if (files != nullptr)
        files->clear();

    if (!isComparing() || viewer == nullptr || compareRightViewer == nullptr || !duplSession.hasBooks()) {
        if (error != nullptr)
            *error = tr("There is nothing to export: both panes need a comic.");
        return false;
    }

    const QString pathA = duplSession.bookPath(Book::A);
    const QString pathB = duplSession.bookPath(Book::B);
    const bool leftIsA = duplLeftIsBookA();
    const Book leftBook = leftIsA ? Book::A : Book::B;
    const Book rightBook = leftIsA ? Book::B : Book::A;
    const QString leftPath = leftIsA ? pathA : pathB;
    const QString rightPath = leftIsA ? pathB : pathA;
    Viewer *paneA = leftIsA ? viewer : compareRightViewer;
    Viewer *paneB = leftIsA ? compareRightViewer : viewer;
    if (paneA->numPages() != duplSession.pageCount(Book::A) || paneB->numPages() != duplSession.pageCount(Book::B)) {
        if (error != nullptr)
            *error = tr("The pages changed after a scan: open the comparison again before exporting.");
        return false;
    }

    struct ExportJob {
        ExportSlot slot = ExportSlot::Merged;
        QVector<PageRef> pages;
        QString metadataPath;
        // Separate exports keep the source archive entry names when every page of the book has
        // a unique original name; an empty list means the archive must number all its pages.
        QStringList sourceNames;
        QString target;
        QString temporary;
    };

    QVector<ExportJob> jobs;
    QSet<QString> reserved;
    QString failure;
    const auto addJob = [&](ExportSlot slot, const QVector<PageRef> &pages, const QString &metadataPath,
                            const QStringList &sourceNames = QStringList()) {
        if (!failure.isEmpty() || pages.isEmpty())
            return;

        const QString directory = Compare::Dupl::resolvedExportDirectory(
                preferences.destination(slot), slot, leftPath, rightPath);
        if (directory.isEmpty() || !QFileInfo(directory).isDir()) {
            failure = tr("The export folder does not exist: %1").arg(QDir::toNativeSeparators(directory));
            return;
        }
        const QString fileName = Compare::Dupl::resolvedExportFileName(
                preferences.destination(slot), slot, leftPath, rightPath);
        if (!Compare::Dupl::exportFileNameIsValid(preferences.destination(slot).fileName)) {
            failure = Compare::Dupl::exportFileNameProblem(preferences.destination(slot).fileName);
            return;
        }

        ExportJob job;
        job.slot = slot;
        job.pages = pages;
        job.metadataPath = metadataPath;
        job.sourceNames = sourceNames;
        job.target = Compare::Dupl::freeExportFilePath(directory, fileName, reserved);
        reserved.insert(job.target.toLower());
        jobs.append(job);
    };

    if (preferences.layout == ExportLayout::Separate) {
        const QString leftPathBook = leftBook == Book::A ? pathA : pathB;
        const QString rightPathBook = rightBook == Book::A ? pathA : pathB;
        addJob(ExportSlot::Left,
               Compare::Dupl::selectedBookPages(duplSession, leftBook, preferences.content),
               leftPathBook,
               archivePageNames(leftPathBook, duplSession.pageCount(leftBook)));
        addJob(ExportSlot::Right,
               Compare::Dupl::selectedBookPages(duplSession, rightBook, preferences.content),
               rightPathBook,
               archivePageNames(rightPathBook, duplSession.pageCount(rightBook)));
    } else {
        // The merged archive keeps the old metadata rule: the ComicInfo.xml of book A.
        addJob(ExportSlot::Merged,
               Compare::Dupl::exportedMergedPageOrder(duplSession, leftBook, preferences.content),
               pathA);
    }

    if (failure.isEmpty() && jobs.isEmpty()) {
        failure = preferences.content == ExportContent::SavedOnly
                ? tr("There are no pages marked to keep to export.")
                : tr("There are no pages left to export: every page is marked for deletion.");
    }
    if (!failure.isEmpty()) {
        if (error != nullptr)
            *error = failure;
        return false;
    }

    // Stage every archive as a temporary file first. Nothing gets its final name and no
    // original is touched until every archive has been written and read back.
    for (ExportJob &job : jobs) {
        job.temporary = job.target + QStringLiteral(".part");
        QFile::remove(job.temporary);

        const QByteArray comicInfo = comicInfoXmlOf(job.metadataPath);
        const QString writeError = tr("The exported comic could not be written to %1.")
                                           .arg(QDir::toNativeSeparators(QFileInfo(job.target).absolutePath()));

        YACReader::ZipWriter writer;
        if (!writer.open(job.temporary)) {
            failure = writeError;
            break;
        }
        if (!comicInfo.isEmpty() && !writer.addFile(QStringLiteral("ComicInfo.xml"), comicInfo)) {
            failure = writeError;
            break;
        }

        const bool preserveNames = !job.sourceNames.isEmpty() && job.slot != ExportSlot::Merged;
        for (int index = 0; index < job.pages.size(); ++index) {
            if (!failure.isEmpty())
                break;

            const PageRef &page = job.pages.at(index);
            Viewer *pane = page.book == Book::A ? paneA : paneB;
            const QByteArray bytes = pane->rawPage(page.page);
            if (bytes.isEmpty()) {
                failure = tr("Page %1 of %2 could not be read: nothing was written.")
                                  .arg(page.page + 1)
                                  .arg(QFileInfo(page.book == Book::A ? pathA : pathB).fileName());
                break;
            }

            // A separate archive copies the source entry name exactly when the whole book has
            // unique original names. A merged archive always numbers its pages; the width
            // follows the number of pages this archive actually contains.
            const QString name = preserveNames && page.page < job.sourceNames.size()
                    ? job.sourceNames.at(page.page)
                    : Compare::Dupl::exportedPageName(index + 1, job.pages.size(), Compare::Dupl::suffixOf(bytes));
            if (!writer.addFile(name, bytes)) {
                failure = writeError;
                break;
            }
        }
        if (failure.isEmpty() && !writer.close())
            failure = writeError;
        if (!failure.isEmpty())
            break;

        const int expectedEntries = int(job.pages.size()) + (comicInfo.isEmpty() ? 0 : 1);
        CompressedArchive check(job.temporary);
        if (!check.isValid() || check.getNumFiles() != expectedEntries) {
            failure = tr("The exported comic could not be read back after writing: nothing was kept.");
            break;
        }
    }

    const auto removeTemps = [&jobs] {
        for (const ExportJob &job : jobs) {
            if (!job.temporary.isEmpty())
                QFile::remove(job.temporary);
        }
    };
    if (!failure.isEmpty()) {
        removeTemps();
        if (error != nullptr)
            *error = failure;
        return false;
    }

    QStringList movedTargets;
    for (const ExportJob &job : jobs) {
        // The target was free when the dialog opened; rename still refuses to replace a file
        // that appeared in the meantime, and nothing is lost when it does.
        if (!QFile::rename(job.temporary, job.target)) {
            for (const QString &moved : movedTargets)
                QFile::remove(moved);
            removeTemps();
            if (error != nullptr)
                *error = tr("The exported comic could not be saved as %1.").arg(job.target);
            return false;
        }
        movedTargets.append(job.target);
    }

    if (files != nullptr) {
        for (const ExportJob &job : jobs)
            files->append(job.target);
    }
    return true;
}

bool MainWindowViewer::mergeDuplComparison(QString *error, QString *mergedFile,
                                           const QString &targetDirectory)
{
    using Compare::Dupl::Book;

    if (mergedFile != nullptr)
        mergedFile->clear();
    if (!duplSession.hasBooks()) {
        Compare::Dupl::ExportPreferences preferences;
        return exportDuplComparison(preferences, nullptr, error);
    }

    Compare::Dupl::ExportPreferences preferences;
    preferences.layout = Compare::Dupl::ExportLayout::Merged;
    preferences.content = Compare::Dupl::ExportContent::NotDeleted;
    const QString pathA = duplSession.bookPath(Book::A);
    const QString pathB = duplSession.bookPath(Book::B);
    preferences.destination(Compare::Dupl::ExportSlot::Merged).directory =
            targetDirectory.isEmpty() ? QFileInfo(pathA).absolutePath() : targetDirectory;
    preferences.destination(Compare::Dupl::ExportSlot::Merged).fileName =
            QFileInfo(pathA).completeBaseName() + QStringLiteral(" + ") + QFileInfo(pathB).completeBaseName() + QStringLiteral(".cbz");

    QStringList files;
    const bool ok = exportDuplComparison(preferences, &files, error);
    if (ok && mergedFile != nullptr && !files.isEmpty())
        *mergedFile = files.first();
    return ok;
}

// The dialog of the export: what will be written, one archive or two, and what happens to each
// original. The writing itself is exportDuplComparison(), so the dialog is the only part a
// test cannot reach; the two delete checkboxes start unchecked for this export only.
void MainWindowViewer::showDuplExport()
{
    using Compare::Dupl::Book;

    if (!isComparing() || !duplSession.hasBooks())
        return;

    const bool leftIsA = duplLeftIsBookA();
    const Book leftBook = leftIsA ? Book::A : Book::B;
    const Book rightBook = leftIsA ? Book::B : Book::A;
    const QString pathA = duplSession.bookPath(Book::A);
    const QString pathB = duplSession.bookPath(Book::B);
    const auto countSaved = [this](Book book) {
        int count = 0;
        const int pages = duplSession.pageCount(book);
        for (int page = 0; page < pages; ++page)
            count += duplSession.isSaved({ book, page }) ? 1 : 0;
        return count;
    };
    const auto countKept = [this](Book book) {
        int count = 0;
        const int pages = duplSession.pageCount(book);
        for (int page = 0; page < pages; ++page)
            count += duplSession.isDeleted({ book, page }) ? 0 : 1;
        return count;
    };
    const auto isPdf = [](const QString &path) {
        return QFileInfo(path).suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) == 0;
    };

    Compare::Dupl::ExportDialogPlan plan;
    plan.leftPath = leftIsA ? pathA : pathB;
    plan.leftPages = duplSession.pageCount(leftBook);
    plan.leftSaved = countSaved(leftBook);
    plan.leftKept = countKept(leftBook);
    plan.rightPath = leftIsA ? pathB : pathA;
    plan.rightPages = duplSession.pageCount(rightBook);
    plan.rightSaved = countSaved(rightBook);
    plan.rightKept = countKept(rightBook);
    plan.anyPdf = isPdf(pathA) || isPdf(pathB);

    Compare::Dupl::ExportDialog dialog(plan, duplExportPreferences, this, duplMergePreviewModel);
    if (dialog.previewView() != nullptr) {
        connect(dialog.previewView(), &Compare::Dupl::MergePreviewView::markToggleRequested, this, [this](const Compare::Dupl::PageRef &page, bool keep) { applyDuplPageMark(page, keep); }, Qt::DirectConnection);
        connect(dialog.previewView(), &Compare::Dupl::MergePreviewView::moveRequested,
                this, &MainWindowViewer::moveDuplPreviewRow, Qt::DirectConnection);
        connect(dialog.previewView(), &Compare::Dupl::MergePreviewView::resetOrderRequested,
                this, &MainWindowViewer::resetDuplPreviewOrder, Qt::DirectConnection);
    }
    if (dialog.exec() != QDialog::Accepted)
        return;

    duplExportPreferences = dialog.preferences();
    updateDuplPreviewOrderEditing();
    if (settings != nullptr) {
        duplExportPreferences.save(*settings);
        settings->sync();
    }

    // Only a side with pages in the export may be deleted afterwards: an archive that was
    // skipped (no page of its side selected) never exported that original.
    const bool leftExported = !Compare::Dupl::selectedBookPages(duplSession, leftBook, duplExportPreferences.content).isEmpty();
    const bool rightExported = !Compare::Dupl::selectedBookPages(duplSession, rightBook, duplExportPreferences.content).isEmpty();
    const bool deleteLeft = leftExported && dialog.deleteLeft();
    const bool deleteRight = rightExported && dialog.deleteRight();

    QString error;
    QStringList files;
    if (!exportDuplComparison(duplExportPreferences, &files, &error)) {
        QMessageBox::critical(this, tr("Export failed"), error);
        return;
    }

    // The export is remembered before the originals can move the panes on: the panel names it
    // under the export tile, and the success box offers its location without a trip to the panel.
    duplSession.setExportedFiles(files);
    saveDuplSession(true);
    refreshDuplPanel();

    if (deleteLeft || deleteRight)
        deleteMergedOriginals(deleteLeft, deleteRight);

    QStringList nativeFiles;
    QStringList names;
    for (const QString &file : files) {
        nativeFiles.append(QDir::toNativeSeparators(file));
        names.append(QFileInfo(file).fileName());
    }
    QMessageBox box(this);
    box.setObjectName(QStringLiteral("duplExportDone"));
    box.setWindowTitle(files.size() == 1 ? tr("Comic exported") : tr("Comics exported"));
    box.setIcon(QMessageBox::Information);
    box.setText(files.size() == 1 ? tr("The new comic is %1.").arg(nativeFiles.first())
                                  : tr("The new comics are:\n%1").arg(nativeFiles.join(QLatin1Char('\n'))));
    box.setInformativeText(tr("Exported: %1").arg(names.join(QStringLiteral(", "))));
    QPushButton *reveal = box.addButton(tr("Open export location"), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Ok);
    box.setDefaultButton(QMessageBox::Ok);
    box.exec();
    if (box.clickedButton() == reveal)
        showDuplExportLocation();
}

// compare-dupl: the folder of the export. One exported file reveals the file; several open
// their folder, asking which one when the two archives were written to different folders.
// Before an export there is no file yet, and the default folder follows each comic's pane.
void MainWindowViewer::showDuplExportLocation()
{
    using Compare::Dupl::Book;

    if (!duplSession.hasBooks())
        return;

    const QStringList exported = duplSession.exportedFiles();
    if (exported.size() == 1) {
        YACReader::revealInFileManager(exported.first());
        return;
    }

    QStringList directories;
    if (!exported.isEmpty()) {
        for (const QString &file : exported) {
            const QString directory = QFileInfo(file).absolutePath();
            if (!directories.contains(directory))
                directories.append(directory);
        }
    } else {
        const bool leftIsA = duplLeftIsBookA();
        const QString leftDirectory = QFileInfo(leftIsA ? duplSession.bookPath(Book::A) : duplSession.bookPath(Book::B)).absolutePath();
        const QString rightDirectory = QFileInfo(leftIsA ? duplSession.bookPath(Book::B) : duplSession.bookPath(Book::A)).absolutePath();
        directories.append(leftDirectory);
        if (!directories.contains(rightDirectory))
            directories.append(rightDirectory);
    }

    QString directory;
    if (directories.size() == 1) {
        directory = directories.first();
        if (!exported.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
    } else {
        QMessageBox box(this);
        box.setObjectName(QStringLiteral("duplExportFolderChoice"));
        box.setWindowTitle(tr("Open export folder"));
        box.setIcon(QMessageBox::Question);
        box.setText(tr("The files are in different folders. Which folder should open?"));
        box.setInformativeText(tr("Left: %1\nRight: %2")
                                       .arg(QDir::toNativeSeparators(directories.value(0)),
                                            QDir::toNativeSeparators(directories.value(1))));
        QPushButton *left = box.addButton(tr("Left folder"), QMessageBox::ActionRole);
        QPushButton *right = box.addButton(tr("Right folder"), QMessageBox::ActionRole);
        box.addButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() == left)
            directory = directories.value(0);
        else if (box.clickedButton() == right)
            directory = directories.value(1);
    }

    if (!directory.isEmpty() && QFileInfo(directory).isDir())
        QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
}

// compare-dupl: the originals of the merge, deleted through the reader's own path so the
// library's trash policy is the one the user already chose. Only the sides the dialog asked
// for are touched. The two books are captured before the first deletion: the pane that is
// freed can move on to another comic at once.
void MainWindowViewer::deleteMergedOriginals(bool deleteLeft, bool deleteRight)
{
    if (!isComparing() || !duplSession.hasBooks())
        return;

    const QString leftPath = QFileInfo(currentComicPath).absoluteFilePath();
    const QString rightPath = QFileInfo(compareRight.path).absoluteFilePath();
    const bool leftWasMerged = duplSession.namesBook(leftPath);
    const bool rightWasMerged = duplSession.namesBook(rightPath);

    const bool removeLeft = deleteLeft && leftWasMerged;
    const bool removeRight = deleteRight && rightWasMerged;
    if (!removeLeft && !removeRight)
        return;

    const auto guard = qScopeGuard([this] { duplDeleteWithoutConfirmation = false; });
    duplDeleteWithoutConfirmation = true;

    if (removeLeft)
        deletePaneComic(Compare::Side::Left, false);
    if (removeRight)
        deletePaneComic(Compare::Side::Right, false);
}

void MainWindowViewer::saveDuplSession(bool evenWithoutResult) const
{
    // The analysis session keeps its pairs and settings. The export marks, explicit
    // order and exported files are runtime data of this application run and are kept beside
    // it in the process-wide export plan, so they work even before a run. The parameter stays
    // for the old callers; every book pair has both records to write.
    Q_UNUSED(evenWithoutResult);
    if (!duplSession.hasBooks())
        return;

    const QString directory = YACReader::getSettingsPath() + QStringLiteral("/dupl");
    const QString file = Compare::Dupl::sessionFilePath(directory, duplSession.bookPath(Compare::Dupl::Book::A),
                                                        duplSession.bookPath(Compare::Dupl::Book::B));
    Compare::Dupl::saveSession(duplSession, file);
    Compare::Dupl::saveRuntimeExportPlan(duplSession);
}

void MainWindowViewer::loadDuplSession()
{
    const QString directory = YACReader::getSettingsPath() + QStringLiteral("/dupl");
    const QString file = Compare::Dupl::sessionFilePath(directory, duplSession.bookPath(Compare::Dupl::Book::A),
                                                        duplSession.bookPath(Compare::Dupl::Book::B));
    const bool loaded = Compare::Dupl::loadSession(duplSession, file);

    // The marks, the export order and the exported-file list are runtime data: the session
    // file never restores them after a full restart. The in-process store keeps them for the
    // same pair until the application exits.
    Compare::Dupl::applyRuntimeExportPlan(duplSession);
    const Compare::Dupl::Book leftBook = duplLeftIsBookA() ? Compare::Dupl::Book::A : Compare::Dupl::Book::B;
    duplSession.ensureExportOrder(leftBook);
    if (!loaded)
        return;

    // The pairs were found with the settings of that day: if the detection has moved since,
    // they are shown but said to be out of date.
    duplSession.setStale(duplSession.isStale() || !Compare::Dupl::sameDetection(duplSession.settings(), duplSettings));
    // The panes are where the user left them, not where the file says: the own page is taken
    // from them on the next refresh.
    duplSession.setBrowsing(false);
}

void MainWindowViewer::applyDuplSettings(const Compare::Dupl::Settings &values, bool needsReanalysis)
{
    duplSettings = values;
    duplSettings.save(*settings);

    if (needsReanalysis) {
        // Nothing is run: a strip that is always on screen would start a whole-book run for
        // every step of a threshold. The pairs of the last run are kept and marked out of
        // date; the run is made again only when the user asks for it.
        duplSession.setStale(duplSession.isAnalysed());
        if (duplPanelSection != nullptr)
            duplPanelSection->setStale(duplSession.isAnalysed());
        // The export does not depend on the pairs, so it stays available; the preview order is
        // unaffected by the detection becoming out of date.
        updateDuplMarkStates();
        updateDuplDifferences();
        updateSaveActionState();
        return;
    }

    updateDuplDifferences();

    // The list is built from the pairs of the run, so a change of the view mode only has to
    // rebuild it; a run in flight delivers with the new settings anyway.
    if (duplSession.isAnalysed())
        updateDuplPanelRows(true);
}

void MainWindowViewer::updateDuplDifferences()
{
    if (duplLeftOverlay == nullptr || duplRightOverlay == nullptr)
        return;

    const bool comparing = isComparing() && compareController != nullptr && compareRightViewer != nullptr && compareRightViewer->numPages() > 0 && viewer->numPages() > 0;
    const bool sameComic = comparing && !currentComicPath.isEmpty() && pathsNameTheSameComic(currentComicPath, compareRight.path);

    const auto state = [this](const QString &text) {
        if (duplPanelSection != nullptr)
            duplPanelSection->setPairState(text);
    };
    const auto clear = [this] {
        duplLeftOverlay->clear();
        duplRightOverlay->clear();
    };

    if (!comparing) {
        clear();
        state(QString());
        return;
    }
    if (sameComic) {
        clear();
        state(tr("Both panes show the same comic"));
        return;
    }
    if (duplAnalyzer == nullptr || duplAnalyzer->isRunning()) {
        clear();
        state(QString());
        return;
    }
    if (!duplSession.isAnalysed()) {
        clear();
        state(tr("Not analysed"));
        return;
    }

    // The pair is found in book pages: after a swap the left pane holds book B, and the row
    // of the session is still (A page, B page).
    const bool leftIsA = duplLeftIsBookA();
    const int leftPage = compareController->page(Compare::Side::Left);
    const int rightPage = compareController->page(Compare::Side::Right);
    const int pageA = leftIsA ? leftPage : rightPage;
    const int pageB = leftIsA ? rightPage : leftPage;

    // The boxes are drawn for the pair on screen only. In the greedy view a page that another
    // page owns is not a pair to mark, even when it appears in the complete list.
    const Compare::Dupl::MatchRow *row = duplSession.findPair(pageA, pageB);
    const bool pairIsShown = row != nullptr && !duplSession.isMistake(pageA, pageB) && (duplSettings.viewMode != Compare::Dupl::ViewMode::Greedy || row->locked);

    if (!pairIsShown) {
        clear();
        if (row != nullptr && duplSession.isMistake(pageA, pageB)) {
            state(tr("Marked as not a duplicate"));
        } else if (row != nullptr) {
            state(tr("Paired with another page"));
        } else {
            // The two pages are not in the result. Say how close they are: a page that is not
            // a pair and a page that differs nowhere look the same otherwise. The features are
            // the thumbnails of the run, so this costs a few milliseconds and no decode.
            Compare::Dupl::Settings probe = duplSettings;
            probe.thresholdSsim = 100;
            probe.thresholdSquaredSum = 15;
            const Compare::Dupl::Feature first = Compare::Dupl::buildFeature(viewer->pixmap().toImage(), probe);
            const Compare::Dupl::Feature second = Compare::Dupl::buildFeature(compareRightViewer->pixmap().toImage(), probe);
            const Compare::Dupl::CompareOutcome outcome = Compare::Dupl::compare(first, second, probe);
            state(outcome.accepted
                          ? tr("Not a pair (similarity %1, threshold %2)")
                                    .arg(qRound(outcome.difference))
                                    .arg(duplSettings.threshold())
                          : tr("Not a pair"));
        }
        return;
    }

    if (!duplSettings.highlightEnabled) {
        clear();
        state(tr("Pair"));
        return;
    }

    const QPixmap leftPixmap = viewer->pixmap();
    const QPixmap rightPixmap = compareRightViewer->pixmap();
    if (leftPixmap.isNull() || rightPixmap.isNull()) {
        clear();
        state(tr("Pair"));
        return;
    }

    // The difference is measured on the pages themselves, not on what the panes show: the
    // same result then serves both whatever their zoom, and a scroll or a resize only repaints
    // it. The key of the page pixmaps is what changes when a page is turned.
    const qint64 leftKey = leftPixmap.cacheKey();
    const qint64 rightKey = rightPixmap.cacheKey();
    if (!duplDifferenceValid || duplDifferenceLeftKey != leftKey || duplDifferenceRightKey != rightKey || duplDifferenceSensitivity != duplSettings.highlightSensitivity || duplDifferenceMaxBoxes != duplSettings.maxBoxes) {
        duplDifference = Compare::Dupl::measureDifference(leftPixmap.toImage(), rightPixmap.toImage(), duplSettings);
        duplDifferenceLeftKey = leftKey;
        duplDifferenceRightKey = rightKey;
        duplDifferenceSensitivity = duplSettings.highlightSensitivity;
        duplDifferenceMaxBoxes = duplSettings.maxBoxes;
        duplDifferenceValid = true;
    }

    // Each pane gets the boxes of its own page: the two scans were cropped differently and
    // stretched to the common square, so one rectangle would land on different artwork in the
    // other pane.
    duplLeftOverlay->setRectangles(duplDifference.leftBoxes, leftPixmap.size(), duplSettings.penThickness);
    duplRightOverlay->setRectangles(duplDifference.rightBoxes, rightPixmap.size(), duplSettings.penThickness);

    const int boxes = duplDifference.leftBoxes.size();
    state(boxes == 0 ? tr("Pair \u00b7 nothing over the threshold")
                     : tr("Pair \u00b7 %n difference(s)", nullptr, boxes));
}

void MainWindowViewer::placeCompareSharedTitle()
{
    if (compareSharedTitle == nullptr || compareSplitter == nullptr || !compareSharedTitle->isVisible())
        return;

    const QRect area(compareSplitter->mapTo(this, QPoint(0, 0)), compareSplitter->size());
    constexpr int margin = 6;
    // titleStyleSheet() pads the label by 8 px on each side; the pill has to leave room for
    // them or the text is clipped.
    constexpr int horizontalPadding = 16;
    const int height = Compare::ComparePaneOverlay::titleRowHeight(
            Compare::ComparePaneOverlay::titleFontPixelSize(this));

    // The text comes first, then the background around it: the title of a same-comic
    // comparison is a small pill over the divider, not a bar across the two pages.
    const int maxTextWidth = qMax(10, area.width() - 2 * margin - horizontalPadding);
    const QString text = compareSharedTitle->fontMetrics().elidedText(
            compareSharedTitleText, Qt::ElideMiddle, maxTextWidth);
    compareSharedTitle->setText(text);

    const int maxWidth = qMax(40, area.width() - 2 * margin);
    const int width = qBound(40, compareSharedTitle->fontMetrics().horizontalAdvance(text) + horizontalPadding, maxWidth);

    // The centre of the pill is the divider, not the middle of the window: the same comic
    // reads as one title over the line that separates the two copies.
    int dividerX = area.left() + compareSplitter->sizes().value(0) + compareSplitter->handleWidth() / 2;
    if (QWidget *handle = compareSplitter->handle(1))
        dividerX = compareSplitter->mapTo(this, handle->geometry().center()).x();

    const int minX = area.left() + margin;
    // area.right() is the last pixel inside the splitter, not one past it.
    const int maxX = qMax(minX, area.right() + 1 - margin - width);
    const int x = qBound(minX, dividerX - width / 2, maxX);

    compareSharedTitle->setGeometry(x, area.top() + margin, width, height);
    compareSharedTitle->raise();
}

void MainWindowViewer::updateCompareActions()
{
    if (ocrCaptureAction != nullptr) {
        ocrCaptureAction->setEnabled(!isComparing() && viewer->numPages() > 0);
    }
    if (ocrNoteAction != nullptr) {
        ocrNoteAction->setEnabled(!isComparing() && viewer->numPages() > 0);
    }
    compareMarkAction->setEnabled(true);
    compareLinkAction->setEnabled(isComparing());
    compareSwapAction->setEnabled(isComparing() && (!currentComicPath.isEmpty() || compareRight.valid()));
    compareExitAction->setEnabled(isComparing());
    showCompareToolsAction->setEnabled(isComparing());

    // The two comics are locked while the panes are open, so every way of opening another one
    // in a new window is refused until the user leaves with Shift+K. Ctrl+Left/Right are the
    // exception: they browse the controlled pane's list.
    if (isComparing()) {
        openPreviousComicInNewWindowAction->setDisabled(true);
        openNextComicInNewWindowAction->setDisabled(true);
        updateCompareNavigationActions();
    }

    // page-edit: the comparison has its own save (the merge), so the key follows
    // the mode like it does in the reader.
    if (markModeAction != nullptr) {
        markModeAction->setEnabled(!isComparing() && !viewer->isOcrMode());
    }
    syncCutModeKeys();
    updatePreviewCutState();
    updateSaveActionState();
}

void MainWindowViewer::sendCompareComic()
{
    if (!compareRight.isClient || compareRightViewer == nullptr || compareRight.comic.file.id.value() == 0)
        return;

    compareRightViewer->updateComic(compareRight.comic);
    compareRight.comic.info.lastTimeOpened = QDateTime::currentSecsSinceEpoch();

    // webtoon: the measurement of the comic and the slice it was on belong to the library
    // record too, so the next single-comic open does not measure the book again.
    if (compareRight.comic.info.id.value() > 0) {
        storeWebtoonState(compareRight.path, compareRight.comic.info.id.value(), compareRightViewer);
    }

    auto *client = new YACReaderLocalClient;
    connect(client, &YACReaderLocalClient::finished, client, &YACReaderLocalClient::deleteLater);

    int retries = 1;
    while (!client->sendComicInfo(compareRight.libraryId, compareRight.comic) && retries != 0)
        retries--;
}

void MainWindowViewer::storeCurrentComicInSiblings()
{
    // The position identifies the comic, not the id: a reading list can hold the same comic
    // twice, and every library has its own comic 1. Comparing the comics updated whichever
    // row happened to match the id, which in a unified list can be a comic of another
    // library.
    if (currentSiblingIndex >= 0 && currentSiblingIndex < siblingComics.size())
        siblingComics[currentSiblingIndex] = currentComicDB;
}

void MainWindowViewer::updatePrevNextActions(bool thereIsPrevious, bool thereIsNext)
{
    // The keys that open another window follow the same direction as the two arrows: in
    // manga mode `<` is the next comic and `>` the previous one, so each key is enabled by
    // the comic on its own side of the screen.
    const bool manga = viewer->getIsMangaMode();
    openPreviousComicInNewWindowAction->setEnabled(manga ? thereIsNext : thereIsPrevious);
    openNextComicInNewWindowAction->setEnabled(manga ? thereIsPrevious : thereIsNext);

    if (thereIsPrevious) {
        if (manga) {
            openComicOnTheRightAction->setDisabled(false);
        } else {
            openComicOnTheLeftAction->setDisabled(false);
        }
    } else {
        if (manga) {
            openComicOnTheRightAction->setDisabled(true);
        } else {
            openComicOnTheLeftAction->setDisabled(true);
        }
    }

    if (thereIsNext) {
        if (manga) {
            openComicOnTheLeftAction->setDisabled(false);
        } else {
            openComicOnTheRightAction->setDisabled(false);
        }
    } else {
        if (manga) {
            openComicOnTheLeftAction->setDisabled(true);
        } else {
            openComicOnTheRightAction->setDisabled(true);
        }
    }

    // A setText() on an unchanged label still asks the menu bar to lay itself
    // out again, which moves the page by a pixel. Only write a new label.
    const auto setActionText = [](QAction *action, const QString &text) {
        if (action->text() != text)
            action->setText(text);
    };
    if (manga) {
        setActionText(openComicOnTheLeftAction, tr("Next Comic"));
        openComicOnTheLeftAction->setToolTip(tr("Open next comic"));
        setActionText(openComicOnTheRightAction, tr("Previous Comic"));
        openComicOnTheRightAction->setToolTip(tr("Open previous comic"));
        setActionText(openPreviousComicInNewWindowAction, tr("Next comic in a new window"));
        openPreviousComicInNewWindowAction->setToolTip(tr("Open next comic in a new window"));
        setActionText(openNextComicInNewWindowAction, tr("Previous comic in a new window"));
        openNextComicInNewWindowAction->setToolTip(tr("Open previous comic in a new window"));
        setActionText(goToPageOnTheLeftAction, tr("&Next"));
        goToPageOnTheLeftAction->setToolTip(tr("Go to next page"));
        setActionText(goToPageOnTheRightAction, tr("&Previous"));
        goToPageOnTheRightAction->setToolTip(tr("Go to previous page"));
    } else {
        setActionText(openComicOnTheLeftAction, tr("Previous Comic"));
        openComicOnTheLeftAction->setToolTip(tr("Open previous comic"));
        setActionText(openComicOnTheRightAction, tr("Next Comic"));
        openComicOnTheRightAction->setToolTip(tr("Open next comic"));
        setActionText(openPreviousComicInNewWindowAction, tr("Previous comic in a new window"));
        openPreviousComicInNewWindowAction->setToolTip(tr("Open previous comic in a new window"));
        setActionText(openNextComicInNewWindowAction, tr("Next comic in a new window"));
        openNextComicInNewWindowAction->setToolTip(tr("Open next comic in a new window"));
        setActionText(goToPageOnTheLeftAction, tr("&Previous"));
        goToPageOnTheLeftAction->setToolTip(tr("Go to previous page"));
        setActionText(goToPageOnTheRightAction, tr("&Next"));
        goToPageOnTheRightAction->setToolTip(tr("Go to next page"));
    }
}

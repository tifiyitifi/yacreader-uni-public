// Window-level tests for the OCR capture mode.
//
// Kept apart from main_window_viewer_test on purpose: that file is where the webtoon and
// comparison work keeps adding cases, and an OCR change that edited the same file would
// merge badly. This suite links the same yacreader_gui object library, so it still drives
// the real MainWindowViewer - same actions, same shortcuts, same theme - offscreen.

#include "appearance_configuration.h"
#include "configuration.h"
#include "main_window_viewer.h"
#include "ocr/ocr_model_manager_dialog.h"
#include "ocr/ocr_models.h"
#include "ocr/ocr_panel.h"
#include "ocr/ocr_save_confirm_dialog.h"
#include "ocr/ocr_save_result_popup.h"
#include "ocr/ocr_selection_overlay.h"
#include "panels/panel_layout_store.h"
#include "shortcuts_manager.h"
#include "theme_manager.h"
#include "theme_repository.h"
#include "viewer.h"
#include "yacreader_global.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSignalSpy>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QToolButton>
#include <QWheelEvent>
#include <QWindow>
#include <QtTest>

#include <algorithm>
#include <cmath>

using namespace YACReader;

namespace {

// The reader keeps its actions as private members; the window is their parent, so the
// shortcut id they carry is enough to reach them.
QAction *actionWithId(QWidget &window, const QString &id)
{
    const auto actions = window.findChildren<QAction *>();
    for (auto *action : actions) {
        if (action->data().toString() == id)
            return action;
    }
    return nullptr;
}

quint32 crc32(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFF;
    for (const auto byte : data) {
        crc ^= static_cast<quint8>(byte);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
        }
    }
    return ~crc;
}

// A ZIP archive with stored (uncompressed) entries, enough for the 7zip backend.
QByteArray storedZip(const QList<QPair<QString, QByteArray>> &entries)
{
    QByteArray archive;
    QByteArray centralDirectory;
    QDataStream out(&archive, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    QDataStream central(&centralDirectory, QIODevice::WriteOnly);
    central.setByteOrder(QDataStream::LittleEndian);

    for (const auto &[name, data] : entries) {
        const auto fileName = name.toUtf8();
        const auto crc = crc32(data);
        const auto offset = static_cast<quint32>(archive.size());

        out << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(0x21)
            << crc << quint32(data.size()) << quint32(data.size()) << quint16(fileName.size()) << quint16(0);
        out.writeRawData(fileName.constData(), fileName.size());
        out.writeRawData(data.constData(), data.size());

        central << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(0x21)
                << crc << quint32(data.size()) << quint32(data.size()) << quint16(fileName.size()) << quint16(0) << quint16(0)
                << quint16(0) << quint16(0) << quint32(0) << offset;
        central.writeRawData(fileName.constData(), fileName.size());
    }

    const auto centralOffset = static_cast<quint32>(archive.size());
    out.writeRawData(centralDirectory.constData(), centralDirectory.size());
    out << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(entries.size()) << quint16(entries.size())
        << quint32(centralDirectory.size()) << centralOffset << quint16(0);

    return archive;
}

// A .cbz of `pages` solid pages of the given size.
QString makeZipComic(const QString &path, int pageWidth, int pageHeight, int pages, const QColor &color)
{
    QList<QPair<QString, QByteArray>> entries;
    for (int i = 1; i <= pages; ++i) {
        QImage image(pageWidth, pageHeight, QImage::Format_RGB32);
        image.fill(color.lighter(100 + i * 3));
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        entries.append({ QStringLiteral("page%1.png").arg(i), data });
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QString();
    file.write(storedZip(entries));
    return path;
}

// A left-button drag over the page, through the same handlers the reader uses.
void dragOnViewer(Viewer *viewer, const QPoint &start, const QPoint &end)
{
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(start),
                      QPointF(viewer->mapToGlobal(start)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    viewer->mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end),
                        QPointF(viewer->mapToGlobal(end)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    viewer->mouseReleaseEvent(&release);
}

} // namespace

class OcrWindowTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();

    void ocrSelectionMapsToSourcePixels();
    void aTurnedPageIsCapturedUpright();
    void ocrSelectionCanBeMovedAndResized();
    void theOverlayDropsItsTextBoxesWithTheSelection();
    void aRecognizedBlockIsOutlinedOnThePage();
    void ocrSelectionSurvivesAPageRedraw();
    void ocrSelectionFollowsThePage();
    void ocrClickDoesNothing();
    void ocrActionOpensAndClosesThePanel();
    void ocrPanelRowsNeverOverlap();
    void theCapturePanelShowsRecognitionProgress();
    void ocrPanelCanBeResizedFromItsCorner();
    void theCaptureWorkspaceKeepsItsPlaceAcrossReaderSizes();
    void theCaptureWorkspaceAdoptsTheOldGeometryOnce();
    void ocrPanelTextSizeFollowsTheButtons();
    void ocrFilenamePreviewCanBeEditedByHand();
    void ocrFilenamePreviewShowsTheWholeName();
    void ocrTextAndFilenameShareAAdjustableHeight();
    void ocrSelectionSavesAPng();
    void aLongNameKeepsTheRecognizedTextWhenSaved();
    void aShrunkSelectionKeepsTheAnswerWithoutTheWorker();
    void ocrSaveOnANewPageRecognizesFirstAndAsks();
    void aLateRecognitionForThePreviousPageIsDropped();
    void ocrSaveConfirmDialogKeyboard();
    void ocrNextComicStartsAFreshSession();
    void aSavedCaptureCardOffersItsFileAndTheWayOut();
    void aSaveCardDismissesOnAnyOtherKeyOrPress();
    void aWindowLevelPressIsNotAPressOutsideTheCard();
    void aSaveCardLeavesCaptureModeOnEnter();
    void aSaveThatLeavesCaptureModeEndsTheWorkspace();
    void aFailedSaveKeepsTheCaptureAndTheCard();
    void theLongNameSettingsAreRemembered();
    void theCapturePanelReloadsSettingsChangedOutsideIt();
    void theCapturePanelSavesOnlyTheSettingChangedInIt();
    void theCaptureFolderPlaceholderNamesTheRealDefaults();
    void ocrPanelDisablesActionsWithoutModels();
    void ocrOpenOutputDirectoryIsRequested();
    void ocrModelManagerListsModels();
    void ocrModelDownloadSmoke();
    void ocrPostProcessingUpdatesFilename();
    void ocrFilenameFollowsTheScriptConversion();
};

void OcrWindowTest::initTestCase()
{
    QVERIFY2(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation).contains("qttest"),
             "the settings are not isolated: refusing to touch the real reader settings");

    // The window shows What's New once per version, and that dialog would take the focus
    // away from the assertions.
    QSettings commonSettings(YACReader::getCommonSettingsFilePath(), QSettings::IniFormat);
    commonSettings.setValue("LAST_VERSION_INSTALLED", VERSION);

    // Shift+S is asserted against its default; a shortcut stored by an earlier run of the
    // suite would otherwise decide the value.
    QSettings readerSettings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    readerSettings.beginGroup("shortcuts");
    readerSettings.remove(OCR_CAPTURE_ACTION_Y);
    readerSettings.endGroup();

    // The reader mode is a saved preference and the suite shares one settings file, so a run
    // that fails while continuous scroll is on leaves it on for this one too. The selection
    // tests assert against the page rectangle of a paged view. Start every run in paged mode.
    readerSettings.remove(QStringLiteral("CONTINUOUS_SCROLL"));

    // A case turns the "leave after saving" switch on and writes it back; start every run
    // from the documented default of a card after each save.
    readerSettings.remove(QStringLiteral("ocr/exitAfterSave"));
    readerSettings.sync();

    auto *appearanceConfig = new AppearanceConfiguration(
            YACReader::getCommonSettingsFilePath(),
            YACReader::getSettingsPath() + "/YACReader.ini", qApp);
    auto *themeRepo = new ThemeRepository(
            ":/themes", YACReader::getSettingsPath() + "/themes/user", "YACReader", minimumThemeVersion);
    ThemeManager::instance().initialize(appearanceConfig, themeRepo);
}

void OcrWindowTest::init()
{
    // The shared panel store reads the configuration's settings, and a window
    // deletes the settings file it loaded when it is destroyed. Hand the
    // configuration a file that outlives every slot first, so a panel built
    // without a window (the workspace tests) still has somewhere to read.
    static QSettings configurationSettings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    Configuration::getConfiguration().load(&configurationSettings);
}

void OcrWindowTest::ocrSelectionMapsToSourcePixels()
{
    QTemporaryDir dir;
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(800, 600);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    viewer->setOcrMode(true);
    QVERIFY(viewer->isOcrMode());

    // Drag the middle half of the page: the source page is 200x200, so the
    // crop has to come back at roughly 100x100 source pixels regardless of the
    // zoom/fit factor on screen.
    const QRect page = viewer->visiblePageRect();
    const QPoint start(page.x() + page.width() / 4, page.y() + page.height() / 4);
    const QPoint end(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4);

    // Call the handlers directly: the window-system path used by
    // QTest::mousePress does not reach the scroll area's override offscreen
    // (the page label is the hit target there), while these handlers are the
    // ones the real reader calls.
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(start),
                      QPointF(viewer->mapToGlobal(start)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    viewer->mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end),
                        QPointF(viewer->mapToGlobal(end)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    viewer->mouseReleaseEvent(&release);

    QVERIFY(!viewer->ocrSelection().isEmpty());
    QCOMPARE(viewer->ocrSelectionPages(), QList<int> { 0 });

    const QImage crop = viewer->ocrSelectionImage();
    QVERIFY(!crop.isNull());
    QVERIFY(std::abs(crop.width() - 100) <= 2);
    QVERIFY(std::abs(crop.height() - 100) <= 2);

    // Zooming stays available, and the rectangle travels with the page: it is
    // stored as a fraction of the page, so the same text stays framed at any
    // zoom instead of being dropped.
    const QRect beforeZoom = viewer->ocrSelection();
    viewer->increaseZoomFactor();
    QVERIFY(viewer->isOcrMode());
    QVERIFY(!viewer->ocrSelection().isEmpty());
    // The preview resizes the page at once; the rectangle is carried to the new
    // geometry when the final render runs, one event-loop turn later.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->ocrSelection() != beforeZoom, 5000);
    const QImage zoomedCrop = viewer->ocrSelectionImage();
    QVERIFY(!zoomedCrop.isNull());
    QVERIFY(std::abs(zoomedCrop.width() - 100) <= 2);
    QVERIFY(std::abs(zoomedCrop.height() - 100) <= 2);

    // Escape drops the rectangle first and leaves the mode on the next press.
    viewer->mousePressEvent(&press);
    viewer->mouseReleaseEvent(&release);
    QVERIFY(!viewer->ocrSelection().isEmpty());
    window.onEscapePressed();
    QVERIFY(viewer->isOcrMode());
    QVERIFY(viewer->ocrSelection().isEmpty());
    window.onEscapePressed();
    QVERIFY(!viewer->isOcrMode());
}

void OcrWindowTest::aTurnedPageIsCapturedUpright()
{
    // Given a page manga turned sideways on screen,
    // When the reader captures a rectangle,
    // Then the saved crop is cut from the upright page, not the screen image.
    QTemporaryDir dir;
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("turned.cbz")), 200, 400, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(800, 600);
    window.show();
    QApplication::setActiveWindow(&window);
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    viewer->togglePageRotation();
    QTRY_VERIFY(viewer->isCurrentPageRotated());
    viewer->setOcrMode(true);
    QVERIFY(viewer->isOcrMode());
    // The orientation is locked while the capture owns the pointer.
    const quint8 transformBefore = viewer->pageTransforms().value(0);
    viewer->togglePageRotation();
    QCOMPARE(viewer->pageTransforms().value(0), transformBefore);

    const QRect page = viewer->visiblePageRect();
    const QPoint start(page.x() + page.width() / 4, page.y() + page.height() / 4);
    const QPoint end(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4);
    dragOnViewer(viewer, start, end);

    const QImage crop = viewer->ocrSelectionImage();
    QVERIFY(!crop.isNull());
    // The screen page is the 200x400 drawing turned by 90 degrees; the upright
    // crop therefore has to be taller than it is wide.
    QVERIFY(crop.height() > crop.width() * 3 / 2);
    viewer->setOcrMode(false);
}

void OcrWindowTest::ocrSelectionCanBeMovedAndResized()
{
    QTemporaryDir dir;
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-move.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(800, 600);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    // No Controller here: the bare viewer emits the finish signal without
    // starting a recognition, which keeps the geometry assertions quiet.
    viewer->setOcrMode(true);
    QVERIFY(viewer->isOcrMode());

    const QRect page = viewer->visiblePageRect();
    const auto send = [viewer](QEvent::Type type, const QPoint &pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent event(type, QPointF(pos), QPointF(viewer->mapToGlobal(pos)), button, buttons, Qt::NoModifier);
        if (type == QEvent::MouseButtonPress) {
            viewer->mousePressEvent(&event);
        } else {
            viewer->mouseReleaseEvent(&event);
        }
    };

    const QPoint start(page.x() + page.width() / 4, page.y() + page.height() / 4);
    const QPoint end(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4);
    send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);

    const QRect selected = viewer->ocrSelection();
    QVERIFY(!selected.isEmpty());
    QVERIFY(selected.width() > 100 && selected.height() > 100);

    QSignalSpy finished(viewer, &Viewer::ocrSelectionFinished);

    // Dragging from the inside moves the rectangle without changing its size.
    const QPoint inside = selected.center();
    send(QEvent::MouseButtonPress, inside, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, inside + QPoint(10, 10), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(viewer->ocrSelection(), selected.translated(10, 10));
    QCOMPARE(finished.count(), 1);

    // Dragging the bottom-right handle grows it and keeps the opposite corner.
    const QRect beforeResize = viewer->ocrSelection();
    const QPoint corner = beforeResize.bottomRight();
    send(QEvent::MouseButtonPress, corner, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, corner + QPoint(20, 20), Qt::LeftButton, Qt::NoButton);

    const QRect resized = viewer->ocrSelection();
    QCOMPARE(resized.topLeft(), beforeResize.topLeft());
    QCOMPARE(resized.width(), beforeResize.width() + 20);
    QCOMPARE(resized.height(), beforeResize.height() + 20);
    QCOMPARE(finished.count(), 2);

    // A plain click inside the rectangle is not an edit and does not ask for a
    // new recognition.
    send(QEvent::MouseButtonPress, resized.center(), Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, resized.center(), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(viewer->ocrSelection(), resized);
    QCOMPARE(finished.count(), 2);

    // Hovering reports the handle under the pointer.
    QCOMPARE(viewer->ocrCursorAt(resized.bottomRight()).shape(), Qt::SizeFDiagCursor);
    QCOMPARE(viewer->ocrCursorAt(resized.center()).shape(), Qt::SizeAllCursor);
    QCOMPARE(viewer->ocrCursorAt(page.topLeft()).shape(), Qt::CrossCursor);
}

void OcrWindowTest::theOverlayDropsItsTextBoxesWithTheSelection()
{
    Ocr::SelectionOverlay overlay;
    overlay.setSelection(QRect(10, 10, 100, 100));
    overlay.setTextBoxes({ QRect(20, 20, 30, 10), QRect(20, 40, 40, 10) });
    QCOMPARE(overlay.textBoxes().size(), 2);

    // A remap keeps the lines: they describe the same page area.
    overlay.setSelection(QRect(15, 15, 110, 110));
    QCOMPARE(overlay.textBoxes().size(), 2);

    // An empty selection has no lines to outline, and neither has a cleared one.
    overlay.setSelection(QRect());
    QVERIFY(overlay.textBoxes().isEmpty());
    overlay.setSelection(QRect(10, 10, 100, 100));
    overlay.setTextBoxes({ QRect(20, 20, 30, 10) });
    overlay.clearSelection();
    QVERIFY(overlay.textBoxes().isEmpty());
}

void OcrWindowTest::aRecognizedBlockIsOutlinedOnThePage()
{
    QTemporaryDir dir;
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-outline.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    // The bare viewer: outlining is geometry, no worker is needed. Its answer
    // arrives from the real controller, but the mapping is the same.
    viewer->setOcrMode(true);
    const QRect page = viewer->visiblePageRect();
    dragOnViewer(viewer, QPoint(page.x() + page.width() / 4, page.y() + page.height() / 4),
                 QPoint(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4));
    const QRect selection = viewer->ocrSelection();
    QVERIFY(!selection.isEmpty());

    Ocr::CropMapping mapping;
    mapping.displayedCrop = viewer->ocrSelectionSourceRect();
    mapping.cropSize = viewer->ocrSelectionImage().size();
    mapping.display = viewer->ocrDisplayTransform();
    QVERIFY(mapping.isValid());

    Ocr::Block block;
    block.box = { QPointF(10, 10), QPointF(70, 10), QPointF(70, 30), QPointF(10, 30) };
    block.text = QStringLiteral("a line");
    viewer->setOcrRecognizedBlocks({ block }, mapping);

    auto *overlay = viewer->findChild<Ocr::SelectionOverlay *>();
    QVERIFY(overlay != nullptr);
    QCOMPARE(overlay->textBoxes().size(), 1);
    QVERIFY(overlay->textBoxes().first().intersects(selection));

    // Adjusting the rectangle drops lines that described the old one.
    QSignalSpy finished(viewer, &Viewer::ocrSelectionFinished);
    const QPoint corner = selection.bottomRight();
    dragOnViewer(viewer, corner, corner - QPoint(20, 20));
    QCOMPARE(finished.count(), 1);
    QVERIFY(overlay->textBoxes().isEmpty());

    viewer->setOcrMode(false);
}

void OcrWindowTest::ocrSelectionSurvivesAPageRedraw()
{
    QTemporaryDir dir;
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-redraw.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(800, 600);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    viewer->setOcrMode(true);
    QVERIFY(viewer->isOcrMode());

    const QRect page = viewer->visiblePageRect();
    const QPoint start(page.x() + page.width() / 4, page.y() + page.height() / 4);
    const QPoint end(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(start),
                      QPointF(viewer->mapToGlobal(start)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    viewer->mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end),
                        QPointF(viewer->mapToGlobal(end)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    viewer->mouseReleaseEvent(&release);

    const QRect selected = viewer->ocrSelection();
    QVERIFY(!selected.isEmpty());

    // The background spread analysis and the webtoon slicing redraw the page on
    // screen by calling updatePage(), which ends in updateContentSize(). That used
    // to drop the rectangle a moment after it was drawn, which made a capture on a
    // long webtoon impossible.
    viewer->updatePage();
    QCOMPARE(viewer->ocrSelection(), selected);
    viewer->updateContentSize();
    QCOMPARE(viewer->ocrSelection(), selected);
    QCOMPARE(viewer->ocrSelectionPages(), QList<int> { 0 });
    QVERIFY(!viewer->ocrSelectionImage().isNull());

    // The rectangle belongs to the page, not to the window: a resize carries it
    // along instead of dropping it.
    const QRect beforeResize = viewer->ocrSelection();
    window.resize(window.width() + 60, window.height() + 60);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->ocrSelection().isEmpty(), 5000);
    QVERIFY(viewer->isOcrMode());
    QVERIFY(viewer->ocrSelection() != beforeResize);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->ocrSelectionImage().isNull(), 5000);
    const QImage resizedCrop = viewer->ocrSelectionImage();
    QVERIFY(std::abs(resizedCrop.width() - 100) <= 2);
    QVERIFY(std::abs(resizedCrop.height() - 100) <= 2);
}

void OcrWindowTest::ocrSelectionFollowsThePage()
{
    QTemporaryDir dir;
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-turn.cbz")), 200, 200, 3, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(800, 600);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    viewer->setOcrMode(true);
    const QRect page = viewer->visiblePageRect();
    dragOnViewer(viewer, QPoint(page.x() + page.width() / 4, page.y() + page.height() / 4),
                 QPoint(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4));
    QVERIFY(!viewer->ocrSelection().isEmpty());
    QCOMPARE(viewer->ocrSelectionPages(), QList<int> { 0 });

    // The rectangle is stored as a fraction of the page, so a page turn keeps the
    // same part of the page framed instead of dropping it: this is what makes a
    // page-by-page capture run possible.
    viewer->next();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->ocrSelectionPages(), QList<int> { 1 }, 5000);
    QVERIFY(!viewer->ocrSelection().isEmpty());

    const QImage crop = viewer->ocrSelectionImage();
    QVERIFY(!crop.isNull());
    QVERIFY(std::abs(crop.width() - 100) <= 2);
    QVERIFY(std::abs(crop.height() - 100) <= 2);

    // And it keeps following on the way back.
    viewer->prev();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->ocrSelectionPages(), QList<int> { 0 }, 5000);
    QVERIFY(!viewer->ocrSelection().isEmpty());
}

void OcrWindowTest::ocrClickDoesNothing()
{
    QTemporaryDir dir;
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-click.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(800, 600);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    viewer->setOcrMode(true);
    const QRect page = viewer->visiblePageRect();
    dragOnViewer(viewer, QPoint(page.x() + page.width() / 4, page.y() + page.height() / 4),
                 QPoint(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4));
    const QRect selected = viewer->ocrSelection();
    QVERIFY(!selected.isEmpty());

    // A click is not a drag: it neither starts a new rectangle nor drops the one
    // on screen, so a stray click cannot empty the panel.
    const QPoint outside(page.x() + 5, page.y() + 5);
    QVERIFY(!selected.contains(outside));
    dragOnViewer(viewer, outside, outside);
    QCOMPARE(viewer->ocrSelection(), selected);

    // The same inside the rectangle: a click is not a move either.
    dragOnViewer(viewer, selected.center(), selected.center());
    QCOMPARE(viewer->ocrSelection(), selected);
}

void OcrWindowTest::ocrSaveConfirmDialogKeyboard()
{
    QWidget host;
    host.resize(800, 600);
    host.show();

    Ocr::SaveConfirmDialog dialog(QStringLiteral("Save as: C:/tmp/a.png?"), QStringLiteral("Save"), &host);
    dialog.show();
    QApplication::setActiveWindow(&dialog);
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    auto *confirm = dialog.confirmButton();
    auto *cancel = dialog.cancelButton();
    QVERIFY(confirm != nullptr);
    QVERIFY(cancel != nullptr);

    // The confirm button owns the focus, so saving twice in a row works without
    // touching the mouse.
    QVERIFY(confirm->hasFocus());

    // The arrows move the focus between the two buttons.
    QTest::keyClick(&dialog, Qt::Key_Left);
    QVERIFY(cancel->hasFocus());
    QTest::keyClick(&dialog, Qt::Key_Right);
    QVERIFY(confirm->hasFocus());

    // Enter runs the focused button, not always the confirm one.
    QTest::keyClick(&dialog, Qt::Key_Left);
    QVERIFY(cancel->hasFocus());
    QTest::keyClick(&dialog, Qt::Key_Return);
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Rejected));

    // Ctrl+S is the save shortcut: it confirms.
    Ocr::SaveConfirmDialog second(QStringLiteral("Save as: C:/tmp/b.png?"), QStringLiteral("Save"), &host);
    second.show();
    QApplication::setActiveWindow(&second);
    QVERIFY(QTest::qWaitForWindowExposed(&second));
    QTest::keyClick(&second, Qt::Key_S, Qt::ControlModifier);
    QCOMPARE(second.result(), static_cast<int>(QDialog::Accepted));
}

void OcrWindowTest::ocrNextComicStartsAFreshSession()
{
    QTemporaryDir dir;
    const QString first = makeZipComic(dir.filePath(QStringLiteral("ocr-one.cbz")), 200, 200, 1, Qt::white);
    const QString second = makeZipComic(dir.filePath(QStringLiteral("ocr-two.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(first);
    QTRY_VERIFY_WITH_TIMEOUT(!loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());
    auto *panel = window.findChild<QWidget *>(QStringLiteral("ocrPanel"));
    QVERIFY(panel != nullptr);

    const QRect page = viewer->visiblePageRect();
    dragOnViewer(viewer, QPoint(page.x() + page.width() / 4, page.y() + page.height() / 4),
                 QPoint(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4));
    QVERIFY(!viewer->ocrSelection().isEmpty());

    // Another comic: capture mode stays on - that is the page-by-page run - but
    // the rectangle, the text and the last saved name belonged to the old one.
    auto *textEdit = panel->findChild<QPlainTextEdit *>(QStringLiteral("ocrTextEdit"));
    QVERIFY(textEdit != nullptr);
    loaded.clear();
    window.openComicFromPath(second);
    QTRY_VERIFY_WITH_TIMEOUT(!loaded.isEmpty(), 15000);

    QVERIFY(viewer->isOcrMode());
    QVERIFY(viewer->ocrSelection().isEmpty());
    QVERIFY(textEdit->toPlainText().isEmpty());
    QVERIFY(panel->isVisible());
}

void OcrWindowTest::ocrActionOpensAndClosesThePanel()
{
    QTemporaryDir dir;
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-panel.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(action != nullptr);
    QCOMPARE(action->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_S));
    QVERIFY(std::find(viewer->actions().cbegin(), viewer->actions().cend(), action) != viewer->actions().cend());

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QVERIFY(action->isEnabled());

    action->trigger();
    QVERIFY(viewer->isOcrMode());
    auto *panel = window.findChild<QWidget *>(QStringLiteral("ocrPanel"));
    QVERIFY(panel != nullptr);
    QVERIFY(panel->isVisible());

    // The panel spells out which inputs capture mode has taken over, and what to
    // do to use the old ones again.
    auto *notes = panel->findChild<QLabel *>(QStringLiteral("ocrCaptureNotes"));
    QVERIFY(notes != nullptr);
    QVERIFY(!notes->text().isEmpty());
    QVERIFY(notes->text().contains(QStringLiteral("Ctrl+S")));
    QVERIFY(notes->text().contains(QStringLiteral("Leave capture mode")));

    // The same action toggles the mode off; closing the panel also leaves it.
    action->trigger();
    QVERIFY(!viewer->isOcrMode());
    QVERIFY(!panel->isVisible());
}

void OcrWindowTest::ocrPanelRowsNeverOverlap()
{
    QWidget host;
    host.resize(1200, 1000);
    host.show();

    Ocr::Panel panel(&host);
    panel.show();

    // Every row that can grow is filled: the note, a name long enough to wrap,
    // and the saved line. This is the content the reported screenshot showed
    // overlapping the recognized text.
    panel.setCaptureNotes(QStringLiteral(
            "Left drag: used to move the page. Now it draws the rectangle, and a click does nothing.\n"
            "Ctrl+S saves the capture. Esc drops the rectangle first, then leaves the mode (it used to close the reader).\n"
            "Still available: page turns, wheel, side buttons, go-to window, Ctrl+wheel zoom. Leave capture mode (Shift+S) to use the old action."));
    const QString longName = QString(80, QLatin1Char('x')) + QStringLiteral(".png");
    panel.setFilenamePreview(longName, QStringLiteral("C:/tmp/") + longName, true);
    panel.setLastSavedPath(QStringLiteral("C:/tmp/previous-capture-with-a-long-name.png"));

    auto *text = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrTextEdit"));
    auto *name = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    auto *templateEdit = panel.findChild<QLineEdit *>(QStringLiteral("ocrTemplateEdit"));
    auto *notes = panel.findChild<QLabel *>(QStringLiteral("ocrCaptureNotes"));
    auto *status = panel.findChild<QLabel *>(QStringLiteral("ocrStatus"));
    auto *lastSaved = panel.findChild<QLabel *>(QStringLiteral("ocrLastSaved"));
    QVERIFY(text != nullptr);
    QVERIFY(name != nullptr);
    QVERIFY(templateEdit != nullptr);
    QVERIFY(notes != nullptr);
    QVERIFY(status != nullptr);
    QVERIFY(lastSaved != nullptr);
    QVERIFY(!lastSaved->isHidden());

    QPushButton *save = nullptr;
    for (auto *button : panel.findChildren<QPushButton *>()) {
        if (button->text().contains(QStringLiteral("Save PNG"))) {
            save = button;
            break;
        }
    }
    QVERIFY(save != nullptr);

    const auto verifyRows = [&] {
        QApplication::processEvents();
        // geometry() is in the immediate parent's coordinates, and the text and
        // the filename now sit in splitter panes while the rest sits in the
        // panel - compare the rows in the panel's coordinates instead.
        const auto inPanel = [&](QWidget *widget) {
            return QRect(widget->mapTo(&panel, QPoint(0, 0)), widget->size());
        };
        QVERIFY(!inPanel(text).intersects(inPanel(name)));
        QVERIFY(!inPanel(templateEdit).intersects(inPanel(name)));
        QVERIFY(inPanel(templateEdit).top() < inPanel(name).top());
        QVERIFY(!inPanel(text).intersects(inPanel(notes)));
        QVERIFY(!inPanel(name).intersects(inPanel(notes)));
        QVERIFY(!inPanel(lastSaved).intersects(inPanel(notes)));
        QVERIFY(!inPanel(notes).intersects(inPanel(status)));
        QVERIFY(panel.rect().contains(inPanel(save)));
        QVERIFY(text->height() >= text->minimumHeight());
        QVERIFY(name->height() >= name->minimumHeight());
    };

    // The geometry the old build stored (440x600) is where the rows overlapped.
    panel.resize(400, 520);
    verifyRows();

    // And at the size the panel picks for itself.
    panel.resize(panel.sizeHint());
    verifyRows();

    // A size below the content minimum is refused, not laid out on top of itself.
    panel.resize(200, 200);
    verifyRows();
}

void OcrWindowTest::theCapturePanelShowsRecognitionProgress()
{
    Ocr::Panel panel;
    auto *bar = panel.findChild<QProgressBar *>(QStringLiteral("ocrProgress"));
    QVERIFY(bar != nullptr);
    QVERIFY(bar->isHidden());

    // Given a recognition with several tiles,
    // When the controller reports two of five,
    // Then the thin bar is visible and shows that share; an empty or one-tile
    // request becomes the indeterminate range instead.
    panel.setBusy(true, QStringLiteral("Recognizing..."));
    QVERIFY(!bar->isHidden());
    panel.setProgress(2, 5);
    QCOMPARE(bar->minimum(), 0);
    QCOMPARE(bar->maximum(), 5);
    QCOMPARE(bar->value(), 2);

    panel.setProgress(0, 1);
    QCOMPARE(bar->minimum(), 0);
    QCOMPARE(bar->maximum(), 0);

    panel.setBusy(false);
    QVERIFY(bar->isHidden());
}

void OcrWindowTest::ocrPanelCanBeResizedFromItsCorner()
{
    QWidget host;
    host.resize(1400, 1200);
    host.show();

    Ocr::Panel panel(&host);
    panel.show();
    QApplication::processEvents();

    auto *corner = panel.findChild<QWidget *>(QStringLiteral("floatingPanelGrip"));
    QVERIFY(corner != nullptr);

    panel.resize(QSize(420, 600).expandedTo(panel.minimumSize()));
    QApplication::processEvents();
    const QSize start = panel.size();

    const auto dragCorner = [&](const QPoint &delta) {
        const QPoint local = corner->rect().center();
        const QPoint global = corner->mapToGlobal(local);
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(local), QPointF(global),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(corner, &press);
        QMouseEvent move(QEvent::MouseMove, QPointF(local), QPointF(global + delta),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(corner, &move);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(local), QPointF(global + delta),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(corner, &release);
    };

    // The corner resizes the panel itself; a QSizeGrip would have resized the
    // reader window instead and left the panel untouched.
    dragCorner(QPoint(60, 40));
    QCOMPARE(panel.size(), start + QSize(60, 40));

    // Dragging back stops at the content minimum, where the rows still fit.
    dragCorner(QPoint(-500, -500));
    QCOMPARE(panel.size(), panel.minimumSize());
}

void OcrWindowTest::theCaptureWorkspaceKeepsItsPlaceAcrossReaderSizes()
{
    QSettings *settings = Configuration::getConfiguration().getSettings();
    QVERIFY(settings != nullptr);
    settings->remove(QStringLiteral("ocr/panelGeometry"));
    settings->remove(QStringLiteral("ocr/panelGeometryMigrated"));
    YACReader::Panels::PanelLayoutStore::shared().reset();

    QWidget host;
    host.resize(2000, 1600);
    host.show();

    Ocr::Panel panel(&host);
    panel.applyPositionFraction(QPointF(0.5, 0.2));
    panel.show();
    QApplication::processEvents();
    QCOMPARE(panel.pos(), QPoint(1000, 320));
    const QSize sizeBefore = panel.size();

    // The place is a share of the reader, so a window of another size puts the
    // workspace in the same relative spot instead of freezing a pixel corner.
    host.resize(1600, 1200);
    QApplication::processEvents();
    QCOMPARE(host.size(), QSize(1600, 1200));
    QCOMPARE(panel.size(), sizeBefore);
    QCOMPARE(panel.pos(), QPoint(800, 240));
    QCOMPARE(panel.positionFraction(), QPointF(0.5, 0.2));
}

void OcrWindowTest::theCaptureWorkspaceAdoptsTheOldGeometryOnce()
{
    QSettings *settings = Configuration::getConfiguration().getSettings();
    QVERIFY(settings != nullptr);
    settings->remove(QStringLiteral("ocr/panelGeometryMigrated"));
    YACReader::Panels::PanelLayoutStore::shared().reset();

    QWidget host;
    host.resize(1200, 1000);
    host.show();

    // The old reader stored a rectangle of the reader in pixels. The first
    // opening turns its place into a share of the reader and keeps its size.
    settings->setValue(QStringLiteral("ocr/panelGeometry"), QRect(300, 120, 420, 600));
    settings->sync();

    Ocr::Panel panel(&host);
    panel.show();
    QApplication::processEvents();

    auto &store = YACReader::Panels::PanelLayoutStore::shared();
    QVERIFY(store.hasPosition(QStringLiteral("ocr.panel")));
    QCOMPARE(store.positionFraction(QStringLiteral("ocr.panel")), QPointF(0.25, 0.12));
    QVERIFY(store.hasSize(QStringLiteral("ocr.panel")));
    QCOMPARE(store.size(QStringLiteral("ocr.panel")), QSize(420, 600));

    // The old key never wins again: changing it leaves the adopted place alone.
    settings->setValue(QStringLiteral("ocr/panelGeometry"), QRect(900, 700, 300, 400));
    settings->sync();

    Ocr::Panel again(&host);
    QCOMPARE(again.positionFraction(), QPointF(0.25, 0.12));
    QCOMPARE(again.size(), QSize(420, 600));
}

void OcrWindowTest::ocrPanelTextSizeFollowsTheButtons()
{
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.remove(QStringLiteral("ocr/textFontSize"));

    Ocr::Panel panel;
    auto *text = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrTextEdit"));
    auto *name = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    auto *smaller = panel.findChild<QToolButton *>(QStringLiteral("ocrFontSmaller"));
    auto *larger = panel.findChild<QToolButton *>(QStringLiteral("ocrFontLarger"));
    QVERIFY(text != nullptr);
    QVERIFY(name != nullptr);
    QVERIFY(smaller != nullptr);
    QVERIFY(larger != nullptr);

    const int initial = text->font().pointSize();
    QVERIFY(initial > 0);
    QCOMPARE(name->font().pointSize(), initial);

    // The filename preview follows the recognized text, and the choice survives
    // a restart through the settings file.
    larger->click();
    larger->click();
    QCOMPARE(text->font().pointSize(), initial + 2);
    QCOMPARE(name->font().pointSize(), initial + 2);
    QCOMPARE(settings.value(QStringLiteral("ocr/textFontSize")).toInt(), initial + 2);

    smaller->click();
    smaller->click();
    QCOMPARE(text->font().pointSize(), initial);
    QCOMPARE(settings.value(QStringLiteral("ocr/textFontSize")).toInt(), initial);

    settings.remove(QStringLiteral("ocr/textFontSize"));
}

void OcrWindowTest::ocrFilenamePreviewCanBeEditedByHand()
{
    Ocr::Panel panel;
    panel.setModelsAvailable(true);
    panel.show();
    QApplication::processEvents();

    auto *name = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    auto *reset = panel.findChild<QToolButton *>(QStringLiteral("ocrFilenameReset"));
    QVERIFY(name != nullptr);
    QVERIFY(reset != nullptr);

    // The buttons spell out what they do, and the save button carries the
    // shortcut the user currently has - by default Ctrl+S.
    QPushButton *saveButton = nullptr;
    QPushButton *copyButton = nullptr;
    for (auto *button : panel.findChildren<QPushButton *>()) {
        if (button->text().contains(QStringLiteral("Save PNG")))
            saveButton = button;
        if (button->text().contains(QStringLiteral("Copy OCR text")))
            copyButton = button;
    }
    QVERIFY(saveButton != nullptr);
    QVERIFY(copyButton != nullptr);
    QVERIFY(saveButton->text().contains(QStringLiteral("Ctrl+S")));
    QVERIFY(copyButton->text().contains(QStringLiteral("OCR")));

    // The save button follows the shortcut setting, not a hard-coded key:
    // change the stored binding and refresh, and the button rewrites.
    {
        QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
        settings.beginGroup(QStringLiteral("shortcuts"));
        settings.setValue(QStringLiteral(SAVE_ACTION_Y), QStringLiteral("Ctrl+Shift+S"));
        settings.endGroup();
        settings.sync();

        panel.refreshSaveButtonText();
        QVERIFY(saveButton->text().contains(QStringLiteral("Ctrl+Shift+S")));
        QVERIFY(!saveButton->text().contains(QStringLiteral("(Ctrl+S)")));

        settings.beginGroup(QStringLiteral("shortcuts"));
        settings.remove(QStringLiteral(SAVE_ACTION_Y));
        settings.endGroup();
        settings.sync();
        panel.refreshSaveButtonText();
        QVERIFY(saveButton->text().contains(QStringLiteral("Ctrl+S")));
    }

    panel.setFilenamePreview(QStringLiteral("template.png"), QStringLiteral("C:/tmp/template.png"), true);
    // The preview is the stem: the .png the save adds stays in the tooltip.
    QCOMPARE(name->toPlainText(), QStringLiteral("template"));
    QCOMPARE(name->toolTip(), QStringLiteral("C:/tmp/template.png"));
    QVERIFY(!panel.hasFilenameOverride());
    QVERIFY(!reset->isEnabled());

    // Refreshing the template name is not an edit by the user: it must not put
    // the field into override mode, which would freeze the name for good.
    panel.setFilenamePreview(QStringLiteral("template_2.png"), QStringLiteral("C:/tmp/template_2.png"), true);
    QVERIFY(!panel.hasFilenameOverride());
    QCOMPARE(name->toPlainText(), QStringLiteral("template_2"));
    QVERIFY(!reset->isEnabled());

    QSignalSpy edited(&panel, &Ocr::Panel::filenameEdited);
    QSignalSpy finished(&panel, &Ocr::Panel::filenameEditFinished);
    QSignalSpy cleared(&panel, &Ocr::Panel::filenameOverrideCleared);

    name->selectAll();
    QTest::keyClicks(name, QStringLiteral("hand-made"));
    QVERIFY(panel.hasFilenameOverride());
    QCOMPARE(panel.manualFileName(), QStringLiteral("hand-made"));
    QVERIFY(edited.count() > 0);
    QVERIFY(reset->isEnabled());

    // A template update while the field is being edited must not replace the
    // text: that is the whole point of the override. Only the path in the
    // tooltip follows what the save would really write.
    panel.setFilenamePreview(QStringLiteral("other.png"), QStringLiteral("C:/tmp/other.png"), true);
    QCOMPARE(name->toPlainText(), QStringLiteral("hand-made"));
    QCOMPARE(name->toolTip(), QStringLiteral("C:/tmp/other.png"));

    // Enter ends the edit (and never starts a second line); losing focus would
    // do the same, but a hidden or offscreen panel may not own the focus.
    QTest::keyClick(name, Qt::Key_Return);
    QVERIFY(finished.count() > 0);
    QVERIFY(!name->toPlainText().contains(QLatin1Char('\n')));

    // A line break that arrives some other way (a paste) is flattened too: the
    // field shows exactly the single-line name that will be saved.
    QTextCursor cursor = name->textCursor();
    cursor.insertText(QStringLiteral("a\nb"));
    QVERIFY(!name->toPlainText().contains(QLatin1Char('\n')));
    QCOMPARE(panel.manualFileName(), name->toPlainText());

    reset->click();
    QVERIFY(!panel.hasFilenameOverride());
    QVERIFY(cleared.count() > 0);
}

void OcrWindowTest::ocrFilenamePreviewShowsTheWholeName()
{
    QWidget host;
    host.resize(1200, 900);
    host.show();

    Ocr::Panel panel(&host);
    panel.resize(420, 700);
    panel.show();
    QApplication::processEvents();

    auto *name = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    auto *splitter = panel.findChild<QSplitter *>(QStringLiteral("ocrSplit"));
    QVERIFY(name != nullptr);
    QVERIFY(splitter != nullptr);
    QVERIFY(name->lineWrapMode() == QPlainTextEdit::WidgetWidth);

    // Give the filename a generous share, as a drag of the handles would: the
    // field no longer grows itself, the splitter decides how tall it is.
    QApplication::processEvents();
    const int totalHeight = splitter->height();
    QVERIFY(totalHeight > name->minimumHeight() + 60);
    splitter->setSizes({ totalHeight / 4, totalHeight / 2, totalHeight / 4 });
    QApplication::processEvents();

    // Long enough to need several rows at the panel's width.
    const QString longName = QStringLiteral("示例漫画_p012_") + QString(70, QLatin1Char('x')) + QStringLiteral(".png");
    panel.setFilenamePreview(longName, QStringLiteral("C:/tmp/") + longName, true);
    QApplication::processEvents();

    // The whole stem is in the field, not elided to its tail, and the field is
    // taller than one row. The extension stays in the tooltip.
    QCOMPARE(name->toPlainText(), longName.left(longName.size() - 4));
    QCOMPARE(name->toolTip(), QStringLiteral("C:/tmp/") + longName);
    const int lineHeight = name->fontMetrics().lineSpacing();
    QVERIFY(name->height() >= lineHeight * 2);
    QVERIFY(name->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff);

    // Clicking a row other than the first puts the caret there: any part of the
    // name can start an edit, which a single-line field could not offer.
    const QPoint secondRow(4, lineHeight * 3 / 2);
    QTest::mouseClick(name->viewport(), Qt::LeftButton, Qt::NoModifier, secondRow);
    QVERIFY(name->isVisible());
    QVERIFY(name->textCursor().position() > 0);
    QVERIFY(name->cursorRect().top() > lineHeight / 2);
    QCOMPARE(name->textCursor().selectedText(), QString());

    // A longer name does not make the field taller: the pane keeps the height
    // the user gave it, and the overflow scrolls instead of covering the panel.
    const int givenHeight = name->height();
    const QString veryLongName = QString(400, QLatin1Char('y')) + QStringLiteral(".png");
    panel.setFilenamePreview(veryLongName, QStringLiteral("C:/tmp/") + veryLongName, true);
    QApplication::processEvents();
    QCOMPARE(name->height(), givenHeight);
}

void OcrWindowTest::ocrTextAndFilenameShareAAdjustableHeight()
{
    QWidget host;
    host.resize(1200, 900);
    host.show();

    Ocr::Panel panel(&host);
    panel.resize(420, 700);
    panel.show();
    QApplication::processEvents();

    auto *text = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrTextEdit"));
    auto *name = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    auto *templateEdit = panel.findChild<QLineEdit *>(QStringLiteral("ocrTemplateEdit"));
    auto *splitter = panel.findChild<QSplitter *>(QStringLiteral("ocrSplit"));
    QVERIFY(text != nullptr);
    QVERIFY(name != nullptr);
    QVERIFY(templateEdit != nullptr);
    QVERIFY(splitter != nullptr);
    QCOMPARE(splitter->count(), 3);
    QVERIFY(!splitter->isCollapsible(0));
    QVERIFY(!splitter->isCollapsible(1));
    QVERIFY(!splitter->isCollapsible(2));

    // The pattern sits above the name it renders, both in the middle pane.
    const auto inPanel = [&](QWidget *widget) {
        return QRect(widget->mapTo(&panel, QPoint(0, 0)), widget->size());
    };
    QVERIFY(inPanel(text).bottom() <= inPanel(templateEdit).top() + 1);
    QVERIFY(inPanel(templateEdit).top() < inPanel(name).top());

    const int totalHeight = splitter->height();
    QVERIFY(totalHeight > 200);
    QVERIFY(text->minimumHeight() >= 60);
    QVERIFY(name->minimumHeight() > 0);

    // Trading height with the top handle: the middle pane can take most of
    // the splitter, and the recognized text can take most of it back.
    splitter->setSizes({ totalHeight / 5, totalHeight * 3 / 5, totalHeight / 5 });
    QApplication::processEvents();
    QVERIFY(splitter->widget(1)->height() > totalHeight / 2);
    QVERIFY(text->height() < splitter->widget(1)->height());

    splitter->setSizes({ totalHeight * 3 / 5, totalHeight / 5, totalHeight / 5 });
    QApplication::processEvents();
    QVERIFY(text->height() > splitter->widget(1)->height());

    // And with the bottom handle: the controls below can take most of it,
    // and the middle pair can take most of it back.
    splitter->setSizes({ totalHeight / 4, totalHeight / 4, totalHeight / 2 });
    QApplication::processEvents();
    QVERIFY(splitter->widget(2)->height() > splitter->widget(1)->height());

    splitter->setSizes({ totalHeight / 4, totalHeight / 2, totalHeight / 4 });
    QApplication::processEvents();
    QVERIFY(splitter->widget(1)->height() > splitter->widget(2)->height());

    // Dragging to the extreme does not collapse any pane: each keeps its
    // minimum height, so a click on any of them is still possible.
    splitter->setSizes({ totalHeight - 2, 1, 1 });
    QApplication::processEvents();
    QVERIFY(text->height() >= text->minimumHeight());
    QVERIFY(splitter->widget(1)->height() >= splitter->widget(1)->minimumHeight());
    QVERIFY(splitter->widget(2)->height() >= splitter->widget(2)->minimumHeight());

    splitter->setSizes({ 1, totalHeight - 2, 1 });
    QApplication::processEvents();
    QVERIFY(name->height() >= name->minimumHeight());
    QVERIFY(name->height() >= name->fontMetrics().lineSpacing());
    QVERIFY(splitter->widget(1)->height() >= splitter->widget(1)->minimumHeight());

    splitter->setSizes({ 1, 1, totalHeight - 2 });
    QApplication::processEvents();
    QVERIFY(text->height() >= text->minimumHeight());
    QVERIFY(splitter->widget(2)->height() >= splitter->widget(2)->minimumHeight());

    // Leave the persisted split where the next panel can still start from.
    splitter->setSizes({ totalHeight * 3 / 5, totalHeight / 5, totalHeight / 5 });
    QApplication::processEvents();
}

void OcrWindowTest::ocrSelectionSavesAPng()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/RapidOCR.dll")) || !QFileInfo::exists(appDir + QStringLiteral("/ocr/models/ch_PP-OCRv5_rec_server.onnx"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-save.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(QStringLiteral("ocr/outputDirectory"), dir.path());
    settings.setValue(QStringLiteral("ocr/fileNameTemplate"), QStringLiteral("{comic}_p{page}_{text}.png"));
    settings.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("rename"));
    settings.sync();

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());
    auto *panel = window.findChild<Ocr::Panel *>(QStringLiteral("ocrPanel"));
    QVERIFY(panel != nullptr);

    const QRect page = viewer->visiblePageRect();
    const QPoint start(page.x() + page.width() / 4, page.y() + page.height() / 4);
    const QPoint end(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(start),
                      QPointF(viewer->mapToGlobal(start)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    viewer->mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end),
                        QPointF(viewer->mapToGlobal(end)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    viewer->mouseReleaseEvent(&release);

    auto *preview = panel->findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    QVERIFY(preview != nullptr);
    // The preview is the stem; the .png the save adds stays in the tooltip.
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("ocr-save_p001")), 60000);
    QVERIFY(!preview->toPlainText().contains(QStringLiteral(".png")));
    // The preview is the file name only; the folder lives in the tooltip.
    QVERIFY(!preview->toPlainText().contains(dir.path()));
    QVERIFY(preview->toolTip().startsWith(dir.path()));
    QVERIFY(preview->toolTip().contains(QStringLiteral("ocr-save_p001.png")));

    // The worker is started off the UI thread; saving while the first recognition is
    // still in flight legitimately asks before writing. This case is about saving the
    // recognized selection, so wait for that first answer.
    QTRY_VERIFY_WITH_TIMEOUT(!panel->isBusy(), 60000);

    auto *warning = panel->findChild<QLabel *>(QStringLiteral("ocrFilenameWarning"));
    QVERIFY(warning != nullptr);
    QVERIFY(warning->isHidden());

    QPushButton *saveButton = nullptr;
    for (auto *button : panel->findChildren<QPushButton *>()) {
        if (button->text().contains(QStringLiteral("Save"))) {
            saveButton = button;
            break;
        }
    }
    QVERIFY(saveButton != nullptr);
    saveButton->click();

    const QString savedPath = dir.filePath(QStringLiteral("ocr-save_p001.png"));
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(savedPath), 10000);
    QImage saved(savedPath);
    QVERIFY(!saved.isNull());
    // The crop maps the viewport selection back to source pixels. Like the first
    // slot, it lands within a pixel of the 200x200 page's half.
    QVERIFY(std::abs(saved.width() - 100) <= 2);
    QVERIFY(std::abs(saved.height() - 100) <= 2);

    // The result is confirmed on screen, the panel remembers the file that was
    // written, and the preview has already moved to the name a second save would
    // use: the renaming is visible before it happens.
    auto *toast = window.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(toast != nullptr);
    QVERIFY(toast->isVisible());
    auto *savedName = toast->findChild<QLabel *>(QStringLiteral("ocrSaveResultName"));
    auto *savedNote = toast->findChild<QLabel *>(QStringLiteral("ocrSaveResultNote"));
    QVERIFY(savedName != nullptr);
    QVERIFY(savedNote != nullptr);
    QCOMPARE(savedName->text(), QStringLiteral("ocr-save_p001.png"));
    QVERIFY(toast->findChild<QLabel *>(QStringLiteral("ocrSaveResultFolder"))->text().contains(QDir::toNativeSeparators(dir.path())));

    auto *lastSaved = panel->findChild<QLabel *>(QStringLiteral("ocrLastSaved"));
    QVERIFY(lastSaved != nullptr);
    QVERIFY(!lastSaved->isHidden());
    QVERIFY(lastSaved->text().contains(QStringLiteral("ocr-save_p001.png")));
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("ocr-save_p001_2")), 5000);
    QVERIFY(!preview->toPlainText().contains(QStringLiteral(".png")));

    // The save shortcut in the reader window is the same save, and the second
    // write lands on the renamed path the preview announced.
    QAction *saveAction = actionWithId(window, QStringLiteral(SAVE_ACTION_Y));
    QVERIFY(saveAction != nullptr);
    QVERIFY(saveAction->shortcut() == QKeySequence(QKeySequence::Save));
    QVERIFY(saveAction->isEnabled());
    // Triggering the action covers the wiring the shortcut hands to the
    // controller without depending on the offscreen platform's window
    // activation.
    saveAction->trigger();

    const QString renamedPath = dir.filePath(QStringLiteral("ocr-save_p001_2.png"));
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(renamedPath), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(savedName->text(), QStringLiteral("ocr-save_p001_2.png"), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(savedNote->text().contains(QStringLiteral("already existed")), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(savedNote->text().contains(QStringLiteral("ocr-save_p001.png")), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("ocr-save_p001_3")), 5000);
    QVERIFY(!preview->toPlainText().contains(QStringLiteral(".png")));
    QTRY_VERIFY_WITH_TIMEOUT(lastSaved->text().contains(QStringLiteral("ocr-save_p001_2.png")), 5000);

    // The card owns the keyboard until it is dismissed; a click on the field
    // would dismiss it and pass through, and Esc is the keyboard way here.
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(toast->isHidden());

    // The preview can be typed into: from the first edit its text wins over the
    // template, so a later text change cannot put the template name back.
    preview->selectAll();
    QTest::keyClicks(preview, QStringLiteral("hand-made"));
    QTRY_VERIFY_WITH_TIMEOUT(preview->toolTip().endsWith(QStringLiteral("/hand-made.png")), 5000);
    QCOMPARE(preview->toPlainText(), QStringLiteral("hand-made"));

    auto *textEdit = panel->findChild<QPlainTextEdit *>(QStringLiteral("ocrTextEdit"));
    QVERIFY(textEdit != nullptr);
    textEdit->setPlainText(QStringLiteral("changed text"));
    QTest::qWait(400);
    QCOMPARE(preview->toPlainText(), QStringLiteral("hand-made"));

    // Enter normalizes the typed name and the tooltip picks up the .png the
    // save adds; the field itself stays the stem it was typed as. Then Ctrl+S
    // writes that name instead of the template one.
    QTest::keyClick(preview, Qt::Key_Return);
    QTRY_COMPARE(preview->toPlainText(), QStringLiteral("hand-made"));
    QTRY_VERIFY_WITH_TIMEOUT(preview->toolTip().endsWith(QStringLiteral("/hand-made.png")), 5000);
    saveAction->trigger();
    const QString handmadePath = dir.filePath(QStringLiteral("hand-made.png"));
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(handmadePath), 10000);

    // The arrow resets the override: the template name comes back, now built
    // from the text on screen.
    auto *reset = panel->findChild<QToolButton *>(QStringLiteral("ocrFilenameReset"));
    QVERIFY(reset != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(reset->isEnabled(), 5000);
    reset->click();
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("ocr-save_p001_changed text")), 5000);
    QVERIFY(!preview->toPlainText().contains(QStringLiteral(".png")));
    QVERIFY(preview->toolTip().contains(QStringLiteral("ocr-save_p001_changed text.png")));

    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
}

void OcrWindowTest::aLongNameKeepsTheRecognizedTextWhenSaved()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/RapidOCR.dll")) || !QFileInfo::exists(appDir + QStringLiteral("/ocr/models/ch_PP-OCRv5_rec_server.onnx"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-long.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    QString longTemplate;
    for (int index = 0; index < 50; ++index) {
        longTemplate += QStringLiteral("{comic}");
    }
    longTemplate += QStringLiteral("_p{page}_{text}.png");

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(QStringLiteral("ocr/outputDirectory"), dir.path());
    settings.setValue(QStringLiteral("ocr/fileNameTemplate"), longTemplate);
    settings.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("rename"));
    settings.remove(QStringLiteral("ocr/balanceFileName"));
    settings.remove(QStringLiteral("ocr/pathLengthLimit"));
    settings.sync();

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());
    auto *panel = window.findChild<Ocr::Panel *>(QStringLiteral("ocrPanel"));
    QVERIFY(panel != nullptr);

    const QRect page = viewer->visiblePageRect();
    dragOnViewer(viewer,
                 QPoint(page.x() + page.width() / 4, page.y() + page.height() / 4),
                 QPoint(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4));
    QTRY_VERIFY_WITH_TIMEOUT(!panel->isBusy(), 60000);

    const QString recognized = QStringLiteral("识别出来的文字应当完整地留在文件名里面");
    panel->setText(recognized);
    auto *preview = panel->findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    auto *warning = panel->findChild<QLabel *>(QStringLiteral("ocrFilenameWarning"));
    QVERIFY(preview != nullptr);
    QVERIFY(warning != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().endsWith(QStringLiteral("_p001_") + recognized), 5000);
    QVERIFY(preview->toolTip().size() <= 240);
    QVERIFY(preview->toolTip().startsWith(dir.path()));
    QVERIFY(!warning->isHidden());
    QVERIFY(warning->text().contains(QStringLiteral("shortened")));
    QVERIFY(warning->text().contains(QStringLiteral("240")));

    QAction *saveAction = actionWithId(window, QStringLiteral(SAVE_ACTION_Y));
    QVERIFY(saveAction != nullptr);
    QVERIFY(saveAction->isEnabled());
    saveAction->trigger();

    QTRY_VERIFY_WITH_TIMEOUT(!QDir(dir.path()).entryList(QDir::Files).isEmpty(), 10000);
    const QStringList written = QDir(dir.path()).entryList(QDir::Files);
    bool found = false;
    for (const QString &name : written) {
        if (name.endsWith(QStringLiteral("_p001_") + recognized + QStringLiteral(".png"))) {
            found = true;
            break;
        }
    }
    QVERIFY2(found, qPrintable(written.join(QStringLiteral(", "))));

    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
    settings.remove(QStringLiteral("ocr/balanceFileName"));
    settings.remove(QStringLiteral("ocr/pathLengthLimit"));
}

void OcrWindowTest::aShrunkSelectionKeepsTheAnswerWithoutTheWorker()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/RapidOCR.dll")) || !QFileInfo::exists(appDir + QStringLiteral("/ocr/models/ch_PP-OCRv5_rec_server.onnx"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-keep.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());
    auto *panel = window.findChild<Ocr::Panel *>(QStringLiteral("ocrPanel"));
    QVERIFY(panel != nullptr);
    auto *status = panel->findChild<QLabel *>(QStringLiteral("ocrStatus"));
    QVERIFY(status != nullptr);

    const QRect page = viewer->visiblePageRect();
    dragOnViewer(viewer, QPoint(page.x() + page.width() / 5, page.y() + page.height() / 5),
                 QPoint(page.x() + page.width() * 4 / 5, page.y() + page.height() * 4 / 5));
    QTRY_VERIFY_WITH_TIMEOUT(!panel->isBusy(), 60000);

    // The white page has no text, but its answer still describes the rectangle.
    const QRect before = viewer->ocrSelection();
    QVERIFY(!before.isEmpty());

    // Shrinking from the bottom-right handle keeps the selection inside the
    // answered rectangle, so the text is kept without asking the worker: a
    // request would have set the panel busy before it returned.
    const QPoint corner = before.bottomRight();
    dragOnViewer(viewer, corner, corner - QPoint(before.width() / 4, before.height() / 4));

    QVERIFY(viewer->ocrSelection().width() < before.width());
    QVERIFY(!panel->isBusy());
    QVERIFY2(status->text().contains(QStringLiteral("Kept the previous recognition")),
             qPrintable(status->text()));
}

void OcrWindowTest::ocrSaveOnANewPageRecognizesFirstAndAsks()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/RapidOCR.dll")) || !QFileInfo::exists(appDir + QStringLiteral("/ocr/models/ch_PP-OCRv5_rec_server.onnx"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-stale.cbz")), 200, 200, 3, Qt::white);
    QVERIFY(!comic.isEmpty());

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(QStringLiteral("ocr/outputDirectory"), dir.path());
    settings.setValue(QStringLiteral("ocr/fileNameTemplate"), QStringLiteral("{comic}_p{page}.png"));
    settings.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("rename"));
    settings.sync();

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());
    auto *panel = window.findChild<QWidget *>(QStringLiteral("ocrPanel"));
    QVERIFY(panel != nullptr);
    auto *preview = panel->findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    QVERIFY(preview != nullptr);

    const QRect page = viewer->visiblePageRect();
    dragOnViewer(viewer, QPoint(page.x() + page.width() / 4, page.y() + page.height() / 4),
                 QPoint(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4));
    // The first rectangle is recognized on release; only then is there a name.
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("ocr-stale_p001")), 60000);
    QVERIFY(!preview->toPlainText().contains(QStringLiteral(".png")));

    QAction *saveAction = actionWithId(window, QStringLiteral(SAVE_ACTION_Y));
    QVERIFY(saveAction != nullptr);

    const QString firstPath = dir.filePath(QStringLiteral("ocr-stale_p002.png"));
    const QString thirdPath = dir.filePath(QStringLiteral("ocr-stale_p003.png"));

    // Turning the page does not recognize anything: the text still describes the
    // page that left, and the rectangle now frames page 2.
    viewer->next();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->ocrSelectionPages(), QList<int> { 1 }, 5000);
    QVERIFY(!viewer->ocrSelection().isEmpty());
    // The rectangle follows the page only once the new page is decoded; a save in
    // between would have nothing to recognize.
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->ocrSelectionImage().isNull(), 15000);
    QVERIFY(window.findChild<Ocr::SaveConfirmDialog *>() == nullptr);

    // Saving that page recognizes it first, and asks before writing.
    saveAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.findChild<Ocr::SaveConfirmDialog *>() != nullptr, 90000);
    auto *dialog = window.findChild<Ocr::SaveConfirmDialog *>();
    QVERIFY(dialog != nullptr);
    auto *message = dialog->findChild<QLabel *>(QStringLiteral("ocrSaveConfirmMessage"));
    QVERIFY(message != nullptr);
    QVERIFY(message->text().contains(QStringLiteral("recognized first")));
    QVERIFY(message->text().contains(QStringLiteral("ocr-stale_p002.png")));
    QVERIFY(!QFileInfo::exists(firstPath));

    // Cancelling keeps the recognition: the text now describes the page, so the
    // next save writes straight away without asking again.
    QApplication::setActiveWindow(dialog);
    QTest::keyClick(dialog, Qt::Key_Escape);
    QTRY_VERIFY_WITH_TIMEOUT(window.findChild<Ocr::SaveConfirmDialog *>() == nullptr, 10000);
    QVERIFY(!QFileInfo::exists(firstPath));

    saveAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(firstPath), 15000);
    QVERIFY(window.findChild<Ocr::SaveConfirmDialog *>() == nullptr);

    // A page that was never recognized asks again, and this time the confirm
    // button answers it.
    viewer->next();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->ocrSelectionPages(), QList<int> { 2 }, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->ocrSelectionImage().isNull(), 15000);
    saveAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.findChild<Ocr::SaveConfirmDialog *>() != nullptr, 90000);
    dialog = window.findChild<Ocr::SaveConfirmDialog *>();
    QVERIFY(dialog != nullptr);
    QApplication::setActiveWindow(dialog);
    QVERIFY(dialog->confirmButton()->hasFocus());
    QTest::keyClick(dialog, Qt::Key_Return);
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(thirdPath), 15000);

    auto *toast = window.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(toast != nullptr);
    auto *savedName = toast->findChild<QLabel *>(QStringLiteral("ocrSaveResultName"));
    QVERIFY(savedName != nullptr);
    QTRY_COMPARE_WITH_TIMEOUT(savedName->text(), QStringLiteral("ocr-stale_p003.png"), 5000);

    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
}

void OcrWindowTest::aLateRecognitionForThePreviousPageIsDropped()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/RapidOCR.dll")) || !QFileInfo::exists(appDir + QStringLiteral("/ocr/models/ch_PP-OCRv5_rec_server.onnx"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-late.cbz")), 200, 200, 3, Qt::white);
    QVERIFY(!comic.isEmpty());

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(QStringLiteral("ocr/outputDirectory"), dir.path());
    settings.setValue(QStringLiteral("ocr/fileNameTemplate"), QStringLiteral("{comic}_p{page}.png"));
    settings.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("rename"));
    settings.sync();

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());
    auto *panel = window.findChild<Ocr::Panel *>(QStringLiteral("ocrPanel"));
    QVERIFY(panel != nullptr);
    auto *status = panel->findChild<QLabel *>(QStringLiteral("ocrStatus"));
    QVERIFY(status != nullptr);

    QAction *saveAction = actionWithId(window, QStringLiteral(SAVE_ACTION_Y));
    QVERIFY(saveAction != nullptr);

    // A rectangle on page 1 starts a recognition; the page turns before the
    // answer arrives. The answer belongs to the page that left and must not
    // mark the page on screen as recognized.
    const QRect page = viewer->visiblePageRect();
    dragOnViewer(viewer, QPoint(page.x() + page.width() / 4, page.y() + page.height() / 4),
                 QPoint(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4));
    viewer->next();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->ocrSelectionPages(), QList<int> { 1 }, 5000);
    QVERIFY(!viewer->ocrSelection().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!panel->isBusy(), 60000);
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("has not been recognized yet")), 5000);

    // Saving page 2 starts a recognition with a pending save; turning to page 3
    // drops that answer too, so no dialog or file may appear for the old page.
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->ocrSelectionImage().isNull(), 15000);
    saveAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(panel->isBusy(), 5000);
    viewer->next();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->ocrSelectionPages(), QList<int> { 2 }, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!panel->isBusy(), 60000);
    QVERIFY(window.findChild<Ocr::SaveConfirmDialog *>() == nullptr);
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("ocr-late_p002.png"))));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("ocr-late_p003.png"))));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("has not been recognized yet")), 5000);

    // Page 3 still has not been recognized: saving it asks after recognizing it.
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->ocrSelectionImage().isNull(), 15000);
    saveAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.findChild<Ocr::SaveConfirmDialog *>() != nullptr, 90000);
    auto *dialog = window.findChild<Ocr::SaveConfirmDialog *>();
    QVERIFY(dialog != nullptr);
    auto *message = dialog->findChild<QLabel *>(QStringLiteral("ocrSaveConfirmMessage"));
    QVERIFY(message != nullptr);
    QVERIFY(message->text().contains(QStringLiteral("ocr-late_p003.png")));
    QApplication::setActiveWindow(dialog);
    QTest::keyClick(dialog, Qt::Key_Escape);
    QTRY_VERIFY_WITH_TIMEOUT(window.findChild<Ocr::SaveConfirmDialog *>() == nullptr, 10000);

    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
}

void OcrWindowTest::aSavedCaptureCardOffersItsFileAndTheWayOut()
{
    QWidget host;
    host.resize(1000, 800);
    host.show();
    QApplication::setActiveWindow(&host);

    Ocr::Panel panel(&host);
    panel.applyPosition(QPoint(500, 60));
    panel.show();

    QSignalSpy closed(&panel, &Ocr::Panel::closed);
    panel.showSaveResult(QString(), true, QStringLiteral("C:/tmp/a.png"));

    auto *card = host.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(card != nullptr);
    QVERIFY(card->isVisible());

    auto *name = card->findChild<QLabel *>(QStringLiteral("ocrSaveResultName"));
    auto *folder = card->findChild<QLabel *>(QStringLiteral("ocrSaveResultFolder"));
    auto *hint = card->findChild<QLabel *>(QStringLiteral("ocrSaveResultHint"));
    auto *open = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultOpen"));
    auto *reveal = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultReveal"));
    auto *exit = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultExit"));
    QVERIFY(name != nullptr);
    QVERIFY(folder != nullptr);
    QVERIFY(hint != nullptr);
    QVERIFY(open != nullptr);
    QVERIFY(reveal != nullptr);
    QVERIFY(exit != nullptr);

    QCOMPARE(name->text(), QStringLiteral("a.png"));
    QVERIFY(folder->text().contains(QDir::toNativeSeparators(QStringLiteral("C:/tmp"))));
    QVERIFY(hint->text().contains(QStringLiteral("any other key")));
    QVERIFY(open->isVisible());
    QVERIFY(reveal->isVisible());
    QCOMPARE(card->defaultButton(), exit);
    QTRY_VERIFY(exit->hasFocus());

    // It is centred over the reader, not anchored to the floating panel that was
    // moved to the right edge.
    QVERIFY((card->geometry().center() - host.rect().center()).manhattanLength() <= 2);

    // Enter runs the default button: the card and the panel go, and the panel
    // asks its owner to leave the capture mode.
    QTest::keyClick(card, Qt::Key_Return);
    QCOMPARE(closed.count(), 1);
    QVERIFY(card->isHidden());
    QVERIFY(panel.isHidden());
}

void OcrWindowTest::aSaveCardDismissesOnAnyOtherKeyOrPress()
{
    QWidget host;
    host.resize(1000, 800);
    host.show();
    QApplication::setActiveWindow(&host);

    Ocr::Panel panel(&host);
    panel.applyPosition(QPoint(500, 60));
    panel.show();

    panel.showSaveResult(QString(), true, QStringLiteral("C:/tmp/a.png"));
    auto *card = host.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(card != nullptr);
    auto *name = card->findChild<QLabel *>(QStringLiteral("ocrSaveResultName"));
    auto *open = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultOpen"));
    auto *reveal = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultReveal"));
    auto *exit = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultExit"));
    QVERIFY(name != nullptr);
    QVERIFY(open != nullptr);
    QVERIFY(reveal != nullptr);
    QVERIFY(exit != nullptr);
    QTRY_VERIFY(exit->hasFocus());

    // The arrows move the focus between the visible buttons, with wrap-around,
    // and do not close the card.
    QTest::keyClick(&host, Qt::Key_Left);
    QVERIFY(reveal->hasFocus());
    QTest::keyClick(&host, Qt::Key_Left);
    QVERIFY(open->hasFocus());
    QTest::keyClick(&host, Qt::Key_Right);
    QVERIFY(reveal->hasFocus());
    QTest::keyClick(&host, Qt::Key_Right);
    QVERIFY(exit->hasFocus());
    QVERIFY(card->isVisible());

    // A modifier on its own is not a decision.
    QTest::keyClick(&host, Qt::Key_Shift);
    QVERIFY(card->isVisible());

    // A click on the card's ground is swallowed: it neither closes the card nor
    // lets the press reach the page underneath.
    QTest::mouseClick(name, Qt::LeftButton, Qt::NoModifier, name->rect().center());
    QVERIFY(card->isVisible());

    // The wheel leaves it alone.
    QWheelEvent wheel(QPointF(card->rect().center()),
                      QPointF(card->mapToGlobal(card->rect().center())), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(card, &wheel);
    QVERIFY(card->isVisible());

    // Esc closes the card alone.
    QTest::keyClick(&host, Qt::Key_Escape);
    QVERIFY(card->isHidden());

    // Any other key closes it too.
    panel.showSaveResult(QString(), true, QStringLiteral("C:/tmp/b.png"));
    QVERIFY(card->isVisible());
    QTest::keyClick(&host, Qt::Key_A);
    QVERIFY(card->isHidden());

    // Any press elsewhere in the window closes it, like a popover.
    panel.showSaveResult(QString(), true, QStringLiteral("C:/tmp/c.png"));
    QVERIFY(card->isVisible());
    QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QVERIFY(card->isHidden());

    // Leaving the window closes it too.
    panel.showSaveResult(QString(), true, QStringLiteral("C:/tmp/d.png"));
    QVERIFY(card->isVisible());
    QEvent deactivate(QEvent::WindowDeactivate);
    QApplication::sendEvent(&host, &deactivate);
    QVERIFY(card->isHidden());

    // A failure names the reason and has no file actions; Close is the default.
    panel.showSaveResult(QStringLiteral("Could not write the file"), false);
    QVERIFY(card->isVisible());
    auto *note = card->findChild<QLabel *>(QStringLiteral("ocrSaveResultNote"));
    auto *close = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultClose"));
    QVERIFY(note != nullptr);
    QVERIFY(close != nullptr);
    QCOMPARE(note->text(), QStringLiteral("Could not write the file"));
    QVERIFY(!open->isVisible());
    QVERIFY(!reveal->isVisible());
    QVERIFY(close->isVisible());
    QCOMPARE(card->defaultButton(), close);
    QTRY_VERIFY(close->hasFocus());

    // The saved line shows the file name only and keeps the full path in the
    // tooltip; clearing it hides it again.
    panel.setLastSavedPath(QStringLiteral("C:/tmp/shot.png"));
    auto *lastSaved = panel.findChild<QLabel *>(QStringLiteral("ocrLastSaved"));
    QVERIFY(lastSaved != nullptr);
    QVERIFY(!lastSaved->isHidden());
    QVERIFY(lastSaved->text().contains(QStringLiteral("shot.png")));
    QVERIFY(!lastSaved->text().contains(QStringLiteral("C:/tmp")));
    QCOMPARE(lastSaved->toolTip(), QDir::toNativeSeparators(QStringLiteral("C:/tmp/shot.png")));
    panel.setLastSavedPath(QString());
    QVERIFY(lastSaved->isHidden());
}

// ocr: a real click is dispatched twice before it reaches a widget. The first
// dispatch names the window, not the place under the pointer; reading it as a
// press outside the card closed the card before its own buttons could see the
// click. Only the widget dispatch can say that a press landed outside it (N26).
void OcrWindowTest::aWindowLevelPressIsNotAPressOutsideTheCard()
{
    QWidget host;
    host.resize(1000, 800);
    host.show();
    QApplication::setActiveWindow(&host);

    Ocr::Panel panel(&host);
    panel.applyPosition(QPoint(500, 60));
    panel.show();

    QSignalSpy closed(&panel, &Ocr::Panel::closed);
    panel.showSaveResult(QString(), true, QStringLiteral("C:/tmp/a.png"));

    auto *card = host.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(card != nullptr);
    auto *name = card->findChild<QLabel *>(QStringLiteral("ocrSaveResultName"));
    auto *exit = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultExit"));
    QVERIFY(name != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(card->isVisible());
    QTRY_VERIFY(exit->hasFocus());

    QWindow *window = host.windowHandle();
    QVERIFY(window != nullptr);

    // A click is sent to the window, as the window system does, not to the
    // widget: QTest's widget overload would skip the dispatch that used to
    // dismiss the card.
    const QPoint ground = window->mapFromGlobal(name->mapToGlobal(name->rect().center()));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, ground);
    QVERIFY(card->isVisible());
    QCOMPARE(closed.count(), 0);

    // The button under the pointer still runs: Exit is the one action that
    // needs no desktop service, so the card's way out is the one this fixture
    // can hold.
    const QPoint exitPoint = window->mapFromGlobal(exit->mapToGlobal(exit->rect().center()));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, exitPoint);
    QTRY_COMPARE(closed.count(), 1);
    QVERIFY(card->isHidden());
    QVERIFY(panel.isHidden());
}

void OcrWindowTest::aSaveCardLeavesCaptureModeOnEnter()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-card.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());
    auto *panel = window.findChild<Ocr::Panel *>(QStringLiteral("ocrPanel"));
    QVERIFY(panel != nullptr);

    panel->showSaveResult(QString(), true, QStringLiteral("C:/tmp/a.png"));
    auto *card = window.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(card != nullptr);
    auto *exit = card->findChild<QPushButton *>(QStringLiteral("ocrSaveResultExit"));
    QVERIFY(exit != nullptr);
    QCOMPARE(card->defaultButton(), exit);

    // Enter on the default button is the way out of Shift+S capture mode.
    QTest::keyClick(card, Qt::Key_Return);
    QTRY_VERIFY(!viewer->isOcrMode());
    QVERIFY(!panel->isVisible());
}

// ocr: the reader who captures page after page can ask a written save to end the capture by
// itself. The file is still named where the reader is looking, without a card to dismiss.
void OcrWindowTest::aSaveThatLeavesCaptureModeEndsTheWorkspace()
{
    QWidget host;
    host.resize(1000, 800);
    host.show();
    QApplication::setActiveWindow(&host);

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.remove(QStringLiteral("ocr/exitAfterSave"));
    settings.sync();

    Ocr::Panel panel(&host);
    panel.applyPosition(QPoint(500, 60));
    panel.show();

    auto *exitAfterSave = panel.findChild<QCheckBox *>(QStringLiteral("ocrExitAfterSave"));
    QVERIFY(exitAfterSave != nullptr);
    QVERIFY(!exitAfterSave->isChecked());
    QVERIFY(!panel.exitAfterSave());

    exitAfterSave->setChecked(true);
    QVERIFY(panel.exitAfterSave());
    settings.sync();
    QVERIFY(settings.value(QStringLiteral("ocr/exitAfterSave")).toBool());

    QSignalSpy closed(&panel, &Ocr::Panel::closed);
    panel.showSaveResult(QString(), true, QStringLiteral("C:/tmp/a.png"));

    // The written file is the result: the workspace goes, with no card to dismiss.
    QCOMPARE(closed.count(), 1);
    QVERIFY(!panel.isVisible());
    auto *card = host.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(card == nullptr || card->isHidden());

    // The switch is a stored preference, and turning it off brings the card back.
    exitAfterSave->setChecked(false);
    settings.sync();
    QVERIFY(!settings.value(QStringLiteral("ocr/exitAfterSave")).toBool());

    panel.show();
    panel.showSaveResult(QString(), true, QStringLiteral("C:/tmp/b.png"));
    QCOMPARE(closed.count(), 1);
    QVERIFY(panel.isVisible());
    card = host.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(card != nullptr);
    QVERIFY(card->isVisible());

    settings.remove(QStringLiteral("ocr/exitAfterSave"));
}

// ocr: a save that did not land is not a result: it keeps the capture open and shows why,
// whatever the "leave after saving" switch says.
void OcrWindowTest::aFailedSaveKeepsTheCaptureAndTheCard()
{
    QWidget host;
    host.resize(1000, 800);
    host.show();
    QApplication::setActiveWindow(&host);

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.remove(QStringLiteral("ocr/exitAfterSave"));
    settings.sync();

    Ocr::Panel panel(&host);
    panel.applyPosition(QPoint(500, 60));
    panel.show();

    auto *exitAfterSave = panel.findChild<QCheckBox *>(QStringLiteral("ocrExitAfterSave"));
    QVERIFY(exitAfterSave != nullptr);
    exitAfterSave->setChecked(true);

    QSignalSpy closed(&panel, &Ocr::Panel::closed);
    panel.showSaveResult(QStringLiteral("Could not save the image: the disk is full"), false);

    QCOMPARE(closed.count(), 0);
    QVERIFY(panel.isVisible());
    auto *card = host.findChild<Ocr::SaveResultPopup *>(QStringLiteral("ocrSaveResult"));
    QVERIFY(card != nullptr);
    QVERIFY(card->isVisible());
    auto *note = card->findChild<QLabel *>(QStringLiteral("ocrSaveResultNote"));
    QVERIFY(note != nullptr);
    QVERIFY(note->text().contains(QStringLiteral("disk is full")));

    exitAfterSave->setChecked(false);
    settings.remove(QStringLiteral("ocr/exitAfterSave"));
}

// ocr: the reader can turn automatic fitting of long names off and choose the
// path limit; both are stored with the capture settings and refresh the name.
void OcrWindowTest::theLongNameSettingsAreRemembered()
{
    QWidget host;
    host.resize(1000, 800);
    host.show();
    QApplication::setActiveWindow(&host);

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.remove(QStringLiteral("ocr/balanceFileName"));
    settings.remove(QStringLiteral("ocr/pathLengthLimit"));
    settings.sync();

    Ocr::Panel panel(&host);
    auto *balance = panel.findChild<QCheckBox *>(QStringLiteral("ocrBalanceFileName"));
    auto *limit = panel.findChild<QSpinBox *>(QStringLiteral("ocrPathLimit"));
    QVERIFY(balance != nullptr);
    QVERIFY(limit != nullptr);
    // On and at 240 for a fresh profile: long names fit without being asked.
    QVERIFY(balance->isChecked());
    QVERIFY(panel.balanceFileNameLength());
    QCOMPARE(limit->value(), 240);
    QCOMPARE(panel.pathLengthLimit(), 240);

    QSignalSpy changed(&panel, &Ocr::Panel::saveSettingsChanged);
    balance->setChecked(false);
    QVERIFY(!panel.balanceFileNameLength());
    QVERIFY(changed.count() >= 1);
    settings.sync();
    QVERIFY(settings.contains(QStringLiteral("ocr/balanceFileName")));
    QVERIFY(!settings.value(QStringLiteral("ocr/balanceFileName")).toBool());

    const int before = changed.count();
    limit->setValue(180);
    QCOMPARE(panel.pathLengthLimit(), 180);
    QVERIFY(changed.count() > before);
    settings.sync();
    QCOMPARE(settings.value(QStringLiteral("ocr/pathLengthLimit")).toInt(), 180);

    settings.remove(QStringLiteral("ocr/balanceFileName"));
    settings.remove(QStringLiteral("ocr/pathLengthLimit"));
}

// The library Options dialog edits the same reader settings while the reader
// may already be running. The capture panel has to pick up those values when
// it is shown again, not keep the ones it loaded when its process started.
void OcrWindowTest::theCapturePanelReloadsSettingsChangedOutsideIt()
{
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
    settings.remove(QStringLiteral("ocr/exitAfterSave"));
    settings.sync();

    QWidget host;
    host.resize(1000, 800);
    host.show();

    Ocr::Panel panel(&host);
    auto *output = panel.findChild<QLineEdit *>(QStringLiteral("ocrOutputEdit"));
    auto *templateEdit = panel.findChild<QLineEdit *>(QStringLiteral("ocrTemplateEdit"));
    auto *conflict = panel.findChild<QComboBox *>(QStringLiteral("ocrConflictCombo"));
    auto *exitAfterSave = panel.findChild<QCheckBox *>(QStringLiteral("ocrExitAfterSave"));
    QVERIFY(output != nullptr);
    QVERIFY(templateEdit != nullptr);
    QVERIFY(exitAfterSave != nullptr);
    QVERIFY(conflict != nullptr);
    QVERIFY(output->text().isEmpty());
    QCOMPARE(templateEdit->text(), QStringLiteral("{comic}_p{page}_{text}.png"));
    QVERIFY(!exitAfterSave->isChecked());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    settings.setValue(QStringLiteral("ocr/outputDirectory"), dir.path());
    settings.setValue(QStringLiteral("ocr/fileNameTemplate"), QStringLiteral("{title}_p{page}.png"));
    settings.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("overwrite"));
    settings.setValue(QStringLiteral("ocr/exitAfterSave"), true);
    settings.sync();

    panel.show();
    QTRY_COMPARE(output->text(), dir.path());
    QCOMPARE(templateEdit->text(), QStringLiteral("{title}_p{page}.png"));
    QCOMPARE(conflict->currentData().toString(), QStringLiteral("overwrite"));
    QVERIFY(exitAfterSave->isChecked());

    panel.hide();
    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
    settings.remove(QStringLiteral("ocr/exitAfterSave"));
    settings.sync();
}

// The library Options dialog writes the same OCR settings while the capture panel may stay
// visible. A change made in the panel has to write only that field, not replay the panel's
// older copies of the settings the library changed.
void OcrWindowTest::theCapturePanelSavesOnlyTheSettingChangedInIt()
{
    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
    settings.remove(QStringLiteral("ocr/pathLengthLimit"));
    settings.sync();
    const auto cleanup = qScopeGuard([&settings] {
        settings.remove(QStringLiteral("ocr/conflictPolicy"));
        settings.remove(QStringLiteral("ocr/pathLengthLimit"));
        settings.sync();
    });

    QWidget host;
    host.resize(1000, 800);
    host.show();

    Ocr::Panel panel(&host);
    panel.show();
    QApplication::processEvents();
    auto *conflict = panel.findChild<QComboBox *>(QStringLiteral("ocrConflictCombo"));
    auto *limit = panel.findChild<QSpinBox *>(QStringLiteral("ocrPathLimit"));
    QVERIFY(conflict != nullptr);
    QVERIFY(limit != nullptr);
    QCOMPARE(conflict->currentData().toString(), QStringLiteral("rename"));
    QCOMPARE(limit->value(), 240);

    // The library writes while the panel stays open.
    settings.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("overwrite"));
    settings.sync();

    // A panel edit to another field must leave the library's conflict policy alone.
    limit->setValue(180);
    settings.sync();
    QCOMPARE(settings.value(QStringLiteral("ocr/conflictPolicy")).toString(), QStringLiteral("overwrite"));
    QCOMPARE(settings.value(QStringLiteral("ocr/pathLengthLimit")).toInt(), 180);
    panel.hide();
}

void OcrWindowTest::theCaptureFolderPlaceholderNamesTheRealDefaults()
{
    Ocr::Panel panel;
    auto *output = panel.findChild<QLineEdit *>(QStringLiteral("ocrOutputEdit"));
    QVERIFY(output != nullptr);
    QCOMPARE(output->placeholderText(),
             QStringLiteral("Default: the library's hidden capture folder, or Pictures/YACReader OCR outside a library"));
}

void OcrWindowTest::ocrPanelDisablesActionsWithoutModels()
{
    Ocr::Panel panel;
    panel.setModelsAvailable(false, QStringLiteral("No recognition model"));

    auto *warning = panel.findChild<QLabel *>(QStringLiteral("ocrModelWarning"));
    QVERIFY(warning != nullptr);
    QVERIFY(!warning->isHidden());
    QVERIFY(warning->text().contains(QStringLiteral("No recognition model")));

    QPushButton *save = nullptr;
    QPushButton *copy = nullptr;
    QPushButton *models = nullptr;
    QPushButton *download = nullptr;
    for (auto *button : panel.findChildren<QPushButton *>()) {
        if (button->text().contains(QStringLiteral("Save PNG"))) {
            save = button;
        } else if (button->text().contains(QStringLiteral("Copy OCR text"))) {
            copy = button;
        } else if (button->text().contains(QStringLiteral("Models"))) {
            models = button;
        } else if (button->text().contains(QStringLiteral("Download a model"))) {
            download = button;
        }
    }
    QVERIFY(save != nullptr);
    QVERIFY(copy != nullptr);
    QVERIFY(models != nullptr);
    QVERIFY(download != nullptr);
    QVERIFY(!save->isEnabled());
    QVERIFY(!copy->isEnabled());
    QVERIFY(models->isEnabled());
    QVERIFY(!download->isHidden());

    auto *convert = panel.findChild<QToolButton *>(QStringLiteral("ocrConvertButton"));
    QVERIFY(convert != nullptr);
    QVERIFY(!convert->isEnabled());
}

void OcrWindowTest::ocrOpenOutputDirectoryIsRequested()
{
    Ocr::Panel panel;
    panel.setModelsAvailable(true);

    auto *button = panel.findChild<QPushButton *>(QStringLiteral("ocrOpenOutputDirectory"));
    QVERIFY(button != nullptr);
    QVERIFY(button->isEnabled());
    QVERIFY(!button->toolTip().isEmpty());

    QSignalSpy requested(&panel, &Ocr::Panel::openOutputDirectoryRequested);
    button->click();
    QCOMPARE(requested.count(), 1);

    // Without a model the panel has no usable output folder, so the button is
    // disabled along with the folder field.
    panel.setModelsAvailable(false, QStringLiteral("No recognition model"));
    QVERIFY(!button->isEnabled());
}

void OcrWindowTest::ocrModelManagerListsModels()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/manifest.json"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    Ocr::ModelStore store;
    Ocr::ModelManagerDialog dialog(&store);

    auto *table = dialog.findChild<QTableWidget *>();
    QVERIFY(table != nullptr);
    QVERIFY(table->rowCount() >= 3);

    auto *download = dialog.findChild<QPushButton *>(QStringLiteral("ocrDownloadModel"));
    auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("ocrDeleteModel"));
    QVERIFY(download != nullptr);
    QVERIFY(remove != nullptr);
}

void OcrWindowTest::ocrModelDownloadSmoke()
{
    if (!qEnvironmentVariableIsSet("YACREADER_TEST_OCR_DOWNLOAD")) {
        QSKIP("set YACREADER_TEST_OCR_DOWNLOAD=1 to exercise the network download");
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/manifest.json"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    Ocr::ModelStore store;
    const QString id = QStringLiteral("ppocrv5_mobile_rec_en");
    const Ocr::ModelInfo *existing = store.find(id);
    QVERIFY(existing != nullptr);
    if (existing->available) {
        QSKIP("the optional English recognizer is already installed");
    }

    Ocr::ModelManagerDialog dialog(&store);
    auto *table = dialog.findChild<QTableWidget *>();
    QVERIFY(table != nullptr);

    int row = -1;
    for (int index = 0; index < table->rowCount(); ++index) {
        if (table->item(index, 0)->data(Qt::UserRole).toString() == id) {
            row = index;
            break;
        }
    }
    QVERIFY(row >= 0);
    table->selectRow(row);

    auto *download = dialog.findChild<QPushButton *>(QStringLiteral("ocrDownloadModel"));
    QVERIFY(download != nullptr);
    QVERIFY(download->isEnabled());
    download->click();

    QTRY_VERIFY_WITH_TIMEOUT(([&store, &id] {
                                 const Ocr::ModelInfo *info = store.find(id);
                                 return info != nullptr && info->available;
                             })(),
                             180000);

    const Ocr::ModelInfo *info = store.find(id);
    QVERIFY(info != nullptr);
    QVERIFY(info->absolutePath.contains(QStringLiteral("ocr-models")));
    QCOMPARE(info->size, 7872351);

    QString error;
    QVERIFY2(store.deleteModel(id, &error), qPrintable(error));
}

void OcrWindowTest::ocrPostProcessingUpdatesFilename()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/RapidOCR.dll")) || !QFileInfo::exists(appDir + QStringLiteral("/ocr/opencc/TSCharacters.txt"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("ocr-post.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(QStringLiteral("ocr/outputDirectory"), dir.path());
    settings.setValue(QStringLiteral("ocr/fileNameTemplate"), QStringLiteral("{comic}_p{page}_{text}.png"));
    settings.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("rename"));
    settings.sync();

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());

    auto *panel = qobject_cast<Ocr::Panel *>(window.findChild<QWidget *>(QStringLiteral("ocrPanel")));
    QVERIFY(panel != nullptr);

    const QRect page = viewer->visiblePageRect();
    const QPoint start(page.x() + page.width() / 4, page.y() + page.height() / 4);
    const QPoint end(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(start),
                      QPointF(viewer->mapToGlobal(start)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    viewer->mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end),
                        QPointF(viewer->mapToGlobal(end)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    viewer->mouseReleaseEvent(&release);

    QTRY_VERIFY_WITH_TIMEOUT(panel->isBusy(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!panel->isBusy(), 60000);

    panel->setText(QStringLiteral("後來他發現頭髮乾了"));
    auto *preview = panel->findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    QVERIFY(preview != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("後來他發現頭髮乾了")), 5000);

    // The conversions live in one menu now; trigger the item, not a button.
    auto *convert = panel->findChild<QToolButton *>(QStringLiteral("ocrConvertButton"));
    QVERIFY(convert != nullptr);
    QVERIFY(convert->isEnabled());
    auto *convertMenu = convert->menu();
    QVERIFY(convertMenu != nullptr);
    QAction *toSimplified = nullptr;
    for (auto *candidate : convertMenu->actions()) {
        if (candidate->objectName() == QStringLiteral("ocrConvertSimplified")) {
            toSimplified = candidate;
            break;
        }
    }
    QVERIFY(toSimplified != nullptr);
    QVERIFY(toSimplified->isEnabled());
    toSimplified->trigger();
    QCOMPARE(panel->text(), QStringLiteral("后来他发现头发干了"));

    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("后来他发现头发干了")), 5000);

    // Ctrl+S has to work even when focus is on the page, not on the panel.
    QTest::keyClick(&window, Qt::Key_S, Qt::ControlModifier);
    QTRY_VERIFY_WITH_TIMEOUT(QDir(dir.path()).entryList(QStringList() << QStringLiteral("ocr-post_p001_*.png"), QDir::Files).size() == 1,
                             10000);

    // An over-long path is reported and refused: the file is never written under
    // a silently shortened name.
    auto *outputEdit = panel->findChild<QLineEdit *>(QStringLiteral("ocrOutputEdit"));
    auto *warning = panel->findChild<QLabel *>(QStringLiteral("ocrFilenameWarning"));
    QVERIFY(outputEdit != nullptr);
    QVERIFY(warning != nullptr);
    QVERIFY(warning->isHidden());

    QPushButton *save = nullptr;
    for (auto *button : panel->findChildren<QPushButton *>()) {
        if (button->text().contains(QStringLiteral("Save PNG"))) {
            save = button;
            break;
        }
    }
    QVERIFY(save != nullptr);
    QVERIFY(save->isEnabled());

    const QString longDirectory = dir.path() + QLatin1Char('/') + QString(300, QLatin1Char('a'));
    outputEdit->setText(longDirectory);
    QMetaObject::invokeMethod(outputEdit, "editingFinished");

    QTRY_VERIFY(!warning->isHidden());
    QVERIFY(warning->text().contains(QStringLiteral("240")));
    QVERIFY(preview->toolTip().startsWith(longDirectory));
    QVERIFY(!preview->toPlainText().endsWith(QStringLiteral(".png")));
    QVERIFY(preview->toolTip().endsWith(QStringLiteral(".png")));
    QVERIFY(!save->isEnabled());

    QTest::keyClick(&window, Qt::Key_S, Qt::ControlModifier);
    QTest::qWait(300);
    QCOMPARE(QDir(dir.path()).entryList(QStringList() << QStringLiteral("ocr-post_p001_*.png"), QDir::Files).size(), 1);

    outputEdit->setText(dir.path());
    QMetaObject::invokeMethod(outputEdit, "editingFinished");
    QTRY_VERIFY(warning->isHidden());
    QVERIFY(save->isEnabled());

    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
}

void OcrWindowTest::ocrFilenameFollowsTheScriptConversion()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!QFileInfo::exists(appDir + QStringLiteral("/ocr/RapidOCR.dll")) || !QFileInfo::exists(appDir + QStringLiteral("/ocr/opencc/TSCharacters.txt"))) {
        QSKIP("the OCR runtime was not built next to the test");
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // The comic name is traditional. The capture beside it is named in the script
    // the panel shows, so the name has to follow the same conversion setting.
    const QString comic = makeZipComic(dir.filePath(QStringLiteral("測試漫畫.cbz")), 200, 200, 1, Qt::white);
    QVERIFY(!comic.isEmpty());

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    settings.setValue(QStringLiteral("ocr/outputDirectory"), dir.path());
    settings.setValue(QStringLiteral("ocr/fileNameTemplate"), QStringLiteral("{comic}_p{page}_{text}.png"));
    settings.setValue(QStringLiteral("ocr/conflictPolicy"), QStringLiteral("rename"));
    settings.setValue(QStringLiteral("ocr/autoConversion"), QStringLiteral("simplified"));
    settings.sync();

    MainWindowViewer window;
    window.resize(900, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *action = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(viewer != nullptr);
    QVERIFY(action != nullptr);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(comic);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1 && !loaded.isEmpty(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->visiblePageRect().isEmpty(), 10000);

    action->trigger();
    QVERIFY(viewer->isOcrMode());

    auto *panel = qobject_cast<Ocr::Panel *>(window.findChild<QWidget *>(QStringLiteral("ocrPanel")));
    QVERIFY(panel != nullptr);

    const QRect page = viewer->visiblePageRect();
    const QPoint start(page.x() + page.width() / 4, page.y() + page.height() / 4);
    const QPoint end(page.x() + page.width() * 3 / 4, page.y() + page.height() * 3 / 4);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(start),
                      QPointF(viewer->mapToGlobal(start)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    viewer->mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end),
                        QPointF(viewer->mapToGlobal(end)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    viewer->mouseReleaseEvent(&release);

    QTRY_VERIFY_WITH_TIMEOUT(panel->isBusy(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!panel->isBusy(), 60000);

    // The text stands for what the conversion left on screen: the name has to
    // carry the comic in the same script.
    panel->setText(QStringLiteral("后来他发现头发干了"));
    auto *preview = panel->findChild<QPlainTextEdit *>(QStringLiteral("ocrFilenamePreview"));
    QVERIFY(preview != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("测试漫画")), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(preview->toolTip()).completeBaseName(),
                              QStringLiteral("测试漫画_p001_后来他发现头发干了"),
                              5000);

    // Turning the setting off gives the comic back its own name: the conversion
    // is a setting, not something baked into the capture.
    QComboBox *conversionBox = nullptr;
    for (auto *box : panel->findChildren<QComboBox *>()) {
        if (box->findData(QStringLiteral("simplified")) >= 0) {
            conversionBox = box;
            break;
        }
    }
    QVERIFY(conversionBox != nullptr);
    conversionBox->setCurrentIndex(conversionBox->findData(QStringLiteral("off")));
    QTRY_VERIFY_WITH_TIMEOUT(preview->toPlainText().contains(QStringLiteral("測試漫畫")), 5000);
    QVERIFY(!preview->toPlainText().contains(QStringLiteral("测试漫画")));

    // A name typed by hand is the user's own words: it is stored as typed, with
    // no conversion applied behind their back.
    preview->setPlainText(QStringLiteral("測試手動"));
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(preview->toolTip()).completeBaseName() == QStringLiteral("測試手動"), 5000);

    settings.remove(QStringLiteral("ocr/outputDirectory"));
    settings.remove(QStringLiteral("ocr/fileNameTemplate"));
    settings.remove(QStringLiteral("ocr/conflictPolicy"));
    settings.remove(QStringLiteral("ocr/autoConversion"));
}

int main(int argc, char *argv[])
{
    // Before QApplication: every path below is resolved from the test location.
    QStandardPaths::setTestModeEnabled(true);

    QApplication app(argc, argv);
    app.setApplicationName("YACReader" YACREADER_APP_NAME_SUFFIX);
    app.setOrganizationName("YACReader");

    OcrWindowTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "main.moc"

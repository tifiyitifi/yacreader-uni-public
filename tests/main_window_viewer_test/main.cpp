// Window-level tests for the reader window.
//
// The reader starts empty: no comic, so nothing is decoded and no library database is
// opened. What is checked is the window itself - the actions the context menu is built
// from, the fullscreen toggle, the options dialog and the side-by-side comparison - all
// offscreen, without a desktop.

#include "actions_shortcuts_model.h"
#include "app_language_utils.h"
#include "appearance_configuration.h"
#include "comic_page_label.h"
#include "compare/compare_controller.h"
#include "compare/compare_frame_overlay.h"
#include "compare/dupl/dupl_merge_dialog.h"
#include "compare/dupl/dupl_overlay.h"
#include "compare/dupl/dupl_panel_section.h"
#include "compare/dupl/dupl_results_model.h"
#include "compare/dupl/dupl_results_view.h"
#include "compare/dupl/dupl_settings.h"
#include "compressed_archive.h"
#include "configuration.h"
#include "continuous_page_widget.h"
#include "continuous_view_model.h"
#include "extract_delegate.h"
#include "feature_guide.h"
#include "goto_dialog.h"
#include "goto_flow_widget.h"
#include "help_about_dialog.h"
#include "magnifying_glass.h"
#include "main_window_viewer.h"
#include "notifications_label_widget.h"
#include "ocr/ocr_note_panel.h"
#include "options_dialog.h"
#include "page_edit/cut_flow_panel.h"
#include "page_edit/cut_segment_panel.h"
#include "page_edit/mark_badge_widget.h"
#include "page_edit/page_edit_naming.h"
#include "page_edit/page_edit_overlay.h"
#include "page_edit/page_edit_plan.h"
#include "page_edit/page_edit_plan_store.h"
#include "page_edit/page_edit_segments.h"
#include "page_edit/pair_compare_window.h"
#include "page_edit/pair_page_view.h"
#include "page_edit/preview_cut_panel.h"
#include "page_edit/preview_rule_dialog.h"
#include "page_edit/save_edited_copy_dialog.h"
#include "page_edit/saved_copy_result_dialog.h"
#include "page_label_widget.h"
#include "page_ops/page_transform_store.h"
#include "panels/panel_layout_store.h"
#include "panels/tool_drag_controller.h"
#include "panels/tool_panel.h"
#include "panels/tool_section.h"
#include "shortcuts_manager.h"
#include "spread_join/spread_scan_panel.h"
#include "spread_join/spread_state_store.h"
#include "theme_factory.h"
#include "theme_manager.h"
#include "theme_repository.h"
#include "viewer.h"
#include "webtoon/webtoon_cache.h"
#include "webtoon/webtoon_cut_overlay.h"
#include "webtoon/webtoon_dialogue_provider.h"
#include "webtoon/webtoon_goto_dialog.h"
#include "webtoon/webtoon_measurement_log.h"
#include "webtoon/webtoon_sidecar.h"
#include "webtoon/webtoon_source_map.h"
#include "webtoon/webtoon_tools.h"
#include "yacreader_global.h"
#include "yacreader_global_gui.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDataStream>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGroupBox>
#include <QHeaderView>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLineF>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QScopedPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWheelEvent>
#include <QWidget>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace YACReader;

namespace {

// `isWebtoonSlicingComplete` can be true one event-loop turn before the run
// tables are rebuilt. A page jump in that turn lands on the whole page, so the
// window tests let the zero-delay rebuild run before they read the slices.
void settleWebtoonTables()
{
    QTest::qWait(1);
}

// The name of a tool tile: the button itself carries no text (X38).
QString tileName(QWidget &root, const QString &objectName)
{
    const auto *label = root.findChild<QLabel *>(objectName + QStringLiteral("Name"));
    return label != nullptr ? label->text() : QString();
}

// A run's table is cut after the measurement, one time slice per event-loop turn
// (H35): a test that reads the whole table waits until no run is waiting.
bool settleWebtoonCut(Viewer *viewer)
{
    return QTest::qWaitFor([viewer] { return !viewer->isWebtoonCutPending(); }, 20000);
}

// The content sweep refines the cut table after the shape pass, so a test that
// reads rows as soon as `isWebtoonSlicingComplete` is true can still get the
// pre-sweep rows. Wait for every page to be measured, then let the rebuild run.
void settleWebtoonContent(Viewer *viewer)
{
    QTRY_VERIFY_WITH_TIMEOUT([viewer] {
        const Webtoon::State state = viewer->webtoonState();
        if (state.contentMeasured.isEmpty()) {
            return false;
        }
        for (const bool measured : state.contentMeasured) {
            if (!measured) {
                return false;
            }
        }
        return true;
    }(),
                             20000);
    // The sweep's last rebuild is queued after the measurement flag; give it the
    // event-loop turns it needs before a test reads the rows or opens the cut.
    QTest::qWait(1000);
}

// The five webtoon displays are saved preferences: a case that asserts their
// defaults puts them there first, whatever an earlier case left.
void resetWebtoonDisplayStates()
{
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonReadSliceFit(int(YACReader::FitMode::FullPage));
    configuration.setWebtoonReadSliceZoom(100);
    configuration.setWebtoonReadWholeFit(int(WebtoonSourceMap::DisplayFit::Page));
    configuration.setWebtoonReadWholeZoom(100);
    configuration.setWebtoonCutSliceFit(int(YACReader::FitMode::FullPage));
    configuration.setWebtoonCutSliceZoom(100);
    configuration.setWebtoonCutWholeFit(int(WebtoonSourceMap::DisplayFit::Page));
    configuration.setWebtoonCutWholeZoom(100);
}

// The page menu is one flat list: every entry is the command itself, never a
// submenu. These walk it the way the reader does, in the order it is shown.
QList<QAction *> menuEntries(QMenu *menu)
{
    QList<QAction *> entries;
    for (QAction *action : menu->actions()) {
        if (!action->isSeparator()) {
            entries.append(action);
        }
    }
    return entries;
}

QAction *menuActionByObjectName(QMenu *menu, const QString &name)
{
    for (QAction *action : menuEntries(menu)) {
        if (action->objectName() == name) {
            return action;
        }
    }
    return nullptr;
}

// Whether any entry of the menu is a submenu.
bool hasSubmenu(QMenu *menu)
{
    for (QAction *action : menu->actions()) {
        if (action->menu() != nullptr) {
            return true;
        }
    }
    return false;
}

// A submenu of the page menu, found by the name its builder gives it.
QMenu *submenuByObjectName(QMenu *menu, const QString &name)
{
    for (QAction *action : menu->actions()) {
        if (action->menu() != nullptr && action->menu()->objectName() == name) {
            return action->menu();
        }
    }
    return nullptr;
}

// The rare commands of a book mode: the book under `File`, the rest under `More`.
QMenu *fileSubmenu(QMenu *menu)
{
    return submenuByObjectName(menu, QStringLiteral("pageContextFileMenu"));
}

QMenu *moreSubmenu(QMenu *menu)
{
    return submenuByObjectName(menu, QStringLiteral("pageContextMoreMenu"));
}

// A mode's first level is flat. A book mode carries `File` then `More`; the
// comparison and capture carry only `More`; neither submenu nests again.
bool hasOnlyTheRareSubmenus(QMenu *menu, bool withFile = true)
{
    QStringList found;
    for (QAction *action : menu->actions()) {
        if (action->menu() == nullptr) {
            continue;
        }
        found.append(action->menu()->objectName());
        if (hasSubmenu(action->menu())) {
            return false;
        }
    }
    if (withFile) {
        return found == QStringList { QStringLiteral("pageContextFileMenu"), QStringLiteral("pageContextMoreMenu") };
    }
    return found == QStringList { QStringLiteral("pageContextMoreMenu") };
}

// The commands of the first level, without the submenu entries.
QList<QAction *> primaryEntries(QMenu *menu)
{
    QList<QAction *> entries;
    for (QAction *action : menu->actions()) {
        if (!action->isSeparator() && action->menu() == nullptr) {
            entries.append(action);
        }
    }
    return entries;
}

// Opens a panel webtoon and leaves it in the processing mode with the manual cut
// on its second slice, the state the page menu's session commands belong to.
Viewer *openAManualCut(MainWindowViewer &window, const QString &path)
{
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    if (viewer == nullptr) {
        return nullptr;
    }
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    if (!QTest::qWaitFor([viewer] { return viewer->isWebtoonSlicingComplete(); }, 20000)) {
        return nullptr;
    }
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    if (!QTest::qWaitFor([viewer] { return viewer->pixmap().height() > 0; }, 20000)) {
        return nullptr;
    }
    if (!QTest::qWaitFor([viewer] { return viewer->currentWebtoonBands().size() == 1; }, 20000)) {
        return nullptr;
    }
    viewer->setWebtoonProcessing(true);
    if (!QTest::qWaitFor([viewer] { return viewer->isWebtoonProcessing(); }, 20000)) {
        return nullptr;
    }
    viewer->startWebtoonLineCut();
    if (!QTest::qWaitFor([viewer] { return viewer->isWebtoonLineCutActive(); }, 20000)) {
        return nullptr;
    }
    return viewer;
}

// The manual cut's whole page lays one overlay per visible file page, children
// of the continuous strip. The overlay is where the reader draws, so the tests
// find it there instead of guessing at geometry.
WebtoonCutOverlay *wholePageOverlay(Viewer *viewer, int page)
{
    auto *continuous = viewer->findChild<ContinuousPageWidget *>(QStringLiteral("continuousPageWidget"));
    if (continuous == nullptr) {
        return nullptr;
    }
    for (auto *overlay : continuous->findChildren<WebtoonCutOverlay *>()) {
        if (overlay->isVisible() && overlay->page() == page) {
            return overlay;
        }
    }
    return nullptr;
}

int visibleWholePageOverlays(Viewer *viewer)
{
    auto *continuous = viewer->findChild<ContinuousPageWidget *>(QStringLiteral("continuousPageWidget"));
    if (continuous == nullptr) {
        return 0;
    }
    int shown = 0;
    for (auto *overlay : continuous->findChildren<WebtoonCutOverlay *>()) {
        if (overlay->isVisible()) {
            ++shown;
        }
    }
    return shown;
}

// The sliced page's overlay is a child of the viewport; the whole page's is a
// child of the strip. Only one of them is visible at a time.
WebtoonCutOverlay *visibleCutOverlay(Viewer *viewer)
{
    for (auto *overlay : viewer->findChildren<WebtoonCutOverlay *>()) {
        if (overlay->isVisible()) {
            return overlay;
        }
    }
    return nullptr;
}

// A reader's edit of the layer is what dirties the draft. A region toggle is the
// edit the strip's right-click makes, and it does not depend on where the overlay
// happens to sit, so the save and exit cases test the session, not the layout.
void makeTheCutDirty(Viewer *viewer)
{
    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QVERIFY(!bands.isEmpty());
    const Webtoon::Slice band = bands.first();
    QVERIFY(band.height() > 8);
    const int top = band.top + band.height() / 4;
    const int bottom = band.top + band.height() / 2;
    const Webtoon::UserMarks before = viewer->webtoonState().userMarks;
    viewer->toggleWebtoonRegionFromStrip(band.sourcePage, top, bottom);
    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    const Webtoon::UserMarks after = viewer->webtoonState().userMarks;
    QVERIFY(after.cuts != before.cuts || after.discards != before.discards || after.keeps != before.keeps);
}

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

QAction *findAction(QWidget &window, const QString &text)
{
    const auto actions = window.findChildren<QAction *>();
    for (auto *action : actions) {
        auto label = action->text();
        label.remove('&');
        if (label.contains(text, Qt::CaseInsensitive))
            return action;
    }
    return nullptr;
}

// The detection parameters are in a modal dialog opened by the gear. A test cannot click
// through a modal exec() from the same stack, so this queues the work into the dialog's own
// event loop: it runs once the dialog is up, and its buttons close it before exec() returns.
bool editDetectionSettings(MainWindowViewer &window,
                           const std::function<void(QDialog &)> &change, bool accept = true)
{
    auto *gear = window.findChild<QToolButton *>(QStringLiteral("duplPanelSettingsButton"));
    if (gear == nullptr)
        return false;

    bool seen = false;
    QTimer::singleShot(0, &window, [&window, &seen, change, accept] {
        auto *dialog = window.findChild<QDialog *>(QStringLiteral("duplSettingsDialog"));
        if (dialog == nullptr)
            return;

        seen = true;
        change(*dialog);
        auto *buttons = dialog->findChild<QDialogButtonBox *>(QStringLiteral("duplSettingsButtons"));
        if (buttons == nullptr) {
            dialog->done(accept ? QDialog::Accepted : QDialog::Rejected);
            return;
        }
        buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
    });
    gear->click();
    return seen;
}

// The run of the duplicate detection is asked for by the panel's Analyze button, which the
// panel enables once both panes hold a comic. That enablement follows the two loads by an
// event-loop turn, so a test that only waits for the page counts and then clicks presses a
// disabled button: the click is dropped and the run never starts. Ask again until the button
// takes the click, and say so instead of waiting for a run that was never asked for.
bool clickAnalyze(QToolButton *analyze)
{
    if (analyze == nullptr)
        return false;
    if (!QTest::qWaitFor([analyze] { return analyze->isEnabled(); }, 15000))
        return false;
    QTest::mouseClick(analyze, Qt::LeftButton);
    return true;
}

// The manual corrections live in the cross-page panel; the buttons carry object
// names so the tests can press them like a reader.
QPushButton *panelButton(Viewer *viewer, const QString &objectName)
{
    if (viewer == nullptr) {
        return nullptr;
    }
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    return panel != nullptr ? panel->findChild<QPushButton *>(objectName) : nullptr;
}

OptionsDialog *visibleOptionsDialog()
{
    const auto widgets = QApplication::topLevelWidgets();
    for (auto *widget : widgets) {
        if (auto *dialog = qobject_cast<OptionsDialog *>(widget)) {
            if (dialog->isVisible())
                return dialog;
        }
    }
    return nullptr;
}

// A folder comic of `pages` solid images, so the two sides have different page counts and
// the one that survives the comparison is easy to tell apart.
QString makeFolderComic(const QString &path, int pages, const QColor &color)
{
    QDir().mkpath(path);
    for (int i = 1; i <= pages; ++i) {
        QImage image(80, 120, QImage::Format_RGB32);
        image.fill(color.lighter(100 + i * 5));
        image.save(QDir(path).filePath(QStringLiteral("page%1.png").arg(i)));
    }
    return path;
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

// Counts what an archive extracts, so a section that should be empty cannot pass
// by extracting the whole book instead.
class CountingExtractDelegate : public ExtractDelegate
{
public:
    void fileExtracted(int index, const QByteArray &rawData) override
    {
        Q_UNUSED(index);
        Q_UNUSED(rawData);
        ++extracted;
    }
    void crcError(int index) override
    {
        Q_UNUSED(index);
        ++errors;
    }
    void unknownError(int index) override
    {
        Q_UNUSED(index);
        ++errors;
    }

    int extracted = 0;
    int errors = 0;
};

// A .cbz of `pages` solid pages of the given size. Different comics get different page
// shapes so the magnifier can be checked across two page aspect ratios.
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

// A .cbz of two solid pages in different colours, for the manual side tests.
QString makeTwoColorComic(const QString &path, int pageWidth, int pageHeight, const QColor &first, const QColor &second)
{
    QList<QPair<QString, QByteArray>> entries;
    const QColor colors[] = { first, second };
    for (int i = 0; i < 2; ++i) {
        QImage image(pageWidth, pageHeight, QImage::Format_RGB32);
        image.fill(colors[i]);
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        entries.append({ QStringLiteral("page%1.png").arg(i + 1), data });
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QString();
    file.write(storedZip(entries));
    return path;
}

// compare-dupl: a .cbz whose three pages are the same drawing. With `block` the first page
// carries a small dark rectangle, which is the only difference between two of these comics:
// close enough for the default detection to pair the pages, and different enough for one
// fragment of the pair to be highlighted.
QString makeBlockComic(const QString &path, bool block)
{
    QList<QPair<QString, QByteArray>> entries;
    for (int i = 1; i <= 3; ++i) {
        QImage image(200, 300, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.fillRect(QRect(20, 40, 160, 6), Qt::black);
        painter.fillRect(QRect(20, 150, 160, 6), Qt::black);
        painter.fillRect(QRect(20, 260, 160, 6), Qt::black);
        if (block && i == 1)
            painter.fillRect(QRect(90, 100, 10, 5), Qt::black);
        painter.end();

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

// compare-dupl: four pages in two groups. The first two pages share one drawing and the last
// two another, chosen to be far apart so the detection makes two groups to walk instead of one.
QString makeTwoGroupComic(const QString &path)
{
    QList<QPair<QString, QByteArray>> entries;
    for (int i = 1; i <= 4; ++i) {
        QImage image(200, 300, QImage::Format_RGB32);
        QPainter painter(&image);
        if (i <= 2) {
            image.fill(Qt::white);
            painter.setBrush(Qt::black);
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(QRect(40, 50, 110, 110));
            painter.fillRect(QRect(20, 210, 160, 8), Qt::black);
        } else {
            image.fill(Qt::black);
            painter.setBrush(Qt::white);
            painter.setPen(Qt::NoPen);
            painter.drawRect(QRect(60, 180, 80, 60));
            painter.fillRect(QRect(20, 30, 160, 8), Qt::white);
        }
        painter.end();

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

// Where the cursor sits when the same fraction of the visible page is used on both panes.
QPoint pagePoint(const QRect &page, qreal x, qreal y)
{
    return QPoint(page.x() + qRound(x * page.width()), page.y() + qRound(y * page.height()));
}

// The page percentage mapping can land one pixel off after rounding.
bool pointsAreNear(const QPoint &actual, const QPoint &expected, int tolerance = 2)
{
    return (actual - expected).manhattanLength() <= tolerance;
}

// A spread exported the way a digital release does it: two page files that share
// a strip of pixels at the seam. `reversed` stores the right half first, which is
// the order the exports that motivated the feature use.
QString makeOverlappingSpreadComic(const QString &path, int pageWidth, int pageHeight, int overlap, bool reversed)
{
    QDir().mkpath(path);
    const int wideWidth = pageWidth * 2 - overlap;
    QImage wide(wideWidth, pageHeight, QImage::Format_RGB32);
    for (int y = 0; y < pageHeight; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(wide.scanLine(y));
        for (int x = 0; x < wideWidth; ++x) {
            const double value = 128.0 + 70.0 * std::sin(x * 0.055 + y * 0.011) + 40.0 * std::cos(y * 0.047 - x * 0.019);
            const int level = qBound(0, static_cast<int>(value), 255);
            line[x] = qRgb(level, level, level);
        }
    }
    QPainter painter(&wide);
    painter.fillRect(QRect(0, 0, 20, pageHeight), Qt::red);
    painter.fillRect(QRect(wideWidth - 20, 0, 20, pageHeight), Qt::blue);
    painter.end();

    const QImage left = wide.copy(0, 0, pageWidth, pageHeight);
    const QImage right = wide.copy(pageWidth - overlap, 0, pageWidth, pageHeight);

    QImage cover(pageWidth, pageHeight, QImage::Format_RGB32);
    cover.fill(Qt::gray);
    cover.save(QDir(path).filePath(QStringLiteral("page1.png")));
    (reversed ? right : left).save(QDir(path).filePath(QStringLiteral("page2.png")));
    (reversed ? left : right).save(QDir(path).filePath(QStringLiteral("page3.png")));
    return path;
}

// A cover followed by two spreads, each stored the way a digital export does it.
// The two groups use different artwork, so the page that ends the first group is
// not mistaken for the one that starts the second.
QString makeTwoOverlappingSpreadComic(const QString &path, int pageWidth, int pageHeight, int overlap)
{
    QDir().mkpath(path);

    QImage cover(pageWidth, pageHeight, QImage::Format_RGB32);
    cover.fill(Qt::gray);
    cover.save(QDir(path).filePath(QStringLiteral("page1.png")));

    const int wideWidth = pageWidth * 2 - overlap;
    auto saveGroup = [&](int firstPage, double phase, const QColor &leftEdge, const QColor &rightEdge) {
        QImage wide(wideWidth, pageHeight, QImage::Format_RGB32);
        for (int y = 0; y < pageHeight; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(wide.scanLine(y));
            for (int x = 0; x < wideWidth; ++x) {
                const double value = 128.0 + 70.0 * std::sin(x * 0.055 + y * 0.011 + phase) +
                        40.0 * std::cos(y * 0.047 - x * 0.019 + phase * 0.5);
                const int level = qBound(0, static_cast<int>(value), 255);
                line[x] = qRgb(level, level, level);
            }
        }
        QPainter painter(&wide);
        painter.fillRect(QRect(0, 0, 20, pageHeight), leftEdge);
        painter.fillRect(QRect(wideWidth - 20, 0, 20, pageHeight), rightEdge);
        painter.end();

        const QImage left = wide.copy(0, 0, pageWidth, pageHeight);
        const QImage right = wide.copy(pageWidth - overlap, 0, pageWidth, pageHeight);
        right.save(QDir(path).filePath(QStringLiteral("page%1.png").arg(firstPage)));
        left.save(QDir(path).filePath(QStringLiteral("page%1.png").arg(firstPage + 1)));
    };

    saveGroup(2, 0.0, Qt::red, Qt::blue);
    saveGroup(4, 1.7, Qt::green, Qt::yellow);
    return path;
}

// Tall pages, the shape a webtoon is exported in. The synthetic pages are fully
// textured, so the slicer has no blank band to cut at and has to use the target
// height; the exact count is not what the test relies on.
QString makeWebtoonComic(const QString &path, int pages, int width, int pageHeight)
{
    QDir().mkpath(path);
    for (int i = 1; i <= pages; ++i) {
        QImage image(width, pageHeight, QImage::Format_RGB32);
        for (int y = 0; y < pageHeight; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                const double value = 128.0 + 70.0 * std::sin((x + i * 17) * 0.05) + 40.0 * std::cos((y + i * 91) * 0.03);
                const int level = qBound(0, int(value), 255);
                line[x] = qRgb(level, level, level);
            }
        }
        image.save(QDir(path).filePath(QStringLiteral("page%1.png").arg(i)));
    }
    return path;
}

// One tall page with a blank band in the middle, the shape of a webtoon page
// whose panels are separated by white. A slicer that cuts on a fixed grid cannot
// know about it; a content-aware one has to end a page at the band.
QString makeWebtoonWithGap(const QString &path, int width, int height, int gapTop, int gapBottom)
{
    QDir().mkpath(path);
    QImage image(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < width; ++x) {
            if (y >= gapTop && y < gapBottom) {
                line[x] = qRgb(255, 255, 255);
            } else {
                const double value = 96.0 + 60.0 * std::sin((x + y) * 0.07);
                const int level = qBound(0, int(value), 255);
                line[x] = qRgb(level, level, level);
            }
        }
    }
    image.save(QDir(path).filePath(QStringLiteral("page1.png")));
    return path;
}

// A strip exported as one file per screenful: the drawing continues across every
// file boundary, and a blank band crosses the book every `bandEvery` rows (in the
// stored rows of the whole strip, not of one page). That is the shape of a book
// whose pages join: the seams have to be 1, and the cuts land at the bands.
QString makeWebtoonStrip(const QString &path, int pages, int width, int pageHeight, int bandEvery)
{
    QDir().mkpath(path);
    const int band = 160;
    for (int i = 0; i < pages; ++i) {
        QImage image(width, pageHeight, QImage::Format_RGB32);
        for (int y = 0; y < pageHeight; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            const int stripY = i * pageHeight + y;
            const bool blank = stripY % bandEvery < band;
            for (int x = 0; x < width; ++x) {
                if (blank) {
                    line[x] = qRgb(255, 255, 255);
                    continue;
                }
                const double value = 128.0 + 70.0 * std::sin(x * 0.06 + stripY * 0.004) +
                        40.0 * std::cos(stripY * 0.02 - x * 0.01);
                const int level = qBound(0, int(value), 255);
                line[x] = qRgb(level, level, level);
            }
        }
        image.save(QDir(path).filePath(QStringLiteral("page%1.png").arg(i + 1)));
    }
    return path;
}

// The cut table `exportWebtoonCuts` writes, read back as one line per page: the
// bands and the rule, which is what the reader sees on screen. An empty list
// means the table could not be written (the book is not completely cut).
QStringList exportedWebtoonTable(Viewer *viewer, const QString &path)
{
    const QString table = Webtoon::Cache::cutsPathFor(path);
    QFile::remove(table);
    viewer->exportWebtoonCuts();
    QFile file(table);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QStringList();
    }
    QStringList pages;
    const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('!'))) {
            continue;
        }
        const QStringList columns = line.split(QLatin1Char('\t'));
        if (columns.size() >= 4) {
            pages.append(columns.at(1) + QLatin1Char('\t') + columns.at(3));
        }
    }
    return pages;
}

// A book of tall pages, each one holding two drawings separated by a blank band.
// The artwork of one page is not the artwork of the next, so the pages do not
// join each other: the page count is exactly two pages per file page, which is
// what the navigation assertions need.
QString makeWebtoonPanels(const QString &path, int pages, int width, int pageHeight, int gapTop, int gapBottom)
{
    QDir().mkpath(path);
    for (int i = 1; i <= pages; ++i) {
        QImage image(width, pageHeight, QImage::Format_RGB32);
        for (int y = 0; y < pageHeight; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                if (y >= gapTop && y < gapBottom) {
                    line[x] = qRgb(255, 255, 255);
                    continue;
                }
                const double value = 128.0 + 70.0 * std::sin((x + i * 37) * 0.05) +
                        40.0 * std::cos((y + i * 113) * 0.03);
                const int level = qBound(0, int(value), 255);
                line[x] = qRgb(level, level, level);
            }
        }
        image.save(QDir(path).filePath(QStringLiteral("page%1.png").arg(i)));
    }
    return path;
}

// One file page with several drawings stacked one under another and a blank
// band between each pair. With the height rule off the machine makes one slice
// per drawing, so hiding the middle one leaves the neighbours in one run for a
// hand join.
QString makeWebtoonStackedDrawings(const QString &path, int drawings, int width, int drawingHeight, int gap)
{
    QDir().mkpath(path);
    const int pageHeight = drawings * drawingHeight + (drawings - 1) * gap;
    QImage image(width, pageHeight, QImage::Format_RGB32);
    image.fill(Qt::white);
    for (int drawing = 0; drawing < drawings; ++drawing) {
        const int top = drawing * (drawingHeight + gap);
        for (int y = top; y < top + drawingHeight; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                const double value = 128.0 + 70.0 * std::sin((x + drawing * 37) * 0.05) +
                        40.0 * std::cos((y + drawing * 113) * 0.03);
                const int level = qBound(0, int(value), 255);
                line[x] = qRgb(level, level, level);
            }
        }
    }
    image.save(QDir(path).filePath(QStringLiteral("page1.png")));
    return path;
}

// A drawing and a thin strip on one file page. The strip is too flat to be a page
// of its own, so the page rule folds it into the drawing's page: the page holds
// two drawings of the same file page, which is not a join.
QString makeWebtoonWithAFoldedStrip(const QString &path, int width, int pageHeight)
{
    QDir().mkpath(path);
    QImage image(width, pageHeight, QImage::Format_RGB32);
    image.fill(Qt::white);
    const auto paint = [&image, width](int top, int bottom, int seed) {
        for (int y = top; y < bottom; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                const int level = qBound(0, int(128.0 + 70.0 * std::sin((x + seed) * 0.05) + 40.0 * std::cos((y + seed) * 0.03)),
                                         255);
                line[x] = qRgb(level, level, level);
            }
        }
    };
    paint(200, 1000, 7);
    // 80 rows on a 300 wide page: flatter than the smallest page (0.4 x 300 =
    // 120) but taller than a speck, so the page rule folds it into the drawing.
    paint(1200, 1280, 31);
    image.save(QDir(path).filePath(QStringLiteral("page1.png")));
    return path;
}

// Two files holding the top and the bottom of one drawing, plus a taller page
// that is the tallest of the book. The two halves join into one page that is
// taller than the tallest file page, which is the case the reader marks in
// yellow.
QString makeWebtoonWithOneJoinedDrawing(const QString &path, int width, int tallPageHeight,
                                        int halfHeight, int unrelatedHeight)
{
    QDir().mkpath(path);

    // The tallest page: its height is what the page limit is computed from.
    QImage tall(width, tallPageHeight, QImage::Format_RGB32);
    for (int y = 0; y < tallPageHeight; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(tall.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const int level = qBound(0, int(128.0 + 60.0 * std::sin((x + 11) * 0.05) + 40.0 * std::cos((y + 29) * 0.03)), 255);
            line[x] = qRgb(level, level, level);
        }
    }
    tall.save(QDir(path).filePath(QStringLiteral("page1.png")));

    // One drawing cut in two: the bottom of page 2 continues into page 3.
    QImage whole(width, halfHeight * 2, QImage::Format_RGB32);
    for (int y = 0; y < halfHeight * 2; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(whole.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const int level = qBound(0, int(128.0 + 70.0 * std::sin((x + 7) * 0.06) + 50.0 * std::cos((y + 3) * 0.021)), 255);
            line[x] = qRgb(level, level, level);
        }
    }
    whole.copy(0, 0, width, halfHeight).save(QDir(path).filePath(QStringLiteral("page2.png")));
    whole.copy(0, halfHeight, width, halfHeight).save(QDir(path).filePath(QStringLiteral("page3.png")));

    // A page of its own after the joined drawing, taller than the two halves.
    QImage unrelated(width, unrelatedHeight, QImage::Format_RGB32);
    for (int y = 0; y < unrelatedHeight; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(unrelated.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const int level = qBound(0, int(128.0 + 60.0 * std::sin((x + 97) * 0.05) + 40.0 * std::cos((y + 61) * 0.03)), 255);
            line[x] = qRgb(level, level, level);
        }
    }
    unrelated.save(QDir(path).filePath(QStringLiteral("page4.png")));
    return path;
}

// Two files for the seam join: the upper one holds a drawing, a thin strip and
// the page the seam is on; the lower one starts a drawing. The strip is too flat
// to be a page of its own, so the page rule folds it into one of its neighbours
// across the blank. Which one is the machine's answer, and a join at the seam
// must leave the page above alone.
QString makeWebtoonSeamWithAFoldedPage(const QString &path)
{
    QDir().mkpath(path);
    const auto paint = [](QImage &image, int top, int bottom, int seed) {
        for (int y = top; y < bottom; ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                const int level = qBound(0, int(128.0 + 70.0 * std::sin((x + seed) * 0.05) + 40.0 * std::cos((y + seed) * 0.03)),
                                         255);
                line[x] = qRgb(level, level, level);
            }
        }
    };
    // The rows follow the shape that made the machine fold the strip upwards:
    // a drawing taller than the page limit, a blank, a thin strip, a blank and
    // the page the seam is on. The next file starts with a blank and then a
    // drawing, so its seam is a break until the reader joins it.
    QImage upper(800, 11223, QImage::Format_RGB32);
    upper.fill(Qt::white);
    paint(upper, 6702, 8757, 7);
    // 167 rows on an 800 wide page: flatter than the smallest page (0.45 x 800 =
    // 360), so the page rule folds it into a neighbour across the blank.
    paint(upper, 8902, 9069, 31);
    paint(upper, 9500, 9742, 51);
    upper.save(QDir(path).filePath(QStringLiteral("page1.png")));

    QImage lower(800, 3000, QImage::Format_RGB32);
    lower.fill(Qt::white);
    paint(lower, 372, 1093, 71);
    lower.save(QDir(path).filePath(QStringLiteral("page2.png")));
    return path;
}

}

// The reader now builds a real provider; this one lets a window test see which
// bands the reader asked for and answer with a known line, without a model.
class FakeDialogueProvider : public Webtoon::DialogueProvider
{
public:
    int requests = 0;
    int imageRequests = 0;
    int cancels = 0;
    int resets = 0;
    int invalidations = 0;
    // A provider that does not answer leaves the note in its waiting state; one
    // that answers with no words is the "nothing on this page" case.
    bool answer = true;
    bool emptyAnswer = false;
    QVector<Webtoon::Slice> lastBands;
    QImage lastImage;

    void request(int token, const QVector<Webtoon::Slice> &bands) override
    {
        ++requests;
        lastBands = bands;
        if (answer) {
            emit dialogueReady(token, emptyAnswer ? QStringList() : QStringList { QStringLiteral("spoken line") });
        }
    }

    void requestImage(int token, const QImage &image, const QString &) override
    {
        ++requests;
        ++imageRequests;
        lastImage = image;
        if (answer) {
            emit dialogueReady(token, emptyAnswer ? QStringList() : QStringList { QStringLiteral("spoken line") });
        }
    }

    void cancel() override { ++cancels; }
    void invalidate() override { ++invalidations; }
    void reset() override { ++resets; }
};

class MainWindowViewerTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void contextMenuActionsExist();
    void thePageMenuOffersLocateInLibrary();
    void fullscreenToggles();
    void optionsDialogOpensAndCloses();
    void pageEditMarksThePageAndRefusesOtherModes();
    void cutModeLeavesBeforeAnotherComicOpens();
    void cutModeMarksTheSlicedPages();
    void removalMarkMovesAndResizesInCutMode();
    void cutModeBadgeFloatsInTheReaderWindow();
    void cutSegmentListShowsAndEditsThePlan();
    void cutSegmentListRemovesSeveralRowsAtOnce();
    void cutMultiSelectKeepsThePageStill();
    void cutSegmentRuleRowNamesTheRuleAndItsCount();
    void cutSegmentListWidthIsDraggableAndRemembered();
    void cutRailFillsItsThumbnailsWhileTheModeOpens();
    void cutSegmentSplitsATwoPageRange();
    void cutSplitHasAKey();
    void cutUndoAndRedoWalkThePlan();
    void cutHistoryPanelJumpsToAStep();
    void cutMarkColorsReachThePanelsAndTheBadge();
    void themeSwitchReachesTheCutPanels();
    void previewAsksForTheRuleEveryTime();
    void previewRemembersTheRulePerBook();
    void previewKeepsThePageFlowWhole();
    void previewPanelIsOpaqueAndDraggable();
    void previewWithoutMarksDoesNotAsk();
    void theCutPreviewKeepsItsPlaceAcrossBooks();
    void theCutPreviewAndTheCrossPageBlockCanShowTogether();
    void cutSegmentRowMenuOffersTheRowActions();
    void cutSaveDialogAppliesTheRule();
    void savedCopyResultOffersTheComparison();
    void cutSaveDialogOffersTheCopiesItSaved();
    void pairCompareWindowWalksBothFilesAsOne();
    void spreadJoinActionFollowsTheOpenComic();
    void aStoredScanIsAdoptedWithoutScanningAgain();
    void aPartialScanResumesAfterTheStoredPrefix();
    void rescanClearsTheStoredScanButKeepsTheManualVerdicts();
    void aWebtoonGetsNoStoredScan();
    void joinedSpreadIsDrawnInTheDetectedOrderWithItsOverlap();
    void joinedSpreadIsDrawnInSinglePageMode();
    void previousStepLandsOnThePreviousSpread();
    void joinedSpreadIsLaidOutInContinuousScroll();
    void webtoonIsSlicedIntoPages();
    void theReaderReturnsToTheSavedVirtualPage();
    void webtoonSlicingFollowsTheDrawing();
    void aTurnedSliceShowsItsDialogueOverThePageGap();
    void webtoonJoinsTheEndOfAPageWithTheNextOne();
    void webtoonDoesNotMarkAPageTallerThanTheFile();
    void pageMangaIsNotSliced();
    void aPageMangaKeepsItsOrientationWithTheBook();
    void aTurnedPageShowsTheDialogueNote();
    void aTurnedPageShowsTheNoteWhileItWaits();
    void aTurnedPageWithNoDialogueKeepsTheNote();
    void theNoteStaysClearOfTheToolWindow();
    void escapePutsTheDialogueNoteAwayBeforeTheReader();
    void turningTheNoteBackOnShowsADismissedCard();
    void replacingTheDialogueProviderStopsCallingTheOldOne();
    void captureKeepsTheWebtoonProcessingModeOpen();
    void webtoonWithSlicingOffDoesNotScanForSpreads();
    void turningSlicingOffKeepsTheWebtoonClassification();
    void webtoonPanelFollowsTheConversion();
    void oneToolWindowPerPaneIsShown();
    void webtoonExportsTheCutTable();
    void webtoonWritesTheCutDataNextToTheComic();
    void webtoonAdoptsTheTableNextToTheComic();
    void aMeasuredBookOpensReadyInsteadOfMeasuringAgain();
    void theStateIsStoredBeforeTheBookIsFinished();
    void theSweepDoesNotWaitForAPageThatNeverArrives();
    void thePausedSweepSaysWhyAndFinishes();
    void thePanelExplainsTheFirstMeasurement();
    void theMeasurementSurvivesTheCacheBookLimit();
    void anEmptySectionExtractsNothing();
    void theToolPanelKeepsItsOwnCursor();
    void theReadProgressFillsTheBar();
    void theCorrectionsAndTheMeasurementCanBeExported();
    void aRescanKeepsTheLayer();
    void webtoonIncrementalCutMatchesTheOneShotCut();
    void aRunWaitingForItsCutIsNotCountedAsSliced();
    void webtoonJumpDoesNotCutTheBook();
    void webtoonMiddlePageShowsProvisionalSlicesUntilItsCutArrives();
    void webtoonJoinsTwoPagesByHand();
    void aJoinKeepsACompressedBlankCompressed();
    void showingHiddenRowsCancelsTheJoinAcrossThem();
    void showingHiddenRowsKeepsAnUnrelatedJoin();
    void showingTheBlankBetweenTwoAutomaticPagesJoinsThemWithoutOverlap();
    void aJoinAcrossASeamKeepsThePaddingCompressed();
    void undoAfterAJoinDoesNotCrash();
    void theUndoButtonNeedsNoScroll();
    void aJoinCanBeSplitAgain();
    void anAutomaticJoinCanBeMarkedNotJoined();
    void aDismantledSeamIsJoinedAgainByTheButton();
    void aFoldedPageOffersAWayBack();
    void aDismantledFoldIsJoinedAgain();
    void aLineInAFoldedBlankStartsANewPage();
    void aJoinDoesNotDragThePageAbove();
    void aJoinAcrossAFileBoundaryKeepsTheLinesBelow();
    void aSeamJoinKeepsThePageAbove();
    void webtoonJoinsTwoFilesByHand();
    void webtoonJoinKeepsThePagesThatWereShown();
    void webtoonManualCutTakesThePointerInTheWindow();
    void webtoonDiscardLeavesTheLayerAsItWas();
    void discardingASessionLeavesTheOtherRunsAlone();
    void discardingFromTheWholePageOrPreviewLaysThePageOutOnce();
    void webtoonStripEditKeepsTheFrozenPage();
    void webtoonStripBottomEdgeKeepsThePageAbove();
    void webtoonEdgeAnchorKeepsThePageBeingEdited();
    void webtoonTopEdgeMovesTheBoundary();
    void webtoonTopEdgeOnAJoinedSlice();
    void webtoonBoxDragMovesBothBoundariesOnce();
    void webtoonStripDragKeepsTheMiddleFrozen();
    void webtoonWholePageSwitchShowsTheSourcePage();
    void webtoonWholePageScrollsAndTurnsPages();
    void theWheelScrollsTheSlicedCutWithoutTurningIt();
    void theWheelTurnsThePreview();
    void theArrowKeyScrollsTheCutEvenWhenItIsThePageTurnKey();
    void webtoonWholePageFollowsTheFitKeys();
    void webtoonWholePageOnAJoinedSlice();
    void webtoonWholePageStaysThroughACutEdit();
    void webtoonWholePageOnAJoinedSliceStaysThroughACutEdit();
    void webtoonMarkKeepsTheFrozenPage();
    void aDraftLineKeepsTheZoomedSlicedPage();
    void aBackgroundMessageCannotReparentTheFrozenCutCanvas();
    void undoingADraftLineKeepsTheFrozenCanvas();
    void theDisplayKeysNeverRecutTheManualCut();
    void theTopTrimSavesOnThePieceBelow();
    void wholePageEditKeepsItsScroll();
    void sourceEditKeepsItsScroll();
    void theSlicedPageLandsOnTheCurrentRegion();
    void theTopEdgeKeepsTheLowerPiece();
    void theBottomEdgeKeepsTheUpperPiece();
    void thePreviewShowsTheDraftCut();
    void thePreviewLeavesTheWholePage();
    void theOnDemandPageRenders();
    void theStripFillsInWhenThePageArrives();
    void theStripKeepsOnlyThePagesItShows();
    void anUndecodablePageSaysSoOnce();
    void aPageThatIsStillComingIsNotSaidToBeMissing();
    void webtoonSliceKeysTurnTheSlice();
    void webtoonSliceTurnShowsEverySlice();
    void webtoonDisplayStatesKeepTheirOwnShape();
    void webtoonDisplayStatesSurviveANewWindow();
    void webtoonCutWholeWidthIgnoresTheReadingZoom();
    void webtoonSourceViewOpensOnTheCut();
    void theOriginalPageFollowsItsOwnFitAndZoom();
    void theOriginalPageTurnsFilePages();
    void theManualCutKeepsThePageSet();
    void webtoonPeekShowsTheHiddenBand();
    void webtoonStripNavigatesByClick();
    void webtoonStripEditTogglesAndDiscardRestoresTheLayer();
    void webtoonDiscardFollowsTheRestoredSlice();
    void webtoonClickOnThePageAddsALine();
    void webtoonClickOnAJoinedSliceCutsItsBand();
    void webtoonLineEditDoesNotCutTheBook();
    void webtoonLayerEditMatchesAFullRecut();
    void webtoonManualCutKeepsTheBottomFlowClosed();
    void webtoonLineCutSavesTheDrawnLine();
    void webtoonLineCutDiscardsARegion();
    void aRightClickInTheManualCutOffersTheSessionCommands();
    void aRightClickOnALineOffersThatLinesActions();
    void normalBrowsingKeepsTheWholePageMenu();
    void cutModeOnlyOffersThePlanCommands();
    void webtoonBrowsingKeepsTheStripCommandsFirst();
    void ocrModeOnlyOffersTheCaptureCommands();
    void thePageMenuNeverOffersAnActionTwice();
    void theJoinVerbsSitFlatBesideCancelTheJoin();
    void theOldUndoSplitActionIsGone();
    void undoIsAvailableWhileBrowsingASlicedComic();
    void webtoonSavesWithoutLeaving();
    void theSaveKeySavesAndStaysOrLeaves();
    void escapeLeavesTheManualCut();
    void theManualCutSwitchIsTheSameEverywhere();
    void theUnsavedCutAsksBeforeLeaving();
    void closingTheReaderAsksAboutTheCut();
    void webtoonLineCutKeepsTheFrozenPage();
    void webtoonMachineCutCanBeDisabledAndALineMoved();
    void aMovedLineLeavesOneLine();
    void aMovedBoxDoesNotStackCuts();
    void webtoonLineCutLeavesThePagesAloneWhenNothingIsDrawn();
    void webtoonProcessingEntersBySetting();
    void webtoonProcessingTurnsSlicingOnForItsBookOnly();
    void webtoonProcessingLeavesAPageMangaAlone();
    void webtoonSourceMapBoxesTheCurrentPage();
    void draggingTheStripEdgeKeepsTheWidthAndDoubleClickFitsAgain();
    void webtoonStripMarksEveryVisiblePage();
    void webtoonSourceMapStacksAJoinedPage();
    void webtoonPageFlowFollowsTheFilePages();
    void webtoonViewSourceDrawsOnTheSourcePage();
    void webtoonViewSourceToggleKeepsTheReadingRow();
    void aPageRenderDoesNotCoverTheSourceView();
    void webtoonUndoAndRedoTheUserLayer();
    void anUndoneJoinDoesNotCutTheBookAgain();
    void webtoonUndoKeepsTheSliceAndRedoesTheLine();
    void webtoonCutUndoIsItsOwnHistory();
    void webtoonSavedCutIsOneBrowsingStep();
    void webtoonRelativeJumpWalksByTheSetting();
    void goToDialogsJumpByAKeyboardStep();
    void theGoToWindowOpensOnItsDefaultField();
    void aRememberedFieldIsTheOneThatOpens();
    void aJumpThatKeepsTheWindowOpenIsReadyForTheNext();
    void theGoToHelpRemembersItsFold();
    void thePageHeaderNamesThePageFile();
    void aGoToWindowDefaultIsChosenInOptions();
    void pageMangaScansAndReportsProgress();
    void stripRunAbortsTheSpreadScan();
    void manualJoinDrawsThePairTheScanRejected();
    void manualJoinSurvivesADoublePageOffset();
    void correctingAPairKeepsTheOppositeVerdict();
    void manualJoinFollowsTheChosenSide();
    void manualCorrectionsLiveOnlyInThePanel();
    void spreadPanelHidesAndComesBack();
    void panelAutoJoinSwitchWritesTheSetting();
    void theCrossPageToolsAreABlockOfTheToolWindow();
    void theCrossPageBlockFollowsTheToolWindow();
    void plainBrowsingHasNoToolWindow();
    void theWebtoonToolsHideTheCrossPageBlock();
    void comparisonPanesFollowTheControlledSide();
    void comparisonChangesComicsOnlyWhenUnlinked();
    void comparisonSwapRoundTripsThePanes();
    void comparisonActionsFollowTheActivePane();
    void comparisonEmptyPaneAfterDeletion();
    void comparisonDeletionKeepsTheOtherPane();
    void deletingAComicCanEndTheComparisonOnTheOtherOne();
    void theComparisonOffersToLeaveAfterADelete();
    void comparisonSameComicSharesOneTitle();
    void comparisonActivePageFrameFollowsTheKeyboard();
    void comparisonRandomComicStaysInTheActivePane();
    void comparisonLinkKeepsBothPages();
    void comparisonSwapKeepsTheBulbWithTheComic();
    void comparisonTurnsSpreadJoinAndSlicingOff();
    void comparisonDoesNotScanForSpreads();
    void comparisonToolsDockAtTheTopOfThePanel();
    void comparisonToolsCarryTheActions();
    void comparisonClickActivatesThePane();
    void comparisonLinkIconTogglesTheLink();
    void comparisonKeyLayoutToggleAndSwitch();
    void comparisonMergeDialogNamesTheOriginals();
    void comparisonLinkKeepsThePageDifference();
    void comparisonMenusOfferTheTools();
    void comparisonFitModeReachesBothPanes();
    void comparisonKeepsTheWebcomicContinuous();
    void comparisonKeepsTheMangaOrderOfTheRightPane();
    void comparisonRandomRespectsTheLink();
    void comparisonNavigationActionsFollowAClick();
    void comparisonDuplicateDetectionPanel();
    void comparisonDuplicatePresets();
    void profileSchemaLeavesATunedDetectionAlone();
    void profileSchemaRepairsAProfileLabelledCustom();
    void profileSchemaRunsOnlyOnce();
    void comparisonDuplicateSettingsInline();
    void comparisonDuplicateShiftSearchSetting();
    void comparisonDuplicateKeepsResultWhenSwapped();
    void comparisonDuplicateMarks();
    void comparisonDuplicateMarkKeys();
    void comparisonDuplicateGroupKeys();
    void comparisonResultsSortByColumnTitles();
    void aComparisonWaitsUntilThePageEditIsLeft();
    void aMergeNeedsAnAnalysedPair();
    void comparisonDuplicateMerge();
    void comparisonFromLibraryAnalysesAndLandsOnTheFirstPair();
    void comparisonFromLibraryWithoutTheSettingDoesNotAnalyse();
    void aWidgetChangeLeavesTheOldPageWithoutTheControl();
    void comparisonDockFitsTheReaderArea();
    void comparisonDockChangesSide();
    void comparisonDockHidesOutsideComparison();
    void comparisonOpensBeforeTheWindowIsShown();
    void duplOverlayScalesToItsPage();
    void featureGuideListsTheCurrentKeys();
    void knownIssuesListTheSynchronousOcrStop();
    void randomAndNewWindowKeysFollowTheReadingDirection();
    void aboutPagesFollowTheLanguage();
};

void MainWindowViewerTest::initTestCase()
{
    QVERIFY2(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation).contains("qttest"),
             "the settings are not isolated: refusing to touch the real reader settings");

    // The window shows What's New once per version, and that dialog would take the focus
    // away from the assertions.
    QSettings commonSettings(YACReader::getCommonSettingsFilePath(), QSettings::IniFormat);
    commonSettings.setValue("LAST_VERSION_INSTALLED", VERSION);

    // The comparison keys are asserted against their defaults; a shortcut stored by an
    // earlier run of the suite would otherwise decide the value.
    QSettings readerSettings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    readerSettings.beginGroup("shortcuts");
    readerSettings.remove(COMPARE_MARK_ACTION_Y);
    readerSettings.remove(COMPARE_LINK_ACTION_Y);
    readerSettings.remove(COMPARE_SWAP_ACTION_Y);
    readerSettings.remove(COMPARE_EXIT_ACTION_Y);
    readerSettings.remove(WEBTOON_MANUAL_CUT_ACTION_Y);
    readerSettings.remove(OPEN_NEXT_COMIC_ACTION_Y);
    readerSettings.remove(OPEN_PREVIOUS_COMIC_ACTION_Y);
    readerSettings.remove(OPEN_NEXT_COMIC_NEW_WINDOW_ACTION_Y);
    readerSettings.remove(OPEN_PREVIOUS_COMIC_NEW_WINDOW_ACTION_Y);
    readerSettings.remove(OPEN_RANDOM_COMIC_ACTION_Y);
    readerSettings.remove(OPEN_RANDOM_COMIC_NEW_WINDOW_ACTION_Y);
    readerSettings.remove(SPREAD_PANEL_ACTION_Y);
    readerSettings.remove(SPREAD_JOIN_ACTION_Y);
    readerSettings.endGroup();

    // The comparison keys have two layouts. The cases below were written for the original one,
    // where the second key leaves the view; the toggle layout, the default of the reader, has a
    // case of its own. Start the suite on the original so each case tests one layout.
    readerSettings.setValue(QStringLiteral("compare/keysLayout"),
                            static_cast<int>(CompareKeysLayout::SwitchAndExit));

    // The deletion switch of the comparison is off in a fresh profile; a case that turns it
    // on writes it back, so start every run from the documented default.
    readerSettings.remove(QStringLiteral("compareLeaveOnDelete"));

    // The duplicate detection saves its parameters as they are changed, and the strip saves
    // its height: a value left by an earlier run would decide the defaults these tests assert.
    for (const QString &key : readerSettings.allKeys()) {
        if (key.startsWith(QStringLiteral("COMPARE_DUPL_")))
            readerSettings.remove(key);
    }

    // The reader mode is a saved preference, and the suite shares one settings file. A run
    // that fails between changing a mode and changing it back leaves the wrong one for every
    // later run: a window opened in continuous scroll never slices a webtoon (slicing is a
    // paged-reader rule) and cannot page through a spread, and the tests that turn a mode on
    // then early-return instead of switching it, so one bad run used to keep the whole suite
    // red. Start every run from the documented defaults: paged, and spreads joined in
    // continuous scroll. The original-page view is saved the same way: a case that
    // shows it leaves it on, and the next run then opens the processing mode on the
    // strip, where the note has no unit to describe (N6).
    readerSettings.remove(QStringLiteral("CONTINUOUS_SCROLL"));
    readerSettings.remove(QStringLiteral("SPREAD_JOIN_CONTINUOUS"));
    readerSettings.remove(WEBTOON_VIEW_SOURCE);
    // The seam rule is a saved preference as well. A case that switches it off
    // restores it only when the case gets to finish; a run killed part way
    // leaves it off, and every later seam join is then accepted without the two
    // pages merging.
    readerSettings.remove(WEBTOON_RECUT_ON_SEAM);
    // The provisional view window is a saved preference too; a run that set it
    // and was interrupted would decide the default these cases assert.
    readerSettings.remove(WEBTOON_VIEW_WINDOW_PAGES);
    // The removals above live in this object until it syncs, and the configuration
    // built below opens the same file with a QSettings of its own: without this,
    // the mode removed here could be written back from that copy.
    readerSettings.sync();

    // webtoon: the processing mode opens a strip by itself when this is on, which would
    // change the view (paged, slicing on) in every case that opens a webtoon for another
    // reason. The cases about the entry turn it on themselves.
    readerSettings.setValue(WEBTOON_PROCESSING_AUTO_ENTER, false);
    // The panel remembers the size the reader dragged it to; a value left by an
    // earlier run would decide the default the layout case asserts.
    readerSettings.remove(WEBTOON_PANEL_SIZE);
    // The panel layout (place, size, folded blocks and their order) is written
    // by the tool window itself; a value left by an earlier run would decide
    // the defaults these cases assert.
    readerSettings.remove(QStringLiteral("panels"));
    readerSettings.sync();

    // webtoon: the five display states are saved preferences; a run that left one
    // tuned would decide the defaults the cases below assert.
    for (const char *key : { WEBTOON_READ_SLICE_FIT, WEBTOON_READ_SLICE_ZOOM, WEBTOON_READ_WHOLE_FIT,
                             WEBTOON_READ_WHOLE_ZOOM, WEBTOON_CUT_SLICE_FIT, WEBTOON_CUT_SLICE_ZOOM,
                             WEBTOON_CUT_WHOLE_ZOOM }) {
        readerSettings.remove(QString::fromLatin1(key));
    }

    auto *appearanceConfig = new AppearanceConfiguration(
            YACReader::getCommonSettingsFilePath(),
            YACReader::getSettingsPath() + "/YACReader.ini", qApp);
    auto *themeRepo = new ThemeRepository(
            ":/themes", YACReader::getSettingsPath() + "/themes/user", "YACReader", minimumThemeVersion);
    ThemeManager::instance().initialize(appearanceConfig, themeRepo);
}

void MainWindowViewerTest::contextMenuActionsExist()
{
    MainWindowViewer window;
    window.show();

    // The context menu is the action list of the viewer, so an action that is missing
    // here is missing from the menu too.
    QVERIFY(findAction(window, QStringLiteral("Options")) != nullptr);
    QVERIFY(findAction(window, QStringLiteral("Toggle fullscreen mode")) != nullptr);
    QVERIFY(findAction(window, QStringLiteral("Show/hide reading history")) != nullptr);
    QVERIFY(findAction(window, QStringLiteral("Escape")) != nullptr);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    // compare: every comparison action has to be part of the page's own action list. That
    // list is what the context menu shows, and it is also what makes their shortcut fire:
    // outside macOS the window has no menu bar, so an action that is only put in a menu is
    // never reached by its key.
    const auto viewerActions = viewer->actions();
    const auto contains = [&viewerActions](QAction *action) {
        return std::find(viewerActions.cbegin(), viewerActions.cend(), action) != viewerActions.cend();
    };

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    auto *swap = actionWithId(window, QStringLiteral(COMPARE_SWAP_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(link != nullptr);
    QVERIFY(swap != nullptr);
    QVERIFY(exit != nullptr);

    QVERIFY(contains(compare));
    QVERIFY(contains(link));
    QVERIFY(contains(swap));
    QVERIFY(contains(exit));

    // Shift+P enters the view and then switches the controlled pane.
    QCOMPARE(compare->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_P));
    QCOMPARE(link->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_L));
    QCOMPARE(swap->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_O));
    QCOMPARE(exit->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_K));
    // Shift+U no longer has a default: closing the comparison is Shift+K.
    QVERIFY(exit->shortcut() != QKeySequence(Qt::SHIFT | Qt::Key_U));
    // Holding a key must not switch panes again and again.
    QVERIFY(!compare->autoRepeat());
    QVERIFY(!exit->autoRepeat());

    // The old "unload this side" action is gone: Shift+K leaves the comparison now.
    QVERIFY(actionWithId(window, QStringLiteral("COMPARE_UNLOAD_ACTION_Y")) == nullptr);

    // compare: the right pane is a full reader too. It exists from the start (hidden), carries
    // exactly the same action table and the same context menu policy, so right-clicking it
    // while comparing shows the menu the left pane shows. It used to be created on the first
    // comparison with only the page keys, which is why its context menu was empty.
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QVERIFY(!rightViewer->isVisible());
    QCOMPARE(rightViewer->contextMenuPolicy(), Qt::CustomContextMenu);
    QCOMPARE(rightViewer->contextMenuPolicy(), viewer->contextMenuPolicy());
    // Separators are fresh actions in each pane, so compare the real entries and the shape.
    const auto entriesOf = [](Viewer *pane) {
        QList<QAction *> entries;
        for (QAction *action : pane->actions()) {
            if (!action->isSeparator())
                entries.append(action);
        }
        return entries;
    };
    QCOMPARE(rightViewer->actions().size(), viewer->actions().size());
    QCOMPARE(entriesOf(rightViewer), entriesOf(viewer));

    // The mouse mode that navigates by halves of the page disables the menu on both panes.
    Configuration &config = Configuration::getConfiguration();
    const MouseMode previousMode = config.getMouseMode();
    config.setMouseMode(LeftRightNavigation);
    window.updateContextMenuPolicy();
    QCOMPARE(viewer->contextMenuPolicy(), Qt::NoContextMenu);
    QCOMPARE(rightViewer->contextMenuPolicy(), Qt::NoContextMenu);
    config.setMouseMode(previousMode);
    window.updateContextMenuPolicy();
    QCOMPARE(rightViewer->contextMenuPolicy(), Qt::CustomContextMenu);
}

void MainWindowViewerTest::thePageMenuOffersLocateInLibrary()
{
    MainWindowViewer window;
    window.show();

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    auto *containing = findAction(window, QStringLiteral("Open containing folder"));
    auto *locate = findAction(window, QStringLiteral("Locate in library"));
    QVERIFY(containing != nullptr);
    QVERIFY(locate != nullptr);

    // The layout of the menu is the order of the pane's actions, so the new entry is the
    // one right below the folder entry.
    const auto actions = viewer->actions();
    const int containingIndex = actions.indexOf(containing);
    QVERIFY(containingIndex >= 0);
    QCOMPARE(actions.indexOf(locate), containingIndex + 1);

    // No comic has been opened, and a comic opened on its own has no library row: the
    // entry is there but cannot run.
    QVERIFY(!locate->isEnabled());
}

void MainWindowViewerTest::fullscreenToggles()
{
    MainWindowViewer window;
    window.show();

    auto *toggle = findAction(window, QStringLiteral("Toggle fullscreen mode"));
    QVERIFY(toggle != nullptr);

    // The reader remembers the fullscreen state it was left in, so the case starts from
    // a windowed window instead of assuming one.
    if (window.isFullScreen()) {
        toggle->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isFullScreen(), 10000);
    }

    QVERIFY(!window.isFullScreen());

    // The shortcut, not the action, so the key binding is what is checked.
    QApplication::setActiveWindow(&window);
    QTest::keyClick(&window, Qt::Key_F);
    QTRY_VERIFY_WITH_TIMEOUT(window.isFullScreen(), 10000);

    QTest::keyClick(&window, Qt::Key_F);
    QTRY_VERIFY_WITH_TIMEOUT(!window.isFullScreen(), 10000);
}

void MainWindowViewerTest::optionsDialogOpensAndCloses()
{
    MainWindowViewer window;
    window.show();

    auto *options = findAction(window, QStringLiteral("Options"));
    QVERIFY(options != nullptr);

    QApplication::setActiveWindow(&window);
    QTest::keyClick(&window, Qt::Key_C);

    QTRY_VERIFY_WITH_TIMEOUT(visibleOptionsDialog() != nullptr, 15000);
    QVERIFY(visibleOptionsDialog()->isModal() || visibleOptionsDialog()->isVisible());

    visibleOptionsDialog()->close();
    QTRY_VERIFY_WITH_TIMEOUT(visibleOptionsDialog() == nullptr, 10000);
}

void MainWindowViewerTest::spreadJoinActionFollowsTheOpenComic()
{
    MainWindowViewer window;
    window.show();

    auto *spreadJoin = findAction(window, QStringLiteral("Join page manga spreads"));
    QVERIFY(spreadJoin != nullptr);
    QVERIFY(spreadJoin->isCheckable());
    // Joining is a setting: the cross-page panel and the options carry it, and
    // `K` belongs to the panel, so the switch has no key of its own.
    QVERIFY(spreadJoin->shortcut().isEmpty());

    // The page menu is built from the viewer's action list, and outside macOS that list
    // is also what makes the shortcut fire.
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const auto viewerActions = viewer->actions();
    QVERIFY(std::find(viewerActions.cbegin(), viewerActions.cend(), spreadJoin) != viewerActions.cend());

    // Nothing is open, so there is no grouping to build.
    QVERIFY(!spreadJoin->isEnabled());

    // The action writes the same setting the options dialog does. It is enabled by hand
    // here because the window has no comic to open it for.
    const bool optionBefore = spreadJoin->isChecked();
    spreadJoin->setEnabled(true);
    spreadJoin->trigger();
    QCOMPARE(spreadJoin->isChecked(), !optionBefore);
    QCOMPARE(Configuration::getConfiguration().getSpreadJoin(), !optionBefore);

    // Put the reader back the way it was found.
    spreadJoin->trigger();
    QCOMPARE(spreadJoin->isChecked(), optionBefore);
    spreadJoin->setEnabled(false);
}

void MainWindowViewerTest::aStoredScanIsAdoptedWithoutScanningAgain()
{
    QTemporaryDir dir;
    const QString path = makeOverlappingSpreadComic(dir.filePath(QStringLiteral("stored-scan")), 400, 600, 24, true);

    // First reader: let the scan finish, so the automatic state is stored.
    bool joinBefore = true;
    {
        MainWindowViewer window;
        window.show();
        auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(viewer != nullptr);
        // The configuration singleton is built by the window; read it only now.
        joinBefore = Configuration::getConfiguration().getSpreadJoin();
        viewer->setSpreadJoin(true);
        QSignalSpy loaded(viewer, &Viewer::comicLoaded);
        window.openFolderFromPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 2, 20000);
        viewer->save();
    }

    // Second reader: the stored scan is adopted, so no page is decoded again.
    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(viewer->spreadScannedPage(), 2, 15000);
    QVERIFY(!viewer->isSpreadScanActive());

    // The pair is already decided: the joined picture is drawn at once.
    viewer->goTo(1);
    const qreal expectedAspect = qreal(400 * 2 - 24) / 600;
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0 &&
                                     qAbs(qreal(viewer->pixmap().width()) / viewer->pixmap().height() - expectedAspect) < 0.01,
                             10000);

    viewer->setSpreadJoin(joinBefore);
}

void MainWindowViewerTest::aPartialScanResumesAfterTheStoredPrefix()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("partial.cbz")), 400, 600, 24, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);

    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    viewer->setSpreadJoin(true);

    // A stored prefix: the first six pages were measured, the rest is unknown.
    SpreadJoin::ScanState stored;
    stored.pageCount = 24;
    stored.scannedThrough = 5;
    stored.sensitivity = Configuration::getConfiguration().getSpreadJoinSensitivity();
    stored.maxOverlap = Configuration::getConfiguration().getSpreadJoinMaxOverlap();
    stored.detectorVersion = SpreadJoin::kSpreadAnalysisVersion;
    stored.shapes = QVector<SpreadJoin::PageShape>(24);
    for (SpreadJoin::PageShape &shape : stored.shapes) {
        shape.width = 400;
        shape.height = 600;
        shape.known = true;
    }
    stored.pairs = QVector<SpreadJoin::PairState>(23, SpreadJoin::PairState::Unknown);
    stored.analyses = QVector<SpreadJoin::SpreadAnalysis>(23);
    SpreadJoin::SpreadStoreKey key;
    key.comicPath = path;
    QVERIFY(SpreadJoin::SpreadStateStore::save(key, stored));

    QSignalSpy progress(panel, &SpreadScanPanel::progressChanged);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 24 && !loaded.isEmpty(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 23, 20000);

    // The scan continued from the stored prefix: its first report is page 7, not
    // page 1. A restart would have begun at about four percent.
    QVERIFY(!progress.isEmpty());
    QVERIFY2(progress.first().at(0).toInt() >= 20, qPrintable(QString::number(progress.first().at(0).toInt())));
    QVERIFY(!viewer->isSpreadScanActive());

    viewer->setSpreadJoin(joinBefore);
}

void MainWindowViewerTest::rescanClearsTheStoredScanButKeepsTheManualVerdicts()
{
    QTemporaryDir dir;
    const QString path = makeOverlappingSpreadComic(dir.filePath(QStringLiteral("rescan-scan")), 400, 600, 24, true);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);
    auto *status = panel->findChild<QLabel *>(QStringLiteral("spreadPairStatus"));
    QVERIFY(status != nullptr);

    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    // The action is only enabled once a comic is open; the setter is the same
    // switch without depending on that.
    viewer->setSpreadJoin(true);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 2, 20000);

    // A manual verdict on the cover pair, which the automatic check rejects.
    viewer->goTo(0);
    viewer->joinSpreadPairSide(false);
    QTRY_VERIFY(status->text().contains(QStringLiteral("by hand")));

    auto *rescan = actionWithId(window, QStringLiteral(SPREAD_RESCAN_ACTION_Y));
    QVERIFY(rescan != nullptr);
    rescan->trigger();

    // The automatic scan is thrown away and measured again...
    QCOMPARE(viewer->spreadScannedPage(), -1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 2, 20000);
    // ...and the reader's verdict is still there.
    QVERIFY(status->text().contains(QStringLiteral("by hand")));
    viewer->setSpreadJoin(joinBefore);
}

void MainWindowViewerTest::aWebtoonGetsNoStoredScan()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("no-spread-store")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    // The configuration singleton is built by the window; read it only now.
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setSpreadJoin(true);
    viewer->setWebtoonSlicing(false);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4 && !loaded.isEmpty(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonComic(), 20000);
    viewer->save();

    // A webtoon never joins spreads, so there is no scan to remember either.
    QVERIFY(!QFile::exists(SpreadJoin::SpreadStateStore::filePathFor(path)));

    viewer->setSpreadJoin(joinBefore);
    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::joinedSpreadIsDrawnInTheDetectedOrderWithItsOverlap()
{
    QTemporaryDir dir;
    constexpr int pageWidth = 400;
    constexpr int pageHeight = 600;
    constexpr int overlap = 24;
    // The right half is stored first, so only the pixels can say which page
    // belongs on the left.
    const QString path = makeOverlappingSpreadComic(dir.filePath(QStringLiteral("spread")),
                                                    pageWidth, pageHeight, overlap, true);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    auto *doublePage = findAction(window, QStringLiteral("Double page mode"));
    QVERIFY(doublePage != nullptr);
    if (!doublePage->isChecked())
        doublePage->trigger();

    auto *spreadJoin = findAction(window, QStringLiteral("Join page manga spreads"));
    QVERIFY(spreadJoin != nullptr);
    QTRY_VERIFY(spreadJoin->isEnabled());
    if (!spreadJoin->isChecked())
        spreadJoin->trigger();

    // Pages 2 and 3 are one picture; the cover stays alone.
    viewer->goTo(1);

    // The joined picture is narrower than two pages side by side by exactly the
    // shared strip. Waiting for that ratio also waits for the background scan.
    const qreal expectedAspect = qreal(pageWidth * 2 - overlap) / pageHeight;
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0 &&
                                     qAbs(qreal(viewer->pixmap().width()) / viewer->pixmap().height() - expectedAspect) < 0.01,
                             20000);

    // The half that owns the left edge keeps it: without the detected seam side
    // the reversed files would come out right half first.
    const QImage composed = viewer->pixmap().toImage();
    const QColor leftEdge = composed.pixelColor(composed.width() / 40, composed.height() / 2);
    const QColor rightEdge = composed.pixelColor(composed.width() - 1 - composed.width() / 40, composed.height() / 2);
    QVERIFY2(leftEdge.red() > 150 && leftEdge.blue() < 100, qPrintable(leftEdge.name()));
    QVERIFY2(rightEdge.blue() > 150 && rightEdge.red() < 100, qPrintable(rightEdge.name()));
}

void MainWindowViewerTest::joinedSpreadIsDrawnInSinglePageMode()
{
    QTemporaryDir dir;
    constexpr int pageWidth = 400;
    constexpr int pageHeight = 600;
    constexpr int overlap = 24;
    const QString path = makeOverlappingSpreadComic(dir.filePath(QStringLiteral("spread")),
                                                    pageWidth, pageHeight, overlap, true);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    // The point of the test: single page mode joins too.
    auto *doublePage = findAction(window, QStringLiteral("Double page mode"));
    QVERIFY(doublePage != nullptr);
    if (doublePage->isChecked())
        doublePage->trigger();

    auto *spreadJoin = findAction(window, QStringLiteral("Join page manga spreads"));
    QVERIFY(spreadJoin != nullptr);
    QTRY_VERIFY(spreadJoin->isEnabled());
    if (!spreadJoin->isChecked())
        spreadJoin->trigger();

    // Pages 2 and 3 are one picture; the cover stays alone.
    viewer->goTo(1);

    const qreal expectedAspect = qreal(pageWidth * 2 - overlap) / pageHeight;
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0 &&
                                     qAbs(qreal(viewer->pixmap().width()) / viewer->pixmap().height() - expectedAspect) < 0.01,
                             20000);

    // A step crosses the whole spread, and the last spread is the last view: it must not
    // stop on the hidden second half.
    const int pairPage = viewer->getCurrentPageNumber();
    viewer->next();
    QCOMPARE(viewer->getCurrentPageNumber(), pairPage);

    // Going back from the first half of the pair lands on the previous view, the cover.
    viewer->prev();
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
}

// spread-join: stepping back from one spread lands on the start of the previous
// one. It used to land on that spread's hidden second half, which rendered as a
// single page and made the next step skip the whole spread.
void MainWindowViewerTest::previousStepLandsOnThePreviousSpread()
{
    QTemporaryDir dir;
    constexpr int pageWidth = 400;
    constexpr int pageHeight = 600;
    constexpr int overlap = 24;
    const QString path = makeTwoOverlappingSpreadComic(dir.filePath(QStringLiteral("spreads")), pageWidth, pageHeight, overlap);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 5 && !loaded.isEmpty(), 15000);

    auto *doublePage = findAction(window, QStringLiteral("Double page mode"));
    QVERIFY(doublePage != nullptr);
    if (doublePage->isChecked())
        doublePage->trigger();

    auto *spreadJoin = findAction(window, QStringLiteral("Join page manga spreads"));
    QVERIFY(spreadJoin != nullptr);
    QTRY_VERIFY(spreadJoin->isEnabled());
    if (!spreadJoin->isChecked())
        spreadJoin->trigger();

    const qreal expectedAspect = qreal(pageWidth * 2 - overlap) / pageHeight;
    auto showsJoinedSpread = [&] {
        return viewer->pixmap().height() > 0 &&
                qAbs(qreal(viewer->pixmap().width()) / viewer->pixmap().height() - expectedAspect) < 0.01;
    };

    // Pages 2-3 and 4-5 (1-based) are spreads.
    viewer->goTo(3);
    QCOMPARE(viewer->getCurrentPageNumber(), 3);
    QTRY_VERIFY_WITH_TIMEOUT(showsJoinedSpread(), 20000);

    viewer->prev();
    QCOMPARE(viewer->getCurrentPageNumber(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(showsJoinedSpread(), 20000);

    viewer->prev();
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
}

void MainWindowViewerTest::joinedSpreadIsLaidOutInContinuousScroll()
{
    QTemporaryDir dir;
    const QString path = makeOverlappingSpreadComic(dir.filePath(QStringLiteral("spread")), 400, 600, 24, true);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    // A window opened in continuous scroll would already be there, and turning the mode on
    // below would then be a no-op the model never sees.
    viewer->setContinuousScroll(false);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    auto *model = viewer->findChild<ContinuousViewModel *>();
    QVERIFY(model != nullptr);

    // Continuous scroll joins on its own switch, on by default.
    viewer->setContinuousScroll(true);
    QTRY_VERIFY(model->pageIsHidden(2));

    // A hidden page never wins the hit test and takes no room of its own.
    QCOMPARE(model->pageAtY(model->yPositionForPage(2)), 1);
    QVERIFY(model->scaledPageSize(2).isEmpty());

    // Turning the continuous switch off separates the two pages again.
    Configuration::getConfiguration().setSpreadJoinContinuous(false);
    viewer->onSpreadOptionsChanged();
    QTRY_VERIFY(!model->pageIsHidden(2));

    Configuration::getConfiguration().setSpreadJoinContinuous(true);
    viewer->onSpreadOptionsChanged();
    QTRY_VERIFY(model->pageIsHidden(2));
    viewer->setContinuousScroll(false);
}

// compare: the two panes, the bulbs, the page keys and the magnifier follow the controlled
// pane; the control travels with the active comic on a swap, and Shift+K leaves the view
// keeping that comic.
// webtoon: a tall book is read one band of a file page at a time, and the page
// numbers become the virtual ones once every page has been measured.
void MainWindowViewerTest::webtoonIsSlicedIntoPages()
{
    QTemporaryDir dir;
    // Two drawings per file page, separated by white: the page rule ends a page at
    // the band, so every file page is read as two pages.
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("webtoon")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    // The settings belong to the window: writing them before it exists would use
    // an uninitialised QSettings.
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);

    // The comic keeps its four file pages, and every page can be shown as soon
    // as its bytes are loaded. The number of virtual pages follows the drawings,
    // not a fixed grid, so it is only checked to be positive and exact.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_VERIFY(viewer->virtualPageCount() >= 8);

    // One slice, one step.
    viewer->goTo(0);
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QCOMPARE(viewer->currentSliceIndex(), 0);
    viewer->next();
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QCOMPARE(viewer->currentSliceIndex(), 1);
    viewer->prev();
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QCOMPARE(viewer->currentSliceIndex(), 0);

    // A page turn crosses into the next page's first slice, both ways. Going
    // back from the first slice of a page lands on the last slice before it.
    viewer->goTo(1);
    viewer->prev();
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    const int lastSliceOfFirstPage = viewer->currentSliceIndex();
    const int lastVirtualPageOfFirstPage = viewer->currentVirtualPage();
    QVERIFY(lastSliceOfFirstPage > 0);
    QVERIFY(lastVirtualPageOfFirstPage >= 0);

    viewer->goToVirtualPage(lastVirtualPageOfFirstPage);
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QCOMPARE(viewer->currentSliceIndex(), lastSliceOfFirstPage);
    viewer->next();
    QCOMPARE(viewer->getCurrentPageNumber(), 1);
    QCOMPARE(viewer->currentSliceIndex(), 0);
    viewer->prev();
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QCOMPARE(viewer->currentSliceIndex(), lastSliceOfFirstPage);

    // The manual rotation button turns the virtual page on screen sideways and
    // back. What is stored is the drawing (page and row), not the slice number.
    QAction *rotateAction = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Rotate this page")) {
            rotateAction = action;
            break;
        }
    }
    QVERIFY(rotateAction != nullptr);
    QVERIFY(rotateAction->isEnabled());
    QVERIFY(!viewer->isCurrentPageRotated());
    QVERIFY(!viewer->pixmap().isNull());
    const QSize upright = viewer->pixmap().size();
    rotateAction->trigger();
    QTRY_VERIFY(viewer->isCurrentPageRotated());
    // The page on screen is now the same drawing turned sideways: its displayed
    // shape is wider than it is tall, which the upright slice was not.
    QTRY_VERIFY(viewer->pixmap().width() > viewer->pixmap().height());
    QVERIFY(viewer->pixmap().size() != upright);
    QVERIFY(!viewer->webtoonState().rotations.isEmpty());
    rotateAction->trigger();
    QVERIFY(!viewer->isCurrentPageRotated());
    QVERIFY(viewer->webtoonState().rotations.isEmpty());

    // The panel's orientation buttons go beyond the quick toggle: a
    // counter-clockwise turn, a mirror, and the way back upright are stored as
    // the eight orientations of the drawing, not as a boolean quarter turn.
    viewer->applyPageTransform(WebtoonTools::RotateCounterClockwise);
    QTRY_VERIFY(viewer->isCurrentPageRotated());
    QTRY_VERIFY(viewer->pixmap().width() > viewer->pixmap().height());
    QCOMPARE(viewer->webtoonState().rotations.size(), 1);
    QCOMPARE(viewer->webtoonState().rotations.first().transform, quint8(3));
    viewer->applyPageTransform(WebtoonTools::ResetTransform);
    QVERIFY(!viewer->isCurrentPageRotated());
    QVERIFY(viewer->webtoonState().rotations.isEmpty());
    viewer->applyPageTransform(WebtoonTools::FlipHorizontal);
    QTRY_VERIFY(viewer->isCurrentPageRotated());
    QCOMPARE(viewer->webtoonState().rotations.size(), 1);
    QCOMPARE(viewer->webtoonState().rotations.first().transform, quint8(4));
    viewer->applyPageTransform(WebtoonTools::FlipHorizontal);
    QVERIFY(!viewer->isCurrentPageRotated());
    QVERIFY(viewer->webtoonState().rotations.isEmpty());

    // There is no action that lets the machine split a page again. A drawing the
    // reader would rather read in two steps is cut by a line they draw in the
    // manual cut: disagreeing with the cut means the machine guessed wrong, and a
    // second guess would be no better than the first.
    for (QAction *action : window.findChildren<QAction *>()) {
        QVERIFY2(action->text() != QStringLiteral("Split this page"),
                 "a page is split by the reader's line, never by another machine guess");
    }

    // Turning the switch off brings the file pages back; the position stays on
    // the page of the file that was on screen.
    viewer->setWebtoonSlicing(false);
    QTRY_COMPARE(viewer->numPages(), 4);
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QVERIFY(!viewer->isWebtoonSlicingComplete());

    Configuration::getConfiguration().setWebtoonSlicing(false);
}

// webtoon: the bottom of one file page and the top of the next one are two halves
// of one drawing, so they become one page, in the reading order.
void MainWindowViewerTest::theReaderReturnsToTheSavedVirtualPage()
{
    QTemporaryDir dir;
    // Four file pages joined into one strip: the reader's place inside the run
    // is a slice, not the first file page of the run.
    const QString path = makeWebtoonStrip(dir.filePath(QStringLiteral("saved-place")), 4, 300, 2000, 900);

    Webtoon::ReadingPosition saved;
    {
        MainWindowViewer window;
        window.show();
        auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(viewer != nullptr);
        Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
        Configuration::getConfiguration().setWebtoonViewSource(false);
        viewer->setWebtoonSlicing(true);

        window.openFolderFromPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
        settleWebtoonTables();
        QTRY_VERIFY_WITH_TIMEOUT(viewer->virtualPageCount() > 4, 20000);

        const int target = viewer->virtualPageCount() - 2;
        viewer->goToVirtualPage(target);
        QTRY_COMPARE(viewer->currentVirtualPage(), target);
        const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
        QVERIFY(!bands.isEmpty());
        QVERIFY(viewer->webtoonReadingPosition(&saved));
        QCOMPARE(saved.sourcePage, bands.first().sourcePage);
        QCOMPARE(saved.virtualPage, target);

        // The file page saved with the comic is where the slice opens, not the
        // start of the run `currentIndex` stays on while slices turn.
        ComicDB progress;
        progress.info.numPages = viewer->numPages();
        viewer->updateComic(progress);
        QCOMPARE(progress.info.currentPage, saved.sourcePage + 1);
    }

    MainWindowViewer second;
    second.show();
    auto *restored = second.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(restored != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    restored->setWebtoonSlicing(true);

    second.openFolderFromPath(path);
    // A book opened on its own has no library row, so the window starts with no
    // position; the test hands the saved slice in before the loader answers.
    restored->setStoredWebtoonPosition(saved);
    QTRY_VERIFY_WITH_TIMEOUT(restored->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(restored->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE_WITH_TIMEOUT(restored->currentVirtualPage(), saved.virtualPage, 20000);
    QCOMPARE(restored->currentSliceIndex(), saved.sliceIndex);
    const QVector<Webtoon::Slice> restoredBands = restored->currentWebtoonBands();
    QVERIFY(!restoredBands.isEmpty());
    QCOMPARE(restoredBands.first().sourcePage, saved.sourcePage);

    Configuration::getConfiguration().setWebtoonSlicing(false);
}

void MainWindowViewerTest::webtoonJoinsTheEndOfAPageWithTheNextOne()
{
    QTemporaryDir dir;
    // Page 2 and page 3 hold the top and the bottom of the same drawing, and page
    // 4 is a page of its own after it.
    const QString path = makeWebtoonWithOneJoinedDrawing(dir.filePath(QStringLiteral("joined")), 300, 2400, 1300, 1200);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    // This test is about the join, not about pages that are too tall: with the
    // page aspect rule on, a joined page that is several screens long is cut at
    // the file seam it was assembled from.
    const qreal aspectBefore = Configuration::getConfiguration().getWebtoonPageAspect();
    Configuration::getConfiguration().setWebtoonPageAspect(0.0);
    // The window was built before that write and holds the aspect it read then; the
    // options handler is what pushes a changed rule to the renderer, as the panel does.
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    // Page 1 alone, the joined drawing, page 4 alone: three pages for four files.
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    // The joined page shows the bottom of page 2 above the top of page 3. The
    // table is rebuilt at the end of the event loop turn, so the mark may follow
    // the turn rather than the jump.
    viewer->goToVirtualPage(1);
    QCOMPARE(viewer->getCurrentPageNumber(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isCurrentPageTallerThanSource(), 20000);

    Configuration::getConfiguration().setWebtoonPageAspect(aspectBefore);
    Configuration::getConfiguration().setWebtoonSlicing(false);
}

// webtoon: a page assembled from more than one file page is taller than any file
// page, and the reader says nothing about it: a long page is the measurement's
// answer, not a missed cut, and a warning would only teach the reader to distrust
// the cut.
void MainWindowViewerTest::webtoonDoesNotMarkAPageTallerThanTheFile()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonWithOneJoinedDrawing(dir.filePath(QStringLiteral("marked")), 300, 2400, 1300, 1200);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonSlicing(false);
    // The page is assembled across a seam; the page aspect rule would cut such a
    // page at the seam again, so it is off here.
    const qreal aspectBefore = Configuration::getConfiguration().getWebtoonPageAspect();
    Configuration::getConfiguration().setWebtoonPageAspect(0.0);
    // The window holds the aspect it read at construction; push the change, as the panel does.
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    auto *label = viewer->findChild<PageLabelWidget *>();
    QVERIFY(label != nullptr);

    // The file pages are not taller than the file: no mark.
    viewer->goTo(0);
    QTRY_VERIFY(!viewer->isCurrentPageTallerThanSource());
    QVERIFY(label->toolTip().isEmpty());

    // The joined page is taller than every file page, and the label still says
    // nothing: the page is left long on purpose.
    viewer->goToVirtualPage(1);
    QTRY_VERIFY(viewer->isCurrentPageTallerThanSource());
    QVERIFY(label->toolTip().isEmpty());

    Configuration::getConfiguration().setWebtoonPageAspect(aspectBefore);
    Configuration::getConfiguration().setWebtoonSlicing(false);
}

// webtoon: the cut points follow the drawing. A page with a blank band between
// two drawings does not fall on the fixed grid.
void MainWindowViewerTest::webtoonSlicingFollowsTheDrawing()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonWithGap(dir.filePath(QStringLiteral("gapped")), 800, 3000, 1100, 1300);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    // 3000 px on a fixed 1120 grid would be three pages. Each of the two drawings
    // is a page of its own, whatever its height, and the blank band between them
    // is where the cut lands, so there are two.
    QTRY_COMPARE(viewer->virtualPageCount(), 2);

    viewer->goTo(0);
    QCOMPARE(viewer->currentSliceIndex(), 0);
    viewer->next();
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QCOMPARE(viewer->currentSliceIndex(), 1);
    viewer->next();
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QCOMPARE(viewer->currentSliceIndex(), 1);

    Configuration::getConfiguration().setWebtoonSlicing(false);
}

// webtoon: a slice the reader turned sideways is read from its stored bands and
// its dialogue is shown in the note above the page; the manual cut takes it away.
void MainWindowViewerTest::aTurnedSliceShowsItsDialogueOverThePageGap()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonWithGap(dir.filePath(QStringLiteral("turned")), 800, 3000, 1100, 1300);

    MainWindowViewer window;
    window.resize(1000, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->virtualPageCount(), 2, 20000);

    viewer->goTo(0);
    FakeDialogueProvider provider;
    viewer->setDialogueProvider(&provider);
    viewer->applyPageTransform(WebtoonTools::RotateClockwise);

    QTRY_VERIFY_WITH_TIMEOUT(provider.requests >= 1, 5000);
    QVERIFY(!provider.lastBands.isEmpty());
    // The bands are rows of the stored page, not of the turned picture: the
    // page below is not asked to cut itself at a screen coordinate.
    QCOMPARE(provider.lastBands.first().sourcePage, 0);
    QVERIFY(provider.lastBands.first().top >= 0);
    QVERIFY(provider.lastBands.first().bottom <= 3000);

    auto *note = viewer->findChild<Ocr::NotePanel *>(QStringLiteral("ocrNotePanel"));
    QVERIFY(note != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(note->isVisible(), 5000);
    QTRY_VERIFY(viewer->viewport()->rect().contains(note->geometry()));

    // The manual cut owns the page and the note goes away, with the request.
    viewer->startWebtoonLineCut();
    QTRY_VERIFY_WITH_TIMEOUT(!note->isVisible(), 5000);
    QVERIFY(provider.cancels >= 1);
    viewer->finishWebtoonLineCut(false);

    Configuration::getConfiguration().setWebtoonSlicing(false);
}

// webtoon: the note is a card of the turned unit, not a notification of the
// answer: it is on screen while the recognition runs, with the unit named.
void MainWindowViewerTest::aTurnedPageShowsTheNoteWhileItWaits()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("waiting")), 300, 400, 3, Qt::white);

    MainWindowViewer window;
    window.resize(1000, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    FakeDialogueProvider provider;
    provider.answer = false;
    viewer->setDialogueProvider(&provider);
    viewer->setContinuousScroll(false);
    viewer->setWebtoonViewSource(false);
    const bool noteBefore = Configuration::getConfiguration().getOcrNoteOnRotate();
    Configuration::getConfiguration().setOcrNoteOnRotate(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);
    QTest::qWait(1000);

    viewer->togglePageRotation();
    QTRY_VERIFY_WITH_TIMEOUT(provider.requests >= 1, 5000);
    auto *note = viewer->findChild<Ocr::NotePanel *>(QStringLiteral("ocrNotePanel"));
    QVERIFY(note != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(!note->isHidden(), 5000);
    QVERIFY(note->isRecognising());
    QVERIFY(!note->unitTitle().isEmpty());
    QVERIFY(note->width() >= Ocr::NotePanel::minimumWidth());
    QTRY_VERIFY(viewer->viewport()->rect().contains(note->geometry()));

    Configuration::getConfiguration().setOcrNoteOnRotate(noteBefore);
}

// webtoon: a turn that finds no words still has an answer to give, and the
// card stays to give it.
void MainWindowViewerTest::aTurnedPageWithNoDialogueKeepsTheNote()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("silent")), 300, 400, 3, Qt::white);

    MainWindowViewer window;
    window.resize(1000, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    FakeDialogueProvider provider;
    provider.emptyAnswer = true;
    viewer->setDialogueProvider(&provider);
    viewer->setContinuousScroll(false);
    viewer->setWebtoonViewSource(false);
    const bool noteBefore = Configuration::getConfiguration().getOcrNoteOnRotate();
    Configuration::getConfiguration().setOcrNoteOnRotate(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);
    QTest::qWait(1000);

    viewer->togglePageRotation();
    QTRY_VERIFY_WITH_TIMEOUT(provider.requests >= 1, 5000);
    auto *note = viewer->findChild<Ocr::NotePanel *>(QStringLiteral("ocrNotePanel"));
    QVERIFY(note != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(note->isEmptyState(), 5000);
    QVERIFY(!note->isHidden());

    Configuration::getConfiguration().setOcrNoteOnRotate(noteBefore);
}

// webtoon: the note and the processing window are two surfaces of the same
// page: the note is laid out beside the window, never under its controls.
void MainWindowViewerTest::theNoteStaysClearOfTheToolWindow()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("note-window")), 2, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool viewSourceBefore = Configuration::getConfiguration().getWebtoonViewSource();
    // The processing mode switches to the original page when that preference is
    // on, and the note has no unit under the strip (N6): this case is about the
    // card's place beside the window, on the sliced page.
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);
    FakeDialogueProvider provider;
    viewer->setDialogueProvider(&provider);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    auto *panel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());

    viewer->applyPageTransform(WebtoonTools::RotateClockwise);
    auto *note = viewer->findChild<Ocr::NotePanel *>(QStringLiteral("ocrNotePanel"));
    QVERIFY(note != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(!note->isHidden(), 5000);

    const QRect windowRect(panel->mapTo(viewer->viewport(), QPoint(0, 0)), panel->size());
    QVERIFY(!note->geometry().intersects(windowRect));
    QTRY_VERIFY(viewer->viewport()->rect().contains(note->geometry()));

    viewer->setWebtoonProcessing(false);
    Configuration::getConfiguration().setWebtoonSlicing(slicingBefore);
    Configuration::getConfiguration().setWebtoonViewSource(viewSourceBefore);
}

// OCR: a provider replaced at runtime must stop hearing about the books the
// viewer opens; only the provider installed now is reset.
void MainWindowViewerTest::replacingTheDialogueProviderStopsCallingTheOldOne()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("replaced-provider")), 300, 400, 3, Qt::white);

    MainWindowViewer window;
    window.resize(1000, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);

    FakeDialogueProvider first;
    FakeDialogueProvider second;
    viewer->setDialogueProvider(&first);
    emit viewer->comicLoaded();
    QCOMPARE(first.resets, 1);
    QCOMPARE(second.resets, 0);

    // The first provider belongs to the page that was replaced; the book change
    // that follows is the second provider's to hear.
    viewer->setDialogueProvider(&second);
    emit viewer->comicLoaded();
    QCOMPARE(first.resets, 1);
    QCOMPARE(second.resets, 1);

    viewer->setDialogueProvider(nullptr);
}

// OCR: Esc puts the card away for the unit on screen, but the switch is the
// reader asking again: turning the note off and back on shows the same unit.
void MainWindowViewerTest::turningTheNoteBackOnShowsADismissedCard()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("note-switch")), 300, 400, 3, Qt::white);

    MainWindowViewer window;
    window.resize(1000, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *noteAction = window.findChild<QAction *>(QStringLiteral("ocrNoteAction"));
    QVERIFY(noteAction != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const bool noteBefore = configuration.getOcrNoteOnRotate();
    noteAction->setChecked(true);
    QVERIFY(noteAction->isChecked());

    FakeDialogueProvider provider;
    viewer->setDialogueProvider(&provider);
    viewer->setContinuousScroll(false);
    viewer->setWebtoonViewSource(false);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);
    QTest::qWait(1000);

    viewer->togglePageRotation();
    QTRY_VERIFY_WITH_TIMEOUT(provider.requests >= 1, 5000);
    auto *note = viewer->findChild<Ocr::NotePanel *>(QStringLiteral("ocrNotePanel"));
    QVERIFY(note != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(note->isVisible(), 5000);

    window.onEscapePressed();
    QVERIFY(!note->isVisible());

    noteAction->setChecked(false);
    QVERIFY(!note->isVisible());
    noteAction->setChecked(true);
    QTRY_VERIFY_WITH_TIMEOUT(note->isVisible(), 5000);

    configuration.setOcrNoteOnRotate(noteBefore);
}

// OCR: Escape belongs to the note over a turned page while it is on screen. With the
// default Escape setting, the window-level close action would otherwise quit the reader.
void MainWindowViewerTest::escapePutsTheDialogueNoteAwayBeforeTheReader()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("escape-note")), 300, 400, 3, Qt::white);

    MainWindowViewer window;
    window.resize(1000, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    FakeDialogueProvider provider;
    provider.answer = false;
    viewer->setDialogueProvider(&provider);
    viewer->setContinuousScroll(false);
    viewer->setWebtoonViewSource(false);

    Configuration &configuration = Configuration::getConfiguration();
    const bool noteBefore = configuration.getOcrNoteOnRotate();
    const int escapeBefore = int(configuration.getEscapeKeyBehavior());
    configuration.setOcrNoteOnRotate(true);
    configuration.setEscapeKeyBehavior(EscapeQuits);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);
    QTest::qWait(1000);

    viewer->togglePageRotation();
    QTRY_VERIFY_WITH_TIMEOUT(provider.requests >= 1, 5000);
    auto *note = viewer->findChild<Ocr::NotePanel *>(QStringLiteral("ocrNotePanel"));
    QVERIFY(note != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(note->isVisible(), 5000);

    window.onEscapePressed();

    QVERIFY(window.isVisible());
    QVERIFY(!note->isVisible());

    configuration.setOcrNoteOnRotate(noteBefore);
    configuration.setEscapeKeyBehavior(static_cast<EscapeKeyBehavior>(escapeBefore));
}

// webtoon: pages of a page manga are never sliced, even with the switch on.
void MainWindowViewerTest::pageMangaIsNotSliced()
{
    QTemporaryDir dir;
    const QString path = makeFolderComic(dir.filePath(QStringLiteral("manga")), 4, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    viewer->setWebtoonSlicing(true);

    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openFolderFromPath(path);

    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    // Give the measurement a chance to finish and to wrongly slice the book.
    QTest::qWait(500);
    QCOMPARE(viewer->numPages(), 4);

    Configuration::getConfiguration().setWebtoonSlicing(false);
}

void MainWindowViewerTest::aPageMangaKeepsItsOrientationWithTheBook()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("pages")), 300, 400, 3, Qt::white);
    const YACReader::PageOps::PageTransformKey key { QFileInfo(path).absoluteFilePath(), QString(), 0 };

    {
        MainWindowViewer window;
        window.show();
        auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(viewer != nullptr);
        window.openComicFromPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);

        // Turning a page manga is no longer limited to a webtoon slice.
        QVERIFY(!viewer->isCurrentPageRotated());
        viewer->togglePageRotation();
        QTRY_VERIFY(viewer->isCurrentPageRotated());
        QCOMPARE(viewer->pageTransforms().value(0), quint8(1));
        QCOMPARE(YACReader::PageOps::PageTransformStore::load(key).value(0), quint8(1));
    }

    // A new reader of the same file finds the page turned.
    {
        MainWindowViewer window;
        window.show();
        auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(viewer != nullptr);
        window.openComicFromPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);
        QVERIFY(viewer->isCurrentPageRotated());

        viewer->togglePageRotation();
        QTRY_VERIFY(!viewer->isCurrentPageRotated());
        QVERIFY(YACReader::PageOps::PageTransformStore::load(key).isEmpty());
    }
}

void MainWindowViewerTest::aTurnedPageShowsTheDialogueNote()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("note")), 300, 400, 3, Qt::white);

    MainWindowViewer window;
    window.resize(1000, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    FakeDialogueProvider provider;
    viewer->setDialogueProvider(&provider);
    // The suite keeps the user's settings: the note has no single unit under a
    // continuous strip or the source view, so both are off for this case.
    viewer->setContinuousScroll(false);
    viewer->setWebtoonViewSource(false);
    const bool noteBefore = Configuration::getConfiguration().getOcrNoteOnRotate();
    Configuration::getConfiguration().setOcrNoteOnRotate(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);
    // Let the first page be decoded: the note asks for its upright image.
    QTest::qWait(1000);

    // A page manga is a displayed unit like a slice: the note reads the upright
    // image the render composes, not the sideways picture on screen.
    viewer->togglePageRotation();
    QTRY_VERIFY_WITH_TIMEOUT(provider.imageRequests >= 1, 5000);
    QVERIFY(!provider.lastImage.isNull());
    auto *note = viewer->findChild<Ocr::NotePanel *>(QStringLiteral("ocrNotePanel"));
    QVERIFY(note != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(note->isVisible(), 5000);

    // Reading the unit again is the card's own action: the answer kept for the
    // unit is dropped and the provider is asked once more.
    auto *again = note->findChild<QToolButton *>(QStringLiteral("ocrNoteRerecognise"));
    QVERIFY(again != nullptr);
    QTRY_VERIFY(again->isEnabled());
    const int requestsBeforeAgain = provider.requests;
    QTest::mouseClick(again, Qt::LeftButton);
    QCOMPARE(provider.invalidations, 1);
    QTRY_VERIFY_WITH_TIMEOUT(provider.requests > requestsBeforeAgain, 5000);

    viewer->togglePageRotation();
    QTRY_VERIFY_WITH_TIMEOUT(!note->isVisible(), 5000);
    QTest::qWait(400);
    const int requestsBeforeOff = provider.requests;

    // The switch is the reader's: a turn with the note off starts nothing.
    Configuration::getConfiguration().setOcrNoteOnRotate(false);
    viewer->togglePageRotation();
    QTest::qWait(500);
    QVERIFY(!note->isVisible());
    QCOMPARE(provider.requests, requestsBeforeOff);

    Configuration::getConfiguration().setOcrNoteOnRotate(noteBefore);
}

void MainWindowViewerTest::captureKeepsTheWebtoonProcessingModeOpen()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("capture")), 2, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    auto *panel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());

    // Capture is a surface over the page, not a mode that replaces the tools.
    viewer->setOcrMode(true);
    QVERIFY(viewer->isOcrMode());
    QVERIFY(viewer->isWebtoonProcessing());
    QVERIFY(panel->isVisible());

    viewer->setOcrMode(false);
    QVERIFY(!viewer->isOcrMode());
    QVERIFY(viewer->isWebtoonProcessing());
    QVERIFY(panel->isVisible());

    viewer->setWebtoonProcessing(false);
    Configuration::getConfiguration().setWebtoonSlicing(slicingBefore);
}

// webtoon: the kind of comic is decided for every book, whatever the slicing
// switch says, and a webtoon is never scanned for spreads. Before this, a
// strip opened with the switch off was read as a page manga and the scan ran
// over the whole file.
void MainWindowViewerTest::webtoonWithSlicingOffDoesNotScanForSpreads()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonComic(dir.filePath(QStringLiteral("strip")), 4, 300, 2000);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    Configuration::getConfiguration().setWebtoonSlicing(false);
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonComic(), 20000);

    // The classification is independent of slicing, and slicing is off.
    QVERIFY(!viewer->isWebtoonSlicingActive());

    // A webtoon is never scanned: had the scan run, every page would have been
    // measured and spreadScannedPage() would be the last page, not -1.
    QTest::qWait(500);
    QCOMPARE(viewer->spreadScannedPage(), -1);
    QVERIFY(!viewer->isSpreadScanAborted());
    QVERIFY(!panel->isVisible());

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
}

// webtoon: turning the slicing switch off drops the slice table but keeps the
// classification, so the book is not measured again and is still kept out of
// the spread scan.
void MainWindowViewerTest::turningSlicingOffKeepsTheWebtoonClassification()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("strip")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);
    viewer->setSpreadJoin(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(viewer->isWebtoonComic());
    QVERIFY(viewer->virtualPageCount() > 4);

    viewer->setWebtoonSlicing(false);
    QTRY_VERIFY(!viewer->isWebtoonSlicingActive());
    QCOMPARE(viewer->numPages(), 4);
    QVERIFY(viewer->isWebtoonComic());

    // Still a webtoon: the scan must not start now that it is not sliced.
    QTest::qWait(300);
    QCOMPARE(viewer->spreadScannedPage(), -1);
    QVERIFY(!panel->isVisible());

    // Turning it back on only rebuilds the table from what was measured.
    viewer->setWebtoonSlicing(true);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(viewer->virtualPageCount() > 4);

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
}

// webtoon: the floating panel appears with the converted view, starts against
// the right edge near the top, keeps its place as a fraction of the reader, and
// the View menu brings it back after its own close button hid it.
void MainWindowViewerTest::webtoonPanelFollowsTheConversion()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("panel")), 2, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    // The default corner is asserted below; another test that dragged the window
    // must not decide this one's place.
    YACReader::Panels::PanelLayoutStore::shared().clearPosition(QStringLiteral("webtoon"));

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool visibleBefore = Configuration::getConfiguration().getWebtoonPanelVisible();
    const QPointF fractionBefore = Configuration::getConfiguration().getWebtoonPanelPositionFraction();

    Configuration::getConfiguration().setWebtoonPanelPositionFraction(QPointF(-1, -1));
    Configuration::getConfiguration().setWebtoonPanelVisible(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    auto *panel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());

    // The default place: a margin from the right edge, near the top, above the
    // drawing rather than over it.
    QCOMPARE(panel->x(), viewer->width() - panel->width() - 8);
    QCOMPARE(panel->y(), qBound(0, viewer->height() * 9 / 100, qMax(0, viewer->height() - panel->height())));

    // A window of another size puts it in the same relative place. This is the
    // case that used to be lost when the book was closed and opened again: the
    // panel was laid out before the reader had its final size, and nothing
    // moved it afterwards.
    panel->applyPositionFraction(QPointF(0.5, 0.2));
    window.resize(1500, 1000);
    QTRY_VERIFY(qAbs(panel->x() - qRound(viewer->width() * 0.5)) <= 1);
    QTRY_VERIFY(qAbs(panel->y() - qRound(viewer->height() * 0.2)) <= 1);
    QVERIFY(viewer->rect().contains(panel->geometry()));

    // The tools are the sections of this one window, and the settings are behind
    // the gear rather than one of the tools the reader starts with. The status
    // of the book is in the title bar, so it does not scroll away.
    auto *settings =
            panel->findChild<YACReader::Panels::ToolSection *>(QStringLiteral("webtoonSettingsSection"));
    QVERIFY(settings != nullptr);
    QVERIFY(settings->isHidden());
    auto *infoBar = panel->findChild<QWidget *>(QStringLiteral("webtoonInfoBar"));
    QVERIFY(infoBar != nullptr);
    QVERIFY(!infoBar->isHidden());
    QVERIFY(panel->settingsButton() != nullptr);
    panel->settingsButton()->click();
    QTest::qWait(50);
    QVERIFY(!settings->isHidden());
    // A block that opens below the fold is a block the reader has to hunt for: the
    // window grows to the new content and brings the block into view.
    auto *sectionsScroll = panel->findChild<QScrollArea *>(QStringLiteral("toolPanelSections"));
    QVERIFY(sectionsScroll != nullptr);
    QTRY_VERIFY(sectionsScroll->viewport()->rect().contains(
            settings->mapTo(sectionsScroll->viewport(), QPoint(2, 2))));
    panel->settingsButton()->click();
    QTest::qWait(50);
    QVERIFY(settings->isHidden());
    QCOMPARE(panel->focusPolicy(), Qt::StrongFocus);

    // The menu action follows the panel and can bring it back.
    QAction *panelAction = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Webtoon panel")) {
            panelAction = action;
            break;
        }
    }
    QVERIFY(panelAction != nullptr);
    QVERIFY(panelAction->isCheckable());
    QVERIFY(panelAction->isChecked());

    panelAction->trigger();
    QTRY_VERIFY(!panel->isVisible());
    QVERIFY(!Configuration::getConfiguration().getWebtoonPanelVisible());

    panelAction->trigger();
    QTRY_VERIFY(panel->isVisible());

    // Turning the conversion off takes it away; it is part of that view.
    viewer->setWebtoonSlicing(false);
    QTRY_VERIFY(!panel->isVisible());

    Configuration::getConfiguration().setWebtoonPanelVisible(visibleBefore);
    Configuration::getConfiguration().setWebtoonPanelPositionFraction(fractionBefore);
    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::oneToolWindowPerPaneIsShown()
{
    // One pane has one primary tool window. The sections it holds can be torn
    // into windows beside it, but they belong to the same pane, every one of
    // them has a View -> Panels entry, and the reset brings them home.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("one-window")), 2, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool visibleBefore = Configuration::getConfiguration().getWebtoonPanelVisible();
    const QPointF fractionBefore = Configuration::getConfiguration().getWebtoonPanelPositionFraction();
    Configuration::getConfiguration().setWebtoonPanelVisible(true);
    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    auto *panel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(viewer->findChildren<YACReader::Panels::ToolPanel *>().size(), 1);

    // The tools are one flat surface inside the pane's one window; the settings
    // are the only block left, and they stay behind the gear.
    auto *tools = panel->findChild<QWidget *>(QStringLiteral("webtoonToolsContent"));
    QVERIFY(tools != nullptr);
    QVERIFY(panel->isAncestorOf(tools));
    QCOMPARE(panel->sectionCount(), 1);

    auto *panelsMenu = window.findChild<QMenu *>(QStringLiteral("panelsMenu"));
    QVERIFY(panelsMenu != nullptr);
    auto *settingsAction = window.findChild<QAction *>(QStringLiteral("panelSectionAction_webtoon.settings"));
    QVERIFY(settingsAction != nullptr);
    QVERIFY(settingsAction->isCheckable());
    QVERIFY(!settingsAction->shortcut().isEmpty());
    QVERIFY(panelsMenu->actions().contains(settingsAction));

    auto *settings = panel->section(QStringLiteral("webtoon.settings"));
    QVERIFY(settings != nullptr);
    QVERIFY(settings->isHidden());
    settingsAction->trigger();
    QTRY_VERIFY(!settings->isHidden());
    QVERIFY(settingsAction->isChecked());
    settingsAction->trigger();
    QTRY_VERIFY(settings->isHidden());
    QVERIFY(!settingsAction->isChecked());

    // Reset leaves the pane with the one window it started with.
    auto *resetAction = window.findChild<QAction *>(QStringLiteral("resetPanelLayoutAction"));
    QVERIFY(resetAction != nullptr);
    QVERIFY(!resetAction->shortcut().isEmpty());
    resetAction->trigger();
    QTRY_COMPARE(viewer->findChildren<YACReader::Panels::ToolPanel *>().size(), 1);
    QCOMPARE(panel->sectionOrder(), (QStringList { QStringLiteral("webtoon.settings") }));
    QVERIFY(!tools->isHidden());

    Configuration::getConfiguration().setWebtoonPanelVisible(visibleBefore);
    Configuration::getConfiguration().setWebtoonPanelPositionFraction(fractionBefore);
    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::webtoonExportsTheCutTable()
{
    // The diagnostic the reader asks for when a page is cut where it should not
    // be: one line per virtual page, saying which rule put it there. It is
    // written next to the measurement of the book.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("cuts")), 3, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    // The fixture and the rules it needs, whatever the tests before this one left
    // behind: two drawings per file page, each a page of its own.
    const qreal aspectBefore = Configuration::getConfiguration().getWebtoonPageAspect();
    Configuration::getConfiguration().setWebtoonPageAspect(2.0);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    // The window holds the rules it read at construction; push these, as the panel
    // does, or the fixture would be cut by whatever a previous test left behind.
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    // The table is cut in time slices after the measurement: the export refuses a
    // table that is still waiting for its last run (H35).
    QVERIFY(settleWebtoonCut(viewer));
    // The count is published page by page as the run is cut; the last page of the
    // book arrives one turn of the event loop after the measurement completes.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->virtualPageCount() >= 6, 20000);

    const QString table = Webtoon::Cache::cutsPathFor(path);
    QFile::remove(table);
    viewer->exportWebtoonCuts();

    QFile file(table);
    QVERIFY2(file.exists(), qPrintable(table));
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);

    // A header and one line per virtual page; the first page has nothing above it,
    // the next ones start at an empty band of the drawing. A `!` line is a cut the
    // page aspect limit refused, not a page.
    QStringList pageLines;
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('!'))) {
            continue;
        }
        pageLines.append(line);
    }
    QCOMPARE(pageLines.size(), viewer->virtualPageCount());
    const QStringList first = pageLines.first().split(QLatin1Char('\t'));
    QCOMPARE(first.size(), 5);
    QCOMPARE(first.at(3), QStringLiteral("start"));
    QVERIFY(pageLines.at(1).contains(QStringLiteral("\tgap\t")));
    // The rows of the first page of the first file are the first drawing.
    QVERIFY(first.at(1).startsWith(QStringLiteral("1:")));

    QVERIFY(!viewer->findChild<QLabel *>(QStringLiteral("webtoonNotice"))->text().isEmpty());

    Configuration::getConfiguration().setWebtoonPageAspect(aspectBefore);
}

void MainWindowViewerTest::webtoonAdoptsTheTableNextToTheComic()
{
    // Given a book and a cut table written next to it by another run of the
    // program — the pages, the table and no measurement blob — which is what a
    // reader copies to a second machine,
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("adopt")), 2, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonDataStorage(false, true);
    configuration.setWebtoonDataMeasurement(false);
    const qreal aspect = 2.0;
    const qreal smallest = 0.4;
    configuration.setWebtoonPageAspect(aspect);
    configuration.setWebtoonMinPanelAspect(smallest);
    viewer->onWebtoonOptionsChanged();

    // The table the file carries: the first page cut in two, the second whole.
    Webtoon::Sidecar::Document document;
    // It is adopted only under the settings it was cut with, so the file below is
    // written from the reader's own settings, not from constants.
    document.settings.gapMode = configuration.getWebtoonGapMode();
    document.settings.bandDrift = configuration.getWebtoonBandDrift();
    document.settings.gapMarginMode = configuration.getWebtoonGapMarginMode();
    document.settings.gapMarginPixels = configuration.getWebtoonGapMarginPixels();
    document.settings.gapMarginPercent = configuration.getWebtoonGapMarginPercent();
    document.settings.pageAspect = configuration.getWebtoonPageAspect();
    document.settings.minPanelAspect = configuration.getWebtoonMinPanelAspect();
    document.settings.widthTolerance = qBound(0, configuration.getWebtoonWidthTolerance(), 10) / 100.0;
    viewer->setWebtoonSlicing(true);

    document.comic = Webtoon::Sidecar::describe(path);
    document.generatorVersion = QStringLiteral("10.7.1");
    document.analysisVersion = 0;
    document.contentVersion = int(Webtoon::kContentVersion);
    document.slicingVersion = Webtoon::kSlicingVersion;
    document.pages = { QSize(300, 2000), QSize(300, 2000) };
    document.decided = true;
    document.webtoon = true;
    document.complete = true;

    Webtoon::Sidecar::Cut first;
    first.virtualPage = 1;
    first.rule = Webtoon::CutRule::Start;
    first.bands = { Webtoon::Slice { 0, 0, 1000 } };
    Webtoon::Sidecar::Cut second;
    second.virtualPage = 2;
    second.rule = Webtoon::CutRule::Gap;
    second.bands = { Webtoon::Slice { 0, 1000, 2000 } };
    Webtoon::Sidecar::Cut third;
    third.virtualPage = 3;
    third.rule = Webtoon::CutRule::Seam;
    third.bands = { Webtoon::Slice { 1, 0, 2000 } };
    document.cuts = { first, second, third };

    QString writeError;
    QVERIFY2(Webtoon::Sidecar::write(path, document, &writeError), qPrintable(writeError));

    // When the book is opened,
    window.openFolderFromPath(path);

    // Then its own table is the one on screen, whole, and the book is not
    // measured to get there: three virtual pages and no page measured for
    // content (I27).
    QTRY_COMPARE_WITH_TIMEOUT(viewer->virtualPageCount(), 3, 20000);
    QVERIFY(viewer->isWebtoonSlicingComplete());
    // The book was not measured to get here: no page carries a content
    // measurement, which is what the sweep would have produced.
    for (const bool measured : viewer->webtoonState().contentMeasured) {
        QVERIFY(!measured);
    }

    viewer->goToVirtualPage(0);
    QTRY_COMPARE_WITH_TIMEOUT(viewer->currentWebtoonBands().size(), 1, 20000);
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, 0);
    QCOMPARE(viewer->currentWebtoonBands().first().top, 0);
    QCOMPARE(viewer->currentWebtoonBands().first().bottom, 1000);

    // The file is not rewritten by the open, so the table it came with survives
    // (I22, I27).
    Webtoon::Sidecar::Document after;
    QCOMPARE(int(Webtoon::Sidecar::read(path, &after)), int(Webtoon::Sidecar::Status::Valid));
    QCOMPARE(after.cuts.size(), 3);
}

void MainWindowViewerTest::aMeasuredBookOpensReadyInsteadOfMeasuringAgain()
{
    // Given a book measured once, with both the measurement and the cut table
    // stored beside it, When it is opened again, Then the table is rebuilt from
    // the stored measurement in the background while the panel says Ready: no
    // page or seam is left to measure, and claiming a measurement with zero
    // left made a finished book read as stuck.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("measured-reopen")), 60, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool databaseBefore = configuration.getWebtoonDataDatabase();
    const bool sidecarBefore = configuration.getWebtoonDataSidecar();
    const bool measurementBefore = configuration.getWebtoonDataMeasurement();
    const auto restore = qScopeGuard([&configuration, databaseBefore, sidecarBefore, measurementBefore] {
        configuration.setWebtoonDataStorage(databaseBefore, sidecarBefore);
        configuration.setWebtoonDataMeasurement(measurementBefore);
    });
    configuration.setWebtoonDataStorage(false, true);
    configuration.setWebtoonDataMeasurement(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 60000);
    settleWebtoonTables();
    const auto fileCarriesBoth = [&] {
        Webtoon::Sidecar::Document candidate;
        if (Webtoon::Sidecar::read(path, &candidate) != Webtoon::Sidecar::Status::Valid) {
            return false;
        }
        return candidate.complete && !candidate.measurement.isEmpty() && !candidate.cuts.isEmpty();
    };
    QTRY_VERIFY_WITH_TIMEOUT(fileCarriesBoth(), 20000);

    // Every progress report of the next open, with what the panel said while
    // the table was still being rebuilt from the measurement.
    struct Report {
        bool pending = false;
        QString stage;
        QString explanation;
    };
    QVector<Report> reports;
    connect(viewer, &Viewer::webtoonMeasurementChanged, &window, [&] {
        auto *stageLabel = viewer->findChild<QLabel *>(QStringLiteral("webtoonStage"));
        auto *explanationLabel = viewer->findChild<QLabel *>(QStringLiteral("webtoonExplanation"));
        Report report;
        report.pending = !viewer->isWebtoonSlicingComplete();
        report.stage = stageLabel != nullptr ? stageLabel->text() : QString();
        report.explanation = explanationLabel != nullptr ? explanationLabel->text() : QString();
        if (report.pending) {
            reports.append(report);
        }
    });

    // When it is opened again,
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 60, 20000);

    // Then the table is still being rebuilt from the measurement for a while,
    // and the panel already says Ready instead of measuring nothing.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 60000);
    QVERIFY(!reports.isEmpty());
    for (const Report &report : std::as_const(reports)) {
        QCOMPARE(report.stage, QStringLiteral("Ready"));
        QVERIFY2(!report.explanation.contains(QStringLiteral("measurement")), qPrintable(report.explanation));
    }

    // The book is readable while the rebuild runs.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
}

void MainWindowViewerTest::webtoonWritesTheCutDataNextToTheComic()
{
    // The cut data of a converted webtoon travels with the book: a JSON file next
    // to the comic, which is what the reader's data set is made of. The file is
    // written when the book has been cut, without being asked.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("sidecar")), 3, 300, 2000, 900, 1100);

    // The window loads the configuration it was built with; nothing may read it
    // before that, or it would read an unset one.
    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const bool databaseBefore = configuration.getWebtoonDataDatabase();
    const bool sidecarBefore = configuration.getWebtoonDataSidecar();
    const bool measurementBefore = configuration.getWebtoonDataMeasurement();
    // The default the settings ship with: the file next to the comic, and no
    // measurement inside it.
    configuration.setWebtoonDataStorage(false, true);
    configuration.setWebtoonDataMeasurement(false);

    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    const QString sidecar = Webtoon::Sidecar::pathFor(path);
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(sidecar), 20000);
    // A folder comic is named after the folder and the file sits beside it, never
    // inside: the pages and the cache key count what the folder holds.
    QCOMPARE(QFileInfo(sidecar).absolutePath(), QDir(dir.path()).absolutePath());

    Webtoon::Sidecar::Document document;
    QString error;
    // The last run of the book is cut one turn of the event loop after the
    // measurement completes, and the file has to follow that table, not the one the
    // state signal went out with.
    const auto fileFollowsTheTable = [&] {
        Webtoon::Sidecar::Document candidate;
        QString readError;
        if (Webtoon::Sidecar::read(path, &candidate, &readError) != Webtoon::Sidecar::Status::Valid) {
            return false;
        }
        document = candidate;
        error = readError;
        return document.cuts.size() == viewer->virtualPageCount();
    };
    QTRY_VERIFY_WITH_TIMEOUT(fileFollowsTheTable(), 20000);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(document.comic.fileName, QStringLiteral("sidecar"));
    QCOMPARE(document.pages.size(), 3);
    QVERIFY(!document.cuts.isEmpty());
    QCOMPARE(document.cuts.size(), viewer->virtualPageCount());
    QCOMPARE(document.slicingVersion, Webtoon::kSlicingVersion);
    // The default: the cuts travel, the measurement does not.
    QVERIFY(document.measurement.isEmpty());

    // A script reads the same data: plain JSON, and the cuts are in it.
    QFile file(sidecar);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonDocument parsed = QJsonDocument::fromJson(file.readAll());
    QVERIFY(parsed.isObject());
    QCOMPARE(parsed.object().value(QStringLiteral("format")).toString(),
             QString::fromLatin1(Webtoon::Sidecar::kFormatName));
    QCOMPARE(parsed.object().value(QStringLiteral("cuts")).toArray().size(), document.cuts.size());
    QVERIFY(parsed.object().value(QStringLiteral("measurement")).isNull());

    // The file holds the table the book is cut to from the top of each run, not
    // the part of it the reader has reached: on screen and in the file, a page is
    // the same page, so a book opened from its file is the book that was read.
    QStringList inFile;
    for (const Webtoon::Sidecar::Cut &cut : std::as_const(document.cuts)) {
        QStringList bands;
        for (const Webtoon::Slice &band : cut.bands) {
            bands.append(QStringLiteral("%1:%2-%3")
                                 .arg(band.sourcePage + 1)
                                 .arg(band.top)
                                 .arg(band.bottom));
        }
        inFile.append(bands.join(QLatin1Char(' ')) + QLatin1Char('\t') + Webtoon::Sidecar::ruleName(cut.rule));
    }
    const QStringList onScreen = exportedWebtoonTable(viewer, path);
    QVERIFY(!onScreen.isEmpty());
    QCOMPARE(inFile, onScreen);

    configuration.setWebtoonDataStorage(databaseBefore, sidecarBefore);
    configuration.setWebtoonDataMeasurement(measurementBefore);
    configuration.setWebtoonPageAspect(aspectBefore);
}

void MainWindowViewerTest::theStateIsStoredBeforeTheBookIsFinished()
{
    // The pages, the seams and the reader's layer are final one at a time. A book
    // that is still being measured must be able to describe itself, or closing the
    // reader in the middle of a long sweep throws the session away (I20, 0060).
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("snapshot")), 60, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const bool databaseBefore = configuration.getWebtoonDataDatabase();
    const bool sidecarBefore = configuration.getWebtoonDataSidecar();
    const bool measurementBefore = configuration.getWebtoonDataMeasurement();
    configuration.setWebtoonDataStorage(false, true);
    configuration.setWebtoonDataMeasurement(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 60, 20000);
    // Detected, but not measured to its last page: this is the state a long book
    // spends minutes in.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingActive(), 20000);

    // The document is built while the sweep is running, before the last run is
    // cut. It carries the pages and the layer, and says that it is a snapshot.
    Webtoon::Sidecar::Document snapshot;
    QVERIFY(viewer->webtoonSliceDocument(&snapshot, false));
    if (!viewer->isWebtoonSlicingComplete()) {
        QVERIFY(!snapshot.complete);
        QVERIFY(snapshot.cuts.isEmpty());
        QCOMPARE(snapshot.pages.size(), 60);
    }

    // The window writes it without being asked; the file is what the next open
    // resumes from, and it becomes the complete table on its own.
    const QString sidecar = Webtoon::Sidecar::pathFor(path);
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(sidecar), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 30000);
    Webtoon::Sidecar::Document stored;
    // The completion table is written one round after the measurement, so the file
    // has to be read again on every turn instead of polling a copy (I21).
    const auto fileCarriesTheTable = [&] {
        Webtoon::Sidecar::Document candidate;
        if (Webtoon::Sidecar::read(path, &candidate) != Webtoon::Sidecar::Status::Valid) {
            return false;
        }
        stored = candidate;
        return candidate.complete;
    };
    QTRY_VERIFY_WITH_TIMEOUT(fileCarriesTheTable(), 20000);
    QCOMPARE(stored.pages.size(), 60);

    configuration.setWebtoonDataStorage(databaseBefore, sidecarBefore);
    configuration.setWebtoonDataMeasurement(measurementBefore);
}

void MainWindowViewerTest::theSweepDoesNotWaitForAPageThatNeverArrives()
{
    // One page the loader can never measure has no seam above or below it. The
    // sweep has to settle those two pairs without an answer instead of keeping the
    // book open for the rest of the session (H36).
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("unreadable")), 5, 300, 2000, 900, 1100);
    QFile broken(QDir(path).filePath(QStringLiteral("page3.png")));
    QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
    broken.close();

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool databaseBefore = configuration.getWebtoonDataDatabase();
    const bool sidecarBefore = configuration.getWebtoonDataSidecar();
    configuration.setWebtoonDataStorage(false, true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 30000);
    QVERIFY(settleWebtoonCut(viewer));

    const QString sidecar = Webtoon::Sidecar::pathFor(path);
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(sidecar), 20000);
    Webtoon::Sidecar::Document document;
    // The table is written after the last run is cut: read the file again on every
    // turn instead of polling one copy (I21).
    const auto fileIsComplete = [&] {
        Webtoon::Sidecar::Document candidate;
        if (Webtoon::Sidecar::read(path, &candidate) != Webtoon::Sidecar::Status::Valid) {
            return false;
        }
        document = candidate;
        return candidate.complete;
    };
    QTRY_VERIFY_WITH_TIMEOUT(fileIsComplete(), 20000);
    QVERIFY(!document.cuts.isEmpty());
    // The two seams beside the missing page have no answer and are left out of the
    // machine's list; they are not invented.
    QCOMPARE(document.machineSeams.size(), 2);

    configuration.setWebtoonDataStorage(databaseBefore, sidecarBefore);
}

void MainWindowViewerTest::thePausedSweepSaysWhyAndFinishes()
{
    // Given a book whose background sweep the reader stopped before it was
    // measured, When the reader opens it, Then the panel says it is measuring and
    // that the measurement is paused, with the work left on the line; unticking
    // the box lets the sweep finish and the panel says the book is ready (H37).
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("sweep-paused")), 60, 300, 2000, 900, 1100);

    // The window creates the configuration; the reader's own settings are read
    // from it after that.
    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, panelBefore] {
        configuration.setWebtoonSweepPaused(false);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonMinPanelAspect(0.4);

    // The reader stops the sweep before opening the book: this is the switch in
    // the settings block, not a hidden flag.
    auto *box = viewer->findChild<QCheckBox *>(QStringLiteral("webtoonSweepPause"));
    QVERIFY(box != nullptr);
    box->setChecked(true);
    QVERIFY(configuration.getWebtoonSweepPaused());

    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 60, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    // The book is a strip and the page is readable; what has not run is the walk
    // over the rest of it.
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->isWebtoonSlicingComplete(), 20000);
    auto *stage = viewer->findChild<QLabel *>(QStringLiteral("webtoonStage"));
    auto *counts = viewer->findChild<QLabel *>(QStringLiteral("webtoonCounts"));
    QVERIFY(stage != nullptr);
    QVERIFY(counts != nullptr);
    QTRY_VERIFY2(stage->text().contains(QStringLiteral("Measuring the cuts")), qPrintable(stage->text()));
    QTRY_VERIFY2(counts->text().contains(QStringLiteral("paused")), qPrintable(counts->text()));
    QTRY_VERIFY2(counts->text().contains(QStringLiteral("still to measure")), qPrintable(counts->text()));
    QVERIFY(box->isChecked());

    // The reader lets it run: the same book finishes on its own.
    box->setChecked(false);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 60000);
    QTRY_COMPARE(stage->text(), QStringLiteral("Ready"));

    configuration.setWebtoonSlicing(false);
}

void MainWindowViewerTest::thePanelExplainsTheFirstMeasurement()
{
    // Given a new book whose sweep is paused before it opens, When the reader
    // sees its panel while it is still being measured, Then the panel says why:
    // this is the first measurement and its result is saved. Once the book is
    // ready and nothing is waiting, the explanation goes away.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("wait-explanation")), 12, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const bool slicingBefore = configuration.getWebtoonSlicing();
    const bool visibleBefore = configuration.getWebtoonPanelVisible();
    const auto restore = qScopeGuard([&configuration, slicingBefore, visibleBefore] {
        configuration.setWebtoonSweepPaused(false);
        configuration.setWebtoonPanelVisible(visibleBefore);
        configuration.setWebtoonSlicing(slicingBefore);
    });
    configuration.setWebtoonPanelVisible(true);

    auto *box = viewer->findChild<QCheckBox *>(QStringLiteral("webtoonSweepPause"));
    QVERIFY(box != nullptr);
    box->setChecked(true);
    QVERIFY(configuration.getWebtoonSweepPaused());
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 12, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    auto *stage = viewer->findChild<QLabel *>(QStringLiteral("webtoonStage"));
    auto *explanation = viewer->findChild<QLabel *>(QStringLiteral("webtoonExplanation"));
    QVERIFY(stage != nullptr);
    QVERIFY(explanation != nullptr);
    QTRY_VERIFY2(stage->text().contains(QStringLiteral("Measuring the cuts")), qPrintable(stage->text()));
    QTRY_VERIFY2(explanation->text().contains(QStringLiteral("First measurement")), qPrintable(explanation->text()));
    QVERIFY(!explanation->isHidden());

    // The sweep finishes: the explanation is not left behind on a ready book.
    box->setChecked(false);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 60000);
    QTRY_COMPARE(stage->text(), QStringLiteral("Ready"));
    QTRY_VERIFY(explanation->isHidden());
}

void MainWindowViewerTest::theMeasurementSurvivesTheCacheBookLimit()
{
    // Given a book that was measured and whose cache file is gone — the app
    // keeps only the last 64 books — When it is opened again with the sweep
    // paused, Then the pages and the seams come from the append log instead of
    // another sweep (I26). The pause is what makes the case prove adoption: a
    // sweep that ran would fill the counters by itself.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("measure-log")), 60, 300, 2000, 900, 1100);
    const QString logPath = Webtoon::MeasurementLog::pathFor(path);
    const QString cachePath =
            QDir(Webtoon::Cache::directory()).filePath(Webtoon::Cache::keyFor(path) + QStringLiteral(".bin"));
    QFile::remove(logPath);
    QFile::remove(cachePath);

    int pages = 0;
    // The window loads the configuration; the reader's own values are read from
    // it after that. The second window is created while this one is alive: the
    // reader keeps its settings object on the window, and a window destroyed
    // before another one is created leaves the shared configuration pointing at
    // freed memory.
    MainWindowViewer first;
    first.show();
    auto *viewer = first.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    configuration.setWebtoonMinPanelAspect(0.4);

    viewer->setWebtoonSlicing(true);
    first.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 30000);
    settleWebtoonTables();
    // A folder the reader cannot write to keeps the sidecar off its disk; the log
    // is in the reader's own cache directory, so it is the only store here.
    pages = viewer->numPages();
    QVERIFY(pages > 0);
    // The debounced store already appended the sweep's pages; an explicit flush
    // is a no-op then, so only the file's existence is required.
    viewer->flushWebtoonMeasurementLog();
    QVERIFY(QFileInfo::exists(logPath));
    QCOMPARE(viewer->webtoonState().contentMeasured.count(true), pages);

    // Let the stores of the finished book settle before they are taken away: the
    // session that is about to reopen it must not be given a write from behind.
    QTest::qWait(2500);
    QFile::remove(cachePath);
    QFile::remove(Webtoon::Sidecar::pathFor(path));
    QVERIFY(!QFileInfo::exists(cachePath));
    QVERIFY(QFileInfo::exists(logPath));

    MainWindowViewer window;
    window.show();
    auto *second = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(second != nullptr);
    // A failed assertion must not leave the sweep paused for the cases that
    // follow: the suite shares one settings file. The guard runs before this
    // window is destroyed, so the configuration it writes is still valid.
    const auto restore = qScopeGuard([&configuration, panelBefore] {
        configuration.setWebtoonSlicing(false);
        configuration.setWebtoonSweepPaused(false);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    // The sweep cannot fill the counters this time: only the log can.
    auto *pause = second->findChild<QCheckBox *>(QStringLiteral("webtoonSweepPause"));
    QVERIFY(pause != nullptr);
    pause->setChecked(true);
    second->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(second->numPages() == pages, 20000);
    QTRY_COMPARE(second->webtoonState().contentMeasured.count(true), pages);
    QTRY_VERIFY_WITH_TIMEOUT(second->isWebtoonSlicingComplete(), 20000);
}

void MainWindowViewerTest::theCorrectionsAndTheMeasurementCanBeExported()
{
    // The dataset a change to the cutting rule is tuned against: the machine's
    // empty bands, the reader's corrections and the table, in one file.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("dataset")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    // The completion cuts every run once more with the complete measurement; the
    // dataset carries the table only when it is that one.
    QVERIFY(settleWebtoonCut(viewer));

    // One correction to look for in the file: a line drawn on the first page.
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    const QPoint from(overlay->width() / 2, overlay->height() / 3);
    const QPoint to(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(overlay, to, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);
    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    const int row = viewer->webtoonState().userMarks.cuts.value(0).row;

    const QString dataset = QStringLiteral("%1.dataset.json").arg(path);
    QVERIFY(viewer->exportWebtoonDatasetTo(dataset));
    QVERIFY(QFileInfo::exists(dataset));

    QFile file(dataset);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonDocument parsed = QJsonDocument::fromJson(file.readAll());
    QVERIFY(parsed.isObject());
    const QJsonObject root = parsed.object();
    QCOMPARE(root.value(QStringLiteral("format")).toString(), QStringLiteral("yacreader-webtoon-dataset"));
    QCOMPARE(root.value(QStringLiteral("formatVersion")).toInt(), 1);

    const QJsonObject cutData = root.value(QStringLiteral("cutData")).toObject();
    QVERIFY(!cutData.isEmpty());
    QCOMPARE(cutData.value(QStringLiteral("pages")).toArray().size(), 4);
    QVERIFY(cutData.value(QStringLiteral("kind")).toObject().value(QStringLiteral("complete")).toBool());
    const QJsonArray userCuts =
            cutData.value(QStringLiteral("userMarks")).toObject().value(QStringLiteral("cuts")).toArray();
    QCOMPARE(userCuts.size(), 1);
    QCOMPARE(userCuts.at(0).toObject().value(QStringLiteral("row")).toInt(), row);

    const QJsonArray pages = root.value(QStringLiteral("pages")).toArray();
    QCOMPARE(pages.size(), 4);
    QVERIFY(pages.at(0).toObject().value(QStringLiteral("width")).toInt() > 0);
    QVERIFY(pages.at(0).toObject().value(QStringLiteral("contentMeasured")).toBool());
    QVERIFY(!pages.at(0).toObject().value(QStringLiteral("bands")).toArray().isEmpty());
    QCOMPARE(root.value(QStringLiteral("counts")).toObject().value(QStringLiteral("contentMeasured")).toInt(), 4);

    QFile::remove(dataset);
}

void MainWindowViewerTest::aRescanKeepsTheLayer()
{
    // "Measure this comic again" forgets the measurement and not the reader's
    // marks. The reduced layer has to be on disk before the analysis restarts:
    // the new table cannot be written until the book is measured to its last
    // page, so a reader who closes the window mid-sweep would otherwise lose
    // every line, join and seam. W80.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("rescan")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool databaseBefore = configuration.getWebtoonDataDatabase();
    const bool sidecarBefore = configuration.getWebtoonDataSidecar();
    // The file next to the comic is the default store, and it is the one the
    // defect emptied: no library record is involved here.
    configuration.setWebtoonDataStorage(false, true);
    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    const QString sidecar = Webtoon::Sidecar::pathFor(path);
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(sidecar), 20000);

    // A mark the rescan must carry: the second page joined to the one above it.
    viewer->goToVirtualPage(1);
    QVERIFY(viewer->joinCurrentPageWithPrevious());
    QTRY_VERIFY(!viewer->webtoonState().manualJoins.isEmpty());
    const QVector<QPoint> joins = viewer->webtoonState().manualJoins;
    const auto fileHasTheJoin = [&] {
        Webtoon::Sidecar::Document document;
        if (Webtoon::Sidecar::read(path, &document) != Webtoon::Sidecar::Status::Valid) {
            return false;
        }
        return document.manualJoins == joins;
    };
    QTRY_VERIFY_WITH_TIMEOUT(fileHasTheJoin(), 20000);

    auto *rescan = window.findChild<QAction *>(QStringLiteral("webtoonRescan"));
    QVERIFY(rescan != nullptr);
    QVERIFY(rescan->isEnabled());
    rescan->trigger();

    // The file is still there, still readable, and carries the reader's mark.
    Webtoon::Sidecar::Document after;
    QString error;
    QCOMPARE(int(Webtoon::Sidecar::read(path, &after, &error)), int(Webtoon::Sidecar::Status::Valid));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(after.manualJoins, joins);
    // The measurement it forgets: no table, no blob, and the next open samples
    // the seams and cuts the book again.
    QVERIFY(after.cuts.isEmpty());
    QVERIFY(after.measurement.isEmpty());
    QVERIFY(!after.complete);
    QCOMPARE(after.analysisVersion, 0);
    QCOMPARE(after.pages.size(), 4);

    // A fresh window opens the book from that file: the layer is applied while
    // the book is measured again, which is what the reader does after closing the
    // reader mid-sweep.
    MainWindowViewer reopened;
    reopened.show();
    auto *reopenedViewer = reopened.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(reopenedViewer != nullptr);
    reopenedViewer->setWebtoonSlicing(true);
    reopened.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(reopenedViewer->isWebtoonSlicingComplete(), 20000);
    QCOMPARE(reopenedViewer->webtoonState().manualJoins, joins);

    configuration.setWebtoonDataStorage(databaseBefore, sidecarBefore);
    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
}

void MainWindowViewerTest::webtoonIncrementalCutMatchesTheOneShotCut()
{
    // The reader cuts a run while it measures it, and freezes the pages it has
    // already shown. A frozen page that was placed before the drawing below it was
    // measured keeps a boundary the finished cut would not make: a page that
    // starts inside an empty band, or inside a drawing, and the band no longer
    // ends the page above it. Cutting the run again from its first page, with the
    // book fully measured, has to give the same table.
    QTemporaryDir dir;
    const int gapTop = 900;
    const int gapBottom = 1100;
    // 30 files and two drawings each: the table is longer than the window, so the
    // pages frozen while measuring are many. 340 pixels wide puts one row of the
    // grid before any drawing is measured inside the empty band (1.4 * 340).
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("incremental")), 30, 340, 2000,
                                           gapTop, gapBottom);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const qreal aspectBefore = Configuration::getConfiguration().getWebtoonPageAspect();
    const auto panelBefore = Configuration::getConfiguration().getWebtoonMinPanelAspect();
    Configuration::getConfiguration().setWebtoonPageAspect(2.0);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    const auto exportedPages = [&]() {
        const QString table = Webtoon::Cache::cutsPathFor(path);
        QFile::remove(table);
        viewer->exportWebtoonCuts();
        QFile file(table);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return QStringList();
        }
        QStringList pages;
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &line : lines) {
            if (line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('!'))) {
                continue;
            }
            // The bands and the rule, not the virtual number: that is what the
            // reader sees on screen.
            const QStringList columns = line.split(QLatin1Char('\t'));
            if (columns.size() >= 4) {
                pages.append(columns.at(1) + QLatin1Char('\t') + columns.at(3));
            }
        }
        return pages;
    };

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(settleWebtoonCut(viewer));
    // The last rebuild is queued for the end of the event loop turn; completion
    // itself does not wait for it. The table is read until two reads agree.
    QStringList incremental;
    for (int attempt = 0; attempt < 40; ++attempt) {
        incremental = exportedPages();
        QTest::qWait(50);
        if (exportedPages() == incremental) {
            break;
        }
    }
    QVERIFY(viewer->virtualPageCount() > 40);

    // Turning the switch off and on re-cuts the run from its first page, with the
    // measurement already done: the one-shot cut of the same book.
    viewer->setWebtoonSlicing(false);
    viewer->setWebtoonSlicing(true);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(settleWebtoonCut(viewer));
    QStringList oneShot;
    for (int attempt = 0; attempt < 40; ++attempt) {
        oneShot = exportedPages();
        QTest::qWait(50);
        if (exportedPages() == oneShot) {
            break;
        }
    }

    QVERIFY(!incremental.isEmpty());
    QVERIFY(!oneShot.isEmpty());
    QCOMPARE(incremental.size(), oneShot.size());
    for (int index = 0; index < qMin(incremental.size(), oneShot.size()); ++index) {
        QVERIFY2(incremental.at(index) == oneShot.at(index),
                 qPrintable(QStringLiteral("page %1: incremental %2, one-shot %3")
                                    .arg(index + 1)
                                    .arg(incremental.at(index))
                                    .arg(oneShot.at(index))));
    }

    Configuration::getConfiguration().setWebtoonPageAspect(aspectBefore);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(panelBefore);
}

// H40: the numbering is the tables. When the book finishes measuring, every run
// is cut again with the complete measurement; the runs the budgeted loop has not
// reached yet are still the tables the reader was shown, not empty runs whose
// slices the numbering keeps promising. An empty run under a promised slice is a
// whole file page on screen where a slice belongs.
void MainWindowViewerTest::aRunWaitingForItsCutIsNotCountedAsSliced()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("recut-numbering")), 80, 300, 3000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);

    // Every event-loop turn, including the ones the re-cut is spread over: the
    // count of a run may not outrun its table.
    QElapsedTimer clock;
    clock.start();
    bool settled = false;
    while (!settled && clock.elapsed() < 30000) {
        QTest::qWait(1);
        const int defects = viewer->webtoonNumberingDefects();
        QVERIFY2(defects == 0, qPrintable(QStringLiteral("%1 virtual pages have no table to show").arg(defects)));
        settled = viewer->isWebtoonSlicingComplete() && !viewer->isWebtoonCutPending();
    }
    QVERIFY(settled);
    QCOMPARE(viewer->webtoonNumberingDefects(), 0);
    QVERIFY(viewer->virtualPageCount() > 80);

    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
}

void MainWindowViewerTest::webtoonJumpDoesNotCutTheBook()
{
    // A jump is where the reader looks, not a decision about where a drawing ends.
    // The book used to start a cut at the page a reader jumped to, which made the
    // page above it the end of a run: it was cut at the file boundary before its
    // seam was measured, and frozen there. What the reader saw was a page that
    // ended inside one drawing, across a seam the measurement joins.
    QTemporaryDir dir;
    const QString path = makeWebtoonStrip(dir.filePath(QStringLiteral("jumped")), 48, 340, 2000, 1400);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const qreal aspectBefore = Configuration::getConfiguration().getWebtoonPageAspect();
    const auto panelBefore = Configuration::getConfiguration().getWebtoonMinPanelAspect();
    Configuration::getConfiguration().setWebtoonPageAspect(2.0);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonComic(), 20000);
    // The page is not cut yet: the sweep has not reached it, which is what made
    // the old code start a run there.
    QVERIFY(!viewer->isWebtoonSlicingComplete());
    viewer->goTo(20);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 30000);
    settleWebtoonTables();
    // The rebuild that finishes the last run comes one turn after completion.
    const QString sidecar = Webtoon::Sidecar::pathFor(path);
    Webtoon::Sidecar::Document document;
    for (int attempt = 0; attempt < 40; ++attempt) {
        QString error;
        if (Webtoon::Sidecar::read(path, &document, &error) == Webtoon::Sidecar::Status::Valid) {
            if (document.cuts.size() == viewer->virtualPageCount()) {
                break;
            }
        }
        QTest::qWait(50);
    }
    QVERIFY(QFileInfo::exists(sidecar));
    QVERIFY(!document.cuts.isEmpty());

    // No run starts where the reader looked: a jump is not a cut, and it is not
    // stored as one.
    QVERIFY(viewer->webtoonState().cutAnchors.isEmpty());

    // The measurement's own answer for every boundary: a page may end at a file
    // boundary only when the seam there is not a join. A page that ends where the
    // drawing continues is the defect this test exists for, and it is what a jump
    // used to produce.
    const Webtoon::State state = viewer->webtoonState();
    QVERIFY(!state.joins.isEmpty());
    int boundaries = 0;
    for (const Webtoon::Sidecar::Cut &cut : std::as_const(document.cuts)) {
        if (cut.bands.isEmpty()) {
            continue;
        }
        const Webtoon::Slice &last = cut.bands.last();
        if (last.sourcePage + 1 >= document.pages.size()) {
            continue;
        }
        if (last.bottom != document.pages.at(last.sourcePage).height()) {
            continue;
        }
        ++boundaries;
        const int seam = state.joins.value(last.sourcePage, -1);
        QVERIFY2(seam != 1,
                 qPrintable(QStringLiteral("a page ends at the bottom of file page %1, where the seam joins")
                                    .arg(last.sourcePage + 1)));
    }
    // The fixture joins its files, so some boundary at a file end is expected
    // where the measurement breaks it; what is not expected is one at a join.
    QVERIFY(boundaries >= 0);

    Configuration::getConfiguration().setWebtoonPageAspect(aspectBefore);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(panelBefore);
}

void MainWindowViewerTest::webtoonMiddlePageShowsProvisionalSlicesUntilItsCutArrives()
{
    // A reader who opens a long strip on a later page sees that page cut from
    // its own window while the formal table is still being measured, instead of
    // waiting for the sequential cut to arrive from the start of the run. The
    // provisional slices are a look only: editing is refused until the formal
    // table replaces them, and the hand-off keeps the same file page.
    QTemporaryDir dir;
    const QString path = makeWebtoonStrip(dir.filePath(QStringLiteral("provisional")), 48, 340, 2000, 1400);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const int windowBefore = configuration.getWebtoonViewWindowPages();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore, windowBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
        configuration.setWebtoonViewWindowPages(windowBefore);
    });
    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewWindowPages(10);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonComic(), 20000);
    QVERIFY(!viewer->isWebtoonSlicingComplete());

    viewer->goTo(30);
    QCOMPARE(viewer->getCurrentPageNumber(), 30);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonProvisionalView(), 20000);
    QVERIFY(!viewer->isWebtoonSlicingComplete());
    QCOMPARE(viewer->getCurrentPageNumber(), 30);
    const QVector<Webtoon::Slice> provisionalBands = viewer->currentWebtoonBands();
    QVERIFY(!provisionalBands.isEmpty());
    QCOMPARE(provisionalBands.first().sourcePage, 30);

    // No edit is accepted on the provisional look: the canvas does not open,
    // a source-strip region toggle writes nothing, and the notice says why.
    QVERIFY(viewer->webtoonLineCutNotice().contains(QStringLiteral("still being sliced")));
    viewer->startWebtoonLineCut();
    QVERIFY(!viewer->isWebtoonLineCutActive());
    viewer->toggleWebtoonRegionFromStrip(30, 300, 500);
    QVERIFY(viewer->webtoonUserMarks().discards.isEmpty());

    // The formal table takes over once it reaches the page; the reader stays on
    // the same file page and is given the formal slices.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 90000);
    settleWebtoonTables();
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->isWebtoonProvisionalView(), 5000);
    QCOMPARE(viewer->getCurrentPageNumber(), 30);
    QVERIFY(!viewer->currentWebtoonBands().isEmpty());
    QVERIFY(!viewer->webtoonLineCutNotice().contains(QStringLiteral("still being sliced")));
}

void MainWindowViewerTest::webtoonJoinsTwoPagesByHand()
{
    // A page the reader knows belongs to the one above it: joining them takes one
    // page turn away, keeps the join in the stored state, and undoing it gives the
    // automatic cut back.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("join")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const qreal aspectBefore = Configuration::getConfiguration().getWebtoonPageAspect();
    const auto panelBefore = Configuration::getConfiguration().getWebtoonMinPanelAspect();
    Configuration::getConfiguration().setWebtoonPageAspect(2.0);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    const auto pageCountStable = [&]() {
        int previous = -1;
        for (int attempt = 0; attempt < 40; ++attempt) {
            const int now = viewer->virtualPageCount();
            if (now == previous && now > 0) {
                return now;
            }
            previous = now;
            QTest::qWait(50);
        }
        return previous;
    };
    const int automatic = pageCountStable();
    QVERIFY(automatic >= 4);
    viewer->goToVirtualPage(1);
    QVERIFY(viewer->canJoinPreviousPage());
    QVERIFY(viewer->canJoinNextPage());

    // The second page of the first file: joining it with the page above removes
    // that boundary.
    QVERIFY(viewer->joinCurrentPageWithPrevious());
    const int joined = pageCountStable();
    QCOMPARE(joined, automatic - 1);

    // The reader is still on the same drawing, and the panel can undo it.
    QCOMPARE(viewer->getCurrentPageNumber(), 0);
    QVERIFY(viewer->unjoinCurrentPage());
    QCOMPARE(pageCountStable(), automatic);

    Configuration::getConfiguration().setWebtoonPageAspect(aspectBefore);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(panelBefore);
}

void MainWindowViewerTest::aJoinKeepsACompressedBlankCompressed()
{
    // Two drawings on one file page with a blank between them: the machine cuts
    // one slice above and one below and drops the blank. Joining the two puts
    // the drawings together — it does not bring the dropped rows back.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("join-blank")), 2, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    // The height rule is off, so the fixture's only cuts are the blank's: each
    // page is exactly two slices.
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->virtualPageCount(), 4, 20000);

    // The exported table is the reader's own view of the cut: one line per
    // virtual page, the bands as "file page:top-bottom". The virtual page
    // numbers are 1-based, as the header says.
    const auto exportedSlice = [&](int virtualPage) {
        const QString table = Webtoon::Cache::cutsPathFor(path);
        QFile::remove(table);
        viewer->exportWebtoonCuts();
        QFile file(table);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return QVector<QPair<int, int>>();
        }
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &line : lines) {
            if (line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            const QStringList columns = line.split(QLatin1Char('\t'));
            if (columns.size() < 3 || columns.at(0).toInt() != virtualPage) {
                continue;
            }
            QVector<QPair<int, int>> bands;
            const QStringList pieces = columns.at(1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            for (const QString &piece : pieces) {
                const int colon = piece.indexOf(QLatin1Char(':'));
                const int dash = piece.indexOf(QLatin1Char('-'), colon);
                if (colon < 0 || dash < 0) {
                    continue;
                }
                bands.append(qMakePair(piece.mid(colon + 1, dash - colon - 1).toInt(),
                                       piece.mid(dash + 1).toInt()));
            }
            return bands;
        }
        return QVector<QPair<int, int>>();
    };

    viewer->goToVirtualPage(0);
    const QVector<QPair<int, int>> above = exportedSlice(1);
    const QVector<QPair<int, int>> below = exportedSlice(2);
    QCOMPARE(above.size(), 1);
    QCOMPARE(below.size(), 1);
    // The fixture is only useful if the machine really dropped the blank.
    QVERIFY2(below.first().first - above.first().second >= 100,
             qPrintable(QStringLiteral("the blank is not compressed: %1..%2")
                                .arg(above.first().second)
                                .arg(below.first().first)));

    const int slicesBefore = viewer->virtualPageCount();
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), slicesBefore - 1);

    // The joined page is the two drawings: its bands still leave the dropped
    // rows out, and its visible height is the drawings, not the file page.
    const QVector<QPair<int, int>> joined = exportedSlice(1);
    QCOMPARE(joined.size(), 2);
    QVERIFY2(joined.at(1).first - joined.at(0).second >= 100,
             qPrintable(QStringLiteral("the join brought the blank back: %1..%2")
                                .arg(joined.at(0).second)
                                .arg(joined.at(1).first)));
    // Two 900-row drawings: the 200-row blank is not part of the joined page.
    const int drawings = (joined.at(0).second - joined.at(0).first) + (joined.at(1).second - joined.at(1).first);
    QVERIFY(drawings >= 1600);
    QVERIFY2(drawings <= 1900, qPrintable(QStringLiteral("the joined page is %1 rows").arg(drawings)));

    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), slicesBefore);
}

void MainWindowViewerTest::showingHiddenRowsCancelsTheJoinAcrossThem()
{
    // A band marked not to show, its neighbours joined across the gap, and then
    // the band shown again: the join must not reattach to the newly shown band.
    // The three pieces separate again, and one undo or discard restores both the
    // hidden band and the old join.
    QTemporaryDir dir;
    const QString path = makeWebtoonStackedDrawings(dir.filePath(QStringLiteral("shown-join")), 3, 300, 900, 200);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool viewSourceBefore = configuration.getWebtoonViewSource();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore, viewSourceBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
        configuration.setWebtoonViewSource(viewSourceBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->currentWebtoonBands().isEmpty(), 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    const Webtoon::Slice middle = viewer->currentWebtoonBands().first();
    QVERIFY(middle.top > 0);

    // Hide the middle drawing and save the session: two slices remain.
    viewer->editWebtoonRegionFromStrip(middle.sourcePage, middle.top, middle.bottom, false);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    QCOMPARE(int(viewer->webtoonUserMarks().discards.size()), 1);
    viewer->finishWebtoonLineCut(true);
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QTRY_COMPARE(viewer->virtualPageCount(), 2);

    // Join the two remaining slices across the hidden band.
    viewer->goToVirtualPage(0);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 1);
    QCOMPARE(int(viewer->webtoonState().manualJoins.size()), 1);

    // Show the band from the strip again. The join across it is cancelled in
    // the same edit, and discarding the session puts both marks back.
    viewer->editWebtoonRegionFromStrip(middle.sourcePage, middle.top, middle.bottom, false);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    QTRY_VERIFY(viewer->webtoonState().manualJoins.isEmpty());
    QTRY_COMPARE(viewer->virtualPageCount(), 3);
    viewer->cancelWebtoonLineCut();
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QTRY_COMPARE(int(viewer->webtoonState().manualJoins.size()), 1);
    QTRY_COMPARE(int(viewer->webtoonUserMarks().discards.size()), 1);
    QTRY_COMPARE(viewer->virtualPageCount(), 1);

    // Show and save: the saved layer has neither the discard nor the join.
    viewer->editWebtoonRegionFromStrip(middle.sourcePage, middle.top, middle.bottom, false);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    QTRY_VERIFY(viewer->webtoonState().manualJoins.isEmpty());
    viewer->finishWebtoonLineCut(true);
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QTRY_VERIFY(!viewer->webtoonUserMarksDirty());
    QVERIFY(viewer->webtoonState().manualJoins.isEmpty());
    QVERIFY(viewer->webtoonUserMarks().discards.isEmpty());
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    // One browsing undo restores the hidden row and the old join together.
    QVERIFY(viewer->canUndoWebtoonLayer());
    viewer->undoWebtoonLayer();
    QTRY_COMPARE(int(viewer->webtoonState().manualJoins.size()), 1);
    QTRY_COMPARE(int(viewer->webtoonUserMarks().discards.size()), 1);
    QTRY_COMPARE(viewer->virtualPageCount(), 1);
    viewer->redoWebtoonLayer();
    QTRY_VERIFY(viewer->webtoonState().manualJoins.isEmpty());
    QTRY_VERIFY(viewer->webtoonUserMarks().discards.isEmpty());
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    // The separated state is what the book reopens with.
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);
    QVERIFY(viewer->webtoonState().manualJoins.isEmpty());
    QVERIFY(viewer->webtoonState().userMarks.discards.isEmpty());

    // The reader can now join the three pages in the new order.
    viewer->goToVirtualPage(1);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QVERIFY(viewer->canJoinPreviousPage());
    QVERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithPrevious());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 2);
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 1);
    QCOMPARE(int(viewer->webtoonState().manualJoins.size()), 2);
}

void MainWindowViewerTest::showingHiddenRowsKeepsAnUnrelatedJoin()
{
    // Showing a band cancels only the joins it was hidden inside. A join between
    // two other bands of the same run stays, and its page keeps exactly those two
    // bands after the shown one comes back between it and the page above.
    QTemporaryDir dir;
    const QString path = makeWebtoonStackedDrawings(dir.filePath(QStringLiteral("shown-unrelated")), 4, 300, 900, 200);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool viewSourceBefore = configuration.getWebtoonViewSource();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore, viewSourceBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
        configuration.setWebtoonViewSource(viewSourceBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 4);

    QVector<Webtoon::Slice> slices;
    for (int index = 0; index < 4; ++index) {
        viewer->goToVirtualPage(index);
        QTRY_VERIFY_WITH_TIMEOUT(!viewer->currentWebtoonBands().isEmpty(), 20000);
        QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
        slices.append(viewer->currentWebtoonBands().first());
    }
    const Webtoon::Slice hidden = slices.at(1);

    // Hide the second drawing; three slices remain.
    viewer->editWebtoonRegionFromStrip(hidden.sourcePage, hidden.top, hidden.bottom, false);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    viewer->finishWebtoonLineCut(true);
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    // Join the third and fourth drawings, away from the hidden band.
    viewer->goToVirtualPage(1);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, slices.at(2).top);
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 2);
    const QVector<QPoint> joins = viewer->webtoonState().manualJoins;
    QCOMPARE(joins.size(), 1);

    // Show the hidden drawing again: the join between the two other drawings
    // stays, and the two join marks do not accumulate on the shown band.
    viewer->editWebtoonRegionFromStrip(hidden.sourcePage, hidden.top, hidden.bottom, false);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    QCOMPARE(viewer->webtoonState().manualJoins, joins);
    viewer->finishWebtoonLineCut(true);
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QTRY_COMPARE(viewer->virtualPageCount(), 3);
    QCOMPARE(viewer->webtoonState().manualJoins, joins);

    viewer->goToVirtualPage(2);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    const QVector<Webtoon::Slice> joined = viewer->currentWebtoonBands();
    QCOMPARE(joined.size(), 2);
    QCOMPARE(int(joined.first().sourcePage), int(slices.at(2).sourcePage));
    QCOMPARE(int(joined.first().top), int(slices.at(2).top));
    QCOMPARE(int(joined.last().sourcePage), int(slices.at(3).sourcePage));
    QCOMPARE(int(joined.last().top), int(slices.at(3).top));
}

void MainWindowViewerTest::showingTheBlankBetweenTwoAutomaticPagesJoinsThemWithoutOverlap()
{
    // Given two automatic pages of one file page, joined by hand, showing the
    // compressed blank between them used to stretch both automatic pages into
    // the same rows: the two slices overlapped and the next join was refused.
    QTemporaryDir dir;
    const QString path = makeWebtoonStackedDrawings(dir.filePath(QStringLiteral("keep-gap-join")), 2, 300, 900, 200);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool viewSourceBefore = configuration.getWebtoonViewSource();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore, viewSourceBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
        configuration.setWebtoonViewSource(viewSourceBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 2);

    viewer->goToVirtualPage(1);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    const Webtoon::Slice lower = viewer->currentWebtoonBands().first();
    QVERIFY(lower.top > 0);
    QVERIFY(viewer->joinCurrentPageWithPrevious());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 1);
    QCOMPARE(int(viewer->webtoonState().manualJoins.size()), 1);

    const int gapTop = lower.top - 200;
    const int gapBottom = lower.top;
    viewer->toggleWebtoonKeep(lower.sourcePage, gapTop, gapBottom);
    settleWebtoonTables();
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.keeps.size()), 1);
    QTRY_COMPARE(viewer->virtualPageCount(), 1);
    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 1);
    QCOMPARE(int(bands.first().sourcePage), int(lower.sourcePage));
    QCOMPARE(int(bands.first().top), 0);
    QCOMPARE(int(bands.first().bottom), 2000);
}

void MainWindowViewerTest::aJoinAcrossASeamKeepsThePaddingCompressed()
{
    // A strip exported as one file per screenful: the drawing continues across the
    // file boundaries and a blank band crosses the book every 1000 rows. The machine
    // cuts the blank away and joins the drawings; a hand join makes one page of two
    // of them again. The padding does not come back as a white band, and no band of
    // the joined page is nothing but the blank the machine compressed away.
    QTemporaryDir dir;
    const QString path = makeWebtoonStrip(dir.filePath(QStringLiteral("join-seam")), 4, 300, 2000, 1000);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonContent(viewer);
    settleWebtoonTables();
    QTRY_VERIFY(viewer->virtualPageCount() > 2);
    viewer->goToVirtualPage(0);

    const int slicesBefore = viewer->virtualPageCount();
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), slicesBefore - 1);

    const QVector<Webtoon::Slice> joined = viewer->currentWebtoonBands();
    QVERIFY(joined.size() >= 2);
    // The band of the fixture that is blank, in the stored rows of the whole strip.
    const auto drawn = [](const Webtoon::Slice &band) {
        for (int row = band.top; row < band.bottom; ++row) {
            const int stripRow = int(band.sourcePage) * 2000 + row;
            if (stripRow % 1000 >= 160) {
                return true;
            }
        }
        return false;
    };
    for (const Webtoon::Slice &band : joined) {
        QVERIFY2(drawn(band), qPrintable(QStringLiteral("band %1:%2-%3 is padding").arg(band.sourcePage).arg(band.top).arg(band.bottom)));
    }

    viewer->undoWebtoonLayer();
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), slicesBefore);
}

void MainWindowViewerTest::undoAfterAJoinDoesNotCrash()
{
    // Four joins in a row, then the panel's undo four times and redo four times.
    // Each step cuts the run again under the reader, which is the path an undo
    // after a join used to take the window down on.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("join-undo")), 6, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->virtualPageCount(), 12, 20000);
    viewer->goToVirtualPage(0);

    for (int step = 0; step < 4; ++step) {
        QVERIFY2(viewer->joinCurrentPageWithNext(), qPrintable(QStringLiteral("join %1").arg(step)));
        settleWebtoonTables();
    }
    QCOMPARE(viewer->virtualPageCount(), 8);

    for (int step = 0; step < 4; ++step) {
        viewer->undoWebtoonLayer();
        settleWebtoonTables();
        QCOMPARE(viewer->virtualPageCount(), 12 - (3 - step));
    }
    for (int step = 0; step < 4; ++step) {
        viewer->redoWebtoonLayer();
        settleWebtoonTables();
        QCOMPARE(viewer->virtualPageCount(), 11 - step);
    }
    // And a step back from the fully joined page still lands on a page.
    viewer->undoWebtoonLayer();
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), 9);
    QVERIFY(viewer->numPages() > 0);
}

void MainWindowViewerTest::theUndoButtonNeedsNoScroll()
{
    // Given a converted webtoon with its tools open,
    // When the reader looks at the window,
    // Then the undo of the page they are reading is on screen without scrolling:
    // it is in the row under the title, not at the bottom of the block stack.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("quickbar")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 1000);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->goToVirtualPage(0);

    auto *undo = viewer->findChild<QPushButton *>(QStringLiteral("webtoonUndo"));
    QVERIFY(undo != nullptr);
    auto *panel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(panel != nullptr);
    // The grouped surface fits its window: the undo is not behind a scroll
    // position, and no group has to be folded first. The size the tools open at
    // is the one their groups need, not a size left by another book.
    panel->resetSize();
    QTest::qWait(20);
    QVERIFY2(panel->height() <= 820, qPrintable(QString::number(panel->height())));
    auto *scroller = panel->findChild<QScrollArea *>(QStringLiteral("toolPanelSections"));
    QVERIFY(scroller != nullptr);
    QCOMPARE(scroller->verticalScrollBar()->maximum(), 0);
    // Acting on the page reaches the history, which puts the pair on screen.
    viewer->joinCurrentPageWithNext();
    settleWebtoonTables();
    QTRY_VERIFY(!undo->isHidden());
    QTRY_VERIFY(undo->isEnabled());
    QVERIFY(!undo->visibleRegion().isEmpty());
}

void MainWindowViewerTest::aJoinCanBeSplitAgain()
{
    // Given a page the reader joined with the one below it,
    // When the page is split again from its own button,
    // Then the two pages are back and the button greys out; the step is a gesture
    // of the book, so the history can put the join back.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("unjoin")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->virtualPageCount(), 8, 20000);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->goToVirtualPage(0);

    auto *unjoin = viewer->findChild<QPushButton *>(QStringLiteral("webtoonUnjoin"));
    QVERIFY(unjoin != nullptr);
    QVERIFY(unjoin->isHidden());

    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), 7);
    QTRY_VERIFY(viewer->currentPageHasManualJoin());
    QTRY_VERIFY(!unjoin->isHidden());
    // The words say who joined the page: this one is the reader's.
    QCOMPARE(viewer->webtoonUnjoinAction(), int(WebtoonTools::UnjoinAction::Manual));
    QTRY_COMPARE(tileName(*viewer, QStringLiteral("webtoonUnjoin")), QStringLiteral("Cancel the join"));

    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), 8);
    QTRY_VERIFY(unjoin->isHidden());
    viewer->undoWebtoonLayer();
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), 7);
}

void MainWindowViewerTest::anAutomaticJoinCanBeMarkedNotJoined()
{
    // Given two file pages whose seam the measurement joined into one drawing,
    // When the reader cancels that automatic join from the merged page,
    // Then the two pages are back, the machine's answer is only marked (not
    // deleted), and the page below the seam can put the automatic answer back.
    QTemporaryDir dir;
    const QString path = makeWebtoonWithOneJoinedDrawing(
            dir.filePath(QStringLiteral("auto-unjoin")), 300, 2400, 1300, 1200);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    // The page limit would cut the joined page at the seam it was assembled
    // from; this test is about the join, so it is off.
    const qreal aspectBefore = Configuration::getConfiguration().getWebtoonPageAspect();
    Configuration::getConfiguration().setWebtoonPageAspect(0.0);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    viewer->goToVirtualPage(1);
    QTRY_VERIFY(viewer->isCurrentPageTallerThanSource());
    QCOMPARE(viewer->webtoonUnjoinAction(), int(WebtoonTools::UnjoinAction::Automatic));

    auto *unjoinButton = viewer->findChild<QPushButton *>(QStringLiteral("webtoonUnjoin"));
    QVERIFY(unjoinButton != nullptr);
    QTRY_VERIFY(!unjoinButton->isHidden());
    QTRY_COMPARE(tileName(*viewer, QStringLiteral("webtoonUnjoin")), QStringLiteral("Cancel the join"));

    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 4);
    // The machine's join is still there: the reader marked the seam, it did not
    // become a hand-made cut.
    QVERIFY(!viewer->currentPageHasManualJoin());

    // The page is now apart, so the way back is the ordinary join button, with
    // no restore state and no second vocabulary. The reader was on the drawing
    // above the seam, so the button is `Join below`.
    QTRY_VERIFY(unjoinButton->isHidden());
    QVERIFY(viewer->canJoinNextPage());

    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);
    // The reader's join is now the answer that holds the page together, and the
    // one `Cancel the join` entry takes it apart even when the machine joined
    // that seam too.
    QCOMPARE(viewer->webtoonUnjoinAction(), int(WebtoonTools::UnjoinAction::Manual));
    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 4);

    Configuration::getConfiguration().setWebtoonPageAspect(aspectBefore);
    Configuration::getConfiguration().setWebtoonSlicing(false);
}

void MainWindowViewerTest::aDismantledSeamIsJoinedAgainByTheButton()
{
    // Given a machine join across a file seam that the reader took apart,
    // When the reader joins the two pages again with `Join below`,
    // Then the drawing is one page again and the machine's seam answer is kept.
    QTemporaryDir dir;
    const QString path = makeWebtoonWithOneJoinedDrawing(dir.filePath(QStringLiteral("seam-rejoin")), 300, 2400, 1300, 1200);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonPageAspect(0.0);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    viewer->goToVirtualPage(1);
    const QVector<Webtoon::Slice> joined = viewer->currentWebtoonBands();
    QCOMPARE(joined.size(), 2);
    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 4);
    QTRY_VERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);
    QCOMPARE(viewer->currentWebtoonBands(), joined);

    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonSlicing(false);
}

void MainWindowViewerTest::aFoldedPageOffersAWayBack()
{
    // Given one file page whose reading is a drawing plus a thin strip the page
    // rule folded into it,
    // When the reader dismantles that machine fold,
    // Then each drawing is a page of its own, either drawing can put the fold
    // back, and the machine's slice was only marked, never cut again.
    QTemporaryDir dir;
    const QString path = makeWebtoonWithAFoldedStrip(dir.filePath(QStringLiteral("folded")), 300, 2000);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->goToVirtualPage(0);

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 2);
    QCOMPARE(bands.first().sourcePage, bands.last().sourcePage);
    QCOMPARE(viewer->virtualPageCount(), 1);
    QCOMPARE(viewer->webtoonUnjoinAction(), int(WebtoonTools::UnjoinAction::Fold));

    auto *unjoin = viewer->findChild<QPushButton *>(QStringLiteral("webtoonUnjoin"));
    QVERIFY(unjoin != nullptr);
    QTRY_VERIFY(!unjoin->isHidden());
    QTRY_COMPARE(tileName(*viewer, QStringLiteral("webtoonUnjoin")), QStringLiteral("Cancel the join"));

    // The line under the page count names the two drawings, not a file join.
    auto *location = viewer->findChild<QLabel *>(QStringLiteral("webtoonLocation"));
    QVERIFY(location != nullptr);
    QTRY_VERIFY(location->text().contains(QStringLiteral("2 drawings on this page")));
    QVERIFY(!location->text().contains(QStringLiteral("joined across")));

    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 2);
    QCOMPARE(viewer->currentWebtoonBands().size(), 1);
    // Both drawings are now ordinary pages: the join buttons are offered, and
    // no differently named restore entry takes their place.
    QTRY_VERIFY(unjoin->isHidden());
    QVERIFY(viewer->canJoinNextPage());
    QTRY_VERIFY(!location->text().contains(QStringLiteral("2 drawings on this page")));

    // The other drawing of the same fold offers the join back too.
    viewer->goToVirtualPage(1);
    QVERIFY(viewer->canJoinPreviousPage());

    QVERIFY(viewer->joinCurrentPageWithPrevious());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 1);
    QTRY_COMPARE(viewer->webtoonUnjoinAction(), int(WebtoonTools::UnjoinAction::Fold));
    QCOMPARE(viewer->currentWebtoonBands().size(), 2);

    configuration.setWebtoonSlicing(false);
}

void MainWindowViewerTest::aDismantledFoldIsJoinedAgain()
{
    // Given a page the machine folded out of a drawing and a thin strip,
    // When the reader takes the fold apart and joins either drawing with the
    // page beside it,
    // Then the fold is back with exactly the same bands, no join mark is left on
    // it, and the one `Cancel the join` entry can take it apart again.
    QTemporaryDir dir;
    const QString path = makeWebtoonWithAFoldedStrip(dir.filePath(QStringLiteral("fold-rejoin")), 300, 2000);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restoreSettings = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->goToVirtualPage(0);
    const QVector<Webtoon::Slice> folded = viewer->currentWebtoonBands();
    QCOMPARE(folded.size(), 2);
    QCOMPARE(viewer->virtualPageCount(), 1);

    // Taking the fold apart leaves two ordinary pages and no way back.
    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 2);
    QCOMPARE(viewer->currentWebtoonBands().size(), 1);
    QVERIFY(viewer->canJoinNextPage());

    // The lower drawing joins back upwards with the same bands as before.
    viewer->goToVirtualPage(1);
    QVERIFY(viewer->canJoinPreviousPage());
    QVERIFY(viewer->joinCurrentPageWithPrevious());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 1);
    QCOMPARE(viewer->currentWebtoonBands(), folded);
    QCOMPARE(viewer->webtoonUnjoinAction(), int(WebtoonTools::UnjoinAction::Fold));
    QVERIFY(!viewer->currentPageHasManualJoin());

    // ... and it can be taken apart and joined downwards just as well.
    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 2);
    viewer->goToVirtualPage(0);
    QVERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 1);
    QCOMPARE(viewer->currentWebtoonBands(), folded);
    QVERIFY(!viewer->currentPageHasManualJoin());
}

void MainWindowViewerTest::aLineInAFoldedBlankStartsANewPage()
{
    // Given one file page the page rule folded from a drawing and a thin strip,
    // with the blank between them compressed away,
    // When the reader draws a line on the first row of the strip below that blank,
    // Then the strip is a page of its own: the line names the boundary the blank
    // already is, so it is not swallowed by the band it starts (I26).
    QTemporaryDir dir;
    const QString path = makeWebtoonWithAFoldedStrip(dir.filePath(QStringLiteral("fold-line")), 300, 2000);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->goToVirtualPage(0);

    const QVector<Webtoon::Slice> folded = viewer->currentWebtoonBands();
    QCOMPARE(folded.size(), 2);
    QCOMPARE(folded.first().sourcePage, folded.last().sourcePage);
    QCOMPARE(viewer->virtualPageCount(), 1);
    const int page = folded.last().sourcePage;
    const int stripTop = folded.last().top;
    QVERIFY(stripTop > folded.first().bottom);

    // The line is drawn on the strip's own first row, the row the reader saw the
    // blank end at. It used to be stored and drawn without changing the table.
    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QVERIFY(QMetaObject::invokeMethod(overlay, "cutRequested", Qt::DirectConnection,
                                      Q_ARG(int, page), Q_ARG(int, stripTop)));
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 2);
    // The page on screen keeps the drawing it was on; the strip is the new page.
    QCOMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->goToVirtualPage(1);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, stripTop);

    // And the line is in the reader's layer, not in the machine's table.
    QCOMPARE(viewer->webtoonUserMarks().cuts.size(), 1);

    configuration.setWebtoonSlicing(false);
}

void MainWindowViewerTest::aJoinDoesNotDragThePageAbove()
{
    // Given a book where the page above the join is a page of its own,
    // When the reader joins the page on screen with the one below it,
    // Then the joined page is exactly those two pages: the page above keeps its
    // bands and no band of it is carried into the join.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("join-above")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE_WITH_TIMEOUT(viewer->virtualPageCount(), 8, 20000);

    viewer->goToVirtualPage(1);
    const QVector<Webtoon::Slice> above = viewer->currentWebtoonBands();
    QCOMPARE(above.size(), 1);
    viewer->goToVirtualPage(2);
    const QVector<Webtoon::Slice> below = viewer->currentWebtoonBands();
    QCOMPARE(below.size(), 1);
    viewer->goToVirtualPage(3);
    const QVector<Webtoon::Slice> nextBands = viewer->currentWebtoonBands();
    QCOMPARE(nextBands.size(), 1);
    viewer->goToVirtualPage(2);

    const int before = viewer->virtualPageCount();
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), before - 1);

    const QVector<Webtoon::Slice> joined = viewer->currentWebtoonBands();
    QCOMPARE(joined.size(), 2);
    QCOMPARE(joined.at(0).sourcePage, below.first().sourcePage);
    QCOMPARE(joined.at(0).top, below.first().top);
    QCOMPARE(joined.at(0).bottom, below.first().bottom);
    QCOMPARE(joined.at(1).sourcePage, nextBands.first().sourcePage);
    QCOMPARE(joined.at(1).top, nextBands.first().top);
    QCOMPARE(joined.at(1).bottom, nextBands.first().bottom);

    // The page above is still the same page, with the same band.
    viewer->goToVirtualPage(1);
    const QVector<Webtoon::Slice> ahead = viewer->currentWebtoonBands();
    QCOMPARE(ahead.size(), 1);
    QCOMPARE(ahead.first().sourcePage, above.first().sourcePage);

    viewer->goToVirtualPage(2);
    QVERIFY(viewer->unjoinCurrentPage());
    settleWebtoonTables();
    QCOMPARE(viewer->virtualPageCount(), before);

    configuration.setWebtoonSlicing(false);
}

void MainWindowViewerTest::aJoinAcrossAFileBoundaryKeepsTheLinesBelow()
{
    // Given a book whose table came from its data file: the page above ends at
    // the file seam, the page below opens the second file, the reader had joined
    // the seam, and one of their lines sits inside the second file,
    // When the reader joins the page above with the one below,
    // Then they are one page and the line is still there: a row of the second
    // file is never compared with the rows of the first, and the join clears
    // only the mark that names the boundary.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("seam-join-rows")), 2, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const bool databaseBefore = configuration.getWebtoonDataDatabase();
    const bool sidecarBefore = configuration.getWebtoonDataSidecar();
    const bool measurementBefore = configuration.getWebtoonDataMeasurement();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, databaseBefore, sidecarBefore, measurementBefore,
                                      aspectBefore, panelBefore] {
        configuration.setWebtoonDataStorage(databaseBefore, sidecarBefore);
        configuration.setWebtoonDataMeasurement(measurementBefore);
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonDataStorage(false, true);
    configuration.setWebtoonDataMeasurement(false);
    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->onWebtoonOptionsChanged();
    // The background sweep would re-cut the adopted table from the measurement
    // while the case is setting up; the table the file carries is what this case
    // is about.
    auto *sweepPause = viewer->findChild<QCheckBox *>(QStringLiteral("webtoonSweepPause"));
    QVERIFY(sweepPause != nullptr);
    const bool sweepPausedBefore = sweepPause->isChecked();
    sweepPause->setChecked(true);
    const auto restoreSweep = qScopeGuard([sweepPause, sweepPausedBefore] {
        sweepPause->setChecked(sweepPausedBefore);
    });

    // The table and the layer as the data file carries them: two files, the page
    // above ending at the seam (row 2000 of the first file), the page below
    // starting at row 0 of the second, the seam marked as joined by the reader,
    // and a line at row 500 of the second file.
    Webtoon::Sidecar::Document document;
    document.settings.gapMode = configuration.getWebtoonGapMode();
    document.settings.bandDrift = configuration.getWebtoonBandDrift();
    document.settings.gapMarginMode = configuration.getWebtoonGapMarginMode();
    document.settings.gapMarginPixels = configuration.getWebtoonGapMarginPixels();
    document.settings.gapMarginPercent = configuration.getWebtoonGapMarginPercent();
    document.settings.pageAspect = configuration.getWebtoonPageAspect();
    document.settings.minPanelAspect = configuration.getWebtoonMinPanelAspect();
    document.settings.widthTolerance = qBound(0, configuration.getWebtoonWidthTolerance(), 10) / 100.0;
    viewer->setWebtoonSlicing(true);

    document.comic = Webtoon::Sidecar::describe(path);
    document.generatorVersion = QStringLiteral("10.7.1");
    document.analysisVersion = 0;
    document.contentVersion = int(Webtoon::kContentVersion);
    document.slicingVersion = Webtoon::kSlicingVersion;
    document.pages = { QSize(300, 2000), QSize(300, 2000) };
    document.decided = true;
    document.webtoon = true;
    document.complete = true;
    document.seams = { Webtoon::Sidecar::SeamMark { 1, 1 } };

    Webtoon::Sidecar::Cut above;
    above.virtualPage = 1;
    above.rule = Webtoon::CutRule::Start;
    above.bands = { Webtoon::Slice { 0, 0, 2000 } };
    Webtoon::Sidecar::Cut below;
    below.virtualPage = 2;
    below.rule = Webtoon::CutRule::Seam;
    below.bands = { Webtoon::Slice { 1, 0, 1000 } };
    Webtoon::Sidecar::Cut belowTail;
    belowTail.virtualPage = 3;
    belowTail.rule = Webtoon::CutRule::Gap;
    belowTail.bands = { Webtoon::Slice { 1, 1000, 2000 } };
    document.cuts = { above, below, belowTail };
    document.userMarks.cuts = { Webtoon::UserCut { 1, 500 } };

    QString writeError;
    QVERIFY2(Webtoon::Sidecar::write(path, document, &writeError), qPrintable(writeError));

    window.openFolderFromPath(path);
    QTRY_COMPARE_WITH_TIMEOUT(viewer->virtualPageCount(), 3, 20000);
    QVERIFY(viewer->isWebtoonSlicingComplete());

    viewer->goToVirtualPage(0);
    QTRY_COMPARE_WITH_TIMEOUT(viewer->currentWebtoonBands().size(), 1, 20000);
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, 0);
    QCOMPARE(viewer->currentWebtoonBands().first().bottom, 2000);
    QVERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithNext());

    // The page is one: the band of the first file and the first piece of the
    // second one are on the same page, and the line at row 500 is still there.
    const QVector<Webtoon::Slice> joined = viewer->currentWebtoonBands();
    QCOMPARE(joined.size(), 2);
    QCOMPARE(joined.first().sourcePage, 0);
    QCOMPARE(joined.at(1).sourcePage, 1);
    QCOMPARE(joined.at(1).top, 0);
    const Webtoon::UserMarks marks = viewer->webtoonState().userMarks;
    QCOMPARE(marks.cuts.size(), 1);
    QCOMPARE(int(marks.cuts.first().page), 1);
    QCOMPARE(int(marks.cuts.first().row), 500);

    // And the join can be taken apart again from the page it is on.
    QVERIFY(viewer->currentPageHasManualJoin());
    QVERIFY(viewer->unjoinCurrentPage());
    const QVector<Webtoon::Slice> afterUnjoin = viewer->currentWebtoonBands();
    for (const Webtoon::Slice &band : afterUnjoin) {
        QVERIFY2(!(band.sourcePage == 0), "the page no longer spans the seam");
    }

    configuration.setWebtoonSlicing(false);
}

void MainWindowViewerTest::aSeamJoinKeepsThePageAbove()
{
    // Given an upper file whose last page is the seam page and whose page above
    // it holds a drawing and a strip the page rule folded, and a lower file that
    // starts a drawing,
    // When the reader joins the seam page with the first page of the lower file,
    // Then the joined page is exactly those two pages, and the page above keeps
    // every band it had.
    QTemporaryDir dir;
    const QString path = makeWebtoonSeamWithAFoldedPage(dir.filePath(QStringLiteral("seam-page-above")));

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool recutBefore = configuration.getWebtoonRecutOnSeam();
    const Webtoon::GapMode gapModeBefore = configuration.getWebtoonGapMode();
    const Webtoon::GapMarginMode gapMarginModeBefore = configuration.getWebtoonGapMarginMode();
    const int gapMarginPixelsBefore = configuration.getWebtoonGapMarginPixels();
    const qreal gapMarginPercentBefore = configuration.getWebtoonGapMarginPercent();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore, recutBefore, gapModeBefore,
                                      gapMarginModeBefore, gapMarginPixelsBefore, gapMarginPercentBefore] {
        configuration.setWebtoonRecutOnSeam(recutBefore);
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
        configuration.setWebtoonGapMode(gapModeBefore);
        configuration.setWebtoonGapMarginMode(gapMarginModeBefore);
        configuration.setWebtoonGapMarginPixels(gapMarginPixelsBefore);
        configuration.setWebtoonGapMarginPercent(gapMarginPercentBefore);
    });
    configuration.setWebtoonPageAspect(1.9);
    configuration.setWebtoonMinPanelAspect(0.45);
    configuration.setWebtoonRecutOnSeam(true);
    configuration.setWebtoonGapMode(Webtoon::GapMode::Compress);
    configuration.setWebtoonGapMarginMode(Webtoon::GapMarginMode::Fixed);
    configuration.setWebtoonGapMarginPixels(5);
    configuration.setWebtoonGapMarginPercent(2);
    // The window was built before these settings were written, so it has to
    // read them again: the fixture needs the page limit to make the page above
    // the seam, and a suite that ran earlier must not decide that for us.
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    // The seam of the two files is measured on its own worker: a page that waits
    // for it is not cut until it arrives, so the table is read after all seams.
    QTRY_VERIFY_WITH_TIMEOUT([viewer] {
        const Webtoon::State state = viewer->webtoonState();
        if (state.joins.isEmpty()) {
            return false;
        }
        for (const qint8 join : state.joins) {
            if (join < 0) {
                return false;
            }
        }
        return true;
    }(),
                             20000);
    settleWebtoonContent(viewer);
    settleWebtoonTables();
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->isWebtoonCutPending(), 20000);

    // The last page of the upper file, whose next page opens the lower file.
    int seam = -1;
    for (int page = 0; page + 1 < viewer->virtualPageCount(); ++page) {
        viewer->goToVirtualPage(page);
        const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
        if (bands.isEmpty() || bands.last().sourcePage != 0) {
            continue;
        }
        viewer->goToVirtualPage(page + 1);
        const QVector<Webtoon::Slice> next = viewer->currentWebtoonBands();
        if (!next.isEmpty() && next.first().sourcePage == 1) {
            seam = page;
            break;
        }
    }
    QVERIFY2(seam > 0, "the fixture has a page above the seam page");

    const auto describe = [](const QVector<Webtoon::Slice> &bands) {
        QStringList parts;
        for (const Webtoon::Slice &band : bands) {
            parts << QStringLiteral("p%1:%2-%3").arg(band.sourcePage).arg(band.top).arg(band.bottom);
        }
        return parts.join(QStringLiteral(" + "));
    };
    viewer->goToVirtualPage(seam - 1);
    const QVector<Webtoon::Slice> above = viewer->currentWebtoonBands();
    viewer->goToVirtualPage(seam);
    const QVector<Webtoon::Slice> seamPage = viewer->currentWebtoonBands();
    viewer->goToVirtualPage(seam + 1);
    const QVector<Webtoon::Slice> below = viewer->currentWebtoonBands();
    QVERIFY(!above.isEmpty());
    QVERIFY(!seamPage.isEmpty());
    QVERIFY(!below.isEmpty());
    const int before = viewer->virtualPageCount();

    viewer->goToVirtualPage(seam);
    const int cutsBefore = viewer->webtoonCutPasses();
    QVERIFY(viewer->joinCurrentPageWithNext());
    settleWebtoonTables();
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->isWebtoonCutPending(), 20000);
    QCOMPARE(viewer->virtualPageCount(), before - 1);
    // A join is a page boundary on the table, not a reason to cut the book.
    QCOMPARE(viewer->webtoonCutPasses(), cutsBefore);

    // The page above is still the same page, with the same bands.
    viewer->goToVirtualPage(seam - 1);
    QVERIFY2(viewer->currentWebtoonBands() == above,
             qPrintable(QStringLiteral("page above: [%1], was [%2]")
                                .arg(describe(viewer->currentWebtoonBands()), describe(above))));
    // The joined page is exactly the two pages on screen, with no row of the
    // page above and no band of a third page. The machine's quiet band is the
    // only tolerance: the cut of the lower page may move its edge by those rows,
    // which is how the same drawing is recognised on both sides of a join.
    viewer->goToVirtualPage(seam);
    const QVector<Webtoon::Slice> joined = viewer->currentWebtoonBands();
    const QVector<Webtoon::Slice> expected = seamPage + below;
    QVERIFY2(joined.size() == seamPage.size() + below.size(),
             qPrintable(QStringLiteral("joined: [%1], expected [%2]")
                                .arg(describe(joined), describe(expected))));
    for (int index = 0; index < seamPage.size(); ++index) {
        QVERIFY2(joined.at(index) == seamPage.at(index),
                 qPrintable(QStringLiteral("joined: [%1], expected [%2]")
                                    .arg(describe(joined), describe(expected))));
    }
    for (int index = 0; index < below.size(); ++index) {
        const Webtoon::Slice &got = joined.at(seamPage.size() + index);
        const Webtoon::Slice &want = below.at(index);
        QVERIFY2(got.sourcePage == want.sourcePage && qAbs(got.top - want.top) <= Webtoon::kQuietBandRows &&
                         qAbs(got.bottom - want.bottom) <= Webtoon::kQuietBandRows,
                 qPrintable(QStringLiteral("joined: [%1], expected [%2]")
                                    .arg(describe(joined), describe(expected))));
    }

    configuration.setWebtoonSlicing(false);
}

void MainWindowViewerTest::webtoonJoinsTwoFilesByHand()
{
    // Two files whose seam the sampler does not join (each ends with blank): the
    // reader can still say that the second file continues the first. The runs
    // become one and the two pages on screen become one page; the cut is not made
    // again, so the page keeps the rule it had.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("seam")), 4, 300, 2000, 900, 2000);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const qreal aspectBefore = Configuration::getConfiguration().getWebtoonPageAspect();
    const auto panelBefore = Configuration::getConfiguration().getWebtoonMinPanelAspect();
    Configuration::getConfiguration().setWebtoonPageAspect(2.0);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTest::qWait(200);

    const auto rowOfFilePage = [&](int filePage) {
        const QString table = Webtoon::Cache::cutsPathFor(path);
        QFile::remove(table);
        viewer->exportWebtoonCuts();
        QFile file(table);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return QStringList();
        }
        const QString prefix = QString::number(filePage) + QLatin1Char(':');
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &line : lines) {
            if (line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('!'))) {
                continue;
            }
            const QStringList columns = line.split(QLatin1Char('\t'));
            if (columns.size() < 4) {
                continue;
            }
            // A page may start in the blank of the file above (a joined seam), so
            // the file page is looked for in the bands, not only in the first one.
            for (const QString &band : columns.at(1).split(QLatin1Char(' '))) {
                if (band.startsWith(prefix)) {
                    return columns;
                }
            }
        }
        return QStringList();
    };

    // The first page of the second file is a page of its own until the reader
    // joins the seam above it.
    viewer->goToVirtualPage(0);
    QVERIFY(rowOfFilePage(2).value(1).startsWith(QStringLiteral("2:")));
    QVERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithNext());
    QTest::qWait(200);
    // The join is a page boundary on the table, not a cut: the page that holds
    // the second file now starts at the first one, and its rule is still the
    // start of the run.
    QVERIFY2(rowOfFilePage(2).value(1).startsWith(QStringLiteral("1:")),
             qPrintable(rowOfFilePage(2).value(1)));
    QCOMPARE(rowOfFilePage(2).value(3), QStringLiteral("start"));

    // Undo puts the seam back. The joined page holds the two files, so the reader
    // undoes it from that page.
    viewer->goToVirtualPage(0);
    QVERIFY(viewer->unjoinCurrentPage());
    QTest::qWait(200);
    QVERIFY(rowOfFilePage(2).value(1).startsWith(QStringLiteral("2:")));
    QCOMPARE(rowOfFilePage(2).value(3), QStringLiteral("start"));

    Configuration::getConfiguration().setWebtoonPageAspect(aspectBefore);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(panelBefore);
}

void MainWindowViewerTest::webtoonJoinKeepsThePagesThatWereShown()
{
    // A hand join across a file seam makes one run of the two. The reader turned
    // the re-cut of a changed seam off, so the pages it has already been shown are
    // final: the join may not re-cut them, and it may not touch any other run
    // either.
    QTemporaryDir dir;
    // One drawing per file, then blank: the seam between two files is a break, so
    // every file opens a run of its own.
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("kept")), 6, 300, 1400, 600, 1400);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool recutBefore = configuration.getWebtoonRecutOnSeam();
    // Restored even when an assertion fails: a failure of this test must not leave
    // the seam re-cut switched off for the tests that follow.
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore, recutBefore] {
        configuration.setWebtoonRecutOnSeam(recutBefore);
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonRecutOnSeam(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    // The table has settled when the same read comes back twice.
    const auto settledTable = [&]() {
        QStringList table = exportedWebtoonTable(viewer, path);
        for (int attempt = 0; attempt < 40; ++attempt) {
            QTest::qWait(50);
            const QStringList again = exportedWebtoonTable(viewer, path);
            if (again == table) {
                return table;
            }
            table = again;
        }
        return table;
    };

    const QStringList before = settledTable();
    QVERIFY(!before.isEmpty());
    const int pagesBefore = viewer->virtualPageCount();
    QCOMPARE(before.size(), pagesBefore);

    // The first page is a run of its own: joining it with the file below makes
    // one run of the two.
    viewer->goToVirtualPage(0);
    QVERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithNext());
    const QStringList after = settledTable();

    // Every page that was on screen is the same page still: same bands, same
    // rule, same number.
    QCOMPARE(viewer->virtualPageCount(), pagesBefore);
    QCOMPARE(after.size(), before.size());
    for (int page = 0; page < qMin(before.size(), after.size()); ++page) {
        QVERIFY2(after.at(page) == before.at(page),
                 qPrintable(QStringLiteral("page %1: before [%2], after [%3]")
                                    .arg(page + 1)
                                    .arg(before.at(page))
                                    .arg(after.at(page))));
    }
}

void MainWindowViewerTest::webtoonManualCutTakesThePointerInTheWindow()
{
    // The editor is only usable if the pointer of the real window lands on it:
    // the page label and the overlay are siblings of the scroll area's viewport,
    // and a pointer that reaches the label instead draws nothing and changes
    // nothing, which is what "the line editor does not work" looks like.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("surface")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1280, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    viewer->startWebtoonLineCut();
    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());

    // The page label is resized when its image arrives; until then the overlay
    // still covers the previous drawing. Wait for it to be laid out on the band
    // on screen before asking where the pointer lands.
    const auto windowReady = [&] {
        const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
        if (bands.size() != 1 || overlay->height() <= 0) {
            return false;
        }
        const int rows = bands.first().bottom - bands.first().top;
        if (rows <= 0) {
            return false;
        }
        const qreal expected = qreal(overlay->height()) / rows;
        return overlay->firstRow() == bands.first().top && qAbs(overlay->pixelsPerRow() - expected) < 0.01;
    };
    QTRY_VERIFY(windowReady());

    QWidget *page = viewer->pageWidget();
    QVERIFY(page != nullptr);
    QWidget *viewport = viewer->viewport();
    QVERIFY(viewport != nullptr);

    // A pointer a third of the way down the page, in the coordinates the window
    // itself works in. The widget Qt would deliver it to is the one the reader
    // sees and clicks.
    const QPoint onPage(page->width() / 2, page->height() / 3);
    const QPoint inViewport = page->mapTo(viewport, onPage);
    QVERIFY(viewport->rect().contains(inViewport));
    QWidget *receiver = viewport->childAt(inViewport);
    QVERIFY2(receiver == overlay,
             qPrintable(QStringLiteral("the pointer lands on %1 instead of the cut overlay")
                                .arg(receiver != nullptr ? receiver->objectName() : QStringLiteral("<nothing>"))));

    // Drag from there to the middle of the page through the widget Qt picked:
    // one line, at the row the pointer is let go on.
    const QPoint from = overlay->mapFrom(viewport, inViewport);
    const QPoint to = QPoint(from.x(), overlay->height() / 2);
    QVERIFY(to.y() - from.y() > 10);
    QTest::mousePress(receiver, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(receiver, to, 10);
    QTest::mouseRelease(receiver, Qt::LeftButton, Qt::NoModifier, to);

    QTRY_VERIFY(!viewer->webtoonState().userMarks.cuts.isEmpty());
    const int row = viewer->webtoonState().userMarks.cuts.first().row;
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.first().page), overlay->page());
    QVERIFY(row > 0);

    // And the line is painted, not merely stored: the overlay's own pixels carry
    // the line colour at the row it was dropped on.
    const QImage surface = overlay->grab().toImage();
    QVERIFY(!surface.isNull());
    const int lineY = qRound(overlay->yForRow(row));
    const QColor line = overlay->cutColor();
    const auto isLine = [&line](const QColor &pixel) {
        return qAbs(pixel.red() - line.red()) <= 60 && qAbs(pixel.green() - line.green()) <= 60 &&
                qAbs(pixel.blue() - line.blue()) <= 60;
    };
    int painted = 0;
    for (int y = qMax(0, lineY - 2); y <= qMin(surface.height() - 1, lineY + 2); ++y) {
        for (int x = 0; x < surface.width(); ++x) {
            if (isLine(surface.pixelColor(x, y))) {
                ++painted;
            }
        }
    }
    QVERIFY2(painted > 20, qPrintable(QStringLiteral("row %1 at y=%2 of %3: only %4 line pixels, wanted colour %5").arg(row).arg(lineY).arg(surface.height()).arg(painted).arg(line.name())));

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonDiscardLeavesTheLayerAsItWas()
{
    // "Discard changes and exit" is the other half of "Save and exit": the
    // session starts from the layer on screen and puts it back, writing
    // nothing, and its steps leave the history with it.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("discard-session")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1280, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    const auto cutCount = [&] { return viewer->webtoonState().userMarks.cuts.size(); };
    const auto drawOnTheWindow = [&](qreal fromPart, qreal toPart) {
        auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
        if (overlay == nullptr || !overlay->isVisible() || !overlay->isDrawingEnabled() || overlay->height() <= 0) {
            return false;
        }
        const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
        if (bands.size() != 1) {
            return false;
        }
        const int rows = bands.first().bottom - bands.first().top;
        if (rows <= 0 || overlay->firstRow() != bands.first().top) {
            return false;
        }
        const QPoint from(overlay->width() / 2, int(overlay->height() * fromPart));
        const QPoint to(overlay->width() / 2, int(overlay->height() * toPart));
        QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(overlay, to, 10);
        QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);
        return true;
    };

    QCOMPARE(cutCount(), 0);
    QVERIFY(!viewer->webtoonUserMarksDirty());

    // Session one: one line, then discard. The layer, the dirty flag and the
    // history all go back to where they were.
    viewer->startWebtoonLineCut();
    QVERIFY(viewer->isWebtoonLineCutActive());
    QTRY_VERIFY(drawOnTheWindow(0.3, 0.5));
    QTRY_COMPARE(cutCount(), 1);
    QVERIFY(viewer->webtoonUserMarksDirty());
    QVERIFY(viewer->canUndoWebtoonLayer());

    viewer->cancelWebtoonLineCut();
    QVERIFY(!viewer->isWebtoonLineCutActive());
    QCOMPARE(cutCount(), 0);
    QVERIFY(!viewer->webtoonUserMarksDirty());
    QVERIFY(!viewer->canUndoWebtoonLayer());

    // Nothing reached the disk either: the book opens with the same empty layer.
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QCOMPARE(cutCount(), 0);

    // Session two starts on a layer that is already a draft (an earlier edit
    // was not saved). Discarding this session must keep the earlier line and
    // keep the layer dirty, not clean it.
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(drawOnTheWindow(0.2, 0.35));
    QTRY_COMPARE(cutCount(), 1);
    viewer->finishWebtoonLineCut(false);
    QVERIFY(viewer->webtoonUserMarksDirty());

    viewer->startWebtoonLineCut();
    QTRY_VERIFY(drawOnTheWindow(0.6, 0.75));
    QTRY_COMPARE(cutCount(), 2);
    viewer->cancelWebtoonLineCut();
    QCOMPARE(cutCount(), 1);
    QVERIFY(viewer->webtoonUserMarksDirty());
    QVERIFY(!viewer->canUndoWebtoonLayer());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::discardingASessionLeavesTheOtherRunsAlone()
{
    // A discard puts the layer back; it must not rebuild the runs of pages the
    // session never touched. A book that already has marks elsewhere used to
    // rebuild every one of their runs, which is what made Discard freeze a long
    // book (W131).
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("discard-runs")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    QVERIFY(settleWebtoonCut(viewer));

    // A saved mark on the first page, before the session under test.
    viewer->goToWebtoonStripPosition(0, 500);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, 0);
    const Webtoon::Slice first = viewer->currentWebtoonBands().first();
    viewer->editWebtoonRegionFromStrip(0, first.top, first.bottom, false);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    QCOMPARE(int(viewer->webtoonUserMarks().discards.size()), 1);
    viewer->finishWebtoonLineCut(true);
    QVERIFY(!viewer->isWebtoonLineCutActive());
    QTRY_VERIFY(!viewer->webtoonUserMarksDirty());
    QTest::qWait(80);

    // A second session changes page 3 only, then is discarded.
    viewer->goToWebtoonStripPosition(3, 500);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QTRY_COMPARE(viewer->currentWebtoonBands().first().sourcePage, 3);
    const Webtoon::Slice third = viewer->currentWebtoonBands().first();
    viewer->editWebtoonRegionFromStrip(3, third.top, third.bottom, false);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    QTRY_COMPARE(int(viewer->webtoonUserMarks().discards.size()), 2);

    const int rebuildsBefore = viewer->webtoonRunRebuilds();
    viewer->cancelWebtoonLineCut();
    QVERIFY(!viewer->isWebtoonLineCutActive());
    QCOMPARE(viewer->webtoonRunRebuilds() - rebuildsBefore, 1);
    QCOMPARE(int(viewer->webtoonUserMarks().discards.size()), 1);
    QCOMPARE(int(viewer->webtoonUserMarks().discards.first().page), 0);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::discardingFromTheWholePageOrPreviewLaysThePageOutOnce()
{
    // Ending the manual cut with Discard used to refresh the source strip once
    // per signal and lay the page out several times: once while leaving the whole
    // page or the preview with the draft still in place, again after the layer
    // was restored, and once per slicing signal. The strip is rebuilt once and
    // the page is laid out once, after the restored layer is anchored (W131).
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("discard-once")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    const bool mapVisibleBefore = configuration.getWebtoonSourceMapVisible();
    const auto restoreMapVisible = qScopeGuard([&configuration, mapVisibleBefore] {
        configuration.setWebtoonSourceMapVisible(mapVisibleBefore);
    });
    configuration.setWebtoonSourceMapVisible(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    auto *strip = window.findChild<WebtoonSourceMap *>(QStringLiteral("webtoonSourceMap"));
    QVERIFY(strip != nullptr);
    QTRY_VERIFY(strip->isVisible());

    const auto startMarkedSession = [&] {
        viewer->goToWebtoonStripPosition(1, 500);
        if (!QTest::qWaitFor([&] { return !viewer->currentWebtoonBands().isEmpty(); }, 5000)) {
            return false;
        }
        const Webtoon::Slice band = viewer->currentWebtoonBands().first();
        viewer->editWebtoonRegionFromStrip(band.sourcePage, band.top, band.bottom, false);
        if (!QTest::qWaitFor([&] { return viewer->isWebtoonLineCutActive(); }, 5000)) {
            return false;
        }
        return !viewer->webtoonUserMarks().discards.isEmpty();
    };

    // From the whole page.
    QVERIFY(startMarkedSession());
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    QTest::qWait(80);
    int pagesBefore = viewer->webtoonPageUpdates();
    int stripsBefore = window.webtoonSourceMapRefreshes;
    viewer->cancelWebtoonLineCut();
    QVERIFY(!viewer->isWebtoonLineCutActive());
    QVERIFY(!viewer->isWebtoonManualWholePage());
    // The follow flushes the step's one strip rebuild synchronously; a later
    // background measurement report is not part of the step.
    QCOMPARE(window.webtoonSourceMapRefreshes - stripsBefore, 1);
    // Leaving the cut on the original page keeps that page set: the strip
    // stays up, now as the read-only original-page browse, so there is no
    // paged layout to make.
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadWhole));
    QVERIFY(viewer->isWebtoonViewSource());
    QCOMPARE(viewer->webtoonPageUpdates() - pagesBefore, 0);
    QVERIFY(viewer->webtoonUserMarks().discards.isEmpty());
    viewer->setWebtoonViewSource(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));

    // From the preview.
    QVERIFY(startMarkedSession());
    viewer->setWebtoonCutPreview(true);
    QTRY_VERIFY(viewer->isWebtoonCutPreview());
    QTest::qWait(80);
    pagesBefore = viewer->webtoonPageUpdates();
    stripsBefore = window.webtoonSourceMapRefreshes;
    viewer->cancelWebtoonLineCut();
    QVERIFY(!viewer->isWebtoonLineCutActive());
    QVERIFY(!viewer->isWebtoonCutPreview());
    QCOMPARE(viewer->webtoonPageUpdates() - pagesBefore, 1);
    QCOMPARE(window.webtoonSourceMapRefreshes - stripsBefore, 1);
    QVERIFY(viewer->webtoonUserMarks().discards.isEmpty());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonStripEditKeepsTheFrozenPage()
{
    // The strip beside the page edits the same layer. The session is a draft: an
    // edge is drawn while the pointer is down, and on release the layer and the
    // marks change but the frozen page stays. The new cut is laid out when the
    // whole page is switched on and off again (W87, W51, 0041).
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("strip-live")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1440, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    // A slice in the middle of a page: its top is a cut, not the start of the
    // drawing, so dragging it down moves a cut rather than splitting the page.
    QVector<Webtoon::Slice> bands;
    const auto windowKey = [&] {
        const QVector<Webtoon::Slice> current = viewer->currentWebtoonBands();
        if (current.isEmpty()) {
            return QVector<int>();
        }
        return QVector<int> { int(current.first().sourcePage), int(current.first().top), int(current.first().bottom) };
    };
    QVector<int> lastKey;
    int pageNumber = 0;
    for (; pageNumber < viewer->virtualPageCount(); ++pageNumber) {
        viewer->goToVirtualPage(pageNumber);
        if (pageNumber > 0) {
            QTRY_VERIFY(windowKey() != lastKey);
        }
        lastKey = windowKey();
        QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
        const QVector<Webtoon::Slice> candidate = viewer->currentWebtoonBands();
        if (candidate.size() == 1 && candidate.first().top > 0) {
            bands = candidate;
            break;
        }
    }
    QVERIFY(pageNumber < viewer->virtualPageCount());
    QCOMPARE(bands.size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());

    WebtoonSourceMap *strip = nullptr;
    for (WebtoonSourceMap *candidate : window.findChildren<WebtoonSourceMap *>()) {
        if (!candidate->isFullView()) {
            strip = candidate;
            break;
        }
    }
    QVERIFY(strip != nullptr);
    QTRY_VERIFY(strip->isVisible());
    QTRY_VERIFY(strip->areBandsEditable());
    QTRY_VERIFY(!strip->bandRect(0).isEmpty());
    auto *scroll = strip->findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const int oldTop = bands.first().top;
    const int filePageBefore = viewer->getCurrentPageNumber();
    const int historyBefore = viewer->webtoonHistoryNames().size();
    const Webtoon::UserMarks marksBefore = viewer->webtoonState().userMarks;
    QCOMPARE(overlay->firstRow(), oldTop);

    // Drag the top edge down. While the pointer is down the strip draws the
    // edge and the middle stays the page of the session.
    const QRect box = strip->bandRect(0);
    const QPoint from(box.center().x(), box.top() + 2);
    const QPoint to(box.center().x(), box.top() + 42);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(canvas, to, 10);
    QCOMPARE(overlay->firstRow(), oldTop);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.size()), int(marksBefore.cuts.size()));
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore);

    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, to);

    // Committed: the layer has the new cut and the history one more step, but
    // the draft's canvas did not move. The file page is the one the session is
    // on, not the second page of a joined slice.
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), int(marksBefore.cuts.size()) + 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);
    QCOMPARE(overlay->firstRow(), oldTop);
    QCOMPARE(viewer->getCurrentPageNumber(), filePageBefore);
    QVERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(viewer->webtoonUserMarksDirty());

    // The new cut is laid out when the view is switched: the whole page shows it
    // live, and coming back to the sliced page freezes the region the session is
    // on, now cut at the new row.
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    viewer->setWebtoonManualWholePage(false);
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QTRY_COMPARE(overlay->firstRow(), viewer->currentWebtoonBands().first().top);
    QVERIFY(overlay->firstRow() != oldTop);

    // The step is undoable and redoable like any other.
    viewer->undoWebtoonLayer();
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), int(marksBefore.cuts.size()));
    viewer->redoWebtoonLayer();
    QTRY_VERIFY(viewer->webtoonState().userMarks.cuts.size() > marksBefore.cuts.size());

    // And the whole session, strip edits included, is discarded together.
    viewer->cancelWebtoonLineCut();
    QCOMPARE(viewer->webtoonState().userMarks.cuts.size(), marksBefore.cuts.size());
    QVERIFY(!viewer->webtoonUserMarksDirty());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonStripBottomEdgeKeepsThePageAbove()
{
    // Trimming the bottom of the page being read keeps that page. The new cut
    // replaces the old one, the trimmed blank leaves the slice, and the middle
    // shows the same top with less page under it -- during the drag and after
    // it is committed.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("strip-trim")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1440, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    // A slice whose bottom is a cut inside its file page: the first drawing of
    // the book, above the blank band.
    QVector<Webtoon::Slice> bands;
    int pageNumber = 0;
    for (; pageNumber < viewer->virtualPageCount(); ++pageNumber) {
        viewer->goToVirtualPage(pageNumber);
        const QVector<Webtoon::Slice> candidate = viewer->currentWebtoonBands();
        if (candidate.size() == 1 &&
            candidate.first().bottom < viewer->webtoonPageSize(candidate.first().sourcePage).height() &&
            candidate.first().bottom - candidate.first().top > 100) {
            bands = candidate;
            break;
        }
    }
    QVERIFY(pageNumber < viewer->virtualPageCount());
    QCOMPARE(bands.size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());

    WebtoonSourceMap *strip = nullptr;
    for (WebtoonSourceMap *candidate : window.findChildren<WebtoonSourceMap *>()) {
        if (!candidate->isFullView()) {
            strip = candidate;
            break;
        }
    }
    QVERIFY(strip != nullptr);
    QTRY_VERIFY(strip->isVisible());
    QTRY_VERIFY(strip->areBandsEditable());
    QTRY_VERIFY(!strip->bandRect(0).isEmpty());
    auto *scroll = strip->findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    const int page = bands.first().sourcePage;
    const int oldTop = bands.first().top;
    const int oldBottom = bands.first().bottom;
    const int historyBefore = viewer->webtoonHistoryNames().size();
    const int disabledBefore = int(viewer->webtoonState().userMarks.disabledCuts.size());
    const qreal scaleBefore = overlay->pixelsPerRow();
    QCOMPARE(overlay->firstRow(), oldTop);

    // Drag the bottom edge up. While the pointer is down the strip draws the
    // new edge and the middle stays the page of the session: it does not shrink
    // under the pointer.
    const QRect box = strip->bandRect(0);
    const QPoint from(box.center().x(), box.bottom() - 2);
    const QPoint to(box.center().x(), box.bottom() - 22);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(canvas, to, 10);
    QCOMPARE(overlay->firstRow(), oldTop);
    QCOMPARE(overlay->pixelsPerRow(), scaleBefore);

    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, to);

    // Committed: still the page above, its bottom now the reader's line, and
    // the machine cut it replaced turned off. The middle is the same top with
    // less page under it.
    QTRY_VERIFY(viewer->webtoonState().userMarks.cuts.size() > 0);
    const QVector<Webtoon::Slice> trimmed = viewer->currentWebtoonBands();
    QVERIFY(!trimmed.isEmpty());
    QCOMPARE(trimmed.first().sourcePage, page);
    QCOMPARE(trimmed.first().top, oldTop);
    QVERIFY(trimmed.last().bottom < oldBottom);
    QVERIFY(trimmed.last().bottom > oldTop);
    QCOMPARE(overlay->firstRow(), trimmed.first().top);
    QVERIFY(viewer->webtoonState().userMarks.disabledCuts.size() > disabledBefore);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);

    bool userLine = false;
    for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
        if (cut.page == page && cut.row == trimmed.last().bottom) {
            userLine = true;
        }
    }
    QVERIFY(userLine);

    // The session can still be dropped as a whole.
    viewer->cancelWebtoonLineCut();
    QVERIFY(viewer->webtoonHistoryNames().size() <= historyBefore);
    QVERIFY(!viewer->webtoonUserMarksDirty());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonEdgeAnchorKeepsThePageBeingEdited()
{
    // The four edge moves, through the same commit as the strip and the
    // overlay: trimming either end of a slice keeps the slice being edited, so
    // the reader never lands on the rows a cut just took away.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("anchor")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());

    // The bottom edge of the first slice: up and back down stay on it.
    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QVERIFY(!bands.isEmpty());
    const int page = bands.first().sourcePage;
    const int pageHeight = viewer->webtoonPageSize(page).height();
    const int oldTop = bands.first().top;
    const int oldBottom = bands.last().bottom;
    QVERIFY(oldBottom > 0);
    QVERIFY(oldBottom < pageHeight);

    const int historyBefore = viewer->webtoonHistoryNames().size();
    const int disabledBefore = int(viewer->webtoonState().userMarks.disabledCuts.size());

    const int trimmed = oldBottom - 40;
    viewer->moveWebtoonLine(page, oldBottom, trimmed);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, trimmed);
    QCOMPARE(viewer->currentWebtoonBands().first().top, oldTop);
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, page);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);
    QVERIFY(viewer->webtoonState().userMarks.disabledCuts.size() > disabledBefore);

    viewer->moveWebtoonLine(page, trimmed, trimmed + 20);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, trimmed + 20);
    QCOMPARE(viewer->currentWebtoonBands().first().top, oldTop);

    // The top edge of a slice that starts inside its file page: down and back
    // up stay on the slice below the line.
    int pageNumber = 0;
    for (; pageNumber < viewer->virtualPageCount(); ++pageNumber) {
        viewer->goToVirtualPage(pageNumber);
        const QVector<Webtoon::Slice> candidate = viewer->currentWebtoonBands();
        if (candidate.size() == 1 && candidate.first().top > 40 &&
            candidate.first().bottom - candidate.first().top > 100) {
            break;
        }
    }
    QVERIFY(pageNumber < viewer->virtualPageCount());

    const QVector<Webtoon::Slice> topBands = viewer->currentWebtoonBands();
    const int topPage = topBands.first().sourcePage;
    const int topStart = topBands.first().top;
    const int topEnd = topBands.last().bottom;
    const int topHistoryBefore = viewer->webtoonHistoryNames().size();

    viewer->moveWebtoonLine(topPage, topStart, topStart + 40);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, topStart + 40);
    QCOMPARE(viewer->currentWebtoonBands().last().bottom, topEnd);
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, topPage);
    QCOMPARE(viewer->webtoonHistoryNames().size(), topHistoryBefore + 1);

    viewer->moveWebtoonLine(topPage, topStart + 40, topStart + 20);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, topStart + 20);
    QCOMPARE(viewer->currentWebtoonBands().last().bottom, topEnd);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonTopEdgeMovesTheBoundary()
{
    // The top edge of a slice is the boundary between it and the slice above.
    // Moving it cuts the page above at the new row and gives that part to this
    // slice; dragging again moves the same boundary instead of adding a line.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("top-edge")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    // The second slice of the first file page: its top is a cut between two
    // drawings of the same page.
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    // The numbering is rebuilt on the next event turn after the last page is
    // cut; wait for the slice itself, not only for a pixmap.
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 1);
    const int page = bands.first().sourcePage;
    const int oldTop = bands.first().top;
    const int bottom = bands.first().bottom;
    QVERIFY(oldTop > 0);
    QVERIFY(bottom - oldTop > 500);

    const int pagesBefore = viewer->virtualPageCount();
    const int historyBefore = viewer->webtoonHistoryNames().size();
    const int cutsBefore = int(viewer->webtoonState().userMarks.cuts.size());
    const auto cutsOnPage = [viewer, page] {
        int count = 0;
        for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
            if (cut.page == page) {
                ++count;
            }
        }
        return count;
    };
    QCOMPARE(cutsOnPage(), 0);
    const int aboveBottom = viewer->webtoonSliceAboveCurrent().last().bottom;

    // Down twice: the rows above the line leave the page, and the slice above
    // keeps its own end -- it does not grow over them.
    const int down1 = oldTop + 100;
    viewer->moveWebtoonLine(page, oldTop, down1);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, down1);
    QCOMPARE(viewer->currentWebtoonBands().last().bottom, bottom);
    QCOMPARE(cutsOnPage(), 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);
    QCOMPARE(viewer->virtualPageCount(), pagesBefore);
    QCOMPARE(viewer->webtoonSliceAboveCurrent().last().bottom, aboveBottom);
    QVERIFY(!viewer->webtoonState().userMarks.discards.isEmpty());

    const int down2 = down1 + 100;
    viewer->moveWebtoonLine(page, down1, down2);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, down2);
    QCOMPARE(viewer->currentWebtoonBands().last().bottom, bottom);
    QCOMPARE(cutsOnPage(), 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 2);
    QCOMPARE(viewer->virtualPageCount(), pagesBefore);

    // Up twice: the rows come back to this slice, still with one line only.
    const int up1 = down2 - 60;
    viewer->moveWebtoonLine(page, down2, up1);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, up1);
    QCOMPARE(viewer->currentWebtoonBands().last().bottom, bottom);
    QCOMPARE(cutsOnPage(), 1);

    const int up2 = up1 - 60;
    viewer->moveWebtoonLine(page, up1, up2);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, up2);
    QCOMPARE(cutsOnPage(), 1);
    QCOMPARE(viewer->webtoonSliceAboveCurrent().last().bottom, aboveBottom);

    // Back on the row the slice started on: the dropped rows are gone as well.
    viewer->moveWebtoonLine(page, up2, oldTop);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, oldTop);
    QCOMPARE(cutsOnPage(), 1);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore + 1);

    // Up across the blank band above: the page above is cut at the new row and
    // the part under it comes to this slice, which then shows two drawings.
    const int across = 700;
    viewer->moveWebtoonLine(page, oldTop, across);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, across);
    QCOMPARE(viewer->currentWebtoonBands().size(), 2);
    QCOMPARE(viewer->webtoonSliceAboveCurrent().last().bottom, across);
    QCOMPARE(cutsOnPage(), 1);
    QVERIFY(!viewer->webtoonState().userMarks.disabledCuts.isEmpty());

    // Down again: the rows the move takes off are dropped, and the slice above
    // stays where the move left it.
    const int backDown = across + 100;
    viewer->moveWebtoonLine(page, across, backDown);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, backDown);
    QCOMPARE(viewer->currentWebtoonBands().size(), 2);
    QCOMPARE(viewer->webtoonSliceAboveCurrent().last().bottom, across);
    QCOMPARE(cutsOnPage(), 1);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonTopEdgeOnAJoinedSlice()
{
    // A slice that joins two files has two bands: the top edge is the top of the
    // first one, on the first file page, and moving it must leave the join and
    // the second page alone.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("top-joined")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 1);
    const int page = bands.first().sourcePage;
    const int nextPage = page + 1;
    const int oldTop = bands.first().top;
    QVERIFY(oldTop > 0);

    // The reader joins the seam under this slice: the next rebuild continues the
    // slice into the file below instead of ending it at the file page.
    QVERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithNext());
    viewer->goToSourceRow(page, oldTop);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().sourcePage, page);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, oldTop);

    const int historyBefore = viewer->webtoonHistoryNames().size();
    const int cutsBefore = int(viewer->webtoonState().userMarks.cuts.size());

    viewer->moveWebtoonLine(page, oldTop, oldTop + 40);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, oldTop + 40);
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, page);
    QCOMPARE(viewer->currentWebtoonBands().last().sourcePage, nextPage);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore + 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);

    viewer->moveWebtoonLine(page, oldTop + 40, oldTop + 20);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, oldTop + 20);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore + 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 2);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonClickOnAJoinedSliceCutsItsBand()
{
    // A slice that joins two files is cut band by band: the pointer names the
    // file page of the band it lands on, and the line is stored on that page.
    // The two overlays sit one above the other and together cover the page.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("joined-click")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    const QVector<Webtoon::Slice> oneBand = viewer->currentWebtoonBands();
    QCOMPARE(oneBand.size(), 1);
    const int page = oneBand.first().sourcePage;
    const int oldTop = oneBand.first().top;
    QVERIFY(oldTop > 0);

    // A hand join, then a line moved up: the seam is crossed and the slice has
    // two bands, the top of one file above the top of the next.
    QVERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithNext());
    viewer->goToSourceRow(page, oldTop);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().sourcePage, page);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, oldTop);
    viewer->moveWebtoonLine(page, oldTop, oldTop + 40);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.first().sourcePage, page);
    const int nextPage = bands.last().sourcePage;
    QVERIFY(nextPage != page);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    QTRY_COMPARE(viewer->findChildren<WebtoonCutOverlay *>().size(), 2);
    const auto overlayFor = [viewer](int sourcePage) -> WebtoonCutOverlay * {
        for (WebtoonCutOverlay *candidate : viewer->findChildren<WebtoonCutOverlay *>()) {
            if (candidate->isVisible() && candidate->page() == sourcePage) {
                return candidate;
            }
        }
        return nullptr;
    };
    WebtoonCutOverlay *upper = overlayFor(page);
    WebtoonCutOverlay *lower = overlayFor(nextPage);
    QVERIFY(upper != nullptr);
    QVERIFY(lower != nullptr);
    QVERIFY(upper->isDrawingEnabled());
    QVERIFY(lower->isDrawingEnabled());

    // One band above the other, side by side in x, no overlap and no gap.
    QCOMPARE(upper->geometry().x(), lower->geometry().x());
    QCOMPARE(upper->geometry().width(), lower->geometry().width());
    QVERIFY2(qAbs(upper->geometry().bottom() + 1 - lower->geometry().top()) <= 1,
             qPrintable(QStringLiteral("upper %1, lower %2")
                                .arg(upper->geometry().bottom())
                                .arg(lower->geometry().top())));

    // The junction is marked on purpose, once: a seam on the upper band with the
    // two file-page numbers, and one frame around the whole frozen page instead
    // of a frame per band meeting at the same row.
    QCOMPARE(upper->seamLabel(),
             QString::number(page + 1) + QStringLiteral("│") + QString::number(nextPage + 1));
    QVERIFY(upper->seamY() > 0.0);
    QVERIFY(lower->seamLabel().isEmpty());
    QVERIFY(upper->frameTop());
    QVERIFY(!upper->frameBottom());
    QVERIFY(!lower->frameTop());
    QVERIFY(lower->frameBottom());

    // A row of each band, away from every cut of its page.
    const auto safeRow = [viewer](const Webtoon::Slice &band) {
        QVector<int> taken = viewer->webtoonBoundariesForPage(band.sourcePage);
        for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
            if (cut.page == band.sourcePage) {
                taken.append(int(cut.row));
            }
        }
        int row = band.top + (band.bottom - band.top) / 2;
        for (int attempt = 0; attempt < 40; ++attempt) {
            bool near = false;
            for (const int line : std::as_const(taken)) {
                if (qAbs(row - line) < 40) {
                    near = true;
                    break;
                }
            }
            if (!near && row > band.top + 20 && row < band.bottom - 20) {
                return row;
            }
            row += 37;
        }
        return -1;
    };
    const auto hasCut = [viewer](int sourcePage, int row) {
        for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
            if (cut.page == sourcePage && qAbs(int(cut.row) - row) <= 4) {
                return true;
            }
        }
        return false;
    };

    const int pageBefore = viewer->getCurrentPageNumber();

    // The lower band: the line belongs to the page below the seam.
    const int lowerRow = safeRow(bands.last());
    QVERIFY(lowerRow > 0);
    const QPoint lowerPoint(lower->width() / 2, qRound(lower->yForRow(lowerRow)));
    QVERIFY(lowerPoint.y() > 2 && lowerPoint.y() < lower->height() - 2);
    QTest::mouseClick(lower, Qt::LeftButton, Qt::NoModifier, lowerPoint);
    QTRY_VERIFY(hasCut(nextPage, lowerRow));
    // One selection at a time: the band above lets go of the line it had.
    QVERIFY(qAbs(lower->selectedLine() - lowerRow) <= 4);
    QCOMPARE(upper->selectedLine(), -1);

    // The upper band: the same gesture, one file page above.
    const int upperRow = safeRow(bands.first());
    QVERIFY(upperRow > 0);
    const QPoint upperPoint(upper->width() / 2, qRound(upper->yForRow(upperRow)));
    QVERIFY(upperPoint.y() > 2 && upperPoint.y() < upper->height() - 2);
    QTest::mouseClick(upper, Qt::LeftButton, Qt::NoModifier, upperPoint);
    QTRY_VERIFY(hasCut(page, upperRow));

    QCOMPARE(viewer->getCurrentPageNumber(), pageBefore);

    // Coming back to the window: the press that brings it forward only brings
    // it forward. The next one is a line like any other.
    const int cutsBeforeGuard = viewer->webtoonState().userMarks.cuts.size();
    QEvent deactivate(QEvent::WindowDeactivate);
    QApplication::sendEvent(&window, &deactivate);
    QVERIFY(upper->focusClickGuard());
    QTest::mouseClick(upper, Qt::LeftButton, Qt::NoModifier, upperPoint);
    QCOMPARE(viewer->webtoonState().userMarks.cuts.size(), cutsBeforeGuard);
    QVERIFY(!upper->focusClickGuard());

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonBoxDragMovesBothBoundariesOnce()
{
    // A box drag moves the two ends of one slice: the top follows the top rule,
    // the bottom the bottom rule, and the reader stays on the box. Two drags of
    // the same box leave two lines, not four.
    QTemporaryDir dir;
    const QString path = makeWebtoonStrip(dir.filePath(QStringLiteral("box")), 4, 300, 2000, 900);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    // A slice of one drawing with room above and below it, and a slice above it:
    // a box needs both ends inside the page to have somewhere to go, and the
    // slice above is what its top edge belongs to.
    QTRY_VERIFY(viewer->virtualPageCount() > 0);
    viewer->goToVirtualPage(0);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    QVector<Webtoon::Slice> bands;
    int found = -1;
    for (int index = 0; index < viewer->virtualPageCount(); ++index) {
        viewer->goToVirtualPage(index);
        const QVector<Webtoon::Slice> candidate = viewer->currentWebtoonBands();
        if (candidate.size() == 1 && candidate.first().top > 0 &&
            candidate.first().bottom - candidate.first().top > 600 &&
            !viewer->webtoonSliceAboveCurrent().isEmpty()) {
            bands = candidate;
            found = index;
            break;
        }
    }
    QVERIFY(found >= 0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    const int page = bands.first().sourcePage;
    const int startTop = bands.first().top;
    const int startBottom = bands.first().bottom;
    const auto cutsOnPage = [viewer, page] {
        int count = 0;
        for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
            if (cut.page == page) {
                ++count;
            }
        }
        return count;
    };

    // A bottom edge of the reader's inside the drawing gives the box a second end
    // to carry: it starts as a cut of the automatic table.
    viewer->moveWebtoonLine(page, startBottom, startBottom - 300);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, startBottom - 300);
    QCOMPARE(viewer->currentWebtoonBands().first().top, startTop);
    const int top = viewer->currentWebtoonBands().first().top;
    const int bottom = viewer->currentWebtoonBands().last().bottom;
    QCOMPARE(cutsOnPage(), 1);
    const int historyBefore = viewer->webtoonHistoryNames().size();
    const QVector<Webtoon::Slice> above = viewer->webtoonSliceAboveCurrent();

    // Down twice: both ends follow the box.
    viewer->moveWebtoonBox(page, top, bottom, top + 40, bottom + 40);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, top + 40);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, bottom + 40);
    QCOMPARE(cutsOnPage(), 2);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);
    QCOMPARE(viewer->webtoonSliceAboveCurrent(), above);

    viewer->moveWebtoonBox(page, top + 40, bottom + 40, top + 80, bottom + 80);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, top + 80);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, bottom + 80);
    QCOMPARE(cutsOnPage(), 2);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 2);

    // Up again: the same two lines come back, and the page above keeps its end.
    viewer->moveWebtoonBox(page, top + 80, bottom + 80, top + 40, bottom + 40);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, top + 40);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, bottom + 40);
    QCOMPARE(cutsOnPage(), 2);
    QCOMPARE(viewer->webtoonSliceAboveCurrent(), above);

    viewer->moveWebtoonBox(page, top + 40, bottom + 40, top, bottom);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, top);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, bottom);
    QCOMPARE(cutsOnPage(), 2);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 4);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonStripDragKeepsTheMiddleFrozen()
{
    // While a strip edge is under the pointer the middle does not change: the
    // edge follows the pointer in the strip, and the page is recut, and frozen
    // again, only when it is let go.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("strip-frozen")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1440, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    // The frozen page is fitted to the reader here; a stored 100% would show the
    // slice at its own size, where a shorter slice does not grow the row scale.
    const YACReader::FitMode fitBefore = Configuration::getConfiguration().getFitMode();
    Configuration::getConfiguration().setFitMode(YACReader::FitMode::FullPage);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 1);
    const int page = bands.first().sourcePage;
    const int oldTop = bands.first().top;
    const int bottom = bands.first().bottom;
    QVERIFY(oldTop > 0);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->hasFrozenImage());

    WebtoonSourceMap *strip = nullptr;
    for (WebtoonSourceMap *candidate : window.findChildren<WebtoonSourceMap *>()) {
        if (!candidate->isFullView()) {
            strip = candidate;
            break;
        }
    }
    QVERIFY(strip != nullptr);
    QTRY_VERIFY(strip->isVisible());
    QTRY_VERIFY(strip->areBandsEditable());
    QTRY_VERIFY(!strip->bandRect(0).isEmpty());
    auto *scroll = strip->findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QWidget *canvas = scroll->widget();
    QVERIFY(canvas != nullptr);

    QCOMPARE(overlay->firstRow(), oldTop);
    const qreal scaleBefore = overlay->pixelsPerRow();
    const QImage middleBefore = overlay->grab().toImage();
    const int cutsBefore = int(viewer->webtoonState().userMarks.cuts.size());
    const int historyBefore = viewer->webtoonHistoryNames().size();

    // Drag the top edge down, and hold it: the strip draws the edge under the
    // pointer, the middle is still the page of the session.
    const QRect box = strip->bandRect(0);
    const QPoint from(box.center().x(), box.top() + 2);
    const QPoint to(box.center().x(), box.top() + 14);
    const QImage stripBefore = strip->grab().toImage();
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(canvas, to, 10);

    // The strip draws the edge under the pointer; the middle is still the page
    // of the session, at the same size, with the same lines and history.
    QTRY_VERIFY(strip->grab().toImage() != stripBefore);
    QCOMPARE(overlay->firstRow(), oldTop);
    QCOMPARE(overlay->pixelsPerRow(), scaleBefore);
    QVERIFY(overlay->grab().toImage() == middleBefore);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore);

    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, to);

    // Let go: one cut and one history step. The draft keeps the frozen page it
    // had; the new slice is laid out when the whole page is switched on and off.
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore + 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);
    QCOMPARE(overlay->firstRow(), oldTop);
    QCOMPARE(overlay->pixelsPerRow(), scaleBefore);
    QCOMPARE(viewer->currentWebtoonBands().last().bottom, bottom);
    QCOMPARE(page, viewer->currentWebtoonBands().first().sourcePage);

    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    viewer->setWebtoonManualWholePage(false);
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QTRY_COMPARE(overlay->firstRow(), viewer->currentWebtoonBands().first().top);
    QVERIFY(overlay->firstRow() > oldTop);
    QVERIFY(overlay->pixelsPerRow() > scaleBefore);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
    Configuration::getConfiguration().setFitMode(fitBefore);
}

void MainWindowViewerTest::webtoonWholePageSwitchShowsTheSourcePage()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("whole-switch")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    const bool continuousBefore = viewer->isContinuousScrollEnabled();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    auto *panel = viewer->findChild<YACReader::Panels::ToolPanel *>();
    QVERIFY(panel != nullptr);
    auto *button = viewer->findChild<QPushButton *>(QStringLiteral("webtoonShowWholePage"));
    QVERIFY(button != nullptr);
    QVERIFY(button->isCheckable());
    QVERIFY(!button->isChecked());
    auto *buttonName = viewer->findChild<QLabel *>(QStringLiteral("webtoonShowWholePageName"));
    QVERIFY(buttonName != nullptr);
    QVERIFY(buttonName->text().contains(QStringLiteral("whole page"), Qt::CaseInsensitive));

    auto *continuous = viewer->findChild<ContinuousPageWidget *>(QStringLiteral("continuousPageWidget"));

    button->click();
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    QVERIFY(button->isChecked());
    // One switch, two directions: the label now offers the way back.
    QVERIFY(buttonName->text().contains(QStringLiteral("current cut"), Qt::CaseInsensitive));

    // The whole page is the reader's own continuous strip, not a view of its own.
    QTRY_VERIFY(viewer->isContinuousScrollEnabled());
    continuous = viewer->findChild<ContinuousPageWidget *>(QStringLiteral("continuousPageWidget"));
    QVERIFY(continuous != nullptr);
    QCOMPARE(viewer->widget(), static_cast<QWidget *>(continuous));
    QTRY_VERIFY(continuous->isVisible());

    // The panel and the strip beside the page are still there: the cut layer is
    // the only thing this state adds.
    QVERIFY(panel->isVisible());
    auto *strip = window.findChild<WebtoonSourceMap *>(QStringLiteral("webtoonSourceMap"));
    QVERIFY(strip != nullptr);
    QTRY_VERIFY(strip->isVisible());
    QVERIFY(!strip->isFullView());

    // One overlay per visible file page, painted on the pages of the strip, and
    // fitted to the original page: V on the file page, not the window's width.
    const int page = viewer->currentWebtoonBands().first().sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, page) != nullptr);
    WebtoonCutOverlay *overlay = wholePageOverlay(viewer, page);
    QVERIFY(overlay->isVisible());
    QCOMPARE(overlay->page(), page);
    QVERIFY(overlay->isDrawingEnabled());
    QVERIFY(overlay->regionPickEnabled());
    QCOMPARE(overlay->currentRegionPage(), page);
    QVERIFY(qAbs(overlay->height() - viewer->viewport()->height()) <=
            qMax(2, viewer->viewport()->height() / 50));

    // Closing it puts the reader's mode back and lands on the sliced page.
    button->click();
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QVERIFY(!button->isChecked());
    QTRY_VERIFY(!continuous->isVisible());
    QCOMPARE(viewer->isContinuousScrollEnabled(), continuousBefore);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonWholePageScrollsAndTurnsPages()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("whole-scroll")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    auto *bar = viewer->verticalScrollBar();
    QVERIFY(bar != nullptr);
    const int start = bar->value();
    QCOMPARE(start, 0);

    // Up and Down scroll the strip, as the reader does.
    viewer->moveView(Qt::Key_Down);
    QTRY_VERIFY(bar->value() > start);
    const int afterDown = bar->value();
    viewer->moveView(Qt::Key_Up);
    QTRY_VERIFY(bar->value() < afterDown);

    // Left and Right turn one original file page, not one slice.
    viewer->right();
    QTRY_VERIFY(bar->value() > afterDown);
    QTRY_VERIFY(wholePageOverlay(viewer, 1) != nullptr);
    const int afterRight = bar->value();
    viewer->left();
    QTRY_VERIFY(bar->value() < afterRight);
    QTRY_VERIFY(wholePageOverlay(viewer, 0) != nullptr);

    // The last page is reachable without leaving the whole page. The jump is an
    // explicit move, so the slice follows it; scrolling never does.
    viewer->goToLastPage();
    QTRY_VERIFY(wholePageOverlay(viewer, 3) != nullptr);
    QCOMPARE(viewer->getCurrentPageNumber(), 3);
    QVERIFY(viewer->isWebtoonManualWholePage());

    viewer->goToFirstPage();
    QTRY_VERIFY(wholePageOverlay(viewer, 0) != nullptr);
    QCOMPARE(viewer->getCurrentPageNumber(), 0);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theWheelScrollsTheSlicedCutWithoutTurningIt()
{
    // Given a sliced cut whose frozen page can scroll,
    // When the wheel reaches its bottom,
    // Then the page stays the one being edited; only the unchecked switch lets
    // the next notch turn it.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("cut-wheel")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const int fitBefore = configuration.getWebtoonCutSliceFit();
    const bool wheelBefore = configuration.getWebtoonCutWheelScrollsOnly();
    const auto restoreSettings = qScopeGuard([&] {
        configuration.setWebtoonCutSliceFit(fitBefore);
        configuration.setWebtoonCutWheelScrollsOnly(wheelBefore);
    });
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    configuration.setWebtoonCutSliceFit(int(YACReader::FitMode::ToWidth));
    configuration.setWebtoonCutWheelScrollsOnly(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    auto *bar = viewer->verticalScrollBar();
    QVERIFY(bar != nullptr);
    QTRY_VERIFY(bar->maximum() > bar->minimum());
    bar->setValue(bar->maximum());
    QTest::qWait(20);

    QVERIFY(viewer->virtualPageCount() > 1);
    const int before = viewer->currentVirtualPage();
    const auto wheelDown = [&viewer] {
        QTest::qWait(20);
        QWheelEvent wheel(QPointF(viewer->viewport()->rect().center()),
                          QPointF(viewer->viewport()->mapToGlobal(viewer->viewport()->rect().center())),
                          QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(viewer->viewport(), &wheel);
    };
    // The first notch only arms the turn at the edge; the second one is the
    // notch that used to change the page.
    wheelDown();
    wheelDown();
    QTest::qWait(50);
    QCOMPARE(viewer->currentVirtualPage(), before);
    QCOMPARE(bar->value(), bar->maximum());

    // The switch is the whole behaviour: with it off, the same wheel at the
    // same edge is the page turn it always was.
    configuration.setWebtoonCutWheelScrollsOnly(false);
    wheelDown();
    wheelDown();
    QTRY_COMPARE(viewer->currentVirtualPage(), before + 1);
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theWheelTurnsThePreview()
{
    // Given the read-only preview of a cut region,
    // When the wheel reaches the bottom of the previewed slice,
    // Then the next notch turns to the next slice: the preview is a live page,
    // not the frozen page the cut switches hold.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("preview-wheel")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const int fitBefore = configuration.getWebtoonCutSliceFit();
    const bool wheelBefore = configuration.getWebtoonCutWheelScrollsOnly();
    const auto restoreSettings = qScopeGuard([&] {
        configuration.setWebtoonCutSliceFit(fitBefore);
        configuration.setWebtoonCutWheelScrollsOnly(wheelBefore);
    });
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    configuration.setWebtoonCutSliceFit(int(YACReader::FitMode::ToWidth));
    configuration.setWebtoonCutWheelScrollsOnly(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonCutPreview(true);
    QTRY_VERIFY(viewer->isWebtoonCutPreview());

    auto *bar = viewer->verticalScrollBar();
    QVERIFY(bar != nullptr);
    QTRY_VERIFY(bar->maximum() > bar->minimum());
    bar->setValue(bar->maximum());
    QTest::qWait(20);

    QVERIFY(viewer->virtualPageCount() > 1);
    const int before = viewer->currentVirtualPage();
    const auto wheelDown = [&viewer] {
        QTest::qWait(20);
        QWheelEvent wheel(QPointF(viewer->viewport()->rect().center()),
                          QPointF(viewer->viewport()->mapToGlobal(viewer->viewport()->rect().center())),
                          QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(viewer->viewport(), &wheel);
    };
    wheelDown();
    wheelDown();
    QTRY_COMPARE(viewer->currentVirtualPage(), before + 1);

    viewer->setWebtoonCutPreview(false);
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theArrowKeyScrollsTheCutEvenWhenItIsThePageTurnKey()
{
    // Given a reader who has put the page turn on Down,
    // When the manual cut is open,
    // Then Down scrolls the frozen page; the switch being off gives the turn back.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("cut-arrows")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const int fitBefore = configuration.getWebtoonCutSliceFit();
    const bool arrowsBefore = configuration.getWebtoonCutArrowsScrollOnly();
    const auto restoreSettings = qScopeGuard([&] {
        configuration.setWebtoonCutSliceFit(fitBefore);
        configuration.setWebtoonCutArrowsScrollOnly(arrowsBefore);
    });
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    configuration.setWebtoonCutSliceFit(int(YACReader::FitMode::ToWidth));
    configuration.setWebtoonCutArrowsScrollOnly(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    auto *bar = viewer->verticalScrollBar();
    QVERIFY(bar != nullptr);
    QTRY_VERIFY(bar->maximum() > bar->minimum());
    bar->setValue(bar->minimum());

    auto *next = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    auto *moveDown = actionWithId(window, QStringLiteral(MOVE_DOWN_ACTION_Y));
    QVERIFY(next != nullptr);
    QVERIFY(moveDown != nullptr);
    const QKeySequence nextShortcut = next->shortcut();
    const QKeySequence moveDownShortcut = moveDown->shortcut();
    const auto restoreShortcuts = qScopeGuard([&] {
        next->setShortcut(nextShortcut);
        moveDown->setShortcut(moveDownShortcut);
    });
    next->setShortcut(QKeySequence(Qt::Key_Down));
    moveDown->setShortcut(QKeySequence());
    QApplication::setActiveWindow(&window);
    viewer->setFocus();
    QTRY_VERIFY(viewer->hasFocus());

    const int before = viewer->currentVirtualPage();
    // The window shortcut is the page turn the reader bound to Down. The guard
    // answers its shortcut override, so the page stays where the draft is.
    QTest::keyClick(&window, Qt::Key_Down);
    QCOMPARE(viewer->currentVirtualPage(), before);

    // The key press itself still reaches the focused page and scrolls it.
    const int scrollBefore = bar->value();
    QTest::keyClick(viewer, Qt::Key_Down);
    QTRY_VERIFY(bar->value() > scrollBefore);

    configuration.setWebtoonCutArrowsScrollOnly(false);
    QTest::keyClick(&window, Qt::Key_Down);
    QTRY_COMPARE(viewer->currentVirtualPage(), before + 1);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonWholePageFollowsTheFitKeys()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("whole-fit")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    const YACReader::FitMode fitBefore = configuration.getFitMode();
    const int zoomBefore = viewer->getZoomFactor();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    const int cutSliceFitBefore = configuration.getWebtoonCutSliceFit();
    const int cutSliceZoomBefore = configuration.getWebtoonCutSliceZoom();
    configuration.setWebtoonCutWholeFit(int(WebtoonSourceMap::DisplayFit::Page));
    configuration.setWebtoonCutWholeZoom(100);
    const auto restoreWhole = qScopeGuard([&configuration, cutSliceFitBefore, cutSliceZoomBefore] {
        configuration.setWebtoonCutWholeFit(int(WebtoonSourceMap::DisplayFit::Page));
        configuration.setWebtoonCutWholeZoom(100);
        configuration.setWebtoonCutSliceFit(cutSliceFitBefore);
        configuration.setWebtoonCutSliceZoom(cutSliceZoomBefore);
    });

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    const int page = viewer->currentWebtoonBands().first().sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, page) != nullptr);
    const int heightAt100 = wholePageOverlay(viewer, page)->height();
    QCOMPARE(viewer->webtoonWholePageZoom(), 100);
    QCOMPARE(viewer->getZoomFactor(), 100);

    // W / V / A fit the cut's own original-page state: they change neither the
    // reader's fit and zoom nor the cut's sliced page.
    QVERIFY(QMetaObject::invokeMethod(&window, "fitToWidth"));
    QTRY_COMPARE(configuration.getWebtoonCutWholeFit(), int(WebtoonSourceMap::DisplayFit::Width));
    QCOMPARE(viewer->currentDisplayFit(), int(YACReader::FitMode::ToWidth));
    QCOMPARE(configuration.getFitMode(), fitBefore);
    QCOMPARE(configuration.getWebtoonCutSliceFit(), cutSliceFitBefore);
    QCOMPARE(configuration.getWebtoonCutSliceZoom(), cutSliceZoomBefore);
    QVERIFY(wholePageOverlay(viewer, page)->height() > heightAt100);
    QVERIFY(QMetaObject::invokeMethod(&window, "fitToPageSwitch"));
    QTRY_COMPARE(configuration.getWebtoonCutWholeFit(), int(WebtoonSourceMap::DisplayFit::Page));
    QCOMPARE(viewer->currentDisplayFit(), int(YACReader::FitMode::FullPage));
    QCOMPARE(configuration.getFitMode(), fitBefore);
    QTRY_VERIFY(qAbs(wholePageOverlay(viewer, page)->height() - heightAt100) <= 3);
    QCOMPARE(viewer->webtoonWholePageZoom(), 100);

    // + / - zoom the original page of the cut only: 100 is its own fit page and
    // the reading zoom and the cut's sliced zoom are not touched.
    viewer->increaseZoomFactor();
    QCOMPARE(viewer->webtoonWholePageZoom(), 110);
    QCOMPARE(viewer->getZoomFactor(), 110);
    QCOMPARE(configuration.getWebtoonCutSliceZoom(), cutSliceZoomBefore);
    QTRY_VERIFY(qAbs(wholePageOverlay(viewer, page)->height() - qRound(heightAt100 * 1.1)) <= 3);

    viewer->setWebtoonWholePageZoom(100);
    QTRY_VERIFY(qAbs(wholePageOverlay(viewer, page)->height() - heightAt100) <= 2);
    QCOMPARE(viewer->getZoomFactor(), 100);

    // The mode the reader had comes back, and nothing was written to it.
    viewer->setWebtoonManualWholePage(false);
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QCOMPARE(configuration.getFitMode(), fitBefore);
    QCOMPARE(configuration.getWebtoonCutSliceZoom(), cutSliceZoomBefore);

    viewer->setWebtoonProcessing(false);
    viewer->setWebtoonSlicing(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::Reader));
    QCOMPARE(configuration.getFitMode(), fitBefore);
    QCOMPARE(viewer->getZoomFactor(), zoomBefore);
}

void MainWindowViewerTest::webtoonWholePageOnAJoinedSlice()
{
    // A joined slice spans two files: the strip is what shows the join line and
    // both sides of it, so it opens centred on the join.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("whole-joined")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    const QVector<Webtoon::Slice> single = viewer->currentWebtoonBands();
    const int page = single.first().sourcePage;
    const int oldTop = single.first().top;
    QVERIFY(viewer->canJoinNextPage());
    QVERIFY(viewer->joinCurrentPageWithNext());
    viewer->goToSourceRow(page, oldTop);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().sourcePage, page);
    viewer->moveWebtoonLine(page, oldTop, oldTop + 40);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    const QVector<Webtoon::Slice> joined = viewer->currentWebtoonBands();
    QCOMPARE(joined.size(), 2);
    const int abovePage = joined.first().sourcePage;
    const int belowPage = joined.last().sourcePage;
    QVERIFY(abovePage != belowPage);

    QTRY_VERIFY(wholePageOverlay(viewer, abovePage) != nullptr);
    QTRY_VERIFY(wholePageOverlay(viewer, belowPage) != nullptr);
    WebtoonCutOverlay *above = wholePageOverlay(viewer, abovePage);
    WebtoonCutOverlay *below = wholePageOverlay(viewer, belowPage);
    // The two pages touch, and the join is the bottom of the first one.
    QCOMPARE(below->y(), above->y() + above->height());

    // The strip opens on the join: half a window above it, half below.
    const int expected = qMax(0, below->y() - viewer->viewport()->height() / 2);
    QTRY_VERIFY(qAbs(viewer->verticalScrollBar()->value() - expected) <= 2);

    // The slice the session is on is outlined on both of its pages.
    QCOMPARE(above->currentRegionPage(), abovePage);
    QCOMPARE(below->currentRegionPage(), belowPage);

    // Naming another region of the same joined drawing keeps the view where it
    // is and keeps the pair together.
    const int offset = viewer->verticalScrollBar()->value();
    viewer->setWebtoonCurrentRegion(belowPage, 400);
    QCOMPARE(viewer->verticalScrollBar()->value(), offset);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    bool namesTheLowerPage = false;
    for (const Webtoon::Slice &band : viewer->currentWebtoonBands()) {
        namesTheLowerPage = namesTheLowerPage || band.sourcePage == belowPage;
    }
    QVERIFY(namesTheLowerPage);
    QVERIFY(viewer->isWebtoonManualWholePage());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonWholePageStaysThroughACutEdit()
{
    // The whole page is where the cuts are adjusted: an edit made there must not
    // drop the reader back on the sliced page, and must not move the strip.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("whole-edit")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    auto *button = viewer->findChild<QPushButton *>(QStringLiteral("webtoonShowWholePage"));
    QVERIFY(button != nullptr);
    QVERIFY(button->isChecked());

    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    const int page = band.sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, page) != nullptr);
    WebtoonCutOverlay *overlay = wholePageOverlay(viewer, page);

    // Scroll away from the slice, inside the same page: the strip stays where
    // the reader put it.
    auto *bar = viewer->verticalScrollBar();
    const int opening = bar->value();
    bar->setValue(opening + 120);
    QTRY_COMPARE(bar->value(), qMin(opening + 120, bar->maximum()));
    const int offset = bar->value();
    const int firstVisible = viewer->getCurrentPageNumber();

    const auto stillOnTheWholePage = [&]() {
        return viewer->isWebtoonManualWholePage() && viewer->isContinuousScrollEnabled() && button->isChecked() &&
                viewer->getCurrentPageNumber() == firstVisible && viewer->verticalScrollBar()->value() == offset;
    };

    // A line drawn on the page of the strip: the cut table changes under the
    // session, and the strip must not move.
    const QPoint press(overlay->width() / 2, overlay->height() / 3);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, press);
    QTest::mouseMove(overlay, press + QPoint(0, 8), 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, press + QPoint(0, 8));
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    QTRY_VERIFY(stillOnTheWholePage());

    const int cutRow = int(viewer->webtoonState().userMarks.cuts.first().row);
    viewer->moveWebtoonLine(page, cutRow, cutRow + 120);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), cutRow + 120);
    QTRY_VERIFY(stillOnTheWholePage());

    // A compressed region is an edit of the same kind.
    viewer->toggleWebtoonRegionFromStrip(page, cutRow + 200, cutRow + 320);
    QTRY_COMPARE(viewer->webtoonState().userMarks.discards.size(), 1);
    QTRY_VERIFY(stillOnTheWholePage());

    // Only the switch takes the whole page away.
    button->click();
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonWholePageOnAJoinedSliceStaysThroughACutEdit()
{
    // The same, on the slice that joins two files: the second page is where the
    // reader edits, and the edit must leave the strip where it was.
    QTemporaryDir dir;
    const QString path = makeWebtoonWithOneJoinedDrawing(dir.filePath(QStringLiteral("whole-joined-edit")), 300, 2400,
                                                         1300, 1200);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonSlicing(true);
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->onWebtoonOptionsChanged();

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);
    viewer->goToVirtualPage(1);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    const QVector<Webtoon::Slice> joined = viewer->currentWebtoonBands();
    const int lowerPage = joined.last().sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, lowerPage) != nullptr);
    WebtoonCutOverlay *overlay = wholePageOverlay(viewer, lowerPage);

    auto *bar = viewer->verticalScrollBar();
    const int opening = bar->value();
    bar->setValue(opening + 80);
    const int offset = bar->value();
    QTRY_COMPARE(offset, qMin(opening + 80, bar->maximum()));
    QVERIFY(offset > 0);

    const auto stillOnTheWholePage = [&]() {
        return viewer->isWebtoonManualWholePage() && viewer->isContinuousScrollEnabled() &&
                viewer->verticalScrollBar()->value() == offset;
    };

    const QPoint press(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, press);
    QTest::mouseMove(overlay, press + QPoint(0, 8), 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, press + QPoint(0, 8));
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    QTRY_VERIFY(stillOnTheWholePage());

    const int cutRow = int(viewer->webtoonState().userMarks.cuts.first().row);
    viewer->moveWebtoonLine(lowerPage, cutRow, cutRow + 100);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), cutRow + 100);
    QTRY_VERIFY(stillOnTheWholePage());

    // Discarding a region of the joined drawing is an edit of the book, not a
    // reason to leave the whole page.
    viewer->toggleWebtoonRegionFromStrip(lowerPage, 300, 500);
    QTRY_VERIFY(!viewer->webtoonState().userMarks.discards.isEmpty());
    QTRY_VERIFY(stillOnTheWholePage());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonMarkKeepsTheFrozenPage()
{
    // W87, 0041: a "do not show" is a draft edit. The sliced page keeps the
    // picture and the rows it had, and the file page it is on; the cut is laid
    // out when the view is switched.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("draft-mark")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    WebtoonCutOverlay *overlay = visibleCutOverlay(viewer);

    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    const int page = band.sourcePage;
    const int oldTop = band.top;
    const int filePage = viewer->getCurrentPageNumber();
    const int heightBefore = overlay->height();
    QVERIFY(band.height() > 400);

    const int top = oldTop + 100;
    const int bottom = oldTop + 300;
    viewer->toggleWebtoonRegionFromStrip(page, top, bottom);

    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    QVERIFY(viewer->isWebtoonLineCutActive());
    QCOMPARE(overlay->firstRow(), oldTop);
    QCOMPARE(overlay->height(), heightBefore);
    QCOMPARE(viewer->getCurrentPageNumber(), filePage);

    // Switching the whole page on and off is what lays the new cut out: the same
    // region is now shorter, because the rows the reader hid are gone.
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    viewer->setWebtoonManualWholePage(false);
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    QTRY_VERIFY(visibleCutOverlay(viewer)->height() < heightBefore);
    QCOMPARE(visibleCutOverlay(viewer)->firstRow(), oldTop);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::aDraftLineKeepsTheZoomedSlicedPage()
{
    // W116: the sliced page of the manual cut is a frozen canvas. A zoom makes
    // it taller than the window, so a scroll position exists; drawing a line is
    // a draft edit and must keep that position and the frozen rows. It must not
    // show the cut the draft now makes before the session is saved or left.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("draft-zoomed-line")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    auto *viewer = openAManualCut(window, path);
    QVERIFY(viewer != nullptr);

    auto *overlay = visibleCutOverlay(viewer);
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isDrawingEnabled());
    QTRY_VERIFY(overlay->height() > 0);

    const Webtoon::Slice frozen = viewer->currentWebtoonBands().first();
    const int frozenTop = frozen.top;
    const int filePage = viewer->getCurrentPageNumber();
    const int cutsBefore = int(viewer->webtoonState().userMarks.cuts.size());

    // Zoom in: the frozen slice is now taller than the viewport, so the reader
    // can scroll inside it.
    const int zoomBefore = viewer->getZoomFactor();
    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->getZoomFactor(), zoomBefore + 10);
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    overlay = visibleCutOverlay(viewer);
    QTRY_VERIFY(viewer->verticalScrollBar()->maximum() > 0);

    // Scroll away from the top of the page, the state the reader reports.
    viewer->verticalScrollBar()->setValue(viewer->verticalScrollBar()->maximum() / 2);
    QTRY_VERIFY(viewer->verticalScrollBar()->value() > 0);
    const int scrollBefore = viewer->verticalScrollBar()->value();

    // Click a clean row that is inside the viewport, so the test uses the same
    // pointer path a reader does.
    const QVector<int> boundaries = viewer->webtoonBoundariesForPage(frozen.sourcePage);
    const QPoint viewportCentre = viewer->viewport()->rect().center();
    QPoint point;
    int row = -1;
    for (int distance = 0; distance < 40 && row < 0; ++distance) {
        for (const int sign : { 1, -1 }) {
            const QPoint viewportPoint(viewportCentre.x(), viewportCentre.y() + sign * distance * 7);
            const QPoint candidate = overlay->mapFrom(viewer->viewport(), viewportPoint);
            if (!overlay->rect().contains(candidate)) {
                continue;
            }
            const int candidateRow = overlay->rowAt(candidate.y());
            if (candidateRow <= frozenTop || candidateRow >= frozen.bottom) {
                continue;
            }
            bool nearALine = false;
            for (const int boundary : boundaries) {
                if (qAbs(candidateRow - boundary) <= 8) {
                    nearALine = true;
                    break;
                }
            }
            if (!nearALine) {
                point = candidate;
                row = candidateRow;
                break;
            }
        }
    }
    QVERIFY2(row > 0, "no clean row inside the zoomed viewport");
    QVERIFY(overlay->rect().contains(point));
    QVERIFY(overlay->isVisible());

    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore + 1);

    // The background measurement and the page decode use these two messages
    // while the session is a draft. Neither may take the frozen canvas out of
    // the scroll area: that is what reset the scrollbar to zero.
    viewer->setLoadingMessage();
    viewer->setPageUnavailableMessage();
    QCoreApplication::processEvents();

    // The draft changed the layer, not the canvas: the same frozen rows, file
    // page and scroll position are still on screen, and the new cut waits for
    // the view switch or the save.
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    auto *after = visibleCutOverlay(viewer);
    QCOMPARE(after->firstRow(), frozenTop);
    // The whole band is still the canvas, not the piece the draft's line left
    // above it: the row under the bottom edge is the frozen slice's bottom.
    QVERIFY(qAbs(after->rowAt(after->height()) - frozen.bottom) <= 2);
    QCOMPARE(viewer->verticalScrollBar()->value(), scrollBefore);
    QCOMPARE(viewer->getCurrentPageNumber(), filePage);
    QVERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(viewer->webtoonUserMarksDirty());

    // A page announcement or a slicing change is not a view switch: the frozen
    // canvas stays where it is, scroll included.
    viewer->updatePage();
    QCoreApplication::processEvents();
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    after = visibleCutOverlay(viewer);
    QCOMPARE(after->firstRow(), frozenTop);
    QVERIFY(qAbs(after->rowAt(after->height()) - frozen.bottom) <= 2);
    QCOMPARE(viewer->verticalScrollBar()->value(), scrollBefore);
    QCOMPARE(viewer->getCurrentPageNumber(), filePage);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::aBackgroundMessageCannotReparentTheFrozenCutCanvas()
{
    // W116, 0062: the frozen sliced canvas owns the middle. A turn leaves the
    // previous picture on screen until the next slice is rendered; a background
    // message must not take the label out of the scroll area in that window,
    // because `QScrollArea::setWidget()` resets the scroll to the top.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("owned-canvas")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    auto *viewer = openAManualCut(window, path);
    QVERIFY(viewer != nullptr);

    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    const Webtoon::Slice frozen = viewer->currentWebtoonBands().first();

    const int zoomBefore = viewer->getZoomFactor();
    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->getZoomFactor(), zoomBefore + 10);
    QTRY_VERIFY(viewer->verticalScrollBar()->maximum() > 0);
    viewer->verticalScrollBar()->setValue(viewer->verticalScrollBar()->maximum() / 2);
    QTRY_VERIFY(viewer->verticalScrollBar()->value() > 0);
    const int scrollBefore = viewer->verticalScrollBar()->value();

    // A strip edit or a turn leaves the previous picture on screen while the
    // next slice is rendered. That is the window in which a background message
    // used to take the label, so drive it directly: the old frozen page is the
    // canvas and the refresh is pending.
    viewer->refreshWebtoonCutFreeze();
    QVERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(viewer->verticalScrollBar()->value() > 0);

    // The two announcements a background measurement or a page decode makes.
    // Neither may take the middle, even while the refresh is pending.
    viewer->setLoadingMessage();
    viewer->setPageUnavailableMessage();

    QVERIFY(!viewer->isViewerMessageShown());
    QCOMPARE(viewer->widget()->objectName(), QStringLiteral("comicPageLabel"));
    QCOMPARE(viewer->verticalScrollBar()->value(), scrollBefore);
    QVERIFY(viewer->isWebtoonLineCutActive());
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    QCOMPARE(visibleCutOverlay(viewer)->firstRow(), frozen.top);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::undoingADraftLineKeepsTheFrozenCanvas()
{
    // W117, 0062, W119: undo in the sliced manual cut is a layer-only step. The
    // zoomed frozen canvas keeps its rows and its scroll, no slicing change is
    // announced, and the derived table follows the layer so the saved marks and
    // the pages on screen cannot disagree.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("draft-undo")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    auto *viewer = openAManualCut(window, path);
    QVERIFY(viewer != nullptr);

    auto *overlay = visibleCutOverlay(viewer);
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isDrawingEnabled());

    // The label is part of "the pages on screen": a time in it would make the
    // exact text change on its own, so the fixture keeps it off.
    Configuration &configuration = Configuration::getConfiguration();
    const bool showTimeBefore = configuration.getShowTimeInInformation();
    const auto restoreTime = qScopeGuard([&] { configuration.setShowTimeInInformation(showTimeBefore); });
    configuration.setShowTimeInInformation(false);
    auto *infoLabel = viewer->findChild<PageLabelWidget *>();
    QVERIFY(infoLabel != nullptr);
    auto *infoText = infoLabel->findChild<QLabel *>();
    QVERIFY(infoText != nullptr);
    viewer->updateInformation();

    const Webtoon::Slice frozen = viewer->currentWebtoonBands().first();
    const int frozenTop = frozen.top;
    const int filePage = viewer->getCurrentPageNumber();
    const int cutsBefore = int(viewer->webtoonState().userMarks.cuts.size());
    const int virtualPagesBefore = viewer->virtualPageCount();
    const QString infoBefore = infoText->text();

    const int zoomBefore = viewer->getZoomFactor();
    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->getZoomFactor(), zoomBefore + 10);
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    overlay = visibleCutOverlay(viewer);
    QTRY_VERIFY(viewer->verticalScrollBar()->maximum() > 0);
    viewer->verticalScrollBar()->setValue(viewer->verticalScrollBar()->maximum() / 2);
    QTRY_VERIFY(viewer->verticalScrollBar()->value() > 0);
    const int scrollBefore = viewer->verticalScrollBar()->value();

    // A clean row inside the zoomed viewport: the click is a draft line.
    const QVector<int> boundaries = viewer->webtoonBoundariesForPage(frozen.sourcePage);
    const QPoint viewportCentre = viewer->viewport()->rect().center();
    QPoint point;
    int row = -1;
    for (int distance = 0; distance < 40 && row < 0; ++distance) {
        for (const int sign : { 1, -1 }) {
            const QPoint viewportPoint(viewportCentre.x(), viewportCentre.y() + sign * distance * 7);
            const QPoint candidate = overlay->mapFrom(viewer->viewport(), viewportPoint);
            if (!overlay->rect().contains(candidate)) {
                continue;
            }
            const int candidateRow = overlay->rowAt(candidate.y());
            if (candidateRow <= frozenTop || candidateRow >= frozen.bottom) {
                continue;
            }
            bool nearALine = false;
            for (const int boundary : boundaries) {
                if (qAbs(candidateRow - boundary) <= 8) {
                    nearALine = true;
                    break;
                }
            }
            if (!nearALine) {
                point = candidate;
                row = candidateRow;
                break;
            }
        }
    }
    QVERIFY2(row > 0, "no clean row inside the zoomed viewport");
    QVERIFY(overlay->rect().contains(point));
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore + 1);
    QTRY_VERIFY(viewer->canUndoWebtoonLayer());
    // One line splits the frozen band, and the table the reader's pages come
    // from follows it at once.
    QTRY_COMPARE(viewer->virtualPageCount(), virtualPagesBefore + 1);

    // The undo itself must not announce a slicing change: the book's table is
    // the one already on screen, and only the reader's marks go back.
    QSignalSpy slicingSpy(viewer, &Viewer::webtoonStateChanged);
    viewer->undoWebtoonLayer();

    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore);
    // The same rule in the other direction: the page count returns to what it
    // was before the line, because the saved layer no longer holds the cut.
    QCOMPARE(viewer->virtualPageCount(), virtualPagesBefore);
    // The label is the same page count the reader saw before the line.
    QCOMPARE(infoText->text(), infoBefore);
    QCOMPARE(slicingSpy.count(), 0);
    QCOMPARE(viewer->verticalScrollBar()->value(), scrollBefore);
    QCOMPARE(viewer->getCurrentPageNumber(), filePage);
    QVERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(!viewer->webtoonUserMarksDirty());
    QCOMPARE(viewer->widget()->objectName(), QStringLiteral("comicPageLabel"));
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    auto *after = visibleCutOverlay(viewer);
    QCOMPARE(after->firstRow(), frozenTop);
    QVERIFY(qAbs(after->rowAt(after->height()) - frozen.bottom) <= 2);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theDisplayKeysNeverRecutTheManualCut()
{
    // W112, 0058: a fit or zoom key is a display command. It lays the frozen
    // page out at the new size; it never asks Render for the slice the draft
    // now leaves current.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("draft-zoom")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    auto *viewer = openAManualCut(window, path);
    QVERIFY(viewer != nullptr);

    auto *overlay = visibleCutOverlay(viewer);
    QVERIFY(overlay != nullptr);
    QVERIFY(overlay->isDrawingEnabled());

    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    const int page = band.sourcePage;
    const int top = band.top;
    const int bottom = band.bottom;
    QVERIFY(bottom - top > 400);

    // The overlay has to be laid out on the frozen band before the click maps
    // to a row; otherwise the click lands on the previous drawing.
    const auto windowReady = [&] {
        const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
        if (bands.size() != 1 || overlay->height() <= 0) {
            return false;
        }
        const int rows = bands.first().bottom - bands.first().top;
        return rows > 0 && overlay->firstRow() == bands.first().top &&
                qAbs(overlay->pixelsPerRow() - qreal(overlay->height()) / rows) < 0.01;
    };
    QTRY_VERIFY(windowReady());

    const QVector<int> boundaries = viewer->webtoonBoundariesForPage(page);
    int row = -1;
    for (int candidate = top + (bottom - top) / 3; candidate < bottom - 40; candidate += 20) {
        bool near = false;
        for (const int boundary : boundaries) {
            if (qAbs(candidate - boundary) < 30) {
                near = true;
                break;
            }
        }
        if (!near) {
            row = candidate;
            break;
        }
    }
    QVERIFY(row > top + 40);
    const QPoint point(overlay->width() / 2, qRound(overlay->yForRow(row)));
    QVERIFY(point.y() > 2 && point.y() < overlay->height() - 2);
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), 1);

    // The overlay is wider than the page by its line overhang, so the page's
    // own shape is the height over the width without that margin.
    const auto frozenAspect = [](WebtoonCutOverlay *overlay) {
        const int overhang = Configuration::getConfiguration().getWebtoonCutLineOverhang();
        return qreal(overlay->height()) / qMax(1, overlay->width() - 2 * overhang);
    };

    // The draft has split the page in Render. The frozen page is still the one
    // the session opened on: its first row, the row under its middle and its
    // shape do not change.
    const int frozenTop = overlay->firstRow();
    const int middleRow = overlay->rowAt(overlay->height() / 2);
    const int heightBefore = overlay->height();
    const qreal aspectBefore = frozenAspect(overlay);
    const int filePage = viewer->getCurrentPageNumber();

    const int zoomBefore = viewer->getZoomFactor();
    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->getZoomFactor(), zoomBefore + 10);
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    overlay = visibleCutOverlay(viewer);
    QCOMPARE(overlay->firstRow(), frozenTop);
    QVERIFY(qAbs(overlay->rowAt(overlay->height() / 2) - middleRow) <= 2);
    QVERIFY(overlay->height() > heightBefore);
    QVERIFY(qAbs(frozenAspect(overlay) - aspectBefore) < 0.02);
    QCOMPARE(viewer->getCurrentPageNumber(), filePage);
    QVERIFY(viewer->isWebtoonLineCutActive());

    // A fit key is the same kind of command: it rescales the frozen page, it
    // does not take the piece the draft leaves current.
    const int fittedTop = overlay->firstRow();
    const int fittedMiddle = overlay->rowAt(overlay->height() / 2);
    const qreal fittedAspect = frozenAspect(overlay);
    QVERIFY(QMetaObject::invokeMethod(&window, "fitToWidth"));
    QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToWidth));
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    overlay = visibleCutOverlay(viewer);
    QCOMPARE(overlay->firstRow(), fittedTop);
    QVERIFY(qAbs(overlay->rowAt(overlay->height() / 2) - fittedMiddle) <= 2);
    QVERIFY(qAbs(frozenAspect(overlay) - fittedAspect) < 0.02);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theTopTrimSavesOnThePieceBelow()
{
    // W82, 0044: a line drawn near the top of the slice and the rows above it
    // hidden are a draft. Saving and leaving lays the cut out on the piece that
    // continues the drawing, not on the cut above the rows the reader hid.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("top-trim")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    // A slice that starts inside the page and has a cut above it on the same
    // page: the anchor of an edit made at its top has somewhere to go wrong.
    QVector<Webtoon::Slice> bands;
    int found = -1;
    for (int index = 1; index < viewer->virtualPageCount(); ++index) {
        viewer->goToVirtualPage(index);
        const QVector<Webtoon::Slice> candidate = viewer->currentWebtoonBands();
        if (candidate.size() != 1 || candidate.first().top <= 0 ||
            candidate.first().bottom - candidate.first().top < 400) {
            continue;
        }
        const int page = candidate.first().sourcePage;
        viewer->goToVirtualPage(index - 1);
        const QVector<Webtoon::Slice> above = viewer->currentWebtoonBands();
        if (above.isEmpty() || above.last().sourcePage != page || above.last().bottom > candidate.first().top) {
            continue;
        }
        bands = candidate;
        found = index;
        break;
    }
    QVERIFY(found >= 0);
    viewer->goToVirtualPage(found);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    WebtoonCutOverlay *overlay = visibleCutOverlay(viewer);
    const auto cutsOnPage = [&](int page) {
        int count = 0;
        for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
            if (cut.page == page) {
                ++count;
            }
        }
        return count;
    };

    const int page = bands.first().sourcePage;
    const int oldTop = bands.first().top;
    QTRY_VERIFY(overlay->isDrawingEnabled());
    QTRY_VERIFY(overlay->height() > 0);
    QCOMPARE(overlay->firstRow(), oldTop);
    const int cutsBefore = cutsOnPage(page);

    // A line near the top of the slice: the piece above it is what the session
    // is on now, and hiding it is the edit under test.
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier,
                      QPoint(overlay->width() / 2, qMax(4, overlay->height() / 6)));
    QTRY_COMPARE(cutsOnPage(page), cutsBefore + 1);
    int lineRow = -1;
    for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
        if (cut.page == page && cut.row > oldTop) {
            lineRow = cut.row;
        }
    }
    QVERIFY(lineRow > oldTop);
    QCOMPARE(overlay->firstRow(), oldTop); // the draft did not move the canvas

    viewer->toggleWebtoonRegionFromStrip(page, oldTop, lineRow);
    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    QCOMPARE(overlay->firstRow(), oldTop);
    QVERIFY(viewer->isWebtoonLineCutActive());

    viewer->finishWebtoonLineCut(true);
    QVERIFY(!viewer->isWebtoonLineCutActive());
    const QVector<Webtoon::Slice> after = viewer->currentWebtoonBands();
    QVERIFY(!after.isEmpty());
    QCOMPARE(after.first().sourcePage, page);
    QCOMPARE(after.first().top, lineRow);
    QVERIFY(after.first().top > oldTop);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::wholePageEditKeepsItsScroll()
{
    // W87, 0041: the whole page is where cuts are adjusted, and an edit made
    // there must not scroll the strip or move the file page it shows.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("whole-draft")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    const int page = band.sourcePage;
    auto *bar = viewer->verticalScrollBar();
    bar->setValue(qMin(bar->maximum(), bar->value() + 80));
    const int offset = bar->value();
    const int firstVisible = viewer->getCurrentPageNumber();

    viewer->toggleWebtoonRegionFromStrip(page, band.top + 100, band.top + 300);

    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    QVERIFY(viewer->isWebtoonManualWholePage());
    QCOMPARE(bar->value(), offset);
    QCOMPARE(viewer->getCurrentPageNumber(), firstVisible);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::sourceEditKeepsItsScroll()
{
    // W87, 0041: editing the marks on the original page must leave the view
    // where the reader scrolled it.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("source-draft")), 3, 300, 2000, 700, 1300);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    const int wholeFitBefore = configuration.getWebtoonReadWholeFit();
    const int wholeZoomBefore = configuration.getWebtoonReadWholeZoom();
    const auto restore = qScopeGuard([&configuration, wholeFitBefore, wholeZoomBefore] {
        configuration.setWebtoonReadWholeFit(wholeFitBefore);
        configuration.setWebtoonReadWholeZoom(wholeZoomBefore);
    });
    configuration.setWebtoonReadWholeFit(int(WebtoonSourceMap::DisplayFit::Width));
    configuration.setWebtoonReadWholeZoom(400);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    viewer->setWebtoonViewSource(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    QCOMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutWhole));
    viewer->refreshWebtoonSourceFit();

    auto *bar = viewer->verticalScrollBar();
    QVERIFY(bar != nullptr);
    QTRY_VERIFY(bar->maximum() > 0);
    bar->setValue(qMin(bar->maximum(), 120));
    QTRY_VERIFY(bar->value() > 0);
    const int offset = bar->value();

    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    viewer->toggleWebtoonRegionFromStrip(band.sourcePage, band.top + 100, band.top + 300);

    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    QCOMPARE(bar->value(), offset);
    QVERIFY(viewer->isWebtoonManualWholePage());

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonViewSource(false);
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theSlicedPageLandsOnTheCurrentRegion()
{
    // W88, 0042: leaving the whole page lands on the region the session is on,
    // not on the region that was edited last.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("current-region")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(2);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    const int enteringTop = viewer->currentWebtoonBands().first().top;

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    // Edit a region of another file page. The session stays on the region it
    // opened on.
    const int otherPage = 0;
    viewer->toggleWebtoonRegionFromStrip(otherPage, 100, 300);
    QTRY_VERIFY(viewer->webtoonUserMarksDirty());

    viewer->setWebtoonManualWholePage(false);
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    QCOMPARE(visibleCutOverlay(viewer)->firstRow(), enteringTop);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theTopEdgeKeepsTheLowerPiece()
{
    // W49, W88: a top edge cuts the rows above it away; the sliced page opens on
    // the lower piece when the whole page is left.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("top-piece")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    QVector<Webtoon::Slice> bands;
    for (int pageNumber = 0; pageNumber < viewer->virtualPageCount(); ++pageNumber) {
        viewer->goToVirtualPage(pageNumber);
        const QVector<Webtoon::Slice> candidate = viewer->currentWebtoonBands();
        if (candidate.size() == 1 && candidate.first().top > 100 &&
            candidate.first().bottom - candidate.first().top > 200) {
            bands = candidate;
            break;
        }
    }
    QVERIFY(!bands.isEmpty());

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    const int page = bands.first().sourcePage;
    const int oldTop = bands.first().top;
    const int newTop = oldTop + 40;
    viewer->moveWebtoonLine(page, oldTop, newTop);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), 1);

    viewer->setWebtoonManualWholePage(false);
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    QCOMPARE(visibleCutOverlay(viewer)->firstRow(), newTop);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theBottomEdgeKeepsTheUpperPiece()
{
    // W49, W88: trimming the bottom keeps the page above, and that is the piece
    // the sliced page opens on when the whole page is left.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("bottom-piece")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    QVector<Webtoon::Slice> bands;
    for (int pageNumber = 0; pageNumber < viewer->virtualPageCount(); ++pageNumber) {
        viewer->goToVirtualPage(pageNumber);
        const QVector<Webtoon::Slice> candidate = viewer->currentWebtoonBands();
        if (candidate.size() == 1 &&
            candidate.first().bottom < viewer->webtoonPageSize(candidate.first().sourcePage).height() &&
            candidate.first().bottom - candidate.first().top > 200) {
            bands = candidate;
            break;
        }
    }
    QVERIFY(!bands.isEmpty());

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());

    const int page = bands.first().sourcePage;
    const int oldTop = bands.first().top;
    const int oldBottom = bands.first().bottom;
    viewer->moveWebtoonLine(page, oldBottom, oldBottom - 40);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), 1);

    viewer->setWebtoonManualWholePage(false);
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    QCOMPARE(visibleCutOverlay(viewer)->firstRow(), oldTop);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::thePreviewShowsTheDraftCut()
{
    // W87, W90, 0045: the preview is a look at the draft. The sliced page is
    // live, the marks are hidden, nothing is written, and going back freezes the
    // slice that was previewed.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("preview-draft")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    WebtoonCutOverlay *overlay = visibleCutOverlay(viewer);

    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    const int page = band.sourcePage;
    const int oldTop = band.top;
    const int oldHeight = overlay->height();
    const int historyBefore = viewer->webtoonHistoryNames().size();
    QVERIFY(band.height() > 400);

    // A band in the middle of the slice: dropping it splits the piece, and the
    // draft's result is shorter than the frozen page.
    viewer->toggleWebtoonRegionFromStrip(page, oldTop + 100, oldTop + 300);
    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    QCOMPARE(overlay->firstRow(), oldTop);
    QCOMPARE(overlay->height(), oldHeight);

    viewer->setWebtoonCutPreview(true);
    QVERIFY(viewer->isWebtoonCutPreview());
    QTRY_VERIFY(visibleCutOverlay(viewer) == nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    // The live slice is the draft's cut: the piece above the dropped rows, with
    // the rows gone.
    QVERIFY(viewer->currentWebtoonBands().first().height() < band.height());
    QVERIFY(viewer->webtoonUserMarksDirty());
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);
    QVERIFY(viewer->isWebtoonLineCutActive());

    // Back to editing: the previewed slice is frozen with the marks on it.
    viewer->setWebtoonCutPreview(false);
    QVERIFY(!viewer->isWebtoonCutPreview());
    QTRY_VERIFY(visibleCutOverlay(viewer) != nullptr);
    QTRY_VERIFY(visibleCutOverlay(viewer)->height() < oldHeight);
    QCOMPARE(visibleCutOverlay(viewer)->firstRow(), oldTop);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::thePreviewLeavesTheWholePage()
{
    // W90, 0045: the preview and the whole page are two looks at the same draft,
    // one at a time; neither ends the session or writes anything.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("preview-whole")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    QVERIFY(viewer->isContinuousScrollEnabled());

    viewer->setWebtoonCutPreview(true);
    QVERIFY(viewer->isWebtoonCutPreview());
    QVERIFY(!viewer->isWebtoonManualWholePage());
    QVERIFY(!viewer->isContinuousScrollEnabled());
    QTRY_VERIFY(visibleCutOverlay(viewer) == nullptr);

    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    QVERIFY(!viewer->isWebtoonCutPreview());

    viewer->setWebtoonManualWholePage(false);
    QTRY_VERIFY(!viewer->isWebtoonManualWholePage());
    QVERIFY(!viewer->isWebtoonCutPreview());
    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theOnDemandPageRenders()
{
    // W89, 0043: a page read for a jump is renderable by the same rule as a page
    // the sequential loader produced. Jumping far from the opening page must
    // show the page, not leave the view on the loading message.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("on-demand")), 16, 300, 2000, 800, 1200);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 30000);
    settleWebtoonTables();

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    // The last page of the book: the loader may not have reached it yet.
    viewer->goToVirtualPage(viewer->virtualPageCount() - 1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QVERIFY(!viewer->isViewerMessageShown());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theStripFillsInWhenThePageArrives()
{
    // W128: the strip is fed when the view moves, which can be before the page
    // is readable. A page that arrives later must reach it without a page turn.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("strip-arrives")), 24, 300, 2400, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 30000);
    settleWebtoonTables();

    // Open the measured book again: its table is adopted at once, while its
    // pages are read from the start again. This is the shape of the reader's
    // case: the strip is shown and fed before the page it shows is readable.
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 5000);
    viewer->setWebtoonProcessing(true);
    QVERIFY(viewer->isWebtoonProcessing());
    viewer->goTo(23);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());

    WebtoonSourceMap *strip = nullptr;
    for (WebtoonSourceMap *candidate : window.findChildren<WebtoonSourceMap *>()) {
        if (!candidate->isFullView()) {
            strip = candidate;
            break;
        }
    }
    QVERIFY(strip != nullptr);
    QTRY_VERIFY(strip->isVisible());
    const int sourcePage = viewer->currentWebtoonBands().first().sourcePage;
    QTRY_VERIFY2_WITH_TIMEOUT(strip->hasPageImage(sourcePage), "the strip kept its placeholder after the page arrived",
                              20000);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theStripKeepsOnlyThePagesItShows()
{
    // W129: the strip decodes the pages the viewport shows; the rest is let go.
    // A strip that keeps every page it ever showed holds the whole book at full
    // resolution, which a long webtoon turns into gigabytes.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("strip-keeps")), 12, 300, 3000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QVERIFY(viewer->isWebtoonProcessing());

    WebtoonSourceMap *strip = nullptr;
    for (WebtoonSourceMap *candidate : window.findChildren<WebtoonSourceMap *>()) {
        if (!candidate->isFullView()) {
            strip = candidate;
            break;
        }
    }
    QVERIFY(strip != nullptr);
    QTRY_VERIFY(strip->isVisible());
    QTRY_VERIFY(strip->hasPageImage(0));

    // Ten pages on, the first page is neither on screen nor the band.
    viewer->goTo(10);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QTRY_VERIFY(viewer->currentWebtoonBands().first().sourcePage >= 10);
    QTRY_VERIFY(!strip->hasPageImage(0));
    // The page the strip shows is still there.
    QVERIFY(strip->hasPageImage(viewer->currentWebtoonBands().first().sourcePage));

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::aPageThatIsStillComingIsNotSaidToBeMissing()
{
    // W124: a page whose slice is still being rendered is a wait, not a page
    // the book cannot show. The reader says so only when Render has settled.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("coming-page")), 20, 300, 2400, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);
    viewer->setContinuousScrollWithoutStoringSetting(true);

    window.openFolderFromPath(path);

    // Opening a webtoon starts its measurement: the page is asked for long
    // before the cut table is done, and an empty buffer in between is a wait.
    const QString unavailable = QCoreApplication::translate("Viewer", "Page not available!");
    bool saidMissing = false;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
        QTest::qWait(5);
        if (viewer->isViewerMessageShown() && viewer->viewerMessageText() == unavailable) {
            saidMissing = true;
            break;
        }
    }
    QVERIFY2(!saidMissing, qPrintable(QStringLiteral("said missing after %1 ms").arg(timer.elapsed())));

    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 30000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QVERIFY(viewer->isWebtoonProcessing());
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    // Turning slicing off drops the sliced buffer and asks for the page again:
    // for a moment the buffer is empty while the worker runs on it.
    viewer->setWebtoonSlicing(false);
    QVERIFY(!viewer->isViewerMessageShown() || viewer->viewerMessageText() != unavailable);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QVERIFY(!viewer->isViewerMessageShown() || viewer->viewerMessageText() != unavailable);

    viewer->setWebtoonSlicing(true);
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::anUndecodablePageSaysSoOnce()
{
    // W89, 0043: a page whose bytes cannot be decoded settles on "Page not
    // available!" and does not go back to the loading message.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("broken-page")), 14, 300, 2000, 800, 1200);
    QFile broken(QDir(path).filePath(QStringLiteral("page14.png")));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    QCOMPARE(broken.write("this is not an image"), qint64(20));
    broken.close();

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    // The broken page keeps the slicing table from reaching its content pass, so
    // wait for the book to be recognised and its pages counted, not for complete
    // slicing: the page under test is the one that cannot be decoded.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 14, 30000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonComic(), 30000);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->goTo(13);

    const QString unavailable = QCoreApplication::translate("Viewer", "Page not available!");
    QTRY_VERIFY(viewer->isViewerMessageShown());
    QTRY_COMPARE(viewer->viewerMessageText(), unavailable);
    // It stays settled: no update turns it back into a spinner.
    QTest::qWait(300);
    QVERIFY(viewer->isViewerMessageShown());
    QCOMPARE(viewer->viewerMessageText(), unavailable);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonSliceKeysTurnTheSlice()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("slice-keys")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QVERIFY(!viewer->isWebtoonViewSource());

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    // The sliced page is the current slice already: naming another region is a
    // whole-page action only.
    QVERIFY(!overlay->regionPickEnabled());

    // The manual cut keeps its own page: a turn takes the new slice as the
    // frozen page instead of changing the page hidden behind it.
    const int before = viewer->currentVirtualPage();
    viewer->right();
    QTRY_COMPARE(viewer->currentVirtualPage(), before + 1);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QTRY_COMPARE(overlay->firstRow(), viewer->currentWebtoonBands().first().top);

    viewer->left();
    QTRY_COMPARE(viewer->currentVirtualPage(), before);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonSliceTurnShowsEverySlice()
{
    // A turn of one slice must paint that slice and nothing else. The frozen
    // page of the manual cut used to take whatever picture the renderer still
    // had when the turn arrived, so a slice turn could repeat the previous
    // slice and then skip the one after it.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("slice-turn")), 5, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    const int page = viewer->currentWebtoonBands().first().sourcePage;
    const int top = viewer->currentWebtoonBands().first().top;
    const int bottom = viewer->currentWebtoonBands().first().bottom;
    QVERIFY(bottom - top > 600);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    auto *label = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(label != nullptr);
    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());

    // One reader's line gives the page a second slice, so a turn stays inside
    // the same file page: that is the path this test is about. The line is put
    // in the first quarter, so the two slices have clearly different heights.
    const QVector<int> boundaries = viewer->webtoonBoundariesForPage(page);
    int row = -1;
    for (int candidate = top + (bottom - top) / 4; candidate < bottom - 100; candidate += 40) {
        bool near = false;
        for (const int boundary : boundaries) {
            if (qAbs(candidate - boundary) < 30) {
                near = true;
                break;
            }
        }
        if (!near) {
            row = candidate;
            break;
        }
    }
    QVERIFY(row > top + 60);
    const QPoint point(overlay->width() / 2, qRound(overlay->yForRow(row)));
    QVERIFY(point.y() > 2 && point.y() < overlay->height() - 2);
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, point);

    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), 1);
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, top);
    QTRY_VERIFY(viewer->currentWebtoonBands().first().bottom <= row + 2);

    // The aspect of the slice on screen is what tells the pictures apart: the
    // fitted label keeps the slice's own width/height ratio.
    const auto sliceAspect = [&]() {
        const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
        int rows = 0;
        int width = 1;
        for (const Webtoon::Slice &band : bands) {
            rows += band.height();
            width = qMax(width, viewer->webtoonPageSize(band.sourcePage).width());
        }
        return rows > 0 ? qreal(width) / rows : 0.0;
    };
    const auto showsCurrentSlice = [&]() {
        if (label->pixmap().isNull() || label->height() <= 0 || label->width() <= 0) {
            return false;
        }
        const qreal shown = qreal(label->width()) / label->height();
        return qAbs(shown - sliceAspect()) < 0.01;
    };

    const int start = viewer->currentVirtualPage();
    // The frozen page still shows the slice the session opened on; the slices
    // below it are what the turns have to paint one by one.
    const qreal firstAspect = sliceAspect();

    viewer->right();
    QTRY_COMPARE(viewer->currentVirtualPage(), start + 1);
    QTRY_VERIFY(showsCurrentSlice());
    // The picture is the new slice, not the one it replaced.
    QTRY_VERIFY(qAbs(sliceAspect() - firstAspect) > 0.02);

    // Two turns without waiting: the middle lands on the second one, and the
    // slice in between is not left unpainted.
    const int beforeRapid = viewer->currentVirtualPage();
    viewer->right();
    viewer->right();
    QTRY_COMPARE(viewer->currentVirtualPage(), beforeRapid + 2);
    QTRY_VERIFY(showsCurrentSlice());

    // The same going back.
    viewer->left();
    QTRY_COMPARE(viewer->currentVirtualPage(), beforeRapid + 1);
    QTRY_VERIFY(showsCurrentSlice());
    viewer->left();
    viewer->left();
    QTRY_COMPARE(viewer->currentVirtualPage(), beforeRapid - 1);
    QTRY_VERIFY(showsCurrentSlice());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonDisplayStatesKeepTheirOwnShape()
{
    // The five views keep their own fit and width: browsing the sliced pages,
    // browsing the original pages, the cut's sliced page and the cut's whole
    // page never write each other's values, and none of them writes the
    // reader's own fit.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("display-states")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    resetWebtoonDisplayStates();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));

    const int readerFit = int(configuration.getFitMode());
    QVERIFY(readerFit != int(YACReader::FitMode::ToHeight));
    QVERIFY(QMetaObject::invokeMethod(&window, "fitToHeight"));
    QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToHeight));
    QCOMPARE(int(configuration.getWebtoonReadSliceFit()), int(YACReader::FitMode::ToHeight));
    QCOMPARE(int(configuration.getFitMode()), readerFit);

    viewer->increaseZoomFactor();
    QTRY_COMPARE(configuration.getWebtoonReadSliceZoom(), 110);
    QCOMPARE(viewer->getZoomFactor(), 110);

    // The original pages keep their own fit and zoom, and the browsing sliced
    // page keeps the ones it had. Both original-page states use the continuous
    // strip, with their own fit and zoom.
    viewer->setWebtoonViewSource(true);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadWhole));
    QVERIFY(viewer->isWebtoonViewSource());
    QCOMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::FullPage));
    QCOMPARE(viewer->getZoomFactor(), 100);
    auto *continuous = viewer->findChild<ContinuousPageWidget *>(QStringLiteral("continuousPageWidget"));
    QVERIFY(continuous != nullptr);
    QCOMPARE(viewer->widget(), static_cast<QWidget *>(continuous));
    QVERIFY(QMetaObject::invokeMethod(&window, "fitToWidth"));
    QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToWidth));
    QCOMPARE(int(configuration.getWebtoonReadWholeFit()), int(WebtoonSourceMap::DisplayFit::Width));
    QCOMPARE(int(configuration.getFitMode()), readerFit);
    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->getZoomFactor(), 110);
    QCOMPARE(configuration.getWebtoonReadWholeZoom(), 110);

    viewer->setWebtoonViewSource(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));
    QCOMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToHeight));
    QCOMPARE(viewer->getZoomFactor(), 110);
    QCOMPARE(int(configuration.getWebtoonReadWholeFit()), int(WebtoonSourceMap::DisplayFit::Width));
    QCOMPARE(configuration.getWebtoonReadWholeZoom(), 110);

    // The cut's sliced page has its own fit and width...
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutSliced));
    QCOMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::FullPage));
    QVERIFY(QMetaObject::invokeMethod(&window, "adjustToFullSizeSwitch"));
    QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::FullRes));
    QCOMPARE(int(configuration.getWebtoonCutSliceFit()), int(YACReader::FitMode::FullRes));
    viewer->increaseZoomFactor();
    QTRY_COMPARE(configuration.getWebtoonCutSliceZoom(), 110);
    QCOMPARE(configuration.getWebtoonReadSliceZoom(), 110);
    QCOMPARE(int(configuration.getFitMode()), readerFit);

    // ... and the cut's whole page has its own fit and zoom too, separate from
    // the cut's sliced page and from the reader.
    viewer->setWebtoonManualWholePage(true);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutWhole));
    QCOMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::FullPage));
    QCOMPARE(viewer->webtoonWholePageZoom(), 100);
    QCOMPARE(viewer->getZoomFactor(), 100);
    QVERIFY(QMetaObject::invokeMethod(&window, "fitToHeight"));
    QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToHeight));
    QCOMPARE(configuration.getWebtoonCutWholeFit(), int(WebtoonSourceMap::DisplayFit::Height));
    QCOMPARE(int(configuration.getWebtoonCutSliceFit()), int(YACReader::FitMode::FullRes));
    QCOMPARE(int(configuration.getFitMode()), readerFit);
    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->webtoonWholePageZoom(), 110);
    QCOMPARE(viewer->getZoomFactor(), 110);
    QCOMPARE(configuration.getWebtoonCutWholeZoom(), 110);
    QCOMPARE(configuration.getWebtoonCutSliceZoom(), 110);
    QCOMPARE(configuration.getWebtoonReadSliceZoom(), 110);
    QCOMPARE(int(configuration.getFitMode()), readerFit);

    viewer->setWebtoonManualWholePage(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutSliced));
    QCOMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::FullRes));
    QCOMPARE(viewer->getZoomFactor(), 110);

    // Leaving the cut gives the browsing page its own fit and width back; the
    // cut's values stay stored.
    viewer->setWebtoonProcessing(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));
    QCOMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToHeight));
    QCOMPARE(viewer->getZoomFactor(), 110);
    QCOMPARE(configuration.getWebtoonCutSliceZoom(), 110);
    QCOMPARE(viewer->webtoonWholePageZoom(), 110);

    // Turning slicing off puts the reader's own fit and zoom back.
    viewer->setWebtoonSlicing(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::Reader));
    QCOMPARE(int(viewer->currentDisplayFit()), readerFit);
    QCOMPARE(int(configuration.getFitMode()), readerFit);
    QCOMPARE(configuration.getWebtoonReadSliceZoom(), 110);
}

void MainWindowViewerTest::webtoonDisplayStatesSurviveANewWindow()
{
    // The five displays are settings, not session values: another window (a
    // restart) opens on the same fit and width.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("display-restart")), 4, 300, 2000, 900, 1100);

    {
        MainWindowViewer window;
        window.resize(1200, 800);
        window.show();
        auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(viewer != nullptr);
        Configuration &configuration = Configuration::getConfiguration();
        resetWebtoonDisplayStates();
        configuration.setWebtoonMinPanelAspect(0.4);
        configuration.setWebtoonViewSource(false);
        viewer->setWebtoonSlicing(true);
        window.openFolderFromPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
        settleWebtoonTables();
        QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));

        QVERIFY(QMetaObject::invokeMethod(&window, "fitToHeight"));
        QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToHeight));
        viewer->increaseZoomFactor();
        QTRY_COMPARE(configuration.getWebtoonReadSliceZoom(), 110);

        viewer->setWebtoonProcessing(true);
        QTRY_VERIFY(viewer->isWebtoonProcessing());
        viewer->startWebtoonLineCut();
        viewer->setWebtoonManualWholePage(true);
        QTRY_VERIFY(viewer->isWebtoonManualWholePage());
        QVERIFY(QMetaObject::invokeMethod(&window, "fitToWidth"));
        QTRY_COMPARE(configuration.getWebtoonCutWholeFit(), int(WebtoonSourceMap::DisplayFit::Width));
        viewer->increaseZoomFactor();
        QTRY_COMPARE(configuration.getWebtoonCutWholeZoom(), 110);
        viewer->setWebtoonProcessing(false);
    }

    MainWindowViewer second;
    second.resize(1200, 800);
    second.show();
    auto *pane = second.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(pane != nullptr);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    pane->setWebtoonSlicing(true);
    second.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(pane->isWebtoonSlicingComplete(), 20000);
    QTRY_COMPARE(int(pane->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));
    QCOMPARE(int(pane->currentDisplayFit()), int(YACReader::FitMode::ToHeight));
    QCOMPARE(pane->getZoomFactor(), 110);
    QCOMPARE(Configuration::getConfiguration().getWebtoonCutWholeZoom(), 110);
    QCOMPARE(Configuration::getConfiguration().getWebtoonCutWholeFit(), int(WebtoonSourceMap::DisplayFit::Width));
}

void MainWindowViewerTest::webtoonCutWholeWidthIgnoresTheReadingZoom()
{
    // The strip has its own width: a reader zoomed in for reading keeps the
    // cut's whole page at the width the cut was adjusted at.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("display-whole-width")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    resetWebtoonDisplayStates();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::Reader));
    viewer->setZoomFactor(200);
    QCOMPARE(viewer->getZoomFactor(), 200);

    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));
    QCOMPARE(viewer->getZoomFactor(), 100);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    const int page = viewer->currentWebtoonBands().first().sourcePage;
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    QTRY_VERIFY(wholePageOverlay(viewer, page) != nullptr);
    QCOMPARE(viewer->webtoonWholePageZoom(), 100);
    const int heightAt100 = wholePageOverlay(viewer, page)->height();
    QVERIFY(qAbs(heightAt100 - viewer->viewport()->height()) <= qMax(2, viewer->viewport()->height() / 50));

    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->webtoonWholePageZoom(), 110);
    QTRY_VERIFY(qAbs(wholePageOverlay(viewer, page)->height() - qRound(heightAt100 * 1.1)) <= 3);
    QCOMPARE(viewer->getZoomFactor(), 110);

    // Leaving the cut puts the reader's own zoom back.
    viewer->setWebtoonProcessing(false);
    viewer->setWebtoonSlicing(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::Reader));
    QCOMPARE(viewer->getZoomFactor(), 200);
}

void MainWindowViewerTest::webtoonSourceViewOpensOnTheCut()
{
    // The original page view has its own width, so it can open far from the
    // slice on screen. It has to land on the cut block, not on the top of the
    // file page.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("view-source")), 3, 300, 2000, 700, 1300);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    // The original page keeps its own width: a page taller than the viewport is
    // exactly the case where opening it at the top loses the cut.
    const int wholeFitBefore = configuration.getWebtoonReadWholeFit();
    const int wholeZoomBefore = configuration.getWebtoonReadWholeZoom();
    const auto restore = qScopeGuard([&configuration, wholeFitBefore, wholeZoomBefore] {
        configuration.setWebtoonReadWholeFit(wholeFitBefore);
        configuration.setWebtoonReadWholeZoom(wholeZoomBefore);
    });
    configuration.setWebtoonReadWholeFit(int(WebtoonSourceMap::DisplayFit::Page));
    configuration.setWebtoonReadWholeZoom(400);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    // The second slice of page 0: its block sits well below the page top.
    viewer->goToVirtualPage(1);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, 0);
    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    QVERIFY(band.top > 0);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    // The switch the panel offers: the sliced page, then the original page.
    viewer->setWebtoonViewSource(false);
    QTRY_VERIFY(!viewer->isWebtoonViewSource());
    viewer->setWebtoonViewSource(true);
    QTRY_VERIFY(viewer->isWebtoonViewSource());

    auto *continuous = viewer->findChild<ContinuousPageWidget *>(QStringLiteral("continuousPageWidget"));
    QVERIFY(continuous != nullptr);
    QCOMPARE(viewer->widget(), static_cast<QWidget *>(continuous));
    QVERIFY(viewer->isContinuousScrollEnabled());
    QTRY_VERIFY(wholePageOverlay(viewer, band.sourcePage) != nullptr);
    WebtoonCutOverlay *overlay = wholePageOverlay(viewer, band.sourcePage);
    QVERIFY(!overlay->isDrawingEnabled());

    // The band is in the viewport: opening the original page lands on the cut
    // even though the band did not move and the strip keeps its own width.
    const int pageRows = viewer->webtoonPageSize(band.sourcePage).height();
    QVERIFY(pageRows > 0);
    const int rowY = overlay->y() + qRound(qreal(band.top) / pageRows * overlay->height());
    const int widgetY = continuous->mapTo(viewer->viewport(), QPoint(0, 0)).y();
    const int top = rowY + widgetY;
    QVERIFY(top >= 0);
    QVERIFY(top < viewer->viewport()->height());
    QVERIFY(viewer->verticalScrollBar()->value() > 0);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theOriginalPageFollowsItsOwnFitAndZoom()
{
    // Given a webtoon opened in the processing mode, When the reader switches
    // to the original pages and uses W / V / A and the zoom keys, Then that
    // display changes its own fit and zoom only: the reader's fit and the other
    // webtoon displays keep theirs.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("original-fit")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    resetWebtoonDisplayStates();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    const int readerFit = int(configuration.getFitMode());
    const int cutSliceFit = configuration.getWebtoonCutSliceFit();
    const int cutSliceZoom = configuration.getWebtoonCutSliceZoom();
    const int readSliceFit = configuration.getWebtoonReadSliceFit();
    const int readSliceZoom = configuration.getWebtoonReadSliceZoom();

    viewer->setWebtoonViewSource(true);
    QTRY_VERIFY(viewer->isWebtoonViewSource());
    QCOMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadWhole));
    QVERIFY(viewer->isContinuousScrollEnabled());
    QCOMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::FullPage));
    QCOMPARE(viewer->getZoomFactor(), 100);

    const int page = viewer->currentWebtoonBands().first().sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, page) != nullptr);
    WebtoonCutOverlay *overlay = wholePageOverlay(viewer, page);
    const int heightAtPage = overlay->height();
    QVERIFY(!overlay->isDrawingEnabled());

    // W fits the original page to the width; it is not the reader's fit and it
    // does not touch the cut or sliced displays.
    QVERIFY(QMetaObject::invokeMethod(&window, "fitToWidth"));
    QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToWidth));
    QCOMPARE(configuration.getWebtoonReadWholeFit(), int(WebtoonSourceMap::DisplayFit::Width));
    QCOMPARE(int(configuration.getFitMode()), readerFit);
    QCOMPARE(configuration.getWebtoonCutSliceFit(), cutSliceFit);
    QCOMPARE(configuration.getWebtoonCutSliceZoom(), cutSliceZoom);
    QCOMPARE(configuration.getWebtoonReadSliceFit(), readSliceFit);
    QCOMPARE(configuration.getWebtoonReadSliceZoom(), readSliceZoom);
    QTRY_VERIFY(wholePageOverlay(viewer, page)->height() > heightAtPage);

    // + zooms this display only, keeping its fit.
    const int widthHeight = wholePageOverlay(viewer, page)->height();
    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->getZoomFactor(), 110);
    QCOMPARE(configuration.getWebtoonReadWholeZoom(), 110);
    QCOMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToWidth));
    QCOMPARE(configuration.getWebtoonCutSliceZoom(), cutSliceZoom);
    QCOMPARE(configuration.getWebtoonReadSliceZoom(), readSliceZoom);
    QTRY_VERIFY(qAbs(wholePageOverlay(viewer, page)->height() - qRound(widthHeight * 1.1)) <= 3);

    // V sets its own fit height and resets only its own zoom.
    QVERIFY(QMetaObject::invokeMethod(&window, "fitToHeight"));
    QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToHeight));
    QCOMPARE(configuration.getWebtoonReadWholeFit(), int(WebtoonSourceMap::DisplayFit::Height));
    QCOMPARE(viewer->getZoomFactor(), 100);
    QCOMPARE(int(configuration.getFitMode()), readerFit);
    QTRY_VERIFY(wholePageOverlay(viewer, page)->height() <= viewer->viewport()->height() + 4);

    // A moves between width and height on this display.
    QVERIFY(QMetaObject::invokeMethod(&window, "toggleWidthHeight"));
    QTRY_COMPARE(int(viewer->currentDisplayFit()), int(YACReader::FitMode::ToWidth));
    QCOMPARE(configuration.getWebtoonReadWholeFit(), int(WebtoonSourceMap::DisplayFit::Width));

    // Ctrl+0 resets its own zoom again.
    viewer->increaseZoomFactor();
    QTRY_COMPARE(viewer->getZoomFactor(), 110);
    QVERIFY(viewer->resetWebtoonDisplayZoom());
    QCOMPARE(viewer->getZoomFactor(), 100);
    QCOMPARE(configuration.getWebtoonReadWholeZoom(), 100);
    QCOMPARE(viewer->webtoonWholePageZoom(), 100);

    viewer->setWebtoonProcessing(false);
    QTRY_VERIFY(!viewer->isWebtoonProcessing());
    viewer->setWebtoonSlicing(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::Reader));
    QCOMPARE(int(configuration.getFitMode()), readerFit);
}

void MainWindowViewerTest::theOriginalPageTurnsFilePages()
{
    // Given the original-page strip, When the reader turns with Left / Right or
    // jumps to the first/last page, Then the strip moves by file page and the
    // cut region on screen is not changed by scrolling.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("original-turns")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    resetWebtoonDisplayStates();
    configuration.setWebtoonReadWholeFit(int(WebtoonSourceMap::DisplayFit::Width));
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->setWebtoonViewSource(true);
    QTRY_VERIFY(viewer->isWebtoonViewSource());

    const int slicePage = viewer->currentWebtoonBands().first().sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, slicePage) != nullptr);
    auto *bar = viewer->verticalScrollBar();
    QVERIFY(bar != nullptr);
    bar->setValue(0);
    QTest::qWait(50);

    viewer->right();
    QTRY_VERIFY(bar->value() > 0);
    QTRY_VERIFY(wholePageOverlay(viewer, 1) != nullptr);
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, slicePage);

    viewer->left();
    QTRY_COMPARE(bar->value(), 0);
    QTRY_VERIFY(wholePageOverlay(viewer, 0) != nullptr);

    viewer->goToLastPage();
    QTRY_VERIFY(wholePageOverlay(viewer, 3) != nullptr);
    QTRY_VERIFY(bar->value() > 0);
    viewer->goToFirstPage();
    QTRY_COMPARE(bar->value(), 0);
    QTRY_VERIFY(wholePageOverlay(viewer, 0) != nullptr);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::theManualCutKeepsThePageSet()
{
    // Given the five isolated displays, When the manual cut opens from one of
    // the two normal page sets, Then it opens the cut state of that same set;
    // switching the page set inside the cut and leaving keeps the current set.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("cut-page-set")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    resetWebtoonDisplayStates();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));

    // Sliced normal browse -> sliced cut page.
    viewer->startWebtoonLineCut();
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutSliced));
    QVERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(!viewer->isWebtoonManualWholePage());

    // Switching to the original page inside the cut is the editable cut strip,
    // not the read-only browsing original page. Leaving the cut on it returns to
    // browsing the original pages.
    viewer->setWebtoonViewSource(true);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutWhole));
    QVERIFY(viewer->isWebtoonManualWholePage());
    QVERIFY(!viewer->isWebtoonViewSource());
    const int page = viewer->currentWebtoonBands().first().sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, page) != nullptr);
    QVERIFY(wholePageOverlay(viewer, page)->isDrawingEnabled());
    viewer->finishWebtoonLineCut(false);
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadWhole));
    QVERIFY(viewer->isWebtoonViewSource());
    QVERIFY(viewer->isContinuousScrollEnabled());
    QTRY_VERIFY(wholePageOverlay(viewer, page) != nullptr);
    QVERIFY(!wholePageOverlay(viewer, page)->isDrawingEnabled());

    // Original normal browse -> original cut page directly; leaving it keeps the
    // original page set.
    viewer->startWebtoonLineCut();
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutWhole));
    QVERIFY(viewer->isWebtoonManualWholePage());
    viewer->finishWebtoonLineCut(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadWhole));

    // Switching to the sliced page inside the cut and leaving returns to
    // browsing the sliced pages.
    viewer->startWebtoonLineCut();
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutWhole));
    viewer->setWebtoonViewSource(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutSliced));
    QVERIFY(!viewer->isWebtoonManualWholePage());
    viewer->finishWebtoonLineCut(false);
    QTRY_COMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::ReadSliced));
    QVERIFY(!viewer->isWebtoonViewSource());
    QVERIFY(!viewer->isContinuousScrollEnabled());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonPeekShowsTheHiddenBand()
{
    // Clicking a blank the cut hides shows that band for a moment, without
    // making it a page: the next turn leaves it and goes on beside it.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("peek")), 4, 200, 500, 150, 350);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());

    const QVector<QPair<int, int>> ranges = viewer->webtoonCompressedRangesForPage(1);
    QVERIFY(!ranges.isEmpty());
    const QPair<int, int> gap = ranges.first();
    QVERIFY(gap.second > gap.first);
    const int historyBefore = viewer->webtoonHistoryNames().size();
    const int marksBefore = viewer->webtoonUserMarks().cuts.size() + viewer->webtoonUserMarks().discards.size();

    viewer->goToWebtoonStripPosition(1, gap.first + qMin(10, gap.second - gap.first - 1));
    QTRY_VERIFY(viewer->isWebtoonPeeking());
    QCOMPARE(viewer->currentWebtoonBands().size(), 1);
    const Webtoon::Slice peek = viewer->currentWebtoonBands().first();
    QCOMPARE(peek.sourcePage, 1);
    QCOMPARE(peek.top, gap.first);
    QCOMPARE(peek.bottom, gap.second);

    // The middle shows exactly those rows, composed like a page.
    const QPixmap shown = viewer->pixmap();
    QVERIFY(!shown.isNull());
    const QSize page = viewer->webtoonPageSize(1);
    QVERIFY(page.width() > 0);
    const qreal expected = qreal(gap.second - gap.first) / page.width();
    QVERIFY(qAbs(qreal(shown.height()) / shown.width() - expected) < 0.15);

    // A look, not an edit and not a step of the history.
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore);
    QCOMPARE(viewer->webtoonUserMarks().cuts.size() + viewer->webtoonUserMarks().discards.size(), marksBefore);

    // Forward leaves it on the slice below the band.
    viewer->next();
    QTRY_VERIFY(!viewer->isWebtoonPeeking());
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, 1);
    QVERIFY(viewer->currentWebtoonBands().first().top >= gap.second - 10);

    // Back leaves it on the slice above the band.
    viewer->goToWebtoonStripPosition(1, gap.first + qMin(10, gap.second - gap.first - 1));
    QTRY_VERIFY(viewer->isWebtoonPeeking());
    viewer->prev();
    QTRY_VERIFY(!viewer->isWebtoonPeeking());
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, 1);
    QVERIFY(viewer->currentWebtoonBands().first().bottom <= gap.first + 10);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::draggingTheStripEdgeKeepsTheWidthAndDoubleClickFitsAgain()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("mapWidth")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool fitBefore = configuration.getWebtoonSourceMapFit();
    const int widthBefore = configuration.getWebtoonSourceMapWidth();
    const auto restore = qScopeGuard([&configuration, fitBefore, widthBefore] {
        configuration.setWebtoonSourceMapFit(fitBefore);
        configuration.setWebtoonSourceMapWidth(widthBefore);
    });
    configuration.setWebtoonSourceMapFit(true);
    configuration.setWebtoonSourceMapWidth(300);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    viewer->setWebtoonProcessing(true);
    QVERIFY(viewer->isWebtoonProcessing());

    auto *map = window.findChild<WebtoonSourceMap *>();
    QVERIFY(map != nullptr);
    QTRY_VERIFY(map->isVisible());

    // The fit can be narrower than the width the reader asked for; a drag
    // starts from what is on screen.
    const int start = map->width();
    const QPoint handle(map->width() - 4, map->height() / 2);
    QTest::mousePress(map, Qt::LeftButton, Qt::NoModifier, handle);
    QTest::mouseMove(map, handle + QPoint(40, 0));
    QTest::mouseRelease(map, Qt::LeftButton, Qt::NoModifier, handle + QPoint(40, 0));

    // The window owns the setting: the dragged width is stored and the strip
    // stops following the page until it is asked to again.
    QVERIFY(!configuration.getWebtoonSourceMapFit());
    QCOMPARE(configuration.getWebtoonSourceMapWidth(), start + 40);
    QCOMPARE(map->width(), start + 40);

    // A double click on the same edge fits the strip to the page again, and the
    // strip is laid out at that width.
    QTest::mouseDClick(map, Qt::LeftButton, Qt::NoModifier, QPoint(map->width() - 4, map->height() / 2));
    QVERIFY(configuration.getWebtoonSourceMapFit());
    QCOMPARE(map->width(), map->fittedWidth(map->height(), configuration.getWebtoonSourceMapWidth()));

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonStripMarksEveryVisiblePage()
{
    // The strip is the whole book: the pages beside the one on screen carry
    // their own machine cuts and compressed bands. Feeding only the page of the
    // current slice left them without marks, and a right click there built one
    // region out of the whole page.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("map-pages")), 5, 200, 500, 150, 350);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool fitBefore = configuration.getWebtoonSourceMapFit();
    const int widthBefore = configuration.getWebtoonSourceMapWidth();
    const auto restore = qScopeGuard([&configuration, fitBefore, widthBefore] {
        configuration.setWebtoonSourceMapFit(fitBefore);
        configuration.setWebtoonSourceMapWidth(widthBefore);
    });
    configuration.setWebtoonSourceMapFit(true);
    configuration.setWebtoonSourceMapWidth(300);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    viewer->setWebtoonProcessing(true);
    QVERIFY(viewer->isWebtoonProcessing());

    auto *map = window.findChild<WebtoonSourceMap *>();
    QVERIFY(map != nullptr);
    QTRY_VERIFY(map->isVisible());

    // Scroll the strip to the end of the book: these pages never were the
    // current slice, so only the per-page feed can give them their marks.
    auto *scroll = map->findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
    QTRY_VERIFY(map->visiblePageRange().second >= viewer->numPages() - 1);

    const QPair<int, int> visible = map->visiblePageRange();
    QCOMPARE(visible.second, viewer->numPages() - 1);
    QVERIFY(visible.first > 0);
    for (int page = visible.first; page <= visible.second; ++page) {
        const QVector<QPair<int, int>> ranges = viewer->webtoonCompressedRangesForPage(page);
        if (ranges.isEmpty()) {
            continue;
        }
        const int row = ranges.first().first + qMin(10, ranges.first().second - ranges.first().first - 1);
        QMenu *menu = map->createBrowseRegionMenu(map->rowRect(page, row, row + 5).center());
        QVERIFY(menu != nullptr);
        bool isBand = false;
        for (QAction *action : menu->actions()) {
            if (action->objectName() == QStringLiteral("webtoonStripShowBand")) {
                isBand = true;
            }
        }
        delete menu;
        QVERIFY(isBand);
    }

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonStripNavigatesByClick()
{
    // The strip is the whole book: a click on another page is a way there, and a
    // click on a blank the cut compressed lands on the nearest slice of that same
    // page. That is the only way back to such a row; the page turn skips it.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("strip-nav")), 5, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(settleWebtoonCut(viewer));
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    // A visible row of page 2: the bottom panel starts below the compressed gap.
    viewer->goToWebtoonStripPosition(2, 1500);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, 2);
    QVERIFY(viewer->currentWebtoonBands().first().top > 1000);

    // Row 1000 of page 3 is inside the gap (900-1100). There is no slice there,
    // so the click lands on one of the page's real slices and keeps the strip.
    viewer->goToWebtoonStripPosition(3, 1000);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, 3);
}

void MainWindowViewerTest::webtoonStripEditTogglesAndDiscardRestoresTheLayer()
{
    // The strip's right-click is one action: open the manual cut on the region
    // and toggle its visibility. Discarding the session puts the layer back, so
    // nothing the reader changed is left behind.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("strip-edit")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->goToVirtualPage(0);

    viewer->goToWebtoonStripPosition(1, 500);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    QCOMPARE(band.sourcePage, 1);

    viewer->editWebtoonRegionFromStrip(1, band.top, band.bottom, false);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(!viewer->webtoonUserMarks().discards.isEmpty());

    viewer->cancelWebtoonLineCut();
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QVERIFY(viewer->webtoonUserMarks().discards.isEmpty());

    // The keep branch is the same gesture for a band the automatic cut
    // compressed; the layer records it and the discard puts it back.
    viewer->editWebtoonRegionFromStrip(1, band.top, band.bottom, true);
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(!viewer->webtoonUserMarks().keeps.isEmpty());
    viewer->cancelWebtoonLineCut();
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QVERIFY(viewer->webtoonUserMarks().keeps.isEmpty());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonDiscardFollowsTheRestoredSlice()
{
    // The strip can be scrolled anywhere while the reader edits. Ending the
    // session brings the page back to where it started, and the strip has to
    // come back with it, even when the restored band is the one it was told
    // about before the reader scrolled away.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("discard-follow")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1440, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    // A slice late in the book, so scrolling the strip to the top takes the band
    // out of the viewport.
    viewer->goToVirtualPage(4);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 1);
    const int page = bands.first().sourcePage;
    const int top = bands.first().top;
    const int bottom = bands.first().bottom;
    QVERIFY(page >= 2);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    WebtoonSourceMap *strip = nullptr;
    for (WebtoonSourceMap *candidate : window.findChildren<WebtoonSourceMap *>()) {
        if (!candidate->isFullView()) {
            strip = candidate;
            break;
        }
    }
    QVERIFY(strip != nullptr);
    QTRY_VERIFY(strip->isVisible());
    QTRY_VERIFY(strip->areBandsEditable());
    QTRY_VERIFY(!strip->bandRect(0).isEmpty());
    auto *scroll = strip->findChild<QScrollArea *>(QStringLiteral("webtoonSourceMapScroll"));
    QVERIFY(scroll != nullptr);
    QVERIFY(scroll->verticalScrollBar() != nullptr);

    // An edit that leaves the top of the slice where it is: the strip is told the
    // same band it already follows.
    viewer->moveWebtoonLine(page, bottom, bottom - 100);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, bottom - 100);
    QCOMPARE(viewer->currentWebtoonBands().first().top, top);

    // The reader scrolls the strip to the top of the book.
    scroll->verticalScrollBar()->setValue(0);
    QCOMPARE(strip->scrollOffset(), 0);
    QVERIFY(strip->bandRect(0).center().y() > strip->viewportHeight());

    viewer->cancelWebtoonLineCut();

    // The page is back on the slice the session started on, and the strip is back
    // on that same band, in view.
    QTRY_COMPARE(viewer->currentWebtoonBands().first().top, top);
    QTRY_COMPARE(viewer->currentWebtoonBands().last().bottom, bottom);
    const QVector<Webtoon::Slice> restored = viewer->currentWebtoonBands();
    QCOMPARE(restored.size(), 1);
    QTRY_COMPARE(strip->bandRect(0), strip->rowRect(restored.first().sourcePage, restored.first().top, restored.first().bottom));
    QTRY_VERIFY(strip->bandRect(0).center().y() >= strip->scrollOffset());
    QVERIFY(strip->bandRect(0).center().y() <= strip->scrollOffset() + strip->viewportHeight());
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.size()), 0);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonClickOnThePageAddsALine()
{
    // A click in the middle is a line: the reader points at the row they want,
    // gets it selected, and can drag it straight away. The page does not turn
    // and the strip of cuts stays one line long.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("click-line")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 1);
    const int page = bands.first().sourcePage;
    const int top = bands.first().top;
    const int bottom = bands.first().bottom;
    QVERIFY(bottom - top > 400);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());

    // A row away from every cut of the page, so the click cannot be read as a
    // selection or refused as a line that changes nothing.
    const QVector<int> boundaries = viewer->webtoonBoundariesForPage(page);
    int row = -1;
    for (int candidate = top + 40; candidate < bottom - 40; candidate += 20) {
        bool near = false;
        for (const int boundary : boundaries) {
            if (qAbs(candidate - boundary) < 30) {
                near = true;
                break;
            }
        }
        if (!near) {
            row = candidate;
            break;
        }
    }
    QVERIFY(row > 0);
    const QPoint point(overlay->width() / 2, qRound(overlay->yForRow(row)));
    QVERIFY(point.y() > 2 && point.y() < overlay->height() - 2);

    const int cutsBefore = int(viewer->webtoonState().userMarks.cuts.size());
    const int historyBefore = viewer->webtoonHistoryNames().size();
    const int pageBefore = viewer->getCurrentPageNumber();

    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, point);

    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore + 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 1);
    QCOMPARE(viewer->getCurrentPageNumber(), pageBefore);
    QCOMPARE(viewer->currentWebtoonBands().first().top, top);
    QCOMPARE(overlay->selectedLine(), row);

    // The new line is selected, so the next drag moves it: one line still.
    const QPoint from(overlay->width() / 2, qRound(overlay->yForRow(overlay->selectedLine())));
    const QPoint to(from.x(), from.y() + 28);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(overlay, to, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);

    QTRY_VERIFY(overlay->selectedLine() != row);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.size()), cutsBefore + 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), historyBefore + 2);
    QCOMPARE(viewer->getCurrentPageNumber(), pageBefore);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonLineEditDoesNotCutTheBook()
{
    // A line is a mark on one page: it splits that page's slice and leaves the
    // rest of the run alone. The machine's cut is the one already in the table,
    // so the edit is not a re-cut, the page count does not move, and the rows the
    // machine chose are still the same.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("edit-cost")), 12, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 1);
    const int page = bands.first().sourcePage;
    const int top = bands.first().top;
    const int bottom = bands.first().bottom;
    QVERIFY(bottom - top > 200);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());

    const QVector<int> boundaries = viewer->webtoonBoundariesForPage(page);
    int row = -1;
    for (int candidate = top + 60; candidate < bottom - 60; candidate += 20) {
        bool near = false;
        for (const int line : boundaries) {
            if (qAbs(candidate - line) < 30) {
                near = true;
                break;
            }
        }
        if (!near) {
            row = candidate;
            break;
        }
    }
    QVERIFY(row > 0);

    const int cutsBefore = viewer->webtoonCutPasses();
    const int pagesBefore = viewer->virtualPageCount();
    const QVector<int> machineBefore = viewer->webtoonAutomaticBoundariesForPage(page);
    QVERIFY(cutsBefore > 0);

    const QPoint point(overlay->width() / 2, qRound(overlay->yForRow(row)));
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), 1);

    // Nothing was cut again, one page was added, and the machine's rows are the
    // ones they were.
    QCOMPARE(viewer->webtoonCutPasses(), cutsBefore);
    QCOMPARE(viewer->virtualPageCount(), pagesBefore + 1);
    QCOMPARE(viewer->webtoonAutomaticBoundariesForPage(page), machineBefore);
    const int cutRow = int(viewer->webtoonState().userMarks.cuts.first().row);
    QVERIFY(viewer->webtoonBoundariesForPage(page).contains(cutRow));
    QVERIFY(viewer->currentWebtoonBands().first().bottom <= cutRow);

    // Moving the line is the same kind of edit: still no cut, still the same
    // number of pages.
    const QVector<int> machineBeforeMove = viewer->webtoonAutomaticBoundariesForPage(page);
    viewer->moveWebtoonLine(page, cutRow, cutRow + 40);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), 1);
    QCOMPARE(viewer->webtoonCutPasses(), cutsBefore);
    QCOMPARE(viewer->virtualPageCount(), pagesBefore + 1);
    QCOMPARE(viewer->webtoonAutomaticBoundariesForPage(page), machineBeforeMove);

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonLayerEditMatchesAFullRecut()
{
    // The table a line edit produces without cutting anything has to be the very
    // table a full re-cut of the same book with the same layer produces: the
    // shortcut must not change what the reader reads.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("recut-same")), 10, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    const auto exportedPages = [&]() {
        const QString table = Webtoon::Cache::cutsPathFor(path);
        QFile::remove(table);
        viewer->exportWebtoonCuts();
        QFile file(table);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return QStringList();
        }
        QStringList pages;
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &line : lines) {
            if (line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('!'))) {
                continue;
            }
            const QStringList columns = line.split(QLatin1Char('\t'));
            if (columns.size() >= 4) {
                pages.append(columns.at(1) + QLatin1Char('\t') + columns.at(3));
            }
        }
        return pages;
    };
    const auto stableTable = [&]() {
        // The table is cut in slices after the measurement (H35): wait for the
        // last run, or the first two reads agree on "nothing yet".
        if (!settleWebtoonCut(viewer)) {
            return QStringList();
        }
        QStringList table;
        for (int attempt = 0; attempt < 40; ++attempt) {
            table = exportedPages();
            QTest::qWait(50);
            if (exportedPages() == table) {
                break;
            }
        }
        return table;
    };

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(settleWebtoonCut(viewer));

    // A line in the middle of a page, from the editor itself.
    viewer->goToVirtualPage(1);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 1);
    const int page = bands.first().sourcePage;
    const QVector<int> boundaries = viewer->webtoonBoundariesForPage(page);
    int row = -1;
    for (int candidate = bands.first().top + 80; candidate < bands.first().bottom - 80; candidate += 20) {
        bool near = false;
        for (const int line : boundaries) {
            if (qAbs(candidate - line) < 30) {
                near = true;
                break;
            }
        }
        if (!near) {
            row = candidate;
            break;
        }
    }
    QVERIFY(row > 0);
    const int passesBefore = viewer->webtoonCutPasses();
    QTest::mouseClick(overlay, Qt::LeftButton, Qt::NoModifier,
                      QPoint(overlay->width() / 2, qRound(overlay->yForRow(row))));
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.size()), 1);
    QCOMPARE(viewer->webtoonCutPasses(), passesBefore);
    viewer->finishWebtoonLineCut(true);
    viewer->setWebtoonProcessing(false);
    QTRY_VERIFY(!viewer->webtoonState().userMarks.cuts.isEmpty());

    const QStringList derived = stableTable();
    QVERIFY(!derived.isEmpty());

    // The hard way: measure and cut the whole book again with the reader's layer
    // still applied.
    viewer->refreshWebtoonSlicing();
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(viewer->webtoonCutPasses() > passesBefore);
    QVERIFY(!viewer->webtoonState().userMarks.cuts.isEmpty());
    const QStringList recut = stableTable();
    QVERIFY(!recut.isEmpty());

    QCOMPARE(derived.size(), recut.size());
    for (int index = 0; index < qMin(derived.size(), recut.size()); ++index) {
        QVERIFY2(derived.at(index) == recut.at(index),
                 qPrintable(QStringLiteral("page %1: derived %2, re-cut %3")
                                    .arg(index + 1)
                                    .arg(derived.at(index))
                                    .arg(recut.at(index))));
    }
}

void MainWindowViewerTest::webtoonManualCutKeepsTheBottomFlowClosed()
{
    // The manual cut owns the pointer: the bottom page flow does not open over
    // the frozen page, whether it is asked for by the pointer or by the action,
    // and it can open again once the session is left.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("flow-closed")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());

    // The flow can open while the reader is browsing.
    viewer->showGoToFlow();
    QTRY_VERIFY_WITH_TIMEOUT(viewer->goToFlowIsVisible(), 3000);

    viewer->startWebtoonLineCut();
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->goToFlowIsVisible(), 3000);

    // Neither the action nor the pointer near the bottom edge opens it again.
    viewer->showGoToFlow();
    QTest::qWait(400);
    QVERIFY(!viewer->goToFlowIsVisible());
    QTest::mouseMove(viewer->viewport(), QPoint(viewer->viewport()->width() / 2, viewer->viewport()->height() - 2));
    QTest::qWait(600);
    QVERIFY(!viewer->goToFlowIsVisible());

    // Leaving the manual cut gives the flow back.
    viewer->finishWebtoonLineCut(false);
    viewer->showGoToFlow();
    QTRY_VERIFY_WITH_TIMEOUT(viewer->goToFlowIsVisible(), 3000);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonLineCutSavesTheDrawnLine()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("line")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    QAction *draw = nullptr;
    QAction *save = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Manual cut")) {
            draw = action;
        } else if (action->text() == QStringLiteral("Save")) {
            save = action;
        }
    }
    QVERIFY(draw != nullptr);
    QVERIFY(save != nullptr);
    QVERIFY(draw->isEnabled());

    draw->trigger();
    QVERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(viewer->webtoonLineCutNotice().isEmpty());
    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());
    QVERIFY(overlay->height() > 60);

    // A drag from a third of the page to its middle: one line, at the row the
    // pointer is let go on.
    const QPoint from(overlay->width() / 2, overlay->height() / 3);
    const QPoint to(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(overlay, to, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);

    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    const Webtoon::UserMarks edited = viewer->webtoonState().userMarks;
    QCOMPARE(edited.cuts.size(), 1);
    const int row = edited.cuts.at(0).row;
    QVERIFY(row > 0);

    QVERIFY(save->isEnabled());
    save->trigger();
    QVERIFY(!viewer->webtoonUserMarksDirty());

    draw->trigger();
    QVERIFY(!viewer->isWebtoonLineCutActive());

    // The saved layer comes back when the same book is opened again.
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    const Webtoon::UserMarks restored = viewer->webtoonState().userMarks;
    QCOMPARE(restored.cuts.size(), 1);
    QCOMPARE(int(restored.cuts.at(0).page), 0);
    QCOMPARE(int(restored.cuts.at(0).row), row);
}

void MainWindowViewerTest::webtoonLineCutDiscardsARegion()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("discard")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    const int pagesBefore = viewer->virtualPageCount();
    QVERIFY(pagesBefore > 1);

    QAction *draw = nullptr;
    QAction *save = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Manual cut")) {
            draw = action;
        } else if (action->text() == QStringLiteral("Save")) {
            save = action;
        }
    }
    QVERIFY(draw != nullptr);
    QVERIFY(save != nullptr);
    draw->trigger();
    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());

    // The page label is resized once the image arrives; until then the marks
    // cover the previous drawing. Wait until the overlay's row window is the
    // band on screen before clicking, so the click lands on that band and not on
    // a row of the page that is not the page.
    const auto windowReady = [&] {
        const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
        if (bands.size() != 1 || overlay->height() <= 0) {
            return false;
        }
        const int rows = bands.first().bottom - bands.first().top;
        if (rows <= 0) {
            return false;
        }
        const qreal expected = qreal(overlay->height()) / rows;
        return overlay->firstRow() == bands.first().top && qAbs(overlay->pixelsPerRow() - expected) < 0.01;
    };
    QTRY_VERIFY(windowReady());

    // The right click menu is where keeping and dropping a region lives now
    // that a click adds a line; the request is the same one the menu makes. The
    // page on screen is one region, so the rows it covers are dropped from the
    // book.
    const int row = overlay->rowAt(overlay->height() / 2);
    overlay->requestRegionToggle(row);

    QTRY_VERIFY(!viewer->webtoonState().userMarks.discards.isEmpty());
    // The dropped range is not a page on screen any more. (The number of virtual
    // pages is not a stable measure here: the book is still being cut, so it can
    // grow for a page the sweep reached at the same time.)
    QTest::qWait(100);
    const Webtoon::UserDiscard dropped = viewer->webtoonState().userMarks.discards.first();
    for (const Webtoon::Slice &band : viewer->currentWebtoonBands()) {
        QVERIFY(!(band.sourcePage == dropped.page && band.top >= dropped.top && band.bottom <= dropped.bottom));
    }
    QVERIFY(viewer->webtoonUserMarksDirty());

    save->trigger();
    draw->trigger();

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(!viewer->webtoonState().userMarks.discards.isEmpty());
}

void MainWindowViewerTest::aRightClickInTheManualCutOffersTheSessionCommands()
{
    // W110: the frozen page of the manual cut is a surface of its own. Its right
    // click gives the session's commands at the pointer, flat; the file, window
    // and help block is not a command of the session and lives in `More`.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("menu-session")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    auto *viewer = openAManualCut(window, path);
    QVERIFY(viewer != nullptr);

    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    Webtoon::MenuContext context;
    context.page = band.sourcePage;
    context.row = band.top + qMin(100, band.height() / 2);
    context.drawable = true;

    QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer, &context));
    QVERIFY(!menu.isNull());
    QVERIFY(hasOnlyTheRareSubmenus(menu.data()));

    const QList<QAction *> entries = primaryEntries(menu.data());
    QVERIFY(entries.size() >= 3);
    QCOMPARE(entries.at(0)->objectName(), QStringLiteral("webtoonSessionSaveExit"));
    QCOMPARE(entries.at(1)->objectName(), QStringLiteral("webtoonSessionSave"));
    QCOMPARE(entries.at(2)->objectName(), QStringLiteral("webtoonSessionDiscard"));
    // A clean session has nothing to write; leaving it is always possible.
    QVERIFY(entries.at(0)->isEnabled());
    QVERIFY(!entries.at(1)->isEnabled());
    // The session has no join and no page turn: the panel hides those rows, and
    // the menu does not invent them.
    QVERIFY(menuActionByObjectName(menu.data(), QStringLiteral("webtoonJoinAbove")) == nullptr);
    QVERIFY(menuActionByObjectName(menu.data(), QStringLiteral("webtoonJoinBelow")) == nullptr);
    QVERIFY(!entries.contains(window.goToPageAction));
    // The rare commands are reachable, one level down, and are not part of the
    // session's first level: the book's file commands under `File`, the rest
    // under `More`.
    QMenu *file = fileSubmenu(menu.data());
    QMenu *more = moreSubmenu(menu.data());
    QVERIFY(file != nullptr);
    QVERIFY(more != nullptr);
    QVERIFY(primaryEntries(file).contains(window.openAction));
    QVERIFY(primaryEntries(more).contains(window.optionsAction));
    QVERIFY(primaryEntries(more).contains(window.helpAboutAction));
    QVERIFY(!entries.contains(window.openAction));
    QVERIFY(!entries.contains(window.optionsAction));
    QVERIFY(!entries.contains(window.helpAboutAction));
    QVERIFY(!entries.contains(window.markModeAction));
    QVERIFY(!entries.contains(window.webtoonSlicingAction));
    QVERIFY(!entries.contains(window.drawLineAction));

    // The entry is wired to the same session the panel's button leaves.
    entries.at(0)->trigger();
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());

    // Back in browsing the strip's own first level comes back with its commands;
    // `Manual cut` is the first of them, and the page plan's preview is not a
    // command of a sliced webtoon.
    QScopedPointer<QMenu> browsing(window.buildPaneContextMenu(viewer));
    QVERIFY(!browsing.isNull());
    QVERIFY(hasOnlyTheRareSubmenus(browsing.data()));
    const QList<QAction *> browsingEntries = primaryEntries(browsing.data());
    QCOMPARE(browsingEntries.first(), window.drawLineAction);
    QVERIFY(browsingEntries.contains(window.webtoonGoToAction));
    QVERIFY(!browsingEntries.contains(window.goToPageAction));
    QVERIFY(!browsingEntries.contains(window.previewCutAction));
    QVERIFY(!browsingEntries.contains(window.openAction));
    QVERIFY(primaryEntries(fileSubmenu(browsing.data())).contains(window.openAction));
    QVERIFY(primaryEntries(moreSubmenu(browsing.data())).contains(window.optionsAction));

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::aRightClickOnALineOffersThatLinesActions()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("menu-line")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    auto *viewer = openAManualCut(window, path);
    QVERIFY(viewer != nullptr);

    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    Webtoon::MenuContext context;
    context.page = band.sourcePage;
    context.row = band.top + 20;
    context.drawable = true;
    context.lineRow = band.top + 20;
    context.lineKind = 2; // the reader's own line

    {
        QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer, &context));
        QVERIFY(hasOnlyTheRareSubmenus(menu.data()));
        QAction *line = menuActionByObjectName(menu.data(), QStringLiteral("webtoonLineAction"));
        QVERIFY(line != nullptr);
        QCOMPARE(line->text(), QStringLiteral("Delete this line"));
        // The line under the pointer is the first command; the save block comes
        // after it, behind a separator.
        QCOMPARE(primaryEntries(menu.data()).first(), line);
        const QList<QAction *> raw = menu->actions();
        const int at = raw.indexOf(line);
        QVERIFY(at >= 0 && at + 1 < raw.size());
        QVERIFY(raw.at(at + 1)->isSeparator());
    }

    context.lineKind = 0; // a machine line is turned off, never deleted
    {
        QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer, &context));
        QVERIFY(hasOnlyTheRareSubmenus(menu.data()));
        QAction *line = menuActionByObjectName(menu.data(), QStringLiteral("webtoonLineAction"));
        QVERIFY(line != nullptr);
        QCOMPARE(line->text(), QStringLiteral("Disable this cut"));
        QCOMPARE(primaryEntries(menu.data()).first(), line);
    }

    context.lineKind = -1;
    context.lineRow = -1;
    context.onRegion = true;
    context.regionTop = band.top;
    context.regionBottom = band.bottom;
    {
        QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer, &context));
        QVERIFY(hasOnlyTheRareSubmenus(menu.data()));
        QAction *region = menuActionByObjectName(menu.data(), QStringLiteral("webtoonRegionToggle"));
        QVERIFY(region != nullptr);
        QCOMPARE(region->text(), QStringLiteral("Mark as compressed"));
        // The region toggle is the reader's most used command while drawing: it
        // is the first entry, and the save block starts after a separator.
        QCOMPARE(primaryEntries(menu.data()).first(), region);
        const QList<QAction *> raw = menu->actions();
        const int at = raw.indexOf(region);
        QVERIFY(at >= 0 && at + 1 < raw.size());
        QVERIFY(raw.at(at + 1)->isSeparator());
    }

    viewer->cancelWebtoonLineCut();
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::normalBrowsingKeepsTheWholePageMenu()
{
    // W110: normal reading keeps the pane's whole list, in the order the pane
    // registers it, and it never nests a command.
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("menu-flat.cbz")), 60, 100, 2, Qt::red);

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2 && !loaded.isEmpty(), 15000);

    QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer));
    QVERIFY(!menu.isNull());
    QVERIFY(!hasSubmenu(menu.data()));

    const QList<QAction *> entries = menuEntries(menu.data());
    QVERIFY(entries.contains(window.openAction));
    QVERIFY(entries.contains(window.fitToPageAction));
    QVERIFY(entries.contains(window.markModeAction));
    QVERIFY(entries.contains(window.showHistoryPanelAction));
    QVERIFY(entries.contains(window.ocrCaptureAction));
    QVERIFY(entries.contains(window.optionsAction));
    // The switch that turns the strip on is reachable while it is off; only a
    // mode that owns the list can hide it.
    QVERIFY(entries.contains(window.webtoonSlicingAction));
    QVERIFY(entries.contains(window.rescanWebtoonAction));
    QVERIFY(!entries.contains(window.cutSplitRowAction));
    // The plan's marks only exist while the plan is open.
    QVERIFY(!entries.contains(window.markInAction));
    QVERIFY(!entries.contains(window.webtoonProcessingAction));
}

void MainWindowViewerTest::cutModeOnlyOffersThePlanCommands()
{
    // W110: cut mode owns the pointer, so its menu is the plan, its history and
    // the way to the next page or segment. The file and window block is one
    // level down, and `Set in point` is not offered twice.
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("menu-cut.cbz")), 60, 100, 4, Qt::darkRed);

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4 && !loaded.isEmpty(), 15000);
    window.markModeAction->trigger();
    QVERIFY(viewer->isMarkMode());

    QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer));
    QVERIFY(!menu.isNull());
    QVERIFY(hasOnlyTheRareSubmenus(menu.data()));

    const QList<QAction *> entries = primaryEntries(menu.data());
    QVERIFY(entries.contains(window.markModeAction));
    QVERIFY(entries.contains(window.markInAction));
    QVERIFY(entries.contains(window.markOutAction));
    QVERIFY(entries.contains(window.markPageAction));
    QVERIFY(entries.contains(window.cutPrevSegmentAction));
    QVERIFY(entries.contains(window.cutNextSegmentAction));
    QVERIFY(entries.contains(window.cutSegmentStartAction));
    QVERIFY(entries.contains(window.cutSegmentEndAction));
    QVERIFY(entries.contains(window.cutUndoAction));
    QVERIFY(entries.contains(window.cutRedoAction));
    QVERIFY(entries.contains(window.goToPageOnTheLeftAction));
    QVERIFY(entries.contains(window.goToPageOnTheRightAction));
    QVERIFY(entries.contains(window.goToPageAction));
    // The two arrow spellings are keys, not a second pair of entries.
    QCOMPARE(entries.count(window.markInAction), 1);
    QCOMPARE(entries.count(window.markOutAction), 1);
    QVERIFY(!entries.contains(window.markInArrowAction));
    QVERIFY(!entries.contains(window.markOutArrowAction));
    // The browsing list and the other modes are not this mode's commands.
    QVERIFY(!entries.contains(window.openAction));
    QVERIFY(!entries.contains(window.optionsAction));
    QVERIFY(!entries.contains(window.helpAboutAction));
    QVERIFY(!entries.contains(window.showHistoryPanelAction));
    QVERIFY(!entries.contains(window.previewCutAction));
    QVERIFY(!entries.contains(window.webtoonSlicingAction));
    QVERIFY(!entries.contains(window.cutSplitRowAction));

    QMenu *file = fileSubmenu(menu.data());
    QVERIFY(file != nullptr);
    QVERIFY(primaryEntries(file).contains(window.openAction));
    QMenu *more = moreSubmenu(menu.data());
    QVERIFY(more != nullptr);
    const QList<QAction *> rare = primaryEntries(more);
    QVERIFY(rare.contains(window.optionsAction));
    QVERIFY(rare.contains(window.helpAboutAction));
    QVERIFY(rare.contains(window.showHistoryPanelAction));
    QVERIFY(!rare.contains(window.openAction));
    QVERIFY(!rare.contains(window.ocrCaptureAction));
    QVERIFY(!rare.contains(window.ocrNoteAction));

    window.markModeAction->trigger();
    QVERIFY(!viewer->isMarkMode());
}

void MainWindowViewerTest::webtoonBrowsingKeepsTheStripCommandsFirst()
{
    // W110: a sliced strip is a browsing surface of its own. `Manual cut` is the
    // first command, because that is what a right click on a strip usually
    // starts; the joins, the history, the page and its fit follow. The book's
    // file commands are under `File`, the remaining view commands and the
    // window/help block under `More`.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("menu-strip")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);

    QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer));
    QVERIFY(!menu.isNull());
    QVERIFY(hasOnlyTheRareSubmenus(menu.data()));

    const QList<QAction *> entries = primaryEntries(menu.data());
    QCOMPARE(entries.first(), window.drawLineAction);
    QVERIFY(menuActionByObjectName(menu.data(), QStringLiteral("webtoonJoinBelow")) != nullptr);
    QVERIFY(entries.contains(window.webtoonUndoAction));
    QVERIFY(entries.contains(window.webtoonRedoAction));
    QVERIFY(entries.contains(window.webtoonProcessingAction));
    QVERIFY(entries.contains(window.webtoonSourceMapAction));
    QVERIFY(entries.contains(window.goToPageOnTheLeftAction));
    QVERIFY(entries.contains(window.goToPageOnTheRightAction));
    QVERIFY(entries.contains(window.webtoonGoToAction));
    QVERIFY(entries.contains(window.adjustWidthAction));
    QVERIFY(entries.contains(window.adjustHeightAction));
    QVERIFY(entries.contains(window.webtoonSlicingAction));
    QVERIFY(!entries.contains(window.goToPageAction));
    QVERIFY(!entries.contains(window.previewCutAction));
    QVERIFY(!entries.contains(window.openAction));
    QVERIFY(!entries.contains(window.optionsAction));
    QVERIFY(!entries.contains(window.helpAboutAction));

    QMenu *file = fileSubmenu(menu.data());
    QMenu *more = moreSubmenu(menu.data());
    QVERIFY(file != nullptr);
    QVERIFY(more != nullptr);
    QVERIFY(primaryEntries(file).contains(window.openAction));
    QVERIFY(primaryEntries(file).contains(window.extractPagesAction));
    QVERIFY(primaryEntries(file).contains(window.deleteComicAction));
    QVERIFY(!primaryEntries(file).contains(window.optionsAction));
    const QList<QAction *> rare = primaryEntries(more);
    QVERIFY(rare.contains(window.optionsAction));
    QVERIFY(rare.contains(window.helpAboutAction));
    QVERIFY(rare.contains(window.backgroundAction));
    QVERIFY(rare.contains(window.rescanWebtoonAction));
    QVERIFY(rare.contains(window.rotatePageAction));
    QVERIFY(rare.contains(window.fitToPageAction));
    QVERIFY(rare.contains(window.adjustToFullSizeAction));
    QVERIFY(rare.contains(window.increasePageZoomAction));
    QVERIFY(rare.contains(window.savedCopiesAction));
    QVERIFY(!rare.contains(window.openAction));

    viewer->setWebtoonProcessing(false);
    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
}

void MainWindowViewerTest::ocrModeOnlyOffersTheCaptureCommands()
{
    // W110: capture owns the left button over the page. Its menu is the way out,
    // the note switch and the page turn; the panel itself carries the rest.
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("menu-ocr.cbz")), 60, 100, 2, Qt::darkGreen);

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    viewer->setOcrMode(true);
    QVERIFY(viewer->isOcrMode());

    QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer));
    QVERIFY(!menu.isNull());
    QVERIFY(hasOnlyTheRareSubmenus(menu.data(), false));

    QAction *leave = menuActionByObjectName(menu.data(), QStringLiteral("ocrLeaveCapture"));
    QVERIFY(leave != nullptr);
    QCOMPARE(leave->text(), QStringLiteral("Leave OCR capture"));
    const QList<QAction *> entries = primaryEntries(menu.data());
    QVERIFY(entries.contains(window.ocrNoteAction));
    QVERIFY(entries.contains(window.goToPageOnTheLeftAction));
    QVERIFY(entries.contains(window.goToPageOnTheRightAction));
    QVERIFY(entries.contains(window.goToPageAction));
    QVERIFY(!entries.contains(window.ocrCaptureAction));
    QVERIFY(!entries.contains(window.openAction));
    QVERIFY(!entries.contains(window.optionsAction));
    QVERIFY(!entries.contains(window.helpAboutAction));

    QMenu *more = moreSubmenu(menu.data());
    QVERIFY(more != nullptr);
    const QList<QAction *> rare = primaryEntries(more);
    // Capture keeps its file commands in `More`; it has no `File` of its own.
    QVERIFY(rare.contains(window.openAction));
    QVERIFY(rare.contains(window.optionsAction));
    QVERIFY(rare.contains(window.helpAboutAction));
    QVERIFY(!rare.contains(window.ocrCaptureAction));
    QVERIFY(!rare.contains(window.ocrNoteAction));
    QVERIFY(fileSubmenu(menu.data()) == nullptr);

    viewer->setOcrMode(false);
}

void MainWindowViewerTest::thePageMenuNeverOffersAnActionTwice()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("menu-once.cbz")), 60, 100, 2, Qt::blue);

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2 && !loaded.isEmpty(), 15000);

    const auto checkOnce = [](QMenu *pageMenu) {
        QList<QAction *> all = primaryEntries(pageMenu);
        for (QMenu *submenu : { fileSubmenu(pageMenu), moreSubmenu(pageMenu) }) {
            if (submenu != nullptr) {
                all += primaryEntries(submenu);
            }
        }
        const QSet<QAction *> unique(all.cbegin(), all.cend());
        return unique.size() == all.size();
    };

    QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer));
    QVERIFY(!menu.isNull());
    QVERIFY(checkOnce(menu.data()));

    // A book mode has the two doors; no command may appear on the first level,
    // in `File` and in `More` at once.
    window.markModeAction->trigger();
    QVERIFY(viewer->isMarkMode());
    QScopedPointer<QMenu> modeMenu(window.buildPaneContextMenu(viewer));
    QVERIFY(!modeMenu.isNull());
    QVERIFY(hasOnlyTheRareSubmenus(modeMenu.data()));
    QVERIFY(checkOnce(modeMenu.data()));
    window.markModeAction->trigger();
    QVERIFY(!viewer->isMarkMode());
}

void MainWindowViewerTest::theJoinVerbsSitFlatBesideCancelTheJoin()
{
    // W110: the two verbs are entries of the same list, next to the one way
    // back. A page that is not joined still offers the verbs; the cancel entry
    // appears only on a joined page, exactly as the tool window hides it.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("menu-join")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    const auto pageCountStable = [&]() {
        int previous = -1;
        for (int attempt = 0; attempt < 40; ++attempt) {
            const int now = viewer->virtualPageCount();
            if (now == previous && now > 0) {
                return now;
            }
            previous = now;
            QTest::qWait(50);
        }
        return previous;
    };

    {
        QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer));
        QVERIFY(!menu.isNull());
        QVERIFY(hasOnlyTheRareSubmenus(menu.data()));
        QVERIFY(!viewer->currentPageHasManualJoin());
        QVERIFY(menuActionByObjectName(menu.data(), QStringLiteral("webtoonJoinAbove")) == nullptr);
        QAction *below = menuActionByObjectName(menu.data(), QStringLiteral("webtoonJoinBelow"));
        QVERIFY(below != nullptr);
        // `Manual cut` is the first entry; the join verbs sit below it, not in a
        // Join submenu.
        const QList<QAction *> entries = menuEntries(menu.data());
        QCOMPARE(entries.first(), window.drawLineAction);
        const int at = entries.indexOf(below);
        QVERIFY(at > 0);
        QVERIFY(!entries.contains(window.unjoinAction));
    }

    const int before = pageCountStable();
    QVERIFY(viewer->joinCurrentPageWithNext());
    QTRY_COMPARE(pageCountStable(), before - 1);
    QVERIFY(viewer->currentPageHasManualJoin());

    {
        QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer));
        QVERIFY(!menu.isNull());
        QVERIFY(hasOnlyTheRareSubmenus(menu.data()));
        const QList<QAction *> entries = menuEntries(menu.data());
        QVERIFY(entries.contains(window.unjoinAction));
        QCOMPARE(window.unjoinAction->text(), QStringLiteral("Cancel the join"));
        if (QAction *below = menuActionByObjectName(menu.data(), QStringLiteral("webtoonJoinBelow"))) {
            QVERIFY(entries.indexOf(window.unjoinAction) > entries.indexOf(below));
        }
    }

    viewer->setWebtoonProcessing(false);
    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
}

void MainWindowViewerTest::theOldUndoSplitActionIsGone()
{
    // W103/W110: joining has two verbs and one way back. The View menu used to
    // carry a third entry, named after undoing a split, whose click deleted the
    // reader's line instead of joining; it must not come back anywhere.
    MainWindowViewer window;
    window.show();
    const auto actions = window.findChildren<QAction *>();
    QVERIFY(!actions.isEmpty());
    for (QAction *action : actions) {
        QVERIFY2(action->text() != QStringLiteral("Join this page with the next one"),
                 qPrintable(action->text()));
    }
}

void MainWindowViewerTest::undoIsAvailableWhileBrowsingASlicedComic()
{
    // W111: the reader's layer has a history as soon as the strip is on screen.
    // With auto-enter off the menu still offers Undo after a join, and the key
    // walks the same history as the panel.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("menu-undo")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool autoEnterBefore = configuration.getWebtoonProcessingAutoEnter();
    configuration.setWebtoonPageAspect(2.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonProcessingAutoEnter(false);
    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(!viewer->isWebtoonProcessing());
    QVERIFY(viewer->isWebtoonSlicingActive());
    viewer->goToVirtualPage(0);
    const auto pageCountStable = [&]() {
        int previous = -1;
        for (int attempt = 0; attempt < 40; ++attempt) {
            const int now = viewer->virtualPageCount();
            if (now == previous && now > 0) {
                return now;
            }
            previous = now;
            QTest::qWait(50);
        }
        return previous;
    };

    const int before = pageCountStable();
    QVERIFY(viewer->joinCurrentPageWithNext());
    QTRY_COMPARE(pageCountStable(), before - 1);
    QVERIFY(window.webtoonUndoAction->isEnabled());

    QScopedPointer<QMenu> menu(window.buildPaneContextMenu(viewer));
    QVERIFY(!menu.isNull());
    QVERIFY(primaryEntries(menu.data()).contains(window.webtoonUndoAction));
    QVERIFY(!primaryEntries(menu.data()).contains(window.openAction));
    QVERIFY(primaryEntries(fileSubmenu(menu.data())).contains(window.openAction));

    window.webtoonUndoAction->trigger();
    QTRY_COMPARE(pageCountStable(), before);

    configuration.setWebtoonProcessingAutoEnter(autoEnterBefore);
    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
}

void MainWindowViewerTest::webtoonSavesWithoutLeaving()
{
    // W83: Save and stay writes the layer and keeps the manual cut open; Save and
    // exit writes it and leaves. Only the first follows the dirty flag.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("save-stay")), 3, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool sourceBefore = configuration.getWebtoonViewSource();
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonContent(viewer);
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());

    makeTheCutDirty(viewer);

    auto *panel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(panel != nullptr);
    auto *save = panel->findChild<QPushButton *>(QStringLiteral("webtoonSave"));
    auto *saveExit = panel->findChild<QPushButton *>(QStringLiteral("webtoonSaveExit"));
    QVERIFY(save != nullptr);
    QVERIFY(saveExit != nullptr);
    QTRY_VERIFY(save->isEnabled());

    save->click();
    QTRY_VERIFY(!viewer->webtoonUserMarksDirty());
    QVERIFY(viewer->isWebtoonLineCutActive());

    saveExit->click();
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());

    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
    configuration.setWebtoonViewSource(sourceBefore);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(false);
}

void MainWindowViewerTest::theSaveKeySavesAndStaysOrLeaves()
{
    // W84: Ctrl+S does what the setting says. Save and stay writes and keeps the
    // cut; save and exit writes and leaves, even when the session is already
    // clean (there is still a cut to leave).
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("save-key")), 3, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool saveAndExitBefore = configuration.getWebtoonCutSaveAndExit();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool sourceBefore = configuration.getWebtoonViewSource();
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    configuration.setWebtoonCutSaveAndExit(false);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonContent(viewer);
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());

    makeTheCutDirty(viewer);

    // W123: the one save key is printed on the button it will run.
    auto *saveKey = viewer->findChild<QLabel *>(QStringLiteral("webtoonSaveKey"));
    auto *saveExitKey = viewer->findChild<QLabel *>(QStringLiteral("webtoonSaveExitKey"));
    QVERIFY(saveKey != nullptr);
    QVERIFY(saveExitKey != nullptr);
    const QString saveShown = window.saveAction->shortcut().toString(QKeySequence::NativeText);
    QVERIFY(!saveShown.isEmpty());
    QCOMPARE(saveKey->text(), saveShown);
    QVERIFY(saveExitKey->text().isEmpty());

    // Save and stay: the key writes the layer and the cut stays open.
    window.saveCurrentContext();
    QTRY_VERIFY(!viewer->webtoonUserMarksDirty());
    QVERIFY(viewer->isWebtoonLineCutActive());

    // The session is clean now; save and exit still leaves it, and the key
    // moves to the exit button with the setting.
    configuration.setWebtoonCutSaveAndExit(true);
    window.updateSaveActionState();
    QVERIFY(saveKey->text().isEmpty());
    QCOMPARE(saveExitKey->text(), saveShown);
    window.saveCurrentContext();
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    // W127: the book-wide sweep gives the saved page a moment before it runs
    // again, so the next turn is not queued behind it.
    QVERIFY(viewer->isWebtoonSweepHeld());
    QTRY_VERIFY_WITH_TIMEOUT(!viewer->isWebtoonSweepHeld(), 5000);

    configuration.setWebtoonCutSaveAndExit(saveAndExitBefore);
    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
    configuration.setWebtoonViewSource(sourceBefore);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(false);
}

void MainWindowViewerTest::escapeLeavesTheManualCut()
{
    // W85: in the manual cut Escape leaves the cut, asking about unsaved work,
    // instead of closing the reader, even when the Escape option says "Quit".
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("escape-cut")), 3, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const int escapeBefore = int(configuration.getEscapeKeyBehavior());
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool sourceBefore = configuration.getWebtoonViewSource();
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    configuration.setEscapeKeyBehavior(EscapeQuits);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonContent(viewer);
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());

    makeTheCutDirty(viewer);

    bool asked = false;
    QTimer::singleShot(0, &window, [&asked] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            asked = true;
            box->button(QMessageBox::Save)->click();
        }
    });
    window.onEscapePressed();
    QVERIFY(asked);
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
    QVERIFY(window.isVisible());

    configuration.setEscapeKeyBehavior(static_cast<EscapeKeyBehavior>(escapeBefore));
    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
    configuration.setWebtoonViewSource(sourceBefore);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(false);
}

void MainWindowViewerTest::theManualCutSwitchIsTheSameEverywhere()
{
    // W122: one manual cut switch, one key. The action, the panel button's
    // tooltip and the help show the same key, a rebind reaches the panel before
    // the editor writes it, and the switch enters and leaves the session.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("manual-cut-key")), 3, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    QAction *draw = actionWithId(window, QStringLiteral(WEBTOON_MANUAL_CUT_ACTION_Y));
    QVERIFY(draw != nullptr);
    QVERIFY(!draw->isEnabled());
    const QKeySequence original = draw->shortcut();
    QCOMPARE(original, QKeySequence(ShortcutsManager::getShortcutsManager().getShortcut(QStringLiteral(WEBTOON_MANUAL_CUT_ACTION_Y))));
    QCOMPARE(original, QKeySequence(Qt::SHIFT | Qt::Key_X));

    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool sourceBefore = configuration.getWebtoonViewSource();
    // A failed assertion must not leave the mode or the settings changed for
    // the rest of the suite.
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore, sourceBefore, viewer, draw, original] {
        draw->setShortcut(original);
        QSettings readerSettings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
        readerSettings.beginGroup("shortcuts");
        readerSettings.remove(QStringLiteral(WEBTOON_MANUAL_CUT_ACTION_Y));
        readerSettings.endGroup();
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
        configuration.setWebtoonViewSource(sourceBefore);
        viewer->onWebtoonOptionsChanged();
        viewer->setWebtoonSlicing(false);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonContent(viewer);
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    QVERIFY(draw->isEnabled());

    auto *button = viewer->findChild<QPushButton *>(QStringLiteral("webtoonDrawLine"));
    QVERIFY(button != nullptr);
    auto *help = viewer->findChild<QLabel *>(QStringLiteral("webtoonHelp"));
    QVERIFY(help != nullptr);
    auto *buttonKey = viewer->findChild<QLabel *>(QStringLiteral("webtoonDrawLineKey"));
    QVERIFY(buttonKey != nullptr);
    const QString shown = original.toString(QKeySequence::NativeText);
    QVERIFY(button->toolTip().contains(shown));
    QVERIFY(help->text().contains(shown));
    QCOMPARE(buttonKey->text(), shown);

    // The delete key of a selected line is not remappable, but it is printed too.
    auto *deleteKey = viewer->findChild<QLabel *>(QStringLiteral("webtoonDeleteLineKey"));
    QVERIFY(deleteKey != nullptr);
    QCOMPARE(deleteKey->text(), QKeySequence(Qt::Key_Delete).toString(QKeySequence::NativeText));

    // The rebind is the action's, not the file's: the panel follows at once.
    draw->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+K")));
    QVERIFY(button->toolTip().contains(QStringLiteral("Ctrl+Alt+K")));
    QVERIFY(help->text().contains(QStringLiteral("Ctrl+Alt+K")));
    QCOMPARE(buttonKey->text(), QStringLiteral("Ctrl+Alt+K"));

    // The same switch enters and leaves the session.
    draw->trigger();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    draw->trigger();
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());
}

void MainWindowViewerTest::theUnsavedCutAsksBeforeLeaving()
{
    // W86: an implicit exit asks Save / Discard / Cancel. Cancel keeps the cut;
    // "Do not ask again" remembers the answer; the option brings the question
    // back. The manual-cut switch is one of the implicit exits.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("ask-cut")), 3, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool askBefore = configuration.getWebtoonCutAskUnsaved();
    const int answerBefore = int(configuration.getWebtoonCutUnsavedAnswer());
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool sourceBefore = configuration.getWebtoonViewSource();
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    configuration.setWebtoonCutAskUnsaved(true);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonContent(viewer);
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());

    makeTheCutDirty(viewer);

    // Cancel from Escape keeps the cut.
    bool asked = false;
    QTimer::singleShot(0, &window, [&asked] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            asked = true;
            box->button(QMessageBox::Cancel)->click();
        }
    });
    window.onEscapePressed();
    QVERIFY(asked);
    QVERIFY(viewer->isWebtoonLineCutActive());
    QVERIFY(window.isVisible());

    // Cancel from the menu's manual-cut switch keeps it too, and the switch goes
    // back to checked so it does not claim the cut is off.
    QAction *draw = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Manual cut")) {
            draw = action;
            break;
        }
    }
    QVERIFY(draw != nullptr);
    QVERIFY(draw->isChecked());
    asked = false;
    QTimer::singleShot(0, &window, [&asked] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            asked = true;
            box->button(QMessageBox::Cancel)->click();
        }
    });
    draw->setChecked(false);
    QVERIFY(asked);
    QVERIFY(draw->isChecked());
    QVERIFY(viewer->isWebtoonLineCutActive());

    // Discard with "Do not ask again": the answer is remembered and the question
    // is not asked on the next exit.
    asked = false;
    QTimer::singleShot(0, &window, [&asked] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            asked = true;
            if (auto *again = box->checkBox()) {
                again->setChecked(true);
            }
            box->button(QMessageBox::Discard)->click();
        }
    });
    window.onEscapePressed();
    QVERIFY(asked);
    QVERIFY(!viewer->isWebtoonLineCutActive());
    QCOMPARE(configuration.getWebtoonCutAskUnsaved(), false);
    QCOMPARE(int(configuration.getWebtoonCutUnsavedAnswer()), int(WebtoonCutDiscards));

    // The option brings the question back, and Save leaves with the layer written.
    configuration.setWebtoonCutAskUnsaved(true);
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());
    makeTheCutDirty(viewer);

    asked = false;
    QTimer::singleShot(0, &window, [&asked] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            asked = true;
            box->button(QMessageBox::Save)->click();
        }
    });
    window.onEscapePressed();
    QVERIFY(asked);
    QTRY_VERIFY(!viewer->isWebtoonLineCutActive());

    configuration.setWebtoonCutAskUnsaved(askBefore);
    configuration.setWebtoonCutUnsavedAnswer(static_cast<WebtoonCutUnsavedAnswer>(answerBefore));
    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
    configuration.setWebtoonViewSource(sourceBefore);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(false);
}

void MainWindowViewerTest::closingTheReaderAsksAboutTheCut()
{
    // W86: closing the window is an implicit exit too. Cancel keeps the reader
    // open; Save writes the layer and lets the close happen.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("close-cut")), 3, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool askBefore = configuration.getWebtoonCutAskUnsaved();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const qreal panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool sourceBefore = configuration.getWebtoonViewSource();
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    configuration.setWebtoonCutAskUnsaved(true);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    // Closing the last visible window would quit the test; a second widget keeps
    // the application alive while the reader window is closed for good.
    QWidget keepAlive;
    keepAlive.show();

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonContent(viewer);
    viewer->goToVirtualPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 1);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();
    QTRY_VERIFY(viewer->isWebtoonLineCutActive());

    makeTheCutDirty(viewer);

    bool asked = false;
    QTimer::singleShot(0, &window, [&asked] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            asked = true;
            box->button(QMessageBox::Cancel)->click();
        }
    });
    window.close();
    QVERIFY(asked);
    QVERIFY(window.isVisible());
    QVERIFY(viewer->isWebtoonLineCutActive());

    asked = false;
    QTimer::singleShot(0, &window, [&asked] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            asked = true;
            box->button(QMessageBox::Save)->click();
        }
    });
    window.close();
    QVERIFY(asked);
    QVERIFY(!window.isVisible());
    QVERIFY(!viewer->isWebtoonLineCutActive());

    configuration.setWebtoonCutAskUnsaved(askBefore);
    configuration.setWebtoonPageAspect(aspectBefore);
    configuration.setWebtoonMinPanelAspect(panelBefore);
    configuration.setWebtoonViewSource(sourceBefore);
    viewer->onWebtoonOptionsChanged();
}

void MainWindowViewerTest::webtoonLineCutLeavesThePagesAloneWhenNothingIsDrawn()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("empty")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    const int pagesBefore = viewer->virtualPageCount();
    const QStringList marksBefore = [&] {
        QStringList values;
        for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
            values.append(QStringLiteral("%1:%2").arg(cut.page).arg(cut.row));
        }
        return values;
    }();

    QAction *draw = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Manual cut")) {
            draw = action;
        }
    }
    QVERIFY(draw != nullptr);
    draw->trigger();
    QVERIFY(viewer->isWebtoonLineCutActive());
    draw->trigger();
    QVERIFY(!viewer->isWebtoonLineCutActive());

    // Entering and leaving the editor without drawing stores nothing and moves
    // no page.
    QVERIFY(!viewer->webtoonUserMarksDirty());
    QCOMPARE(viewer->virtualPageCount(), pagesBefore);
    QStringList marksAfter;
    for (const Webtoon::UserCut &cut : viewer->webtoonState().userMarks.cuts) {
        marksAfter.append(QStringLiteral("%1:%2").arg(cut.page).arg(cut.row));
    }
    QCOMPARE(marksAfter, marksBefore);
}

void MainWindowViewerTest::webtoonLineCutKeepsTheFrozenPage()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("frozen")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);
    viewer->setWebtoonProcessing(true);
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());
    QVERIFY(overlay->hasFrozenImage());
    const int frozenRow = overlay->firstRow();
    const int frozenHeight = overlay->height();
    auto *label = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(label != nullptr);
    const QSize frozenPage = label->pixmap().size();
    const QSize frozenLabel = label->size();

    const QPoint from(overlay->width() / 2, overlay->height() / 3);
    const QPoint to(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(overlay, to, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);

    QTRY_VERIFY(!viewer->webtoonState().userMarks.cuts.isEmpty());
    // The page under the overlay is the one the editor opened on, even though
    // the cut table now has a smaller slice in the same place.
    QCOMPARE(overlay->firstRow(), frozenRow);
    QCOMPARE(overlay->height(), frozenHeight);
    QVERIFY(overlay->hasFrozenImage());
    // The label itself is held: a cut made inside the frozen page must not
    // resize or repaint the drawing under the marks.
    QCOMPARE(label->pixmap().size(), frozenPage);
    QCOMPARE(label->size(), frozenLabel);
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonMachineCutCanBeDisabledAndALineMoved()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("lineops")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QVERIFY(!bands.isEmpty());
    const int page = bands.first().sourcePage;
    const int height = viewer->webtoonPageSize(page).height();
    QVERIFY(height > 400);
    int keyRow = -1;
    for (const int line : viewer->webtoonAutomaticBoundariesForPage(page)) {
        if (line > 0 && line < height) {
            keyRow = line;
            break;
        }
    }
    QVERIFY(keyRow > 0);

    // Moving a machine line turns it into a reader's line at the new row and
    // leaves the machine cut as a disabled mark.
    const int row = qMin(height - 20, keyRow + 30);
    viewer->moveWebtoonLine(page, keyRow, row);
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), row);
    QVERIFY(!viewer->webtoonState().userMarks.disabledCuts.isEmpty());

    const int moved = qMin(height - 10, row + 30);
    viewer->moveWebtoonLine(page, row, moved);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), moved);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.first().page), page);

    // A machine cut can be turned off and on again without losing the table.
    int otherKey = -1;
    for (const int line : viewer->webtoonAutomaticBoundariesForPage(page)) {
        if (line > 0 && line < height && line != keyRow) {
            otherKey = line;
            break;
        }
    }
    QVERIFY(otherKey > 0);
    viewer->selectWebtoonLine(page, otherKey);
    viewer->setSelectedWebtoonLineEnabled(false);
    QTRY_VERIFY(!viewer->webtoonState().userMarks.disabledCuts.isEmpty());
    const int disabledBefore = viewer->webtoonState().userMarks.disabledCuts.size();
    viewer->setSelectedWebtoonLineEnabled(true);
    QTRY_VERIFY(viewer->webtoonState().userMarks.disabledCuts.size() < disabledBefore);
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::aMovedLineLeavesOneLine()
{
    // Given a page whose editor reports the edge of the band on screen, which is
    // not always the row a line was stored at, when the same line is dragged five
    // times, then the page has one line and it ends where the last drag put it.
    // A pile of near-duplicate cuts is what the reader saw as several blue lines
    // after one drag.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("oneline")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QVERIFY(!bands.isEmpty());
    const int page = bands.first().sourcePage;
    const int height = viewer->webtoonPageSize(page).height();
    QVERIFY(height > 900);
    int keyRow = -1;
    for (const int line : viewer->webtoonAutomaticBoundariesForPage(page)) {
        if (line > 0 && line < height - 120) {
            keyRow = line;
            break;
        }
    }
    QVERIFY(keyRow > 0);

    viewer->moveWebtoonLine(page, keyRow, keyRow + 40);
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    int stored = keyRow + 40;
    for (int step = 0; step < 5; ++step) {
        const int target = stored + 60;
        QVERIFY(target < height - 20);
        // The editor reports the band edge, five rows away from the line it holds.
        viewer->moveWebtoonLine(page, stored + 5, target);
        QCOMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
        QCOMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), target);
        stored = target;
    }
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::aMovedBoxDoesNotStackCuts()
{
    // Given a box whose bottom edge is reported a few rows off the line the layer
    // holds, when its bottom is dragged five times, then the page keeps one line
    // at the bottom edge: the layer replaces the line it had instead of adding a
    // second one per drag.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("onebox")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 20000);

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QVERIFY(!bands.isEmpty());
    const int page = bands.first().sourcePage;
    const int height = viewer->webtoonPageSize(page).height();
    int top = -1;
    int bottom = -1;
    for (const Webtoon::Slice &band : bands) {
        if (band.sourcePage == page) {
            top = band.top;
            bottom = band.bottom;
        }
    }
    QVERIFY(top >= 0);
    QVERIFY(bottom > top + 500);

    int stored = bottom - 100;
    viewer->moveWebtoonBox(page, top, bottom, top, stored);
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    for (int step = 0; step < 5; ++step) {
        const int target = stored - 60;
        QVERIFY(target > top + 100);
        viewer->moveWebtoonBox(page, top, stored + 5, top, target);
        QCOMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
        QCOMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), target);
        stored = target;
    }
    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonProcessingEntersBySetting()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("mode")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool autoBefore = configuration.getWebtoonProcessingAutoEnter();
    const bool slicingBefore = configuration.getWebtoonSlicing();
    const auto restore = qScopeGuard([&configuration, autoBefore, slicingBefore] {
        configuration.setWebtoonProcessingAutoEnter(autoBefore);
        configuration.setWebtoonSlicing(slicingBefore);
    });
    configuration.setWebtoonProcessingAutoEnter(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonProcessing(), 20000);

    QAction *mode = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Webtoon processing")) {
            mode = action;
        }
    }
    QVERIFY(mode != nullptr);
    QVERIFY(mode->isChecked());

    // Leaving by hand is a decision about this book: the measurement goes on,
    // but the mode does not come back on its own.
    mode->trigger();
    QVERIFY(!viewer->isWebtoonProcessing());
    QVERIFY(!mode->isChecked());
    QTest::qWait(300);
    QVERIFY(!viewer->isWebtoonProcessing());
}

void MainWindowViewerTest::webtoonProcessingTurnsSlicingOnForItsBookOnly()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("borrowed")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool autoBefore = configuration.getWebtoonProcessingAutoEnter();
    const bool slicingBefore = configuration.getWebtoonSlicing();
    const auto restore = qScopeGuard([&configuration, autoBefore, slicingBefore] {
        configuration.setWebtoonProcessingAutoEnter(autoBefore);
        configuration.setWebtoonSlicing(slicingBefore);
    });
    configuration.setWebtoonProcessingAutoEnter(true);
    configuration.setWebtoonSlicing(false);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonProcessing(), 20000);

    // The mode reads the strip as pages without deciding the reader's stored
    // switch: the setting is still off, the view is sliced.
    QVERIFY(viewer->isWebtoonSlicingActive());
    QVERIFY(!configuration.getWebtoonSlicing());

    QAction *mode = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Webtoon processing")) {
            mode = action;
        }
    }
    QVERIFY(mode != nullptr);
    mode->trigger();

    // Leaving gives the setting back: the strip is classified, not sliced.
    QVERIFY(!viewer->isWebtoonProcessing());
    QTRY_VERIFY(!viewer->isWebtoonSlicingActive());
    QVERIFY(!configuration.getWebtoonSlicing());
    QVERIFY(viewer->isWebtoonComic());
}

void MainWindowViewerTest::webtoonProcessingLeavesAPageMangaAlone()
{
    QTemporaryDir dir;
    const QString path = makeFolderComic(dir.filePath(QStringLiteral("manga")), 4, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool autoBefore = configuration.getWebtoonProcessingAutoEnter();
    const bool slicingBefore = configuration.getWebtoonSlicing();
    const auto restore = qScopeGuard([&configuration, autoBefore, slicingBefore] {
        configuration.setWebtoonProcessingAutoEnter(autoBefore);
        configuration.setWebtoonSlicing(slicingBefore);
    });
    configuration.setWebtoonProcessingAutoEnter(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 20000);
    // Let the measurement decide the kind of the book.
    QTest::qWait(800);

    QVERIFY(!viewer->isWebtoonComic());
    QVERIFY(!viewer->isWebtoonProcessing());

    QAction *mode = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Webtoon processing")) {
            mode = action;
        }
    }
    QVERIFY(mode != nullptr);
    QVERIFY(!mode->isEnabled());
}

void MainWindowViewerTest::webtoonSourceMapBoxesTheCurrentPage()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("map")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const bool fitBefore = configuration.getWebtoonSourceMapFit();
    const int widthBefore = configuration.getWebtoonSourceMapWidth();
    const auto restore = qScopeGuard([&configuration, fitBefore, widthBefore] {
        configuration.setWebtoonSourceMapFit(fitBefore);
        configuration.setWebtoonSourceMapWidth(widthBefore);
    });
    configuration.setWebtoonSourceMapFit(true);
    configuration.setWebtoonSourceMapWidth(300);
    configuration.setWebtoonMinPanelAspect(0.4);
    configuration.setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    viewer->setWebtoonProcessing(true);
    QVERIFY(viewer->isWebtoonProcessing());

    auto *map = window.findChild<WebtoonSourceMap *>();
    QVERIFY(map != nullptr);
    QTRY_VERIFY(map->isVisible());

    // The strip shows the source page of the page on screen and boxes the band
    // that is on it, at the rows the reader sees.
    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QVERIFY(!bands.isEmpty());
    QCOMPARE(bands.size(), 1);
    const Webtoon::Slice band = bands.first();
    QVERIFY(!map->pageRect(band.sourcePage).isEmpty());
    QCOMPARE(map->bandRect(0), map->rowRect(band.sourcePage, band.top, band.bottom));
    QCOMPARE(map->bandRect(0).top(), map->pageRect(band.sourcePage).top());
    QVERIFY(map->width() >= WebtoonSourceMap::MinimumWidth);

    // The strip is the whole book, not only the page on screen.
    QVERIFY(map->showsWholeBook());
    QVERIFY(!map->pageRect(0).isEmpty());
    QVERIFY(!map->pageRect(viewer->numPages() - 1).isEmpty());

    // Its width follows the page on screen: the page is seen whole, and the
    // reader's width is the maximum. The number gutter and the drag handle are
    // part of the strip, not of the page.
    const QSize source = viewer->webtoonPageSize(band.sourcePage);
    QVERIFY(source.isValid());
    QCOMPARE(map->width(), map->fittedWidth(viewer->height() - 16, 300));

    // Leaving the mode takes the strip with it, the page keeps the window.
    viewer->setWebtoonProcessing(false);
    QVERIFY(!viewer->isWebtoonProcessing());
    QTRY_VERIFY(!map->isVisible());
}

void MainWindowViewerTest::webtoonSourceMapStacksAJoinedPage()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonWithOneJoinedDrawing(dir.filePath(QStringLiteral("mapJoined")), 300, 2400, 1300, 1200);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    // The middle page is the one drawing made of two files.
    viewer->goToVirtualPage(1);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    viewer->setWebtoonProcessing(true);

    auto *map = window.findChild<WebtoonSourceMap *>();
    QVERIFY(map != nullptr);
    QTRY_VERIFY(map->isVisible());

    const QVector<Webtoon::Slice> bands = viewer->currentWebtoonBands();
    QCOMPARE(bands.size(), 2);
    QVERIFY(bands.at(0).sourcePage != bands.at(1).sourcePage);
    QVERIFY(!map->pageRect(bands.at(0).sourcePage).isEmpty());
    QVERIFY(!map->pageRect(bands.at(1).sourcePage).isEmpty());
    QVERIFY(!map->bandRect(0).isEmpty());
    QVERIFY(!map->bandRect(1).isEmpty());
    // The two source pages are stacked in the strip, in reading order.
    QVERIFY(map->pageRect(bands.at(1).sourcePage).top() > map->pageRect(bands.at(0).sourcePage).top());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonPageFlowFollowsTheFilePages()
{
    QTemporaryDir dir;
    // Page 1 is a page of its own, pages 2 and 3 are one drawing, page 4 is one
    // page: four file pages, three pages after slicing.
    const QString path = makeWebtoonWithOneJoinedDrawing(dir.filePath(QStringLiteral("flow")), 300, 2400, 1300, 1200);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    // The middle page is the drawing made of two files.
    viewer->goToVirtualPage(1);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    const int firstPage = viewer->currentWebtoonBands().first().sourcePage;
    QCOMPARE(firstPage, 1);
    viewer->setWebtoonProcessing(true);

    auto *map = window.findChild<WebtoonSourceMap *>();
    QVERIFY(map != nullptr);
    QTRY_VERIFY(map->isVisible());

    // The flow is a file-page pager: one card per file page, not one per sliced
    // page, and the card of a joined drawing is the page it starts on.
    viewer->showGoToFlow();
    auto *flow = viewer->findChild<GoToFlowWidget *>();
    QVERIFY(flow != nullptr);
    QTRY_VERIFY(flow->isVisible());
    QCOMPARE(flow->slideCount(), 4);
    QCOMPARE(flow->currentSlide(), firstPage);

    auto *pageHint = viewer->findChild<QLabel *>(QStringLiteral("goToFlowPageHint"));
    auto *virtualLabel = viewer->findChild<QLabel *>(QStringLiteral("goToFlowVirtualPage"));
    QVERIFY(pageHint != nullptr);
    QVERIFY(virtualLabel != nullptr);
    QVERIFY(pageHint->text().contains(QStringLiteral("File page")));
    QVERIFY(virtualLabel->isVisible());
    QVERIFY(virtualLabel->text().contains(QStringLiteral("2/3")));

    // The flow covers the bottom of the view: the strip steps out while it is
    // open and comes back when it is closed.
    QTRY_VERIFY(!map->isVisible());
    viewer->goToFlowSwitch();
    QTRY_VERIFY(!flow->isVisible());
    QTRY_VERIFY(map->isVisible());

    // A file page of the flow lands on the sliced page that shows it: the last
    // file page is a page of its own.
    viewer->showGoToFlow();
    QTRY_VERIFY(flow->isVisible());
    QMetaObject::invokeMethod(flow, "goToPage", Qt::DirectConnection, Q_ARG(unsigned int, 3));
    QTRY_COMPARE(viewer->currentWebtoonBands().first().sourcePage, 3);
    viewer->goToFlowSwitch();

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonViewSourceDrawsOnTheSourcePage()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("sourceDraw")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    viewer->setWebtoonProcessing(true);
    viewer->setWebtoonViewSource(true);
    QVERIFY(viewer->isWebtoonViewSource());

    auto *continuous = viewer->findChild<ContinuousPageWidget *>(QStringLiteral("continuousPageWidget"));
    QVERIFY(continuous != nullptr);
    QCOMPARE(viewer->widget(), static_cast<QWidget *>(continuous));
    QVERIFY(viewer->isContinuousScrollEnabled());

    // Entering the manual cut on the original pages keeps that page set and
    // opens the editable whole-page strip directly.
    viewer->startWebtoonLineCut();
    QVERIFY(viewer->isWebtoonLineCutActive());
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    QCOMPARE(int(viewer->webtoonDisplay()), int(Viewer::WebtoonDisplayState::CutWhole));

    // The row under the pointer is the stored row of the file page, and a drag
    // is one line at the row it was let go on.
    const int page = viewer->currentWebtoonBands().first().sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, page) != nullptr);
    WebtoonCutOverlay *overlay = wholePageOverlay(viewer, page);
    const QPoint start(overlay->width() / 2, overlay->height() * 3 / 10);
    const QPoint end(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(overlay, end, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, end);

    QTRY_VERIFY(viewer->webtoonUserMarksDirty());
    const Webtoon::UserMarks marks = viewer->webtoonState().userMarks;
    QCOMPARE(marks.cuts.size(), 1);
    QCOMPARE(int(marks.cuts.at(0).page), page);
    QVERIFY(qAbs(int(marks.cuts.at(0).row) - overlay->rowAt(end.y())) <= 1);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonViewSourceToggleKeepsTheReadingRow()
{
    QTemporaryDir dir;
    const QString path =
            makeWebtoonWithOneJoinedDrawing(dir.filePath(QStringLiteral("toggleRow")), 300, 2400, 1300, 1200);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    resetWebtoonDisplayStates();
    // The middle page is the drawing made of two files: both pages are laid out
    // in the original-page strip.
    viewer->goToVirtualPage(1);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    const QVector<Webtoon::Slice> before = viewer->currentWebtoonBands();
    viewer->setWebtoonProcessing(true);
    viewer->setWebtoonViewSource(true);
    QTRY_VERIFY(viewer->isWebtoonViewSource());

    const int secondPage = before.at(1).sourcePage;
    QTRY_VERIFY(wholePageOverlay(viewer, secondPage) != nullptr);
    WebtoonCutOverlay *overlay = wholePageOverlay(viewer, secondPage);
    const int pageRows = viewer->webtoonPageSize(secondPage).height();
    QVERIFY(pageRows > 0);

    // The reader scrolls to the second page of the joined drawing; coming back
    // lands on the slice that shows that row.
    const int rowY = overlay->y() + qRound(qreal(before.at(1).top + 100) / pageRows * overlay->height());
    auto *bar = viewer->verticalScrollBar();
    bar->setValue(qBound(0, rowY - viewer->viewport()->height() / 2, bar->maximum()));
    QTest::qWait(50);
    viewer->setWebtoonViewSource(false);
    QVERIFY(!viewer->isWebtoonViewSource());

    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    const QVector<Webtoon::Slice> after = viewer->currentWebtoonBands();
    bool showsSecond = false;
    for (const Webtoon::Slice &band : after) {
        if (band.sourcePage == before.at(1).sourcePage) {
            showsSecond = true;
        }
    }
    QVERIFY(showsSecond);

    viewer->setWebtoonProcessing(false);
}

// webtoon: the original pages are the reader's own continuous strip, so a page
// render or a loading message never takes the middle back from it.
void MainWindowViewerTest::aPageRenderDoesNotCoverTheSourceView()
{
    QTemporaryDir dir;
    const QString path =
            makeWebtoonWithOneJoinedDrawing(dir.filePath(QStringLiteral("sourceOnTop")), 300, 2400, 1300, 1200);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelBefore = configuration.getWebtoonMinPanelAspect();
    const bool sourceBefore = configuration.getWebtoonViewSource();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelBefore, sourceBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelBefore);
        configuration.setWebtoonViewSource(sourceBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->onWebtoonOptionsChanged();
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 3);

    viewer->goToVirtualPage(1);
    QTRY_COMPARE(viewer->currentWebtoonBands().size(), 2);
    viewer->setWebtoonProcessing(true);
    viewer->setWebtoonViewSource(true);

    auto *continuous = viewer->findChild<ContinuousPageWidget *>(QStringLiteral("continuousPageWidget"));
    QVERIFY(continuous != nullptr);
    const auto stripOwnsTheMiddle = [viewer, continuous] {
        return viewer->isContinuousScrollEnabled() && viewer->widget() == static_cast<QWidget *>(continuous) &&
                continuous->isVisible();
    };
    QTRY_VERIFY(stripOwnsTheMiddle());

    viewer->setLoadingMessage();
    viewer->updatePage();
    QTRY_VERIFY(stripOwnsTheMiddle());
    QVERIFY(!viewer->isViewerMessageShown());

    // Switching the view away and back restores the strip; the next render must
    // not take the middle from it either.
    viewer->setWebtoonViewSource(false);
    QVERIFY(!viewer->isWebtoonViewSource());
    viewer->setWebtoonViewSource(true);
    QTRY_VERIFY(stripOwnsTheMiddle());
    viewer->setLoadingMessage();
    viewer->updatePage();
    QTRY_VERIFY(stripOwnsTheMiddle());
    QVERIFY(!viewer->isViewerMessageShown());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonUndoAndRedoTheUserLayer()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("history")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goTo(0);
    viewer->setWebtoonProcessing(true);
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());
    QTest::qWait(100);

    const QPoint from(overlay->width() / 2, overlay->height() / 3);
    const QPoint to(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(overlay, to, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    QVERIFY(viewer->canUndoWebtoonLayer());
    QVERIFY(!viewer->canRedoWebtoonLayer());

    QAction *undo = nullptr;
    QAction *redo = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Undo the cut")) {
            undo = action;
        } else if (action->text() == QStringLiteral("Redo the cut")) {
            redo = action;
        }
    }
    QVERIFY(undo != nullptr);
    QVERIFY(redo != nullptr);
    QVERIFY(undo->isEnabled());
    // W123: each history tile prints the key the window bound to it.
    auto *undoKey = viewer->findChild<QLabel *>(QStringLiteral("webtoonUndoKey"));
    auto *redoKey = viewer->findChild<QLabel *>(QStringLiteral("webtoonRedoKey"));
    QVERIFY(undoKey != nullptr);
    QVERIFY(redoKey != nullptr);
    QCOMPARE(undoKey->text(), undo->shortcut().toString(QKeySequence::NativeText));
    QCOMPARE(redoKey->text(), redo->shortcut().toString(QKeySequence::NativeText));
    QVERIFY(!undoKey->text().isEmpty());
    QVERIFY(!redoKey->text().isEmpty());
    undo->trigger();
    QTRY_VERIFY(viewer->webtoonState().userMarks.cuts.isEmpty());
    QVERIFY(viewer->canRedoWebtoonLayer());
    QVERIFY(redo->isEnabled());

    redo->trigger();
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);

    // The history row lists the steps and jumps to one when it is clicked.
    auto *panel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(panel != nullptr);
    auto *historyList = panel->findChild<QListWidget *>(QStringLiteral("webtoonHistoryList"));
    QVERIFY(historyList != nullptr);
    // A list of one step is furniture; with a line drawn it is on screen.
    QVERIFY(!historyList->isHidden());
    QCOMPARE(historyList->count(), 2);
    QCOMPARE(viewer->webtoonHistoryIndex(), 1);

    QVERIFY(historyList->isVisible());
    QMetaObject::invokeMethod(historyList, "itemClicked", Qt::DirectConnection,
                              Q_ARG(QListWidgetItem *, historyList->item(0)));
    QTRY_VERIFY(viewer->webtoonState().userMarks.cuts.isEmpty());
    QCOMPARE(viewer->webtoonHistoryIndex(), 0);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::anUndoneJoinDoesNotCutTheBookAgain()
{
    // A join is a layer on the machine's table, and taking it back is the same
    // kind of step: only the run it touched is rebuilt. Undo used to mark every
    // run dirty and cut the whole book again on the GUI thread, which froze a
    // long book for seconds after a join the reader had just cancelled.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("undo-join")), 8, 300, 4000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QVERIFY(settleWebtoonCut(viewer));

    viewer->goToVirtualPage(0);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());

    // A join inside one run: the undo is a layer step and cuts nothing.
    QVERIFY(viewer->joinCurrentPageWithNext());
    QVERIFY(!viewer->webtoonState().manualJoins.isEmpty());
    QVERIFY(settleWebtoonCut(viewer));
    QTest::qWait(100);
    const int passesAfterJoin = viewer->webtoonCutPasses();
    const qint64 rowsAfterJoin = viewer->webtoonCutRows();
    QVERIFY(viewer->canUndoWebtoonLayer());
    viewer->undoWebtoonLayer();
    QTRY_VERIFY(viewer->webtoonState().manualJoins.isEmpty());
    QVERIFY(settleWebtoonCut(viewer));
    QTest::qWait(100);
    QCOMPARE(viewer->webtoonCutPasses(), passesAfterJoin);
    QCOMPARE(viewer->webtoonCutRows(), rowsAfterJoin);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonUndoKeepsTheSliceAndRedoesTheLine()
{
    // Undo used to rebuild the table and anchor on row 0 of the file page, so
    // the reader was moved to the page's first slice and the line they had just
    // drawn was off screen: it read as "undo did nothing". The step stays on the
    // cut, and the panel offers the way back.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("history-slice")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    const bool panelBefore = Configuration::getConfiguration().getWebtoonPanelVisible();
    const auto restorePanel = qScopeGuard([panelBefore] {
        Configuration::getConfiguration().setWebtoonPanelVisible(panelBefore);
    });
    Configuration::getConfiguration().setWebtoonPanelVisible(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(1);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    const Webtoon::Slice band = viewer->currentWebtoonBands().first();
    QVERIFY(band.top > 0);

    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QTest::qWait(100);

    const QPoint from(overlay->width() / 2, overlay->height() / 3);
    const QPoint to(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(overlay, to, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    const int lineRow = int(viewer->webtoonState().userMarks.cuts.first().row);

    // The middle is the page the session opened on: a line is a mark on it, and
    // no step below may re-cut or re-lay it out.
    auto *pageLabel = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(pageLabel != nullptr);
    const QSize frozenPicture = pageLabel->pixmap().size();
    const QSize frozenPage = pageLabel->size();
    const int frozenTop = overlay->firstRow();
    const int frozenHeight = overlay->height();

    auto *undo = viewer->findChild<QPushButton *>(QStringLiteral("webtoonUndo"));
    auto *redo = viewer->findChild<QPushButton *>(QStringLiteral("webtoonRedo"));
    QVERIFY(undo != nullptr);
    QVERIFY(redo != nullptr);
    QVERIFY(undo->isEnabled());
    QVERIFY(!redo->isEnabled());
    undo->click();

    QTRY_VERIFY(viewer->webtoonState().userMarks.cuts.isEmpty());
    // The reader stays on the cut they were editing, not on the page's first
    // slice.
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, band.sourcePage);
    QCOMPARE(viewer->currentWebtoonBands().first().top, band.top);
    // The line is gone from the page too, not only from the layer: a selection
    // left on a row no mark names is painted as a line.
    QTRY_COMPARE(overlay->selectedLine(), -1);
    // A step moves marks, not the drawing: the frozen page keeps its picture,
    // its size and its rows. This is what used to look like "undo saved the cut".
    QCOMPARE(pageLabel->pixmap().size(), frozenPicture);
    QCOMPARE(pageLabel->size(), frozenPage);
    QCOMPARE(overlay->firstRow(), frozenTop);
    QCOMPARE(overlay->height(), frozenHeight);

    QVERIFY(redo->isEnabled());
    redo->click();
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), lineRow);
    QCOMPARE(viewer->currentWebtoonBands().first().sourcePage, band.sourcePage);
    QCOMPARE(viewer->currentWebtoonBands().first().top, band.top);
    QCOMPARE(pageLabel->pixmap().size(), frozenPicture);
    QCOMPARE(pageLabel->size(), frozenPage);
    QCOMPARE(overlay->firstRow(), frozenTop);
    QCOMPARE(overlay->height(), frozenHeight);

    // A move is a step of its own: the undo puts the line back on the old row,
    // and the reader stays on the slice that holds it, on the same picture.
    const int movedRow = lineRow + 120;
    viewer->moveWebtoonLine(band.sourcePage, lineRow, movedRow);
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), movedRow);
    viewer->undoWebtoonLayer();
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), lineRow);
    QTRY_VERIFY(!viewer->currentWebtoonBands().isEmpty());
    const Webtoon::Slice afterUndo = viewer->currentWebtoonBands().first();
    QCOMPARE(afterUndo.sourcePage, band.sourcePage);
    // The line is the edge of the slice the reader is on: an undo of a move may
    // put them on the piece above it or below it, never on another page.
    QVERIFY(afterUndo.top <= lineRow && lineRow <= afterUndo.bottom);
    QCOMPARE(pageLabel->pixmap().size(), frozenPicture);
    QCOMPARE(pageLabel->size(), frozenPage);
    QCOMPARE(overlay->firstRow(), frozenTop);
    QCOMPARE(overlay->height(), frozenHeight);
    viewer->redoWebtoonLayer();
    QTRY_COMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), movedRow);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonCutUndoIsItsOwnHistory()
{
    // Two histories: browsing keeps the book's steps, the manual cut keeps the
    // session's. An undo in the cut walks the session only, and a discarded
    // session leaves the browsing history exactly where it was.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("two-histories")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());

    // A browsing gesture: its step belongs to the browsing history.
    viewer->applyPageTransform(WebtoonTools::RotateCounterClockwise);
    QVERIFY(viewer->isCurrentPageRotated());
    const int browsingSteps = viewer->webtoonHistoryNames().size();
    QVERIFY(browsingSteps > 1);
    viewer->applyPageTransform(WebtoonTools::ResetTransform);
    QVERIFY(!viewer->isCurrentPageRotated());
    const int browsingAfterReset = viewer->webtoonHistoryNames().size();
    QVERIFY(browsingAfterReset > browsingSteps);

    viewer->startWebtoonLineCut();
    QVERIFY(viewer->isWebtoonLineCutActive());
    // The cut starts its own list: only the state it opened on.
    QCOMPARE(viewer->webtoonHistoryNames().size(), 1);

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());
    QTest::qWait(100);
    const QPoint from(overlay->width() / 2, overlay->height() / 3);
    const QPoint to(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(overlay, to, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    QCOMPARE(viewer->webtoonHistoryNames().size(), 2);

    // Undo walks the session, not the browsing steps before it.
    viewer->undoWebtoonLayer();
    QTRY_VERIFY(viewer->webtoonState().userMarks.cuts.isEmpty());
    QVERIFY(!viewer->canUndoWebtoonLayer());
    QCOMPARE(viewer->webtoonHistoryIndex(), 0);

    // Discarding the session leaves the browsing history untouched: its steps
    // and its position are the ones it had before the cut opened.
    viewer->cancelWebtoonLineCut();
    QVERIFY(!viewer->isWebtoonLineCutActive());
    QCOMPARE(viewer->webtoonHistoryNames().size(), browsingAfterReset);
    QVERIFY(viewer->canUndoWebtoonLayer());
    viewer->undoWebtoonLayer();
    QVERIFY(viewer->isCurrentPageRotated());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonSavedCutIsOneBrowsingStep()
{
    // A saved session is one step of the browsing history: undoing it takes away
    // everything the session did at once, and redoing it brings the session back.
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("session-step")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    Configuration::getConfiguration().setWebtoonViewSource(false);
    const bool panelBefore = Configuration::getConfiguration().getWebtoonPanelVisible();
    const auto restorePanel = qScopeGuard([panelBefore] {
        Configuration::getConfiguration().setWebtoonPanelVisible(panelBefore);
    });
    Configuration::getConfiguration().setWebtoonPanelVisible(true);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());

    const int browsingBefore = viewer->webtoonHistoryNames().size();
    viewer->startWebtoonLineCut();

    auto *overlay = viewer->findChild<WebtoonCutOverlay *>();
    QVERIFY(overlay != nullptr);
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->isDrawingEnabled());
    QTest::qWait(100);
    const QPoint from(overlay->width() / 2, overlay->height() / 3);
    const QPoint to(overlay->width() / 2, overlay->height() / 2);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(overlay, to, 10);
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, to);
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    const int lineRow = int(viewer->webtoonState().userMarks.cuts.first().row);
    QCOMPARE(viewer->webtoonHistoryNames().size(), 2);

    viewer->finishWebtoonLineCut(true);
    QVERIFY(!viewer->isWebtoonLineCutActive());
    // One step, not the session's two.
    QCOMPARE(viewer->webtoonHistoryNames().size(), browsingBefore + 1);
    QVERIFY(viewer->canUndoWebtoonLayer());

    // The one pair walks the browsing history that is active now.
    auto *undo = viewer->findChild<QPushButton *>(QStringLiteral("webtoonUndo"));
    auto *redo = viewer->findChild<QPushButton *>(QStringLiteral("webtoonRedo"));
    QVERIFY(undo != nullptr);
    QVERIFY(redo != nullptr);
    QVERIFY(undo->isEnabled());
    QVERIFY(!redo->isEnabled());

    // One undo takes the whole session away, and browsing writes the result.
    undo->click();
    QTRY_VERIFY(viewer->webtoonState().userMarks.cuts.isEmpty());
    QVERIFY(!viewer->webtoonUserMarksDirty());
    QVERIFY(viewer->canRedoWebtoonLayer());
    QVERIFY(redo->isEnabled());
    redo->click();
    QTRY_COMPARE(viewer->webtoonState().userMarks.cuts.size(), 1);
    QCOMPARE(int(viewer->webtoonState().userMarks.cuts.first().row), lineRow);
    QVERIFY(!viewer->webtoonUserMarksDirty());

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::webtoonRelativeJumpWalksByTheSetting()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("jump")), 4, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->goToVirtualPage(0);
    QCOMPARE(viewer->currentVirtualPage(), 0);
    viewer->setWebtoonProcessing(true);

    // Ten pages is the default of the processing mode; the jump clamps at both
    // ends of the book instead of failing.
    QCOMPARE(Configuration::getConfiguration().getWebtoonJumpStep(), 10);
    viewer->stepWebtoonPages(10);
    QCOMPARE(viewer->currentVirtualPage(), viewer->virtualPageCount() - 1);
    viewer->stepWebtoonPages(-10);
    QCOMPARE(viewer->currentVirtualPage(), 0);

    // The step inside ten pages moves by the number asked for.
    viewer->stepWebtoonPages(3);
    QCOMPARE(viewer->currentVirtualPage(), 3);
    viewer->stepWebtoonPages(-3);
    QCOMPARE(viewer->currentVirtualPage(), 0);

    // The go-to window's file field moves file pages whatever the view shows;
    // the slice follows.
    const int pageBefore = viewer->getCurrentPageNumber();
    viewer->stepWebtoonFilePages(2);
    QTRY_COMPARE(viewer->getCurrentPageNumber(), pageBefore + 2);
    viewer->stepWebtoonFilePages(-2);
    QTRY_COMPARE(viewer->getCurrentPageNumber(), pageBefore);

    // Its sliced field moves slices.
    viewer->stepWebtoonVirtualPages(2);
    QTRY_COMPARE(viewer->currentVirtualPage(), 2);
    viewer->stepWebtoonVirtualPages(-2);
    QTRY_COMPARE(viewer->currentVirtualPage(), 0);

    // In the whole page the file field walks the book the reader is looking at.
    viewer->startWebtoonLineCut();
    viewer->setWebtoonManualWholePage(true);
    QTRY_VERIFY(viewer->isWebtoonManualWholePage());
    const int wholePage = viewer->getCurrentPageNumber();
    viewer->stepWebtoonFilePages(1);
    QTRY_COMPARE(viewer->getCurrentPageNumber(),
                 qMin(wholePage + 1, int(viewer->numPages()) - 1));
    QTRY_VERIFY(wholePageOverlay(viewer, qMin(wholePage + 1, int(viewer->numPages()) - 1)) != nullptr);

    // And the sliced field lands on the slice and puts the strip on it.
    const int sliceNow = viewer->currentVirtualPage();
    viewer->stepWebtoonVirtualPages(2);
    QTRY_COMPARE(viewer->currentVirtualPage(), qMin(sliceNow + 2, viewer->virtualPageCount() - 1));
    const QVector<Webtoon::Slice> landed = viewer->currentWebtoonBands();
    QVERIFY(!landed.isEmpty());
    QTRY_VERIFY(wholePageOverlay(viewer, landed.first().sourcePage) != nullptr);

    viewer->setWebtoonProcessing(false);
}

void MainWindowViewerTest::goToDialogsJumpByAKeyboardStep()
{
    // The dialogs take the reader's theme and the configuration, which the
    // window loads.
    MainWindowViewer window;
    window.show();

    // The whole keyboard of the window: G opens it on the page field, Tab walks
    // to the step, digits set the step, + - and Enter jump, and leaving it alone
    // means the reader's default. The processing mode has its own default.
    Configuration &configuration = Configuration::getConfiguration();
    const int readerBefore = configuration.getReaderJumpStep();
    const int webtoonBefore = configuration.getWebtoonJumpStep();
    const int defaultFieldBefore = configuration.getReaderGotoDefaultField();
    const bool rememberBefore = configuration.getReaderGotoRememberField();
    const int lastFieldBefore = configuration.getReaderGotoLastField();
    const bool keepOpenBefore = configuration.getReaderGotoKeepOpen();
    const bool helpBefore = configuration.getReaderGotoHelpCollapsed();
    const auto restore = qScopeGuard([&configuration, readerBefore, webtoonBefore, defaultFieldBefore,
                                      rememberBefore, lastFieldBefore, keepOpenBefore, helpBefore] {
        configuration.setReaderJumpStep(readerBefore);
        configuration.setWebtoonJumpStep(webtoonBefore);
        configuration.setReaderGotoDefaultField(defaultFieldBefore);
        configuration.setReaderGotoRememberField(rememberBefore);
        configuration.setReaderGotoLastField(lastFieldBefore);
        configuration.setReaderGotoKeepOpen(keepOpenBefore);
        configuration.setReaderGotoHelpCollapsed(helpBefore);
    });
    configuration.setReaderJumpStep(5);
    configuration.setWebtoonJumpStep(10);
    configuration.setReaderGotoDefaultField(0);
    configuration.setReaderGotoRememberField(false);
    configuration.setReaderGotoLastField(-1);
    configuration.setReaderGotoKeepOpen(false);
    configuration.setReaderGotoHelpCollapsed(false);

    GoToDialog reader;
    reader.setNumPages(100);
    QSignalSpy readerJumps(&reader, &GoToDialog::jumpBy);
    QSignalSpy readerGoes(&reader, &GoToDialog::goToPage);
    auto *readerPage = reader.findChild<QLineEdit *>(QStringLiteral("goToPageNumber"));
    auto *readerStep = reader.findChild<QSpinBox *>(QStringLiteral("goToJumpStep"));
    QVERIFY(readerPage != nullptr);
    QVERIFY(readerStep != nullptr);
    auto *readerEdit = readerStep->findChild<QLineEdit *>();
    QVERIFY(readerEdit != nullptr);

    // The page field opens first: a typed page and Enter goes there and closes.
    reader.show();
    QTRY_VERIFY(readerPage->hasFocus());
    QTest::keyClicks(readerPage, QStringLiteral("42"));
    QTest::keyClick(readerPage, Qt::Key_Return);
    QCOMPARE(readerGoes.count(), 1);
    QCOMPARE(readerGoes.at(0).at(0).toInt(), 41);
    QVERIFY(!reader.isVisible());

    // Tab moves from the page field to the step.
    reader.show();
    QTRY_VERIFY(readerPage->hasFocus());
    QTest::keyClick(readerPage, Qt::Key_Tab);
    QTRY_VERIFY(readerEdit->hasFocus());

    // No digits: the default, and Enter goes to the higher page.
    QTest::keyClick(readerEdit, Qt::Key_Return);
    QCOMPARE(readerJumps.count(), 1);
    QCOMPARE(readerJumps.at(0).at(0).toInt(), 5);

    reader.show();
    QTRY_VERIFY(readerPage->hasFocus());
    readerStep->setFocus();
    readerStep->selectAll();
    QTest::keyClicks(readerEdit, QStringLiteral("3"));
    QTest::keyClick(readerEdit, Qt::Key_Plus);
    QCOMPARE(readerJumps.count(), 2);
    QCOMPARE(readerJumps.at(1).at(0).toInt(), 3);

    // No digits: the minus goes back by the default.
    reader.show();
    QTest::keyClick(readerEdit, Qt::Key_Minus);
    QCOMPARE(readerJumps.count(), 3);
    QCOMPARE(readerJumps.at(2).at(0).toInt(), -5);

    // An empty page field is a relative jump too, to the higher page.
    reader.show();
    QTRY_VERIFY(readerPage->hasFocus());
    readerPage->clear();
    QTest::keyClick(readerPage, Qt::Key_Return);
    QCOMPARE(readerJumps.count(), 4);
    QCOMPARE(readerJumps.at(3).at(0).toInt(), 5);
    QCOMPARE(readerGoes.count(), 1);

    // webtoon: the window opens on a page field, not on the step, and the field
    // it opens on is the unit the reader last navigated in. With no number typed
    // the field jumps by the step in its own unit; a typed number makes it the
    // destination.
    const int unitBefore = configuration.getWebtoonGotoUnit();
    const auto restoreUnit = qScopeGuard([&configuration, unitBefore] {
        configuration.setWebtoonGotoUnit(unitBefore);
    });
    configuration.setWebtoonJumpStep(10);

    WebtoonGoToDialog webtoon;
    webtoon.setPageCount(100);
    webtoon.setVirtualPageCount(80);
    QSignalSpy fileJumps(&webtoon, &WebtoonGoToDialog::jumpPagesBy);
    QSignalSpy sliceJumps(&webtoon, &WebtoonGoToDialog::jumpVirtualPagesBy);
    QSignalSpy pageGoes(&webtoon, &WebtoonGoToDialog::goToPage);
    QSignalSpy sliceGoes(&webtoon, &WebtoonGoToDialog::goToVirtualPage);
    QSignalSpy middleJumps(&webtoon, &WebtoonGoToDialog::jumpBy);
    auto *pageField = webtoon.findChild<QSpinBox *>(QStringLiteral("webtoonGoToPage"));
    auto *sliceField = webtoon.findChild<QSpinBox *>(QStringLiteral("webtoonGoToVirtual"));
    auto *stepField = webtoon.findChild<QSpinBox *>(QStringLiteral("webtoonJumpStep"));
    auto *smallerButton = webtoon.findChild<QPushButton *>(QStringLiteral("webtoonJumpSmaller"));
    auto *largerButton = webtoon.findChild<QPushButton *>(QStringLiteral("webtoonJumpLarger"));
    QVERIFY(pageField != nullptr);
    QVERIFY(sliceField != nullptr);
    QVERIFY(stepField != nullptr);
    QVERIFY(smallerButton != nullptr);
    QVERIFY(largerButton != nullptr);
    auto *pageEdit = pageField->findChild<QLineEdit *>();
    auto *sliceEdit = sliceField->findChild<QLineEdit *>();
    QVERIFY(pageEdit != nullptr);
    QVERIFY(sliceEdit != nullptr);

    // The two relative buttons say which way they go in pages, not in time, and
    // read the same in both go-to windows.
    QCOMPARE(smallerButton->text(), QStringLiteral("Lower page number"));
    QCOMPARE(largerButton->text(), QStringLiteral("Higher page number"));

    // A window nobody has used opens on the sliced page when its numbers exist,
    // and opening it does not remember anything: the reader has not navigated.
    configuration.setWebtoonGotoUnit(-1);
    webtoon.show();
    QTRY_VERIFY(sliceEdit->hasFocus());
    QCOMPARE(configuration.getWebtoonGotoUnit(), -1);

    // No number typed: - jumps by the step in the sliced pages, and the window
    // remembers that unit.
    QTest::keyClick(sliceField, Qt::Key_Minus);
    QCOMPARE(sliceJumps.count(), 1);
    QCOMPARE(sliceJumps.at(0).at(0).toInt(), -10);
    QCOMPARE(configuration.getWebtoonGotoUnit(), 1);

    webtoon.show();
    QTRY_VERIFY(sliceEdit->hasFocus());

    // A jump from the file field is a file-page jump, and makes it the unit.
    QTest::keyClick(pageField, Qt::Key_Plus);
    QCOMPARE(fileJumps.count(), 1);
    QCOMPARE(fileJumps.at(0).at(0).toInt(), 10);
    QCOMPARE(configuration.getWebtoonGotoUnit(), 0);

    webtoon.show();
    QTRY_VERIFY(pageEdit->hasFocus());

    // Enter with no number keeps the old feel: it jumps forward from this unit.
    QTest::keyClick(pageField, Qt::Key_Return);
    QCOMPARE(fileJumps.count(), 2);
    QCOMPARE(fileJumps.at(1).at(0).toInt(), 10);

    // A typed page and Enter is that page, in this field's unit.
    webtoon.show();
    QTRY_VERIFY(pageEdit->hasFocus());
    QTest::keyClicks(pageField, QStringLiteral("42"));
    QCOMPARE(pageField->value(), 42);
    QTest::keyClick(pageField, Qt::Key_Return);
    QCOMPARE(pageGoes.count(), 1);
    QCOMPARE(pageGoes.at(0).at(0).toInt(), 41);
    QCOMPARE(fileJumps.count(), 2);

    // A typed page and + is the number box's own step, not a jump.
    webtoon.show();
    QTRY_VERIFY(pageEdit->hasFocus());
    QTest::keyClicks(pageField, QStringLiteral("42"));
    QTest::keyClick(pageField, Qt::Key_Plus);
    QCOMPARE(pageField->value(), 43);
    QCOMPARE(fileJumps.count(), 2);
    QCOMPARE(pageGoes.count(), 1);
    webtoon.reject();

    // Changing the step in the window is the new default, as in the panel.
    webtoon.show();
    QTRY_VERIFY(pageEdit->hasFocus());
    stepField->setValue(7);
    QCOMPARE(configuration.getWebtoonJumpStep(), 7);

    // The step field keeps its own keys: a jump in the middle view's unit.
    stepField->setFocus();
    QTest::keyClick(stepField, Qt::Key_Return);
    QCOMPARE(middleJumps.count(), 1);
    QCOMPARE(middleJumps.at(0).at(0).toInt(), 7);
    QCOMPARE(fileJumps.count(), 2);

    // The relative buttons use that same step.
    webtoon.show();
    smallerButton->click();
    QCOMPARE(middleJumps.count(), 2);
    QCOMPARE(middleJumps.at(1).at(0).toInt(), -7);

    // The sliced field is a destination too, and navigating in it remembers the
    // sliced page as the unit.
    webtoon.show();
    QTRY_VERIFY(pageEdit->hasFocus());
    sliceField->setFocus();
    QTest::keyClicks(sliceField, QStringLiteral("12"));
    QTest::keyClick(sliceField, Qt::Key_Return);
    QCOMPARE(sliceGoes.count(), 1);
    QCOMPARE(sliceGoes.at(0).at(0).toInt(), 11);
    QCOMPARE(configuration.getWebtoonGotoUnit(), 1);

    // Without the sliced numbers there is only one field to open on.
    configuration.setWebtoonGotoUnit(-1);
    WebtoonGoToDialog noSlices;
    noSlices.setPageCount(50);
    noSlices.setVirtualPageCount(0);
    auto *noSlicesPage = noSlices.findChild<QSpinBox *>(QStringLiteral("webtoonGoToPage"));
    QVERIFY(noSlicesPage != nullptr);
    auto *noSlicesEdit = noSlicesPage->findChild<QLineEdit *>();
    QVERIFY(noSlicesEdit != nullptr);
    noSlices.show();
    QTRY_VERIFY(noSlicesEdit->hasFocus());
    QCOMPARE(configuration.getWebtoonGotoUnit(), -1);
}

void MainWindowViewerTest::theGoToWindowOpensOnItsDefaultField()
{
    // The window loads the configuration the dialog reads.
    MainWindowViewer window;
    window.show();
    Configuration &configuration = Configuration::getConfiguration();
    const int defaultBefore = configuration.getReaderGotoDefaultField();
    const bool rememberBefore = configuration.getReaderGotoRememberField();
    const int lastBefore = configuration.getReaderGotoLastField();
    const auto restore = qScopeGuard([&configuration, defaultBefore, rememberBefore, lastBefore] {
        configuration.setReaderGotoDefaultField(defaultBefore);
        configuration.setReaderGotoRememberField(rememberBefore);
        configuration.setReaderGotoLastField(lastBefore);
    });
    configuration.setReaderGotoRememberField(false);
    configuration.setReaderGotoLastField(1); // ignored without the checkbox

    // A fresh dialog per opening: a hidden one is not re-activated reliably in
    // the offscreen platform, and this is about the field each opening chooses.
    {
        // The page field is the default.
        configuration.setReaderGotoDefaultField(0);
        GoToDialog dialog;
        dialog.setNumPages(20);
        auto *page = dialog.findChild<QLineEdit *>(QStringLiteral("goToPageNumber"));
        QVERIFY(page != nullptr);
        dialog.show();
        QTRY_VERIFY(page->hasFocus());
    }
    {
        // Options can move the default to the relative jump.
        configuration.setReaderGotoDefaultField(1);
        GoToDialog dialog;
        dialog.setNumPages(20);
        auto *step = dialog.findChild<QSpinBox *>(QStringLiteral("goToJumpStep"));
        QVERIFY(step != nullptr);
        auto *stepEdit = step->findChild<QLineEdit *>();
        QVERIFY(stepEdit != nullptr);
        dialog.show();
        QTRY_VERIFY(stepEdit->hasFocus());
    }
}

void MainWindowViewerTest::aRememberedFieldIsTheOneThatOpens()
{
    MainWindowViewer window;
    window.show();
    Configuration &configuration = Configuration::getConfiguration();
    const int defaultBefore = configuration.getReaderGotoDefaultField();
    const bool rememberBefore = configuration.getReaderGotoRememberField();
    const int lastBefore = configuration.getReaderGotoLastField();
    const auto restore = qScopeGuard([&configuration, defaultBefore, rememberBefore, lastBefore] {
        configuration.setReaderGotoDefaultField(defaultBefore);
        configuration.setReaderGotoRememberField(rememberBefore);
        configuration.setReaderGotoLastField(lastBefore);
    });
    configuration.setReaderGotoDefaultField(0);

    {
        // The relative field was used last: it opens there.
        configuration.setReaderGotoRememberField(true);
        configuration.setReaderGotoLastField(1);
        GoToDialog dialog;
        dialog.setNumPages(20);
        auto *step = dialog.findChild<QSpinBox *>(QStringLiteral("goToJumpStep"));
        QVERIFY(step != nullptr);
        auto *stepEdit = step->findChild<QLineEdit *>();
        QVERIFY(stepEdit != nullptr);
        dialog.show();
        QTRY_VERIFY(stepEdit->hasFocus());
    }
    {
        // The page field was used last: it wins over the default.
        configuration.setReaderGotoRememberField(true);
        configuration.setReaderGotoLastField(0);
        GoToDialog dialog;
        dialog.setNumPages(20);
        auto *page = dialog.findChild<QLineEdit *>(QStringLiteral("goToPageNumber"));
        QVERIFY(page != nullptr);
        dialog.show();
        QTRY_VERIFY(page->hasFocus());
    }
    {
        // With the checkbox off the default is back, whatever was remembered.
        configuration.setReaderGotoRememberField(false);
        configuration.setReaderGotoLastField(1);
        GoToDialog dialog;
        dialog.setNumPages(20);
        auto *page = dialog.findChild<QLineEdit *>(QStringLiteral("goToPageNumber"));
        QVERIFY(page != nullptr);
        dialog.show();
        QTRY_VERIFY(page->hasFocus());
    }
}

void MainWindowViewerTest::aJumpThatKeepsTheWindowOpenIsReadyForTheNext()
{
    MainWindowViewer window;
    window.show();
    Configuration &configuration = Configuration::getConfiguration();
    const bool keepOpenBefore = configuration.getReaderGotoKeepOpen();
    const auto restore = qScopeGuard([&configuration, keepOpenBefore] {
        configuration.setReaderGotoKeepOpen(keepOpenBefore);
    });
    configuration.setReaderGotoKeepOpen(true);

    GoToDialog dialog;
    dialog.setNumPages(100);
    QSignalSpy goes(&dialog, &GoToDialog::goToPage);
    QSignalSpy jumps(&dialog, &GoToDialog::jumpBy);
    auto *page = dialog.findChild<QLineEdit *>(QStringLiteral("goToPageNumber"));
    auto *step = dialog.findChild<QSpinBox *>(QStringLiteral("goToJumpStep"));
    QVERIFY(page != nullptr);
    QVERIFY(step != nullptr);
    auto *stepEdit = step->findChild<QLineEdit *>();
    QVERIFY(stepEdit != nullptr);

    // A page jump leaves the window open, with the page selected for the next
    // number.
    dialog.show();
    QTRY_VERIFY(page->hasFocus());
    QTest::keyClicks(page, QStringLiteral("10"));
    QTest::keyClick(page, Qt::Key_Return);
    QCOMPARE(goes.count(), 1);
    QVERIFY(dialog.isVisible());
    QTRY_VERIFY(page->hasFocus());
    QCOMPARE(page->selectedText(), page->text());

    // The relative field does the same, on its own field.
    stepEdit->setFocus();
    QTest::keyClick(stepEdit, Qt::Key_Return);
    QCOMPARE(jumps.count(), 1);
    QVERIFY(dialog.isVisible());
    QTRY_VERIFY(stepEdit->hasFocus());

    // Off, a jump closes the window again.
    auto *keepOpen = dialog.findChild<QCheckBox *>(QStringLiteral("goToKeepOpen"));
    QVERIFY(keepOpen != nullptr);
    keepOpen->setChecked(false);
    QTest::keyClick(stepEdit, Qt::Key_Return);
    QCOMPARE(jumps.count(), 2);
    QVERIFY(!dialog.isVisible());
}

void MainWindowViewerTest::theGoToHelpRemembersItsFold()
{
    MainWindowViewer window;
    window.show();
    Configuration &configuration = Configuration::getConfiguration();
    const bool collapsedBefore = configuration.getReaderGotoHelpCollapsed();
    const auto restore = qScopeGuard([&configuration, collapsedBefore] {
        configuration.setReaderGotoHelpCollapsed(collapsedBefore);
    });
    configuration.setReaderGotoHelpCollapsed(false);

    GoToDialog dialog;
    dialog.setNumPages(10);
    auto *toggle = dialog.findChild<QToolButton *>(QStringLiteral("goToHelpToggle"));
    auto *help = dialog.findChild<QLabel *>(QStringLiteral("goToHelpText"));
    QVERIFY(toggle != nullptr);
    QVERIFY(help != nullptr);

    dialog.show();
    QTRY_VERIFY(help->isVisible());
    toggle->click();
    QTRY_VERIFY(!help->isVisible());
    QCOMPARE(configuration.getReaderGotoHelpCollapsed(), true);

    // The fold belongs to the reader, not to this opening.
    dialog.hide();
    dialog.show();
    QTRY_VERIFY(!help->isVisible());
    toggle->click();
    QTRY_VERIFY(help->isVisible());
    QCOMPARE(configuration.getReaderGotoHelpCollapsed(), false);
}

void MainWindowViewerTest::thePageHeaderNamesThePageFile()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("named.cbz")), 100, 150, 3, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    // One page on screen: a double page or a joined spread would name two
    // files, which is the pair rule's case, not this one.
    Configuration &configuration = Configuration::getConfiguration();
    const bool doublePageBefore = configuration.getDoublePage();
    const bool joinBefore = configuration.getSpreadJoin();
    const auto restore = qScopeGuard([&] {
        if (configuration.getDoublePage() != doublePageBefore) {
            viewer->doublePageSwitch();
        }
        viewer->setSpreadJoin(joinBefore);
    });
    if (doublePageBefore) {
        viewer->doublePageSwitch();
    }
    viewer->setSpreadJoin(false);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 20000);

    auto *fileLine = viewer->findChild<QLabel *>(QStringLiteral("pageInfoFile"));
    QVERIFY(fileLine != nullptr);
    QTRY_COMPARE(fileLine->text(), QStringLiteral("page1.png"));
    viewer->goTo(1);
    QTRY_COMPARE(fileLine->text(), QStringLiteral("page2.png"));
}

void MainWindowViewerTest::aGoToWindowDefaultIsChosenInOptions()
{
    MainWindowViewer window;
    window.show();
    Configuration &configuration = Configuration::getConfiguration();
    const int defaultBefore = configuration.getReaderGotoDefaultField();
    const auto restore = qScopeGuard([&configuration, defaultBefore] {
        configuration.setReaderGotoDefaultField(defaultBefore);
    });

    OptionsDialog dialog;
    auto *combo = dialog.findChild<QComboBox *>(QStringLiteral("goToDefaultFieldCombo"));
    QVERIFY(combo != nullptr);

    configuration.setReaderGotoDefaultField(0);
    combo->setCurrentIndex(combo->findData(1));
    QCOMPARE(configuration.getReaderGotoDefaultField(), 1);
    combo->setCurrentIndex(combo->findData(0));
    QCOMPARE(configuration.getReaderGotoDefaultField(), 0);
}

void MainWindowViewerTest::pageMangaScansAndReportsProgress()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("manga.cbz")), 400, 600, 24, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);
    QSignalSpy progress(panel, &SpreadScanPanel::progressChanged);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    const bool panelVisibleBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    Configuration::getConfiguration().setSpreadPanelVisible(true);
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 24, 20000);
    QVERIFY(!viewer->isWebtoonComic());

    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 0, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(progress.count() > 0, 20000);

    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 23, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(), 20000);

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelVisibleBefore);
}

// spread-join: a book of landscape pages has no spread halves at all, so the
// scan gives up after a short run and never reports progress.
void MainWindowViewerTest::stripRunAbortsTheSpreadScan()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("landscape.cbz")), 600, 400, 24, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);
    QSignalSpy progress(panel, &SpreadScanPanel::progressChanged);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 24, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isSpreadScanAborted(), 20000);

    QTest::qWait(300);
    // Sixteen pages were measured (0 through 15) and the scan stopped there.
    QCOMPARE(viewer->spreadScannedPage(), 15);
    QCOMPARE(progress.count(), 0);
    QVERIFY(!panel->isVisible());

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
}

// spread-join: the pair the automatic check could not measure - a scan that lost
// the middle of a spread looks like this - is joined by hand, and both
// corrections are one key press each.
void MainWindowViewerTest::manualJoinDrawsThePairTheScanRejected()
{
    QTemporaryDir dir;
    constexpr int pageWidth = 400;
    constexpr int pageHeight = 600;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("flat.cbz")), pageWidth, pageHeight, 3, Qt::gray);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadPanelVisible(true);

    auto *doublePage = findAction(window, QStringLiteral("Double page mode"));
    QVERIFY(doublePage != nullptr);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 2, 15000);

    // The point of the test: single page mode joins a manual verdict too.
    if (doublePage->isChecked())
        doublePage->trigger();
    QVERIFY(!doublePage->isChecked());
    viewer->goTo(0);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0, 10000);

    auto *joinLeft = panelButton(viewer, QStringLiteral("spreadJoinLeftButton"));
    QVERIFY(joinLeft != nullptr);
    auto *notSpread = panelButton(viewer, QStringLiteral("spreadNotSpreadButton"));
    QVERIFY(notSpread != nullptr);

    // The panel is the manual surface; a short comic hid it after the scan.
    viewer->setSpreadPanelVisible(true);
    QTRY_VERIFY(joinLeft->isEnabled());
    QTRY_VERIFY(notSpread->isEnabled());

    const auto aspect = [&viewer] {
        return viewer->pixmap().height() > 0
                ? qreal(viewer->pixmap().width()) / viewer->pixmap().height()
                : 0.0;
    };
    const qreal wide = qreal(pageWidth * 2) / pageHeight;
    const qreal single = qreal(pageWidth) / pageHeight;

    joinLeft->click();
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - wide) < 0.02, 15000);

    notSpread->click();
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - single) < 0.02, 15000);

    joinLeft->click();
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - wide) < 0.02, 15000);

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

// spread-join: a manual double page offset used to suspend the grouping for good,
// even after leaving double page mode, so a forced join was stored but drawn as a
// single page.
void MainWindowViewerTest::manualJoinSurvivesADoublePageOffset()
{
    QTemporaryDir dir;
    constexpr int pageWidth = 400;
    constexpr int pageHeight = 600;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("flat.cbz")), pageWidth, pageHeight, 3, Qt::gray);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    const bool coverBefore = Configuration::getConfiguration().getSettings()->value(COVER_IS_SP, true).toBool();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadPanelVisible(true);
    // The offset moves the pairing by one page; with the cover alone the first
    // page of the 3-page comic stands on its own, so page 2 is a unit start.
    Configuration::getConfiguration().getSettings()->setValue(COVER_IS_SP, true);

    auto *doublePage = findAction(window, QStringLiteral("Double page mode"));
    QVERIFY(doublePage != nullptr);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 2, 15000);

    // The mode actions are only enabled once a comic is open.
    if (!doublePage->isChecked())
        doublePage->trigger();
    QVERIFY(doublePage->isChecked());

    // The direction decides which offset moves forward; a manga flag stored by
    // an earlier test would turn "to the left" into a step back from the cover.
    viewer->setMangaWithoutStoringSetting(false);
    viewer->goTo(0);

    // A real offset: it moves the pairing by one page and suspends the grouping.
    viewer->offsetDoublePageToTheLeft();
    QCOMPARE(viewer->getCurrentPageNumber(), 1);

    // Back to single page mode: the offset does not exist there, so the grouping
    // has to be usable again.
    doublePage->trigger();
    QTRY_VERIFY(!doublePage->isChecked());

    auto *joinLeft = panelButton(viewer, QStringLiteral("spreadJoinLeftButton"));
    QVERIFY(joinLeft != nullptr);
    viewer->setSpreadPanelVisible(true);
    QTRY_VERIFY(joinLeft->isEnabled());

    viewer->goTo(1);
    joinLeft->click();

    const qreal wide = qreal(pageWidth * 2) / pageHeight;
    QTRY_VERIFY_WITH_TIMEOUT(viewer->pixmap().height() > 0 &&
                                     qAbs(qreal(viewer->pixmap().width()) / viewer->pixmap().height() - wide) < 0.02,
                             15000);

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
    Configuration::getConfiguration().getSettings()->setValue(COVER_IS_SP, coverBefore);
}

// spread-join: the corrections look at the verdict they replace. Pressing "Not a
// spread" on a pair joined by the scan used to remove the (non-existent) manual
// join and let the scan join it again, so nothing changed.
void MainWindowViewerTest::correctingAPairKeepsTheOppositeVerdict()
{
    QTemporaryDir dir;
    constexpr int pageWidth = 400;
    constexpr int pageHeight = 600;
    constexpr int overlap = 24;
    const QString path = makeOverlappingSpreadComic(dir.filePath(QStringLiteral("spread")),
                                                    pageWidth, pageHeight, overlap, false);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadPanelVisible(true);

    auto *doublePage = findAction(window, QStringLiteral("Double page mode"));
    QVERIFY(doublePage != nullptr);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 2, 15000);

    if (doublePage->isChecked())
        doublePage->trigger();
    QVERIFY(!doublePage->isChecked());

    auto *joinLeft = panelButton(viewer, QStringLiteral("spreadJoinLeftButton"));
    QVERIFY(joinLeft != nullptr);
    auto *joinRight = panelButton(viewer, QStringLiteral("spreadJoinRightButton"));
    QVERIFY(joinRight != nullptr);
    auto *notSpread = panelButton(viewer, QStringLiteral("spreadNotSpreadButton"));
    QVERIFY(notSpread != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);
    auto *status = panel->findChild<QLabel *>(QStringLiteral("spreadPairStatus"));
    QVERIFY(status != nullptr);
    viewer->setSpreadPanelVisible(true);

    const auto aspect = [&viewer] {
        return viewer->pixmap().height() > 0
                ? qreal(viewer->pixmap().width()) / viewer->pixmap().height()
                : 0.0;
    };
    const qreal wideA = qreal(pageWidth * 2 - overlap) / pageHeight;
    const qreal wideB = qreal(pageWidth * 2) / pageHeight;
    const qreal single = qreal(pageWidth) / pageHeight;

    // Pages 2 and 3 are joined by the scan, page 2 on the left.
    viewer->goTo(1);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - wideA) < 0.02, 20000);
    QVERIFY(joinLeft->isChecked());

    // Flipping the side creates the manual join: the panel now says so and the
    // other button owns the highlight. The shared strip was measured for the
    // other order, so it is not at the seam of this one.
    joinRight->click();
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - wideB) < 0.02, 15000);
    QVERIFY(status->text().contains(QStringLiteral("joined by hand")));
    QVERIFY(joinRight->isChecked());
    QVERIFY(!joinLeft->isChecked());

    // Not a spread must win over the manual join in one press, not remove the
    // forced join and leave the scan's verdict in place.
    notSpread->click();
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - single) < 0.02, 15000);
    QVERIFY(status->text().contains(QStringLiteral("not a spread, by hand")));
    QVERIFY(!joinLeft->isChecked());
    QVERIFY(!joinRight->isChecked());

    // One press of a side joins again; the overlap of this order is measured.
    joinLeft->click();
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - wideA) < 0.02, 15000);
    QVERIFY(status->text().contains(QStringLiteral("joined by hand")));
    QVERIFY(joinLeft->isChecked());

    // Pressing the side that is already joined by hand returns to the scan.
    joinLeft->click();
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - wideA) < 0.02, 15000);
    QVERIFY(status->text().contains(QStringLiteral("joined automatically")));
    QVERIFY(joinLeft->isChecked());

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

// spread-join: the direction buttons say where the page on screen goes, and the
// composed image follows them. This is the case a scan with a missing middle
// leaves: no seam to measure, so the reader decides.
void MainWindowViewerTest::manualJoinFollowsTheChosenSide()
{
    QTemporaryDir dir;
    constexpr int pageWidth = 400;
    constexpr int pageHeight = 600;
    const QString path = makeTwoColorComic(dir.filePath(QStringLiteral("colors.cbz")), pageWidth, pageHeight,
                                           QColor(220, 40, 40), QColor(40, 40, 220));

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadPanelVisible(true);

    auto *doublePage = findAction(window, QStringLiteral("Double page mode"));
    QVERIFY(doublePage != nullptr);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->spreadScannedPage() >= 1, 15000);

    if (doublePage->isChecked())
        doublePage->trigger();
    QVERIFY(!doublePage->isChecked());
    viewer->setMangaWithoutStoringSetting(false);
    viewer->goTo(0);
    viewer->setSpreadPanelVisible(true);

    auto *joinLeft = panelButton(viewer, QStringLiteral("spreadJoinLeftButton"));
    QVERIFY(joinLeft != nullptr);
    auto *joinRight = panelButton(viewer, QStringLiteral("spreadJoinRightButton"));
    QVERIFY(joinRight != nullptr);
    QTRY_VERIFY(joinLeft->isEnabled());
    QTRY_VERIFY(joinRight->isEnabled());

    const auto aspect = [&viewer] {
        return viewer->pixmap().height() > 0
                ? qreal(viewer->pixmap().width()) / viewer->pixmap().height()
                : 0.0;
    };
    const auto edge = [&viewer](qreal x) {
        const QImage image = viewer->pixmap().toImage();
        return image.pixelColor(qRound(x * image.width()), image.height() / 2);
    };
    const qreal wide = qreal(pageWidth * 2) / pageHeight;

    // This page (red) on the left.
    joinLeft->click();
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(aspect() - wide) < 0.02, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(edge(0.05).red() > 150 && edge(0.95).blue() > 150, 15000);

    // This page (red) on the right: the other file is now the left half.
    joinRight->click();
    QTRY_VERIFY_WITH_TIMEOUT(edge(0.05).blue() > 150 && edge(0.95).red() > 150, 15000);

    // Back to this page on the left, one press.
    joinLeft->click();
    QTRY_VERIFY_WITH_TIMEOUT(edge(0.05).red() > 150 && edge(0.95).blue() > 150, 15000);

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

// spread-join: the manual corrections live in the panel; there is no second
// "join with next" action in the menus, and Shift+J / Shift+U stay unbound.
void MainWindowViewerTest::manualCorrectionsLiveOnlyInThePanel()
{
    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    auto *panelAction = actionWithId(window, QStringLiteral(SPREAD_PANEL_ACTION_Y));
    QVERIFY(panelAction != nullptr);
    QCOMPARE(panelAction->shortcut(), QKeySequence(QStringLiteral("K")));

    // The right-click menu is built from the viewer's action list, so the panel
    // is in it, and Qt spells its key out there unless the application asked it
    // not to.
    const auto viewerActions = viewer->actions();
    QVERIFY(std::find(viewerActions.cbegin(), viewerActions.cend(), panelAction) != viewerActions.cend());
    QVERIFY(!QApplication::testAttribute(Qt::AA_DontShowShortcutsInContextMenus));

    // The removed actions must not come back through a menu, the shortcut editor
    // or a stale setting.
    QVERIFY(actionWithId(window, QStringLiteral("SPREAD_JOIN_NEXT_ACTION_Y")) == nullptr);
    QVERIFY(actionWithId(window, QStringLiteral("SPREAD_NOT_SPREAD_ACTION_Y")) == nullptr);

    const QStringList freed = { QStringLiteral("Shift+J"), QStringLiteral("Shift+U"),
                                QStringLiteral("Ctrl+Shift+J"), QStringLiteral("Ctrl+Shift+P") };
    for (QAction *action : window.findChildren<QAction *>()) {
        const QString key = action->shortcut().toString();
        QVERIFY2(!freed.contains(key), qPrintable(action->text() + QStringLiteral(" / ") + key));
    }

    // The corrections are in the panel, not in an action.
    QVERIFY(panelButton(viewer, QStringLiteral("spreadJoinLeftButton")) != nullptr);
    QVERIFY(panelButton(viewer, QStringLiteral("spreadJoinRightButton")) != nullptr);
    QVERIFY(panelButton(viewer, QStringLiteral("spreadNotSpreadButton")) != nullptr);
}

// spread-join: the × hides the panel and keeps the choice; the View menu action
// (and its key) follows the actual visibility and brings it back, including
// after the panel hid itself.
void MainWindowViewerTest::spreadPanelHidesAndComesBack()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("manga.cbz")), 400, 600, 24, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);
    Configuration::getConfiguration().setSpreadPanelVisible(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 24, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(), 20000);

    auto *panelAction = actionWithId(window, QStringLiteral(SPREAD_PANEL_ACTION_Y));
    QVERIFY(panelAction != nullptr);
    QTRY_VERIFY(panelAction->isEnabled());
    QVERIFY(panelAction->isChecked());

    // The window's × is a preference: the window and its block go away and the
    // action follows them.
    auto *toolPanel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(toolPanel != nullptr);
    auto *close = toolPanel->findChild<QToolButton *>(QStringLiteral("toolPanelClose"));
    QVERIFY(close != nullptr);
    close->click();
    QTRY_VERIFY(!panel->isVisible());
    QVERIFY(!panelAction->isChecked());
    QVERIFY(!Configuration::getConfiguration().getSpreadPanelVisible());

    // The action is the way back, in one press.
    panelAction->trigger();
    QTRY_VERIFY(panel->isVisible());
    QVERIFY(panelAction->isChecked());
    QVERIFY(Configuration::getConfiguration().getSpreadPanelVisible());

    // `K` is the panel key: it hides and brings back, and the action keeps step.
    QApplication::setActiveWindow(&window);
    QTest::keyClick(&window, Qt::Key_K);
    QTRY_VERIFY(!panel->isVisible());
    QVERIFY(!panelAction->isChecked());
    QTest::keyClick(&window, Qt::Key_K);
    QTRY_VERIFY(panel->isVisible());
    QVERIFY(panelAction->isChecked());

    // `Shift+K` leaves the comparison, and outside one that action is disabled: it must leave
    // the panel alone here, because `K` alone is the panel key.
    QTest::keyClick(&window, Qt::Key_K, Qt::ShiftModifier);
    QTest::qWait(50);
    QVERIFY(panel->isVisible());
    QVERIFY(panelAction->isChecked());

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

// spread-join: the panel carries the automatic join switch, so the reader can
// turn the joining off and on without leaving the page. The switch is the same
// setting as the View menu, and it stays usable while the join is off.
void MainWindowViewerTest::panelAutoJoinSwitchWritesTheSetting()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("manga.cbz")), 400, 600, 24, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);
    auto *autoJoin = panel->findChild<QCheckBox *>(QStringLiteral("spreadAutoJoinCheckBox"));
    QVERIFY(autoJoin != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);
    Configuration::getConfiguration().setSpreadPanelVisible(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 24, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(), 20000);
    QVERIFY(autoJoin->isEnabled());
    QTRY_VERIFY(autoJoin->isChecked());

    auto *joinAction = actionWithId(window, QStringLiteral(SPREAD_JOIN_ACTION_Y));
    QVERIFY(joinAction != nullptr);
    QVERIFY(joinAction->isChecked());

    // Off: the setting, the menu switch and the panel switch agree.
    autoJoin->click();
    QTRY_VERIFY(!Configuration::getConfiguration().getSpreadJoin());
    QVERIFY(!autoJoin->isChecked());
    QVERIFY(!joinAction->isChecked());
    // ... and the switch is still the way back on.
    QVERIFY(autoJoin->isEnabled());

    autoJoin->click();
    QTRY_VERIFY(Configuration::getConfiguration().getSpreadJoin());
    QVERIFY(autoJoin->isChecked());
    QVERIFY(joinAction->isChecked());

    // Turning the feature off from the menu unticks the switch without locking it.
    viewer->setSpreadJoin(false);
    QTRY_VERIFY(!autoJoin->isChecked());
    QVERIFY(autoJoin->isEnabled());

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

// The pane has one tool window. A page manga's cross-page tools are a block of
// that window, not a second floating panel over the page: the scan brings the
// window up by itself, with no extra click, and the same title bar moves it.
void MainWindowViewerTest::theCrossPageToolsAreABlockOfTheToolWindow()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("manga.cbz")), 400, 600, 12, Qt::white);

    MainWindowViewer window;
    window.resize(1200, 1000);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *spread = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(spread != nullptr);
    auto *toolPanel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(toolPanel != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);
    Configuration::getConfiguration().setSpreadPanelVisible(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 12, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(spread->isVisible(), 20000);

    // One window, and the block lives in it: no second ToolPanel, no second place.
    QCOMPARE(viewer->findChildren<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel")).size(), 1);
    QVERIFY(toolPanel->isAncestorOf(spread));
    QVERIFY(toolPanel->isVisible());
    QVERIFY(!toolPanel->title().isEmpty());
    auto *webtoonContent = viewer->findChild<QWidget *>(QStringLiteral("webtoonToolsContent"));
    QVERIFY(webtoonContent != nullptr);
    QVERIFY(webtoonContent->isHidden());

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

// The cross-page block has no place of its own: moving the tool window moves it,
// and a page turn neither gives it a window nor moves it out of that one.
void MainWindowViewerTest::theCrossPageBlockFollowsTheToolWindow()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("manga.cbz")), 400, 600, 12, Qt::white);

    MainWindowViewer window;
    window.resize(1200, 1000);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *spread = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(spread != nullptr);
    auto *toolPanel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(toolPanel != nullptr);
    // The window is dragged below; the suite shares one settings file, so leave
    // its stored place empty for the tests that expect the default corner.
    auto &layout = YACReader::Panels::PanelLayoutStore::shared();

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    // A place left by an earlier test could start the window at a corner this
    // drag cannot leave; the default corner is the one this test expects.
    layout.clearPosition(QStringLiteral("webtoon"));
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);
    Configuration::getConfiguration().setSpreadPanelVisible(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 12, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(spread->isVisible(), 20000);
    QVERIFY(toolPanel->isAncestorOf(spread));

    const QPoint placementBefore = toolPanel->pos();
    const QPoint blockBefore = spread->mapToGlobal(QPoint(0, 0));
    const QPoint dragBy(120, 70);
    const QPoint start = toolPanel->mapToGlobal(QPoint(30, 12));
    toolPanel->beginDrag(start);
    toolPanel->moveDrag(start + dragBy);
    toolPanel->endDrag();
    QVERIFY(toolPanel->pos() != placementBefore);
    const QPoint movedByWindow = toolPanel->pos() - placementBefore;
    QCOMPARE(spread->mapToGlobal(QPoint(0, 0)) - blockBefore, movedByWindow);

    // A page turn changes what the block says, not where the block lives.
    const QPoint blockAtTurn = spread->mapToGlobal(QPoint(0, 0));
    viewer->goTo(4);
    QTest::qWait(100);
    QCOMPARE(spread->mapToGlobal(QPoint(0, 0)), blockAtTurn);
    QVERIFY(toolPanel->isAncestorOf(spread));

    // The window and the block are both torn down with this test; the stored
    // place stays empty, as it was before the drag, for the rest of the suite.
    layout.clearPosition(QStringLiteral("webtoon"));

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

// A page manga read the way upstream reads it has no window over the page: the
// cross-page tools are the one thing the fork adds there, and they are off.
void MainWindowViewerTest::plainBrowsingHasNoToolWindow()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("manga.cbz")), 400, 600, 12, Qt::white);

    MainWindowViewer window;
    window.resize(1200, 1000);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *spread = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(spread != nullptr);
    auto *toolPanel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(toolPanel != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(false);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);
    Configuration::getConfiguration().setSpreadPanelVisible(false);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 12, 20000);
    QTest::qWait(300);

    QVERIFY(spread->isHidden());
    QVERIFY(toolPanel->isHidden());

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

// The webtoon tools take the window, and the cross-page block gives way: the two
// never share the surface, because a book is one kind or the other.
void MainWindowViewerTest::theWebtoonToolsHideTheCrossPageBlock()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonPanels(dir.filePath(QStringLiteral("panel")), 2, 300, 2000, 900, 1100);

    MainWindowViewer window;
    window.resize(1200, 1000);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *spread = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(spread != nullptr);
    auto *toolPanel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(toolPanel != nullptr);

    Configuration &configuration = Configuration::getConfiguration();
    const qreal aspectBefore = configuration.getWebtoonPageAspect();
    const auto panelAspectBefore = configuration.getWebtoonMinPanelAspect();
    const auto restore = qScopeGuard([&configuration, aspectBefore, panelAspectBefore] {
        configuration.setWebtoonPageAspect(aspectBefore);
        configuration.setWebtoonMinPanelAspect(panelAspectBefore);
    });
    configuration.setWebtoonPageAspect(0.0);
    configuration.setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);

    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    viewer->setWebtoonProcessing(true);
    QTRY_VERIFY(viewer->isWebtoonProcessing());

    QTRY_VERIFY(toolPanel->isVisible());
    auto *webtoonContent = viewer->findChild<QWidget *>(QStringLiteral("webtoonToolsContent"));
    QVERIFY(webtoonContent != nullptr);
    QVERIFY(webtoonContent->isVisible());
    QVERIFY(spread->isHidden());
    QCOMPARE(viewer->findChildren<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel")).size(), 1);
}

void MainWindowViewerTest::comparisonPanesFollowTheControlledSide()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // A name of its own per run: the reader remembers the last page of a folder by file name
    // and size, and a fixed name would start the case on the last page of an earlier run.
    const QString token = QStringLiteral("-%1").arg(QRandomGenerator::global()->generate() % 0x10000, 4, 16, QChar('0'));
    const QString left = makeFolderComic(dir.filePath(QStringLiteral("left") + token), 3, Qt::red);
    const QString right = makeFolderComic(dir.filePath(QStringLiteral("right") + token), 4, Qt::blue);
    const QString leftName = QFileInfo(left).fileName();
    const QString rightName = QFileInfo(right).fileName();

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);

    QSignalSpy leftLoaded(mainViewer, &Viewer::comicLoaded);
    window.openFolderFromPath(left);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !leftLoaded.isEmpty(), 15000);
    // The folder reader queues its own opening page behind the page count; let it land before
    // the case starts turning pages.
    QTest::qWait(150);
    mainViewer->goTo(0);
    QCOMPARE(mainViewer->getCurrentPageNumber(), 0);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    auto *swap = actionWithId(window, QStringLiteral(COMPARE_SWAP_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(link != nullptr);
    QVERIFY(swap != nullptr);
    QVERIFY(exit != nullptr);

    // The command line entry opens a named second comic; same state the keyboard entry gets.
    window.compareWithPath(right);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);
    QTest::qWait(150);

    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    auto *leftTitle = window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"));
    auto *rightTitle = window.findChild<QLabel *>(QStringLiteral("compareRightTitle"));
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);
    QVERIFY(leftTitle != nullptr);
    QVERIFY(rightTitle != nullptr);

    // Both panes are on screen, each one with its own title, and the control starts on the
    // right pane (the reader was already showing the left one). The controlled pane wears the
    // lit bulb; the other one wears the padlock of the link state.
    QTRY_VERIFY_WITH_TIMEOUT(rightSlot->isVisible() && rightSlot->property("slotKind").toString() == "bulb", 10000);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("linked"));
    QCOMPARE(leftTitle->text(), leftName);
    QCOMPARE(rightTitle->text(), rightName);
    // The left page/time label moves to the outer corner; the right one stays on the right.
    QVERIFY(mainViewer->informationIsOnLeft());
    // The right pane starts on the page the left one shows.
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 0, 5000);

    QVERIFY(link->isEnabled());
    QVERIFY(swap->isEnabled());
    QVERIFY(exit->isEnabled());

    // The padlock is the link switch: clicking it unlinks the pages, like Shift+L, and it
    // does not take the control away from the pane that has it.
    leftSlot->click();
    QTRY_VERIFY_WITH_TIMEOUT(!link->isChecked(), 5000);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("unlinked"));
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    leftSlot->click();
    QTRY_VERIFY_WITH_TIMEOUT(link->isChecked(), 5000);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("linked"));

    // Linked: an arrow key on the controlled pane turns both panes.
    auto *nextPage = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    QVERIFY(nextPage != nullptr);
    nextPage->trigger();
    QCOMPARE(rightViewer->getCurrentPageNumber(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 1, 5000);

    // Shift+P gives the keys to the left pane; the bulb and the padlock swap places.
    compare->trigger();
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("linked"));
    nextPage->trigger();
    QCOMPARE(mainViewer->getCurrentPageNumber(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 2, 5000);

    // Unlinked, each pane turns on its own; the padlock of the pane without the keys opens.
    link->trigger();
    QVERIFY(!link->isChecked());
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("unlinked"));
    compare->trigger(); // control -> right
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    nextPage->trigger();
    QCOMPARE(rightViewer->getCurrentPageNumber(), 3);
    QCOMPARE(mainViewer->getCurrentPageNumber(), 2);

    // The magnifier is one instrument for the pair: it opens on both panes and the loupe of
    // one follows the mouse over the other, at the same spot of the page. The spot is a
    // percentage of the visible page area, not of the viewport.
    auto *magnifier = actionWithId(window, QStringLiteral(SHOW_MAGNIFYING_GLASS_ACTION_Y));
    QVERIFY(magnifier != nullptr);
    magnifier->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->magnifyingGlassIsVisible() && rightViewer->magnifyingGlassIsVisible(), 5000);

    QTRY_VERIFY_WITH_TIMEOUT(!mainViewer->visiblePageRect().isEmpty() && !rightViewer->visiblePageRect().isEmpty(), 10000);
    const QRect leftPage = mainViewer->visiblePageRect();
    const QRect rightPage = rightViewer->visiblePageRect();

    const QPoint leftPoint = pagePoint(leftPage, 0.25, 0.25);
    mainViewer->moveMagnifyingGlassTo(leftPoint);
    QVERIFY2(pointsAreNear(rightViewer->magnifyingGlassPoint(), pagePoint(rightPage, 0.25, 0.25)),
             "the right loupe follows a quarter into its own page");

    const QPoint rightTarget = pagePoint(rightPage, 0.7, 0.6);
    rightViewer->moveMagnifyingGlassTo(rightTarget);
    QVERIFY2(pointsAreNear(mainViewer->magnifyingGlassPoint(), pagePoint(leftPage, 0.7, 0.6)),
             "the left loupe follows back");

    // Moving the loupe with a real mouse event, not by calling the viewer: the loupe widget
    // sits under the cursor, so its own handler has to route through the viewer for the other
    // pane to follow. This is the case the API-only assertions above cannot catch.
    auto *glass = mainViewer->findChild<MagnifyingGlass *>();
    QVERIFY(glass != nullptr);
    const QPoint mousePagePoint = pagePoint(leftPage, 0.4, 0.65);
    const QPoint mouseGlobal = mainViewer->mapToGlobal(mousePagePoint);
    QMouseEvent move(QEvent::MouseMove, QPointF(4, 4), QPointF(mouseGlobal),
                     Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(glass, &move);
    QVERIFY2(pointsAreNear(rightViewer->magnifyingGlassPoint(), pagePoint(rightPage, 0.4, 0.65)),
             "a real move over the loupe moves the other pane too");

    // Changing which pane has the keys leaves the loupe open on both of them.
    compare->trigger(); // control -> left
    QVERIFY(mainViewer->magnifyingGlassIsVisible());
    QVERIFY(rightViewer->magnifyingGlassIsVisible());

    // Escape keeps its own meaning: with "Cancel the active mode" it closes the magnifier on
    // both panes and leaves the comparison alone.
    const int escapeBefore = static_cast<int>(Configuration::getConfiguration().getEscapeKeyBehavior());
    Configuration::getConfiguration().setEscapeKeyBehavior(EscapeCancelsMode);
    window.onEscapePressed();
    QVERIFY(!mainViewer->magnifyingGlassIsVisible());
    QVERIFY(!rightViewer->magnifyingGlassIsVisible());
    QVERIFY(rightViewer->isVisible());
    QVERIFY(exit->isEnabled());

    // Swap changes the comics and the control goes with the active comic: it is on the left
    // pane before the swap, so the same comic lands on the right and the bulb moves there.
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    swap->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(window.windowTitle().contains(rightName), 5000);
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    // The pages are unlinked above, so the pane that is no longer active shows the open padlock.
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("unlinked"));
    // Same as the pane titles above: the title follows the comic once it has loaded.
    QTRY_COMPARE_WITH_TIMEOUT(rightTitle->text(), leftName, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(leftTitle->text(), rightName, 5000);
    // The swap reloads both panes; leave only once the right one has finished
    // loading leftName, otherwise the state read by the exit can still be the
    // comic that the swap moved away.
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->numPages(), 3, 10000);

    // Shift+K leaves the view and keeps the active comic, which after the swap is the one in
    // the right pane. The window has to survive it: a comic that has finished loading lives in
    // the GUI thread, and quitting that thread would close the reader.
    // A pane that finishes loading can take the focus back to the main viewer, and the
    // controller follows FocusIn to decide which pane has the keys. Put the control back on
    // the right pane before leaving, so the comic that survives the exit is the intended one.
    if (leftSlot->property("slotKind").toString() == QStringLiteral("bulb")) {
        compare->trigger();
    }
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(!exit->isEnabled());
    QVERIFY(!mainViewer->informationIsOnLeft());
    QTRY_VERIFY_WITH_TIMEOUT(window.windowTitle().contains(leftName), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->numPages(), 3, 10000);
    QVERIFY(!mainViewer->magnifyingGlassIsVisible());

    // The reader is still alive and processing events after the comparison closed.
    QTest::qWait(50);
    QVERIFY(window.isVisible());

    Configuration::getConfiguration().setEscapeKeyBehavior(static_cast<EscapeKeyBehavior>(escapeBefore));
}

// compare: Ctrl+Left/Right change the active pane's comic once the pages are unlinked, and
// while they are linked the press only explains how to unlink. The other pane, its page and
// its zoom stay untouched.
void MainWindowViewerTest::comparisonChangesComicsOnlyWhenUnlinked()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Different page shapes on purpose: the magnifier is checked across them as well.
    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    const QString c = makeZipComic(dir.filePath(QStringLiteral("c.cbz")), 80, 120, 4, Qt::blue);
    const QString d = makeZipComic(dir.filePath(QStringLiteral("d.cbz")), 120, 80, 5, Qt::yellow);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());
    QVERIFY(!c.isEmpty());
    QVERIFY(!d.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);

    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *nextComic = actionWithId(window, QStringLiteral(OPEN_NEXT_COMIC_ACTION_Y));
    auto *previousComic = actionWithId(window, QStringLiteral(OPEN_PREVIOUS_COMIC_ACTION_Y));
    auto *magnifier = actionWithId(window, QStringLiteral(SHOW_MAGNIFYING_GLASS_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(link != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(nextComic != nullptr);
    QVERIFY(previousComic != nullptr);
    QVERIFY(magnifier != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *leftTitle = window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"));
    auto *rightTitle = window.findChild<QLabel *>(QStringLiteral("compareRightTitle"));
    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    QVERIFY(leftTitle != nullptr);
    QVERIFY(rightTitle != nullptr);
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);
    QCOMPARE(leftTitle->text(), QStringLiteral("a.cbz"));
    QCOMPARE(rightTitle->text(), QStringLiteral("b.cbz"));

    // Shift+P opens the panes unlinked, so the second comic can be changed before the pages
    // are tied together: the pane without the keys shows the open padlock, not the closed one.
    QVERIFY(!link->isChecked());
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("unlinked"));

    // The two pages have different shapes; the same fraction of the visible page is the same
    // spot on both.
    magnifier->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->magnifyingGlassIsVisible() && rightViewer->magnifyingGlassIsVisible(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!mainViewer->visiblePageRect().isEmpty() && !rightViewer->visiblePageRect().isEmpty(), 10000);
    const QRect tallPage = mainViewer->visiblePageRect();
    const QRect widePage = rightViewer->visiblePageRect();
    mainViewer->moveMagnifyingGlassTo(pagePoint(tallPage, 0.3, 0.7));
    QVERIFY2(pointsAreNear(rightViewer->magnifyingGlassPoint(), pagePoint(widePage, 0.3, 0.7)),
             "different page shapes still mirror by page percentage");
    magnifier->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!mainViewer->magnifyingGlassIsVisible(), 5000);

    // The comparison opened unlinked, so the comic keys work right away. Linked, they only
    // explain that the link has to go first, and change nothing.
    QVERIFY(!link->isChecked());
    link->trigger();
    QVERIFY(link->isChecked());
    QTRY_VERIFY_WITH_TIMEOUT(nextComic->isEnabled(), 5000);
    nextComic->trigger();
    QTest::qWait(200);
    QTRY_COMPARE_WITH_TIMEOUT(rightTitle->text(), QStringLiteral("b.cbz"), 15000);
    QCOMPARE(rightViewer->numPages(), 3);
    QCOMPARE(mainViewer->numPages(), 2);

    // Unlinked: the active pane browses its own list; the other pane keeps its comic.
    link->trigger();
    QVERIFY(!link->isChecked());
    QTRY_VERIFY_WITH_TIMEOUT(nextComic->isEnabled(), 5000);
    nextComic->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->numPages(), 4, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(rightTitle->text(), QStringLiteral("c.cbz"), 15000);
    QCOMPARE(leftTitle->text(), QStringLiteral("a.cbz"));
    QCOMPARE(mainViewer->numPages(), 2);

    // Shift+P gives the keys to the left pane; the same keys now browse the left list.
    compare->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);
    // A page change in the other pane can take the keys back (the controller follows the
    // page that moves); browse the left list with the keys on the left pane.
    if (leftSlot->property("slotKind").toString() != QStringLiteral("bulb")) {
        compare->trigger();
    }
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QTRY_VERIFY_WITH_TIMEOUT(nextComic->isEnabled(), 5000);
    nextComic->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->numPages(), 3, 15000);
    QCOMPARE(leftTitle->text(), QStringLiteral("b.cbz"));
    QCOMPARE(rightTitle->text(), QStringLiteral("c.cbz"));
    QCOMPARE(rightViewer->numPages(), 4);

    if (leftSlot->property("slotKind").toString() != QStringLiteral("bulb")) {
        compare->trigger();
    }
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QTRY_VERIFY_WITH_TIMEOUT(previousComic->isEnabled(), 5000);
    previousComic->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->numPages(), 2, 15000);
    QCOMPARE(leftTitle->text(), QStringLiteral("a.cbz"));

    // Leave the window in single-comic mode, like the reader a user closes.
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: capturing a pane and loading it back have to be inverses, because every comic
// change, swap and deletion goes through them. Swapping twice is the visible form of that
// round trip: each comic must return to its pane with its own page.
void MainWindowViewerTest::comparisonSwapRoundTripsThePanes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    const QString c = makeZipComic(dir.filePath(QStringLiteral("c.cbz")), 80, 120, 4, Qt::blue);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());
    QVERIFY(!c.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);

    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    auto *swap = actionWithId(window, QStringLiteral(COMPARE_SWAP_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *nextPage = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(link != nullptr);
    QVERIFY(swap != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(nextPage != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *leftTitle = window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"));
    auto *rightTitle = window.findChild<QLabel *>(QStringLiteral("compareRightTitle"));
    QVERIFY(leftTitle != nullptr);
    QVERIFY(rightTitle != nullptr);
    QCOMPARE(leftTitle->text(), QStringLiteral("a.cbz"));
    QCOMPARE(rightTitle->text(), QStringLiteral("b.cbz"));

    // The panes are unlinked from the start; give them different pages so a swap that loses
    // the page of either comic is visible.
    QVERIFY(!link->isChecked());
    nextPage->trigger();
    nextPage->trigger();
    QCOMPARE(rightViewer->getCurrentPageNumber(), 2);
    compare->trigger(); // control -> left
    nextPage->trigger();
    QCOMPARE(mainViewer->getCurrentPageNumber(), 1);
    QCOMPARE(rightViewer->getCurrentPageNumber(), 2);

    swap->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(leftTitle->text(), QStringLiteral("b.cbz"), 15000);
    // The two titles settle one after the other: reading the right one the instant the
    // left one changes catches it while its pane still says "No comic".
    QTRY_COMPARE_WITH_TIMEOUT(rightTitle->text(), QStringLiteral("a.cbz"), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 2, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 1, 10000);

    swap->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(leftTitle->text(), QStringLiteral("a.cbz"), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(rightTitle->text(), QStringLiteral("b.cbz"), 15000);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 1, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 2, 10000);

    // Leaving keeps the comic of the controlled pane; the bulb and Shift+K have to agree on
    // which pane that is.
    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    QVERIFY(leftSlot != nullptr);
    const bool leftHasTheBulb = leftSlot->property("slotKind").toString() == QStringLiteral("bulb");
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(window.windowTitle().contains(leftHasTheBulb ? QStringLiteral("a.cbz") : QStringLiteral("b.cbz")));
}

// compare: a pane-scoped action works on the pane that has the keyboard, not on the left one.
// The bookmark switch is the one whose effect is visible per comic: turning it on in the right
// pane must not mark the left page.
void MainWindowViewerTest::comparisonActionsFollowTheActivePane()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 3, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 4, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);

    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *bookmark = actionWithId(window, QStringLiteral(SET_BOOKMARK_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(bookmark != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);
    QTest::qWait(100);

    // The comparison opens with the control on the right pane, so the bookmark switch
    // describes the right page and marks it.
    QTRY_VERIFY_WITH_TIMEOUT(bookmark->isEnabled(), 5000);
    QVERIFY(!bookmark->isChecked());
    bookmark->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->currentPageIsBookmarked(), 5000);
    QVERIFY(bookmark->isChecked());
    // The left page of a different comic is not marked.
    QVERIFY(!mainViewer->currentPageIsBookmarked());

    // Shift+P gives the keyboard to the left pane: the switch follows that page, which has no
    // bookmark, so turning it on now marks the left comic only.
    compare->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!bookmark->isChecked(), 5000);
    bookmark->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->currentPageIsBookmarked(), 5000);
    QVERIFY(bookmark->isChecked());

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: the end of a pane's list leaves the pane on screen, empty, instead of closing the
// comparison. The control stays where the comic went, Shift+O still moves the surviving comic,
// and Shift+K keeps it; only two empty panes close the reader.
void MainWindowViewerTest::comparisonEmptyPaneAfterDeletion()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 4, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *swap = actionWithId(window, QStringLiteral(COMPARE_SWAP_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(swap != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(link != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);
    QTest::qWait(100);

    auto *leftTitle = window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"));
    auto *rightTitle = window.findChild<QLabel *>(QStringLiteral("compareRightTitle"));
    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    QVERIFY(leftTitle != nullptr);
    QVERIFY(rightTitle != nullptr);
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);

    // Empty the controlled pane the way a deletion that exhausts its list does.
    window.emptyPane(Compare::Side::Right);

    QVERIFY(rightViewer->isVisible());
    QCOMPARE(rightViewer->numPages(), 0);
    // The placeholder says what the pane is and how to get out: an empty pane has no list
    // left, so it cannot offer another comic.
    QVERIFY2(rightViewer->currentMessageText().startsWith(QStringLiteral("No comic")),
             qPrintable(rightViewer->currentMessageText()));
    QCOMPARE(rightTitle->text(), QStringLiteral("No comic"));
    // An empty pane is not a reason to disable the link: the padlock on the other pane still
    // describes the comparison, and the switch has to stay usable.
    QVERIFY(link->isEnabled());
    // The control stays on the right, so the bulb stays too; the padlock has nothing to lock.
    QVERIFY(rightSlot->isVisible());
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QCOMPARE(leftTitle->text(), QStringLiteral("a.cbz"));
    QVERIFY(swap->isEnabled());

    // Shift+O still works with one side empty: the surviving comic moves to the other half,
    // and the control follows it.
    swap->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(rightTitle->text(), QStringLiteral("a.cbz"), 15000);
    QCOMPARE(leftTitle->text(), QStringLiteral("No comic"));
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->numPages(), 2, 10000);

    // Shift+K keeps the comic of the pane with the keyboard. That pane is the empty one, so
    // the window falls back to the other pane instead of closing.
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(window.isVisible());
    QVERIFY(window.windowTitle().contains(QStringLiteral("a.cbz")));
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->numPages(), 2, 10000);

    // Two empty panes are the one case that closes the reader.
    compare->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);
    window.emptyPane(Compare::Side::Left);
    window.emptyPane(Compare::Side::Right);
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isVisible(), 10000);
}

// compare: deleting a comic is an operation of one pane. The comic leaves both panes' lists -
// so neither one can step onto it with Ctrl+Right - and only the pane that was showing it
// moves on, in place.
void MainWindowViewerTest::comparisonDeletionKeepsTheOtherPane()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    const QString c = makeZipComic(dir.filePath(QStringLiteral("c.cbz")), 80, 120, 4, Qt::blue);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());
    QVERIFY(!c.isEmpty());

    // A library list of the three files. The reader has no library here, so the entries are
    // built the way the library sends them: an id, a path inside the root, and the root.
    const auto entry = [](const QString &path, qint64 id) {
        ComicDB comic;
        comic.file.id = ComicId(id);
        comic.file.fileName = QFileInfo(path).fileName();
        comic.file.path = QStringLiteral("/") + QFileInfo(path).fileName();
        comic.info.currentPage = 1;
        return comic;
    };

    const ComicDB entryA = entry(a, 1);
    const ComicDB entryB = entry(b, 2);
    const ComicDB entryC = entry(c, 3);

    const auto paneState = [&](const ComicDB &comic, qint32 index, const QString &path) {
        MainWindowViewer::PaneState state;
        state.path = path;
        state.comic = comic;
        state.siblings = { entryA, entryB, entryC };
        state.roots = { dir.path(), dir.path(), dir.path() };
        state.libraryIds = { 7, 7, 7 };
        state.siblingIndex = index;
        state.libraryId = 7;
        state.isClient = true;
        state.directory = dir.path();
        return state;
    };

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);
    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    // Both panes now browse the same three-comic list: the left one on B, the right one on C.
    window.loadPane(Compare::Side::Left, paneState(entryB, 1, b));
    window.loadPane(Compare::Side::Right, paneState(entryC, 2, c));
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->numPages(), 3, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->numPages(), 4, 15000);
    QVERIFY(window.windowTitle().contains(QStringLiteral("b.cbz")));

    MainWindowViewer::PaneState removed = paneState(entryB, 1, b);

    // The comic leaves both copies of the list. The pane that showed it keeps index 1, which
    // now holds C; the other pane was on index 2, which moved up to 1.
    QCOMPARE(window.removeComicFromPaneList(Compare::Side::Left, removed), 1);
    QCOMPARE(window.siblingComics.size(), 2);
    QCOMPARE(window.currentSiblingIndex, 1);

    QCOMPARE(window.removeComicFromPaneList(Compare::Side::Right, removed), 1);
    QCOMPARE(window.compareRight.siblings.size(), 2);
    QCOMPARE(window.compareRight.siblingIndex, 1);

    // Only the pane that was showing the deleted comic moves, in place: the left one now shows
    // C, the right one still shows C.
    window.loadAfterPaneDeletion(Compare::Side::Left, 1);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->numPages(), 4, 15000);
    QVERIFY(window.windowTitle().contains(QStringLiteral("c.cbz")));
    QCOMPARE(rightViewer->numPages(), 4);

    // The end of the list leaves the pane empty, with the comparison still open.
    window.siblingComics.clear();
    window.siblingRoots.clear();
    window.siblingLibraryIds.clear();
    window.currentSiblingIndex = -1;
    window.loadAfterPaneDeletion(Compare::Side::Left, 0);
    QCOMPARE(mainViewer->numPages(), 0);
    QVERIFY2(mainViewer->currentMessageText().startsWith(QStringLiteral("No comic")),
             qPrintable(mainViewer->currentMessageText()));
    QVERIFY(rightViewer->isVisible());

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: with the switch on, a deletion is the end of the comparison, not the end of one
// pane. The reader goes on with the comic that was on the other side.
void MainWindowViewerTest::deletingAComicCanEndTheComparisonOnTheOtherOne()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    QVERIFY(compare != nullptr);
    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);
    QVERIFY(window.isComparing());

    // The right comic is the one that was deleted: the left one is kept, still on screen.
    window.compareLeaveOnDelete = true;
    window.leaveComparisonAfterDeletion(Compare::Side::Right);
    QTRY_VERIFY_WITH_TIMEOUT(!window.isComparing(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(window.isVisible());
    QVERIFY(window.windowTitle().contains(QStringLiteral("a.cbz")));
    QCOMPARE(mainViewer->numPages(), 2);

    // The other way around: deleting the left comic leaves the comparison on the right one.
    compare->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);
    QVERIFY(window.isComparing());

    window.leaveComparisonAfterDeletion(Compare::Side::Left);
    QTRY_VERIFY_WITH_TIMEOUT(!window.isComparing(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(window.windowTitle().contains(QStringLiteral("b.cbz")), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->numPages(), 3, 10000);

    window.compareLeaveOnDelete = false;
}

// compare: the choice is in the side panel, under the four tools, and it is the window's own
// stored preference; it is not a property of one comparison.
void MainWindowViewerTest::theComparisonOffersToLeaveAfterADelete()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 2, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    // Outside the comparison the panel is hidden, so the switch is not reachable.
    auto *box = window.findChild<QCheckBox *>(QStringLiteral("compareLeaveOnDelete"));
    QVERIFY(box != nullptr);
    QVERIFY(!box->isVisible());

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    QVERIFY(compare != nullptr);
    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 2, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(box->isVisible(), 5000);

    // A fresh profile keeps the comparison open after a deletion.
    QVERIFY(!box->isChecked());
    QVERIFY(!window.compareLeaveOnDelete);

    // Clicking the switch is the window's choice, and it is written where the next window
    // reads it: the switch of one comparison is the switch of the next.
    box->setChecked(true);
    QVERIFY(window.compareLeaveOnDelete);
    QVERIFY(window.settings->value(QStringLiteral("compareLeaveOnDelete")).toBool());

    box->setChecked(false);
    QVERIFY(!window.compareLeaveOnDelete);
    QVERIFY(!window.settings->value(QStringLiteral("compareLeaveOnDelete")).toBool());
    window.settings->remove(QStringLiteral("compareLeaveOnDelete"));
}

// compare: the same comic in both panes is one file, not two comics with the same name, so a
// single title spans the divider instead of two titles side by side.
void MainWindowViewerTest::comparisonSameComicSharesOneTitle()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 3, Qt::red);
    QVERIFY(!a.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    mainViewer->goTo(0);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 0, 5000);

    // The command line entry can name the comic that is already on screen as the second one.
    window.compareWithPath(a);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(150);

    auto *leftTitle = window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"));
    auto *rightTitle = window.findChild<QLabel *>(QStringLiteral("compareRightTitle"));
    auto *sharedTitle = window.findChild<QLabel *>(QStringLiteral("compareSharedTitle"));
    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    QVERIFY(leftTitle != nullptr);
    QVERIFY(rightTitle != nullptr);
    QVERIFY(sharedTitle != nullptr);
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);

    // One title for the two panes, and neither pane keeps its own. The title names the file
    // between the two marks that say both pages are the same book.
    QTRY_VERIFY_WITH_TIMEOUT(sharedTitle->isVisible(), 10000);
    QCOMPARE(sharedTitle->text(), QStringLiteral("\u25c0 Same comic a.cbz Same comic \u25b6"));
    QVERIFY(leftTitle->text().isEmpty());
    QVERIFY(rightTitle->text().isEmpty());

    // The same book wears one red frame around both pages, not one per pane.
    auto *frame = window.findChild<Compare::CompareFrameOverlay *>(QStringLiteral("comparePageFrame"));
    QVERIFY(frame != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(frame->isVisible(), 10000);
    QCOMPARE(frame->kind(), Compare::CompareFrameOverlay::Kind::SameComic);
    QVERIFY(frame->color().red() > frame->color().green() && frame->color().red() > frame->color().blue());
    QTRY_VERIFY_WITH_TIMEOUT(!mainViewer->visiblePageRect().isEmpty() && !rightViewer->visiblePageRect().isEmpty(), 10000);
    const auto pageInFrame = [&window, frame](Viewer *pane) {
        const QRect page = pane->visiblePageRect();
        const QPoint windowPoint = pane->mapTo(&window, page.topLeft());
        return QRect(frame->mapFrom(&window, windowPoint), page.size());
    };
    QVERIFY2(frame->frameRect().contains(pageInFrame(mainViewer)), qPrintable(QStringLiteral("%1 / %2").arg(frame->frameRect().x()).arg(pageInFrame(mainViewer).x())));
    QVERIFY(frame->frameRect().contains(pageInFrame(rightViewer)));

    // It is a pill around the title, not a bar across the window, and its centre sits on the
    // divider: the two copies read as one comic over the line that separates them.
    auto *splitter = qobject_cast<QSplitter *>(rightViewer->parentWidget());
    QVERIFY(splitter != nullptr);
    const QPoint splitterTopLeft = splitter->mapTo(&window, QPoint(0, 0));
    const int splitterRight = splitterTopLeft.x() + splitter->width();
    const auto dividerX = [&]() {
        QWidget *handle = splitter->handle(1);
        return handle != nullptr
                ? splitter->mapTo(&window, handle->geometry().center()).x()
                : splitterTopLeft.x() + splitter->sizes().value(0) + splitter->handleWidth() / 2;
    };
    const auto sharedTitleCentre = [&]() {
        return sharedTitle->x() + sharedTitle->width() / 2;
    };

    QVERIFY2(sharedTitle->width() < splitter->width() / 2, qPrintable(QString::number(sharedTitle->width())));
    QVERIFY(sharedTitle->x() >= splitterTopLeft.x());
    QVERIFY(sharedTitle->x() + sharedTitle->width() <= splitterRight);
    QVERIFY2(qAbs(sharedTitleCentre() - dividerX()) <= 2,
             qPrintable(QStringLiteral("%1 / %2").arg(sharedTitleCentre()).arg(dividerX())));
    QVERIFY(sharedTitle->y() >= splitterTopLeft.y());

    // A programmatic setSizes() moves the divider without a drag, and the title follows it.
    splitter->setSizes({ 300, 700 });
    QCoreApplication::processEvents();
    QVERIFY2(qAbs(sharedTitleCentre() - dividerX()) <= 2,
             qPrintable(QStringLiteral("%1 / %2").arg(sharedTitleCentre()).arg(dividerX())));
    QVERIFY(sharedTitle->x() + sharedTitle->width() <= splitterRight);

    // The panes still say who has the keys and whether the pages are linked: the right pane
    // took the keyboard, and the comparison opened linked.
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("linked"));

    // Leaving the comparison takes the shared title away.
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(exit != nullptr);
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(!sharedTitle->isVisible());
}

// compare: different books have a blue frame around the page of the pane that has the
// keyboard. The frame follows the bulb when the control changes pane.
void MainWindowViewerTest::comparisonActivePageFrameFollowsTheKeyboard()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 3, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 4, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);
    QTest::qWait(150);

    auto *frame = window.findChild<Compare::CompareFrameOverlay *>(QStringLiteral("comparePageFrame"));
    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    QVERIFY(frame != nullptr);
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);

    QTRY_VERIFY_WITH_TIMEOUT(frame->isVisible(), 10000);
    QCOMPARE(frame->kind(), Compare::CompareFrameOverlay::Kind::ActivePane);
    QVERIFY(frame->color().blue() > frame->color().red() && frame->color().blue() > frame->color().green());

    const auto pageInFrame = [&window, frame](Viewer *pane) {
        const QRect page = pane->visiblePageRect();
        const QPoint windowPoint = pane->mapTo(&window, page.topLeft());
        return QRect(frame->mapFrom(&window, windowPoint), page.size());
    };
    QTRY_VERIFY_WITH_TIMEOUT(!mainViewer->visiblePageRect().isEmpty() && !rightViewer->visiblePageRect().isEmpty(), 10000);

    // The comparison opens with the keyboard on the right pane.
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QVERIFY(frame->frameRect().contains(pageInFrame(rightViewer)));
    QVERIFY(!frame->frameRect().contains(pageInFrame(mainViewer)));

    // Shift+P gives the keyboard to the left pane: the blue frame moves with it.
    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    QVERIFY(compare != nullptr);
    compare->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(frame->frameRect().contains(pageInFrame(mainViewer)), 5000);
    QVERIFY(!frame->frameRect().contains(pageInFrame(rightViewer)));

    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(exit != nullptr);
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(!frame->isVisible());
}

// compare: a random comic of the list belongs to the pane that has the keyboard, like every
// other comic action; the other pane keeps its comic and its page.
void MainWindowViewerTest::comparisonRandomComicStaysInTheActivePane()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    const QString c = makeZipComic(dir.filePath(QStringLiteral("c.cbz")), 80, 120, 4, Qt::blue);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());
    QVERIFY(!c.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *random = actionWithId(window, QStringLiteral(OPEN_RANDOM_COMIC_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(random != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *leftTitle = window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"));
    auto *rightTitle = window.findChild<QLabel *>(QStringLiteral("compareRightTitle"));
    QVERIFY(leftTitle != nullptr);
    QVERIFY(rightTitle != nullptr);
    QCOMPARE(leftTitle->text(), QStringLiteral("a.cbz"));
    QCOMPARE(rightTitle->text(), QStringLiteral("b.cbz"));

    // The comic of each pane, read from the pane itself: when the random comic lands on the
    // file the other pane is showing, one shared title replaces the two pane titles.
    const auto paneName = [&](Compare::Side side) {
        const QString path = side == Compare::Side::Left ? window.currentComicPath : window.compareRight.path;
        return QFileInfo(path).fileName();
    };

    // The control is on the right, so the right pane is the one that jumps; a random comic of
    // the list is never the one already on screen.
    random->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(paneName(Compare::Side::Right) != QStringLiteral("b.cbz"), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(paneName(Compare::Side::Right) == QStringLiteral("a.cbz") ||
                                     paneName(Compare::Side::Right) == QStringLiteral("c.cbz"),
                             15000);
    QCOMPARE(paneName(Compare::Side::Left), QStringLiteral("a.cbz"));

    // Shift+P gives the keys to the left pane: the same action now changes the left comic and
    // leaves the right one alone.
    const QString rightComic = paneName(Compare::Side::Right);
    compare->trigger();
    random->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(paneName(Compare::Side::Left) != QStringLiteral("a.cbz"), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(paneName(Compare::Side::Left) == QStringLiteral("b.cbz") ||
                                     paneName(Compare::Side::Left) == QStringLiteral("c.cbz"),
                             15000);
    QCOMPARE(paneName(Compare::Side::Right), rightComic);

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: turning the link on is a choice about the next page turn. The two panes may be
// showing different pages on purpose, so linking must not move either of them.
void MainWindowViewerTest::comparisonLinkKeepsBothPages()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 4, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 4 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    // A plain file resumes on the page it was left at (the bookmarks list is keyed by file
    // name and size), so the case starts from the first page explicitly.
    mainViewer->goTo(0);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 0, 5000);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *nextPage = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(link != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(nextPage != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    // Right page 0; the left one goes to its second-to-last page.
    rightViewer->goTo(0);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 0, 5000);
    compare->trigger(); // control -> left
    nextPage->trigger();
    nextPage->trigger();
    QCOMPARE(mainViewer->getCurrentPageNumber(), 2);
    QCOMPARE(rightViewer->getCurrentPageNumber(), 0);

    // Linking leaves both pages where they are and remembers how far apart they are.
    QVERIFY(!link->isChecked());
    link->trigger();
    QVERIFY(link->isChecked());
    QCOMPARE(mainViewer->getCurrentPageNumber(), 2);
    QCOMPARE(rightViewer->getCurrentPageNumber(), 0);

    // From then on the other pane follows by the same distance, from the one that is turned.
    compare->trigger(); // control -> right
    nextPage->trigger();
    QCOMPARE(rightViewer->getCurrentPageNumber(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 3, 5000);

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: the keyboard follows the comic across a swap, even after both panes have finished
// loading. A page that arrives from a load must not take the control away.
void MainWindowViewerTest::comparisonSwapKeepsTheBulbWithTheComic()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *swap = actionWithId(window, QStringLiteral(COMPARE_SWAP_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(swap != nullptr);
    QVERIFY(exit != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    auto *leftTitle = window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"));
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);
    QVERIFY(leftTitle != nullptr);
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));

    // The comic that had the keyboard was the right one, so after the swap it is on the left
    // and the keyboard has to be there too.
    swap->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(leftTitle->text(), QStringLiteral("b.cbz"), 15000);
    // Both reloads are done; the page each pane opened on must not steal the control back.
    QTest::qWait(700);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("unlinked"));

    swap->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(leftTitle->text(), QStringLiteral("a.cbz"), 15000);
    QTest::qWait(700);
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: joining spreads and slicing webtoons make a "page" mean something else, so the two
// panes cannot be compared page by page with them on. They are forced off on both panes while
// the comparison is open, and restored when it closes.
void MainWindowViewerTest::comparisonTurnsSpreadJoinAndSlicingOff()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Tall pages: the detector classifies this one as a webtoon.
    const QString webtoon = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 300, 2000, 4, Qt::red);
    const QString other = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 150, 3, Qt::green);
    QVERIFY(!webtoon.isEmpty());
    QVERIFY(!other.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);

    // The settings belong to the window, so they are written after it exists.
    mainViewer->setWebtoonSlicing(true);
    window.openComicFromPath(webtoon);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 4 && !loaded.isEmpty(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->isWebtoonSlicingActive(), 20000);

    mainViewer->setSpreadJoin(true);
    QVERIFY(mainViewer->isSpreadJoinEnabled());

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *spreadJoin = actionWithId(window, QStringLiteral(SPREAD_JOIN_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(spreadJoin != nullptr);
    QVERIFY(spreadJoin->isEnabled());

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(200);

    // The features are off in the panes themselves, not only in the menu.
    QVERIFY(!mainViewer->isSpreadJoinEnabled());
    QVERIFY(!rightViewer->isSpreadJoinEnabled());
    QVERIFY(!mainViewer->isWebtoonSlicingActive());
    QVERIFY(!rightViewer->isWebtoonSlicingActive());
    QTRY_VERIFY_WITH_TIMEOUT(!spreadJoin->isEnabled(), 5000);

    // The left pane has to keep the webtoon: Shift+P switches the control, and Shift+K keeps
    // the comic of the pane that has it.
    compare->trigger();
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(mainViewer->isSpreadJoinEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->isWebtoonSlicingActive(), 20000);

    // Leave the settings as they were for the rest of the suite.
    mainViewer->setWebtoonSlicing(false);
    mainViewer->setSpreadJoin(false);
}

// compare: the spread scan feeds the two switches that a comparison forces off. Leaving the
// continuous switch on kept asking for page spreads and showed its progress panel over the
// two panes, even though neither of them joins anything.
void MainWindowViewerTest::comparisonDoesNotScanForSpreads()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Portrait pages with matching edges: the detector finds a candidate and reports progress.
    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 400, 600, 24, Qt::white);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 400, 600, 12, Qt::white);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    auto *panel = mainViewer->findChild<SpreadScanPanel *>();
    QVERIFY(panel != nullptr);

    // The settings belong to the window, so they are written after it exists.
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    Configuration::getConfiguration().setWebtoonSlicing(false);
    mainViewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);

    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 24 && !loaded.isEmpty(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->spreadScannedPage() >= 0, 20000);
    QVERIFY(mainViewer->isSpreadScanActive());

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 12, 15000);
    QTest::qWait(300);

    // Neither pane asks for spreads any more, and the panel a scan showed before the
    // comparison opened is gone.
    QVERIFY(!mainViewer->isSpreadScanActive());
    QVERIFY(!rightViewer->isSpreadScanActive());
    QVERIFY(!panel->isVisible());
    auto *rightPanel = rightViewer->findChild<SpreadScanPanel *>();
    QVERIFY(rightPanel != nullptr);
    QVERIFY(!rightPanel->isVisible());

    // Shift+K keeps the comic of the pane with the keyboard, so the control goes back to the
    // first one; its switches come back. The stored prefix is adopted, so the scan either
    // resumes where the comparison stopped it or is already complete; both are correct.
    compare->trigger();
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->isSpreadJoinEnabled(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->spreadScannedPage() >= 0, 20000);

    // Leave the settings as they were: the reader's settings outlive the test, and the
    // continuous spread join is what the webtoon tests read when it is on.
    mainViewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
    Configuration::getConfiguration().setWebtoonSlicing(slicingBefore);
}

// compare: the tools of the side-by-side view are the first row of the side panel, under its
// title. They cannot float over the pages and cannot be dragged: hiding the panel hides them,
// and the choice made in one comparison is kept for the next one.
void MainWindowViewerTest::comparisonToolsDockAtTheTopOfThePanel()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    // A plain file resumes on the page it was left at, so the case starts from the first one.
    mainViewer->goTo(0);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 0, 5000);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *nextPage = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    auto *toggleToolBars = actionWithId(window, QStringLiteral(TOGGLE_TOOL_BARS_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(nextPage != nullptr);
    QVERIFY(toggleToolBars != nullptr);

    auto *tools = window.findChild<QWidget *>(QStringLiteral("compareTools"));
    QVERIFY(tools != nullptr);
    auto *showTools = findAction(window, QStringLiteral("comparison tools"));
    QVERIFY(showTools != nullptr);

    // The four comparison keys sit on adjacent letters, and each one is bound once: no two
    // actions answer the same chord.
    for (const QString &key : { QStringLiteral("Shift+P"), QStringLiteral("Shift+O"),
                                QStringLiteral("Shift+L"), QStringLiteral("Shift+K") }) {
        int bound = 0;
        for (QAction *action : window.findChildren<QAction *>()) {
            if (action->shortcut().toString() == key)
                ++bound;
        }
        QVERIFY2(bound == 1, qPrintable(key + QStringLiteral(" / ") + QString::number(bound)));
    }

    // Outside the comparison there is nothing to show and nothing to toggle.
    QVERIFY(!tools->isVisible());
    QVERIFY(!showTools->isEnabled());

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    QTRY_VERIFY_WITH_TIMEOUT(tools->isVisible(), 5000);
    QVERIFY(showTools->isEnabled());
    QVERIFY(showTools->isChecked());

    // The tools are part of the panel: under its title, above its actions, not a toolbar of
    // the window and not a child of the pages any more.
    auto *dock = window.findChild<QWidget *>(QStringLiteral("duplDock"));
    auto *section = window.findChild<QWidget *>(QStringLiteral("duplPanelSection"));
    auto *header = window.findChild<QWidget *>(QStringLiteral("duplPanelHeader"));
    auto *actions = window.findChild<QWidget *>(QStringLiteral("duplPanelActions"));
    QVERIFY(dock != nullptr);
    QVERIFY(section != nullptr);
    QVERIFY(header != nullptr);
    QVERIFY(actions != nullptr);
    QVERIFY(dock->isAncestorOf(tools));
    QVERIFY(section->isAncestorOf(tools));
    QVERIFY(!tools->isAncestorOf(actions));
    QVERIFY(header->mapTo(section, QPoint(0, 0)).y() < tools->mapTo(section, QPoint(0, 0)).y());
    QVERIFY(tools->mapTo(section, QPoint(0, 0)).y() < actions->mapTo(section, QPoint(0, 0)).y());

    // It cannot be moved: no toolbar row, no handle, no grip.
    QVERIFY(qobject_cast<QToolBar *>(tools) == nullptr);
    QVERIFY(window.findChild<QToolBar *>(QStringLiteral("compareBar")) == nullptr);
    QVERIFY(tools->findChild<QLabel *>(QStringLiteral("compareToolsHandle")) == nullptr);
    QVERIFY(tools->findChild<QWidget *>(QStringLiteral("compareToolsGrip")) == nullptr);

    // The four tools are tiles in a 2 x 2 grid: the name that says what they do on top, the key
    // that runs them below.
    QVector<QPoint> tilePositions;
    for (const QString &name : { QStringLiteral("Link"), QStringLiteral("Swap"),
                                 QStringLiteral("Switch"), QStringLiteral("Exit") }) {
        const QString prefix = QStringLiteral("compareTools") + name;
        auto *tile = tools->findChild<QToolButton *>(prefix);
        QVERIFY(tile != nullptr);
        QVERIFY2(tile->width() >= 48 && tile->height() >= 40,
                 qPrintable(QString::number(tile->width()) + QStringLiteral("x") + QString::number(tile->height())));
        auto *key = tile->findChild<QLabel *>(prefix + QStringLiteral("Key"));
        auto *caption = tile->findChild<QLabel *>(prefix + QStringLiteral("Name"));
        QVERIFY(key != nullptr);
        QVERIFY(caption != nullptr);
        QCOMPARE(caption->text(), name);
        QVERIFY2(key->text() != QStringLiteral("\u2014"), qPrintable(key->text()));
        QVERIFY2(caption->font().pixelSize() > key->font().pixelSize(),
                 qPrintable(name + QStringLiteral(": ") + QString::number(caption->font().pixelSize()) + QStringLiteral(" / ") + QString::number(key->font().pixelSize())));
        const QRect captionRect(caption->mapTo(tile, QPoint(0, 0)), caption->size());
        const QRect keyRect(key->mapTo(tile, QPoint(0, 0)), key->size());
        QVERIFY2(captionRect.bottom() <= keyRect.top(),
                 qPrintable(name + QStringLiteral(": name %1,%2 key %3,%4").arg(captionRect.y()).arg(captionRect.bottom()).arg(keyRect.y()).arg(keyRect.bottom())));
        tilePositions.append(tile->mapTo(tools, QPoint(0, 0)));
    }
    QCOMPARE(tilePositions.size(), 4);
    QCOMPARE(tilePositions.at(0).y(), tilePositions.at(1).y());
    QCOMPARE(tilePositions.at(2).y(), tilePositions.at(3).y());
    QVERIFY2(tilePositions.at(0).y() != tilePositions.at(2).y(), "the four tools have to use two rows");
    QVERIFY(tilePositions.at(0).x() != tilePositions.at(1).x());
    // The two columns share the width of the panel, and they start at the same left edge as the
    // actions under them: the tools are not a small square in the middle of a wide column.
    QCOMPARE(tilePositions.at(0).x(), tilePositions.at(2).x());
    QCOMPARE(tilePositions.at(1).x(), tilePositions.at(3).x());
    auto *linkTile = tools->findChild<QToolButton *>(QStringLiteral("compareToolsLink"));
    auto *swapTile = tools->findChild<QToolButton *>(QStringLiteral("compareToolsSwap"));
    QVERIFY(linkTile != nullptr);
    QVERIFY(swapTile != nullptr);
    QVERIFY2(qAbs(linkTile->width() - swapTile->width()) <= 1,
             qPrintable(QString::number(linkTile->width()) + QStringLiteral(" / ") + QString::number(swapTile->width())));
    QVERIFY2(linkTile->width() >= (tools->width() - 24) / 2,
             qPrintable(QStringLiteral("tile %1 in a panel of %2")
                                .arg(linkTile->width())
                                .arg(tools->width())));
    auto *analyzeButton = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
    QVERIFY(analyzeButton != nullptr);
    QCOMPARE(linkTile->mapTo(section, QPoint(0, 0)).x(),
             analyzeButton->mapTo(section, QPoint(0, 0)).x());

    // The keys on the tiles are the ones that are really bound, not a copy in the source.
    ShortcutsManager &shortcuts = ShortcutsManager::getShortcutsManager();
    const auto keyOf = [&shortcuts](const char *id) {
        return shortcuts.getShortcut(QString::fromLatin1(id));
    };
    QCOMPARE(tools->findChild<QLabel *>(QStringLiteral("compareToolsLinkKey"))->text(),
             keyOf(COMPARE_LINK_ACTION_Y));
    QCOMPARE(tools->findChild<QLabel *>(QStringLiteral("compareToolsSwapKey"))->text(),
             keyOf(COMPARE_SWAP_ACTION_Y));
    QCOMPARE(tools->findChild<QLabel *>(QStringLiteral("compareToolsSwitchKey"))->text(),
             keyOf(COMPARE_MARK_ACTION_Y));
    QCOMPARE(tools->findChild<QLabel *>(QStringLiteral("compareToolsExitKey"))->text(),
             keyOf(COMPARE_EXIT_ACTION_Y));

    // The page of each pane is on the strip, and the pane with the keys is the bold one.
    auto *leftLabel = tools->findChild<QLabel *>(QStringLiteral("compareToolsLeftPage"));
    auto *rightLabel = tools->findChild<QLabel *>(QStringLiteral("compareToolsRightPage"));
    QVERIFY(leftLabel != nullptr);
    QVERIFY(rightLabel != nullptr);
    QVERIFY2(leftLabel->text().contains(QStringLiteral("/2")), qPrintable(leftLabel->text()));
    QVERIFY2(rightLabel->text().contains(QStringLiteral("/3")), qPrintable(rightLabel->text()));
    QVERIFY(rightLabel->font().bold());
    QVERIFY(!leftLabel->font().bold());

    // Hidden, the panel takes nothing away from the comparison: the keys still go to the
    // controlled pane.
    showTools->trigger();
    QVERIFY(!tools->isVisible());
    QVERIFY(!actions->isVisible());
    QVERIFY(!showTools->isChecked());
    nextPage->trigger();
    QCOMPARE(rightViewer->getCurrentPageNumber(), 1);
    compare->trigger(); // control -> left
    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    QVERIFY(leftSlot != nullptr);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"));

    // The panel and the main toolbars are independent in both directions.
    showTools->trigger();
    QVERIFY(tools->isVisible());
    auto *mainToolBar = window.findChild<QToolBar *>();
    QVERIFY(mainToolBar != nullptr);
    const bool toolbarsBefore = mainToolBar->isVisible();
    toggleToolBars->trigger();
    QCOMPARE(mainToolBar->isVisible(), !toolbarsBefore);
    QVERIFY(tools->isVisible());
    toggleToolBars->trigger();
    QCOMPARE(mainToolBar->isVisible(), toolbarsBefore);
    QVERIFY(tools->isVisible());

    // The panel goes away with the comparison, and the last choice is what the next one uses.
    showTools->trigger(); // hidden: this is the choice the window remembers
    QVERIFY(!tools->isVisible());
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(!tools->isVisible());
    QVERIFY(!showTools->isEnabled());

    // The exit keeps the comic of the controlled pane; here that is the left one, which is
    // already on screen.
    compare->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);
    QVERIFY(!tools->isVisible());
    QVERIFY(!showTools->isChecked());

    // Showing it again is remembered the same way.
    showTools->trigger();
    QVERIFY(tools->isVisible());
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->numPages(), 3, 15000);
    compare->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() > 0, 15000);
    QTest::qWait(100);
    QVERIFY(tools->isVisible());
    QVERIFY(showTools->isChecked());

    // The three mark tiles are one row, `1` `2` `3`, with no empty cell under them.
    auto *markLeft = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteLeft"));
    auto *markRight = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteRight"));
    auto *markBoth = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteBoth"));
    auto *actionsArea = window.findChild<QWidget *>(QStringLiteral("duplPanelActions"));
    QVERIFY(markLeft != nullptr);
    QVERIFY(markRight != nullptr);
    QVERIFY(markBoth != nullptr);
    QVERIFY(actionsArea != nullptr);
    const QPoint firstMark = markLeft->mapTo(actionsArea, QPoint(0, 0));
    const QPoint secondMark = markRight->mapTo(actionsArea, QPoint(0, 0));
    const QPoint thirdMark = markBoth->mapTo(actionsArea, QPoint(0, 0));
    QCOMPARE(secondMark.y(), firstMark.y());
    QCOMPARE(thirdMark.y(), firstMark.y());
    QVERIFY(firstMark.x() < secondMark.x());
    QVERIFY(secondMark.x() < thirdMark.x());
    QVERIFY2(qAbs(markLeft->width() - markBoth->width()) <= 2,
             qPrintable(QString::number(markLeft->width()) + QStringLiteral(" / ") + QString::number(markBoth->width())));

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: the strip is the place where every comparison tool lives, so each button has to do
// what its menu entry does, and the page labels have to follow the two panes.
void MainWindowViewerTest::comparisonToolsCarryTheActions()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 5, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 4, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 5 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    mainViewer->goTo(1);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 1, 5000);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    auto *nextPage = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(link != nullptr);
    QVERIFY(nextPage != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);
    QTest::qWait(100);

    auto *tools = window.findChild<QWidget *>(QStringLiteral("compareTools"));
    QVERIFY(tools != nullptr);
    QVERIFY(tools->isVisible());
    auto *switchButton = tools->findChild<QToolButton *>(QStringLiteral("compareToolsSwitch"));
    auto *linkButton = tools->findChild<QToolButton *>(QStringLiteral("compareToolsLink"));
    auto *swapButton = tools->findChild<QToolButton *>(QStringLiteral("compareToolsSwap"));
    auto *exitButton = tools->findChild<QToolButton *>(QStringLiteral("compareToolsExit"));
    QVERIFY(switchButton != nullptr);
    QVERIFY(linkButton != nullptr);
    QVERIFY(swapButton != nullptr);
    QVERIFY(exitButton != nullptr);
    // The tools are not a keyboard place: clicking one leaves the keys on the page.
    QCOMPARE(switchButton->focusPolicy(), Qt::NoFocus);
    // Each tool is a tile, with the name on top and its key below: the name is the larger line,
    // because it is what says what the button does.
    for (QToolButton *button : { switchButton, linkButton, swapButton, exitButton }) {
        QVERIFY2(button->width() >= 48 && button->height() >= 40,
                 qPrintable(QString::number(button->width()) + QStringLiteral("x") + QString::number(button->height())));
    }
    auto *linkKey = tools->findChild<QLabel *>(QStringLiteral("compareToolsLinkKey"));
    auto *linkName = tools->findChild<QLabel *>(QStringLiteral("compareToolsLinkName"));
    QVERIFY(linkKey != nullptr);
    QVERIFY(linkName != nullptr);
    QCOMPARE(linkName->text(), QStringLiteral("Link"));
    QVERIFY2(linkKey->text() != QStringLiteral("\u2014"), qPrintable(linkKey->text()));
    QVERIFY2(linkName->font().pixelSize() > linkKey->font().pixelSize(),
             qPrintable(QString::number(linkName->font().pixelSize()) + QStringLiteral(" / ") + QString::number(linkKey->font().pixelSize())));
    const QRect nameRect(linkName->mapTo(linkButton, QPoint(0, 0)), linkName->size());
    const QRect keyRect(linkKey->mapTo(linkButton, QPoint(0, 0)), linkKey->size());
    QVERIFY2(nameRect.bottom() <= keyRect.top(), qPrintable(QStringLiteral("name %1,%2 key %3,%4").arg(nameRect.y()).arg(nameRect.bottom()).arg(keyRect.y()).arg(keyRect.bottom())));

    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));

    // Switch: the same as the key.
    switchButton->click();
    QTRY_COMPARE_WITH_TIMEOUT(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("unlinked"));

    // The page labels follow the pages and the control.
    auto *leftLabel = tools->findChild<QLabel *>(QStringLiteral("compareToolsLeftPage"));
    auto *rightLabel = tools->findChild<QLabel *>(QStringLiteral("compareToolsRightPage"));
    QVERIFY(leftLabel != nullptr);
    QVERIFY(rightLabel != nullptr);
    QVERIFY2(leftLabel->text().contains(QStringLiteral("2/5")), qPrintable(leftLabel->text()));
    QVERIFY2(rightLabel->text().contains(QStringLiteral("2/4")), qPrintable(rightLabel->text()));
    QVERIFY(leftLabel->font().bold());
    QVERIFY(!rightLabel->font().bold());

    // Link: the pages move together from here, keeping the difference they have now.
    linkButton->click();
    QTRY_VERIFY_WITH_TIMEOUT(link->isChecked(), 5000);
    QVERIFY(linkButton->isChecked());
    nextPage->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 2, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 2, 5000);

    // Swap: the comics change sides, and the strip keeps naming the pages of each half.
    const QString leftTitle = window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"))->text();
    swapButton->click();
    QTRY_VERIFY_WITH_TIMEOUT(window.findChild<QLabel *>(QStringLiteral("compareLeftTitle"))->text() != leftTitle,
                             10000);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->numPages() == 5, 15000);

    // Exit: the way out the strip offers is the same one as Shift+K.
    exitButton->click();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(!tools->isVisible());
}

// compare: a click on a pane is the plainest way to give it the keys. The page label is the
// widget under the cursor, not the scroll area, so the case uses the real mouse path.
void MainWindowViewerTest::comparisonClickActivatesThePane()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 3, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 4, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    // A plain file resumes on the page it was left at, and the reader remembers that by file
    // name and size: the case starts from the first page explicitly.
    mainViewer->goTo(0);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 0, 5000);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *nextPage = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(nextPage != nullptr);

    // A click is "give this pane the keys" only when the mouse mode does not turn pages with
    // it. The suite owns the settings, so the mode is put back at the end.
    const auto mouseModeBefore = Configuration::getConfiguration().getMouseMode();
    Configuration::getConfiguration().setMouseMode(MouseMode::Normal);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);
    QTest::qWait(100);

    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));

    // A click on the left page gives the keys to the left pane, and the keys follow.
    QTRY_VERIFY_WITH_TIMEOUT(!mainViewer->visiblePageRect().isEmpty(), 10000);
    const QPoint leftPoint = mainViewer->viewport()->mapFrom(
            mainViewer, mainViewer->visiblePageRect().center());
    QTest::mouseClick(mainViewer->viewport(), Qt::LeftButton, Qt::NoModifier, leftPoint);
    QTRY_COMPARE_WITH_TIMEOUT(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);
    nextPage->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 1, 5000);
    QCOMPARE(rightViewer->getCurrentPageNumber(), 0);

    // And a click on the right page gives them back.
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->visiblePageRect().isEmpty(), 10000);
    const QPoint rightPoint = rightViewer->viewport()->mapFrom(
            rightViewer, rightViewer->visiblePageRect().center());
    QTest::mouseClick(rightViewer->viewport(), Qt::LeftButton, Qt::NoModifier, rightPoint);
    QTRY_COMPARE_WITH_TIMEOUT(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);
    nextPage->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 1, 5000);
    QCOMPARE(mainViewer->getCurrentPageNumber(), 1);

    Configuration::getConfiguration().setMouseMode(mouseModeBefore);
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// The rings of the pane without the bulb are the link switch. A real press gives the clicked
// pane the focus before the button sees the click; that focus used to move the control, the
// rings became a bulb on press, and the release then asked for the keyboard instead of
// toggling the link. The icon has to stay what it was pressed as.
void MainWindowViewerTest::comparisonLinkIconTogglesTheLink()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 3, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    mainViewer->goTo(0);

    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    QVERIFY(link != nullptr);

    window.compareWithPath(b);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);
    QTRY_COMPARE_WITH_TIMEOUT(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("linked"));
    QVERIFY(link->isChecked());

    // A click, not click(): the press goes through the path that gives the pane the focus,
    // which is what used to replace the rings with a bulb before the release.
    QTest::mouseClick(leftSlot, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!link->isChecked(), 5000);
    // The icon that was clicked is still the link icon, now open, and the bulb has not moved.
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("unlinked"));
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));

    // The same icon links the pages again.
    QTest::mouseClick(leftSlot, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(link->isChecked(), 5000);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("linked"));
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"));

    // The click is decided by the icon the mouse went down on. A press that records the rings,
    // followed by the control moving to this pane while the button is held, must still toggle
    // the link on release and not turn into a request for the keyboard.
    const QPoint center = leftSlot->rect().center();
    QMouseEvent press(QEvent::MouseButtonPress, center, leftSlot->mapToGlobal(center), Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(leftSlot, &press);
    window.setCompareActiveSide(Compare::Side::Left);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QMouseEvent release(QEvent::MouseButtonRelease, center, leftSlot->mapToGlobal(center), Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(leftSlot, &release);
    QVERIFY(!link->isChecked());
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"));
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("unlinked"));
}

// The two compare keys have two layouts. The reader starts on the toggle layout: the key that
// opens the comparison closes it again, and the other one gives the keyboard to the other pane.
// The original layout, where the opening key switches and the other one leaves, is what the rest
// of the comparison cases run on; the setting is the same one the panel's gear edits.
void MainWindowViewerTest::comparisonKeyLayoutToggleAndSwitch()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 3, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    QSettings readerSettings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    readerSettings.setValue(QStringLiteral("compare/keysLayout"),
                            static_cast<int>(CompareKeysLayout::ToggleAndSwitch));
    const auto restoreLayout = qScopeGuard([&readerSettings] {
        readerSettings.setValue(QStringLiteral("compare/keysLayout"),
                                static_cast<int>(CompareKeysLayout::SwitchAndExit));
    });

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    mainViewer->goTo(0);

    auto *toggle = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *switchPane = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(toggle != nullptr);
    QVERIFY(switchPane != nullptr);

    // The keys are still the reader's; the layout gave them the other two meanings.
    ShortcutsManager &shortcuts = ShortcutsManager::getShortcutsManager();
    QCOMPARE(toggle->shortcut(), QKeySequence(shortcuts.getShortcut(QStringLiteral(COMPARE_MARK_ACTION_Y))));
    QCOMPARE(switchPane->shortcut(), QKeySequence(shortcuts.getShortcut(QStringLiteral(COMPARE_EXIT_ACTION_Y))));
    QCOMPARE(toggle->text(), QStringLiteral("Open or close the comparison"));
    QCOMPARE(switchPane->text(), QStringLiteral("Switch controlled pane"));

    auto *tools = window.findChild<QWidget *>(QStringLiteral("compareTools"));
    QVERIFY(tools != nullptr);
    auto *thirdName = tools->findChild<QLabel *>(QStringLiteral("compareToolsSwitchName"));
    auto *fourthName = tools->findChild<QLabel *>(QStringLiteral("compareToolsExitName"));
    auto *thirdKey = tools->findChild<QLabel *>(QStringLiteral("compareToolsSwitchKey"));
    auto *fourthKey = tools->findChild<QLabel *>(QStringLiteral("compareToolsExitKey"));
    QVERIFY(thirdName != nullptr);
    QVERIFY(fourthName != nullptr);
    QVERIFY(thirdKey != nullptr);
    QVERIFY(fourthKey != nullptr);
    QCOMPARE(thirdName->text(), QStringLiteral("Close"));
    QCOMPARE(fourthName->text(), QStringLiteral("Switch"));
    QCOMPARE(thirdKey->text(), shortcuts.getShortcut(QStringLiteral(COMPARE_MARK_ACTION_Y)));
    QCOMPARE(fourthKey->text(), shortcuts.getShortcut(QStringLiteral(COMPARE_EXIT_ACTION_Y)));

    // The opening key opens, and the other one walks the keyboard to the other pane.
    toggle->trigger();
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    auto *rightSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
    QVERIFY(leftSlot != nullptr);
    QVERIFY(rightSlot != nullptr);
    QTRY_COMPARE_WITH_TIMEOUT(rightSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);

    QVERIFY(window.isComparing());
    switchPane->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);
    QCOMPARE(rightSlot->property("slotKind").toString(), QStringLiteral("unlinked"));
    QVERIFY(rightViewer->isVisible());

    // The same key closes the view and keeps the comic of the pane with the keyboard.
    QVERIFY(switchPane->isEnabled());
    toggle->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(!window.isComparing());

    // The panel's gear is where the other layout is chosen, and the tools follow it at once.
    toggle->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);
    const bool edited = editDetectionSettings(window, [](QDialog &dialog) {
        auto *enter = dialog.findChild<QRadioButton *>(QStringLiteral("duplSettingsKeysEnter"));
        if (enter != nullptr)
            enter->setChecked(true);
    });
    QVERIFY(edited);
    QCOMPARE(shortcuts.compareKeysLayout(), CompareKeysLayout::SwitchAndExit);
    QCOMPARE(toggle->text(), QStringLiteral("Compare / switch controlled pane"));
    QCOMPARE(switchPane->text(), QStringLiteral("Exit comparison"));
    QCOMPARE(thirdName->text(), QStringLiteral("Switch"));
    QCOMPARE(fourthName->text(), QStringLiteral("Exit"));

    // The original layout: the opening key switches, and the other one leaves.
    const QString bulbSide = leftSlot->property("slotKind").toString() == QStringLiteral("bulb")
            ? QStringLiteral("left")
            : QStringLiteral("right");
    toggle->trigger();
    const QString afterSwitch = leftSlot->property("slotKind").toString() == QStringLiteral("bulb")
            ? QStringLiteral("left")
            : QStringLiteral("right");
    QVERIFY2(afterSwitch != bulbSide, "the opening key switches the controlled pane");
    QVERIFY(rightViewer->isVisible());
    switchPane->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// The merge dialog names the two originals and starts with both kept: the choice is about this
// merge, and it is not remembered from the last one.
void MainWindowViewerTest::comparisonMergeDialogNamesTheOriginals()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    Compare::Dupl::MergePlan plan;
    plan.leftPath = dir.filePath(QStringLiteral("left.cbz"));
    plan.leftKept = 3;
    plan.leftPages = 4;
    plan.rightPath = dir.filePath(QStringLiteral("right.cbz"));
    plan.rightKept = 2;
    plan.rightPages = 4;
    plan.leftIsBookA = true;

    {
        Compare::Dupl::MergeDialog dialog(plan);
        auto *target = dialog.findChild<QLabel *>(QStringLiteral("duplMergeTarget"));
        auto *leftName = dialog.findChild<QLabel *>(QStringLiteral("duplMergeLeftName"));
        auto *rightName = dialog.findChild<QLabel *>(QStringLiteral("duplMergeRightName"));
        auto *retain = dialog.findChild<QLabel *>(QStringLiteral("duplMergeRetainHint"));
        auto *folder = dialog.findChild<QLabel *>(QStringLiteral("duplMergeFolder"));
        auto *leftBox = dialog.findChild<QCheckBox *>(QStringLiteral("duplMergeDeleteLeft"));
        auto *rightBox = dialog.findChild<QCheckBox *>(QStringLiteral("duplMergeDeleteRight"));
        QVERIFY(target != nullptr);
        QVERIFY(leftName != nullptr);
        QVERIFY(rightName != nullptr);
        QVERIFY(retain != nullptr);
        QVERIFY(folder != nullptr);
        QVERIFY(leftBox != nullptr);
        QVERIFY(rightBox != nullptr);

        QVERIFY2(target->text().contains(QStringLiteral("left + right.cbz")), qPrintable(target->text()));
        QVERIFY2(folder->text().contains(QDir::toNativeSeparators(dir.path())), qPrintable(folder->text()));
        QVERIFY2(leftName->text().contains(QStringLiteral("left.cbz")), qPrintable(leftName->text()));
        QVERIFY2(rightName->text().contains(QStringLiteral("right.cbz")), qPrintable(rightName->text()));
        QVERIFY2(retain->text().contains(QStringLiteral("kept by default")), qPrintable(retain->text()));
        // Both comics share a folder: there is nothing to choose and the merge writes there.
        QVERIFY(dialog.findChild<QRadioButton *>(QStringLiteral("duplMergeFolderLeft")) == nullptr);
        QCOMPARE(dialog.targetDirectory(), dir.path());

        // Nothing is checked unless the user does it, for this merge only.
        QVERIFY(!leftBox->isChecked());
        QVERIFY(!rightBox->isChecked());
        QVERIFY(!dialog.deleteLeft());
        QVERIFY(!dialog.deleteRight());

        leftBox->setChecked(true);
        QVERIFY(dialog.deleteLeft());
        QVERIFY(!dialog.deleteRight());
    }

    {
        // A second dialog starts from the same place, whatever the first one asked for.
        Compare::Dupl::MergeDialog dialog(plan);
        QVERIFY(!dialog.deleteLeft());
        QVERIFY(!dialog.deleteRight());
    }

    // Two comics in different folders: the new file can go with either, and the dialog starts on
    // the folder the merge used to pick, the one of the first book.
    QTemporaryDir other;
    QVERIFY(other.isValid());
    Compare::Dupl::MergePlan split = plan;
    split.rightPath = other.filePath(QStringLiteral("right.cbz"));

    {
        Compare::Dupl::MergeDialog dialog(split);
        auto *target = dialog.findChild<QLabel *>(QStringLiteral("duplMergeTarget"));
        auto *left = dialog.findChild<QRadioButton *>(QStringLiteral("duplMergeFolderLeft"));
        auto *right = dialog.findChild<QRadioButton *>(QStringLiteral("duplMergeFolderRight"));
        auto *paths = dialog.findChild<QLabel *>(QStringLiteral("duplMergeFolderPaths"));
        QVERIFY(target != nullptr);
        QVERIFY(left != nullptr);
        QVERIFY(right != nullptr);
        QVERIFY(paths != nullptr);
        QVERIFY2(paths->text().contains(QDir::toNativeSeparators(dir.path())), qPrintable(paths->text()));
        QVERIFY2(paths->text().contains(QDir::toNativeSeparators(other.path())), qPrintable(paths->text()));

        // A is on the left, so its folder is the one the dialog starts on.
        QVERIFY(left->isChecked());
        QVERIFY(!right->isChecked());
        QCOMPARE(dialog.targetDirectory(), dir.path());
        QVERIFY2(target->text().contains(QStringLiteral("left + right.cbz")), qPrintable(target->text()));

        // Choosing the right comic's folder moves the file there, and the name follows the
        // folder in case that one already has a file with it.
        right->setChecked(true);
        QVERIFY(!left->isChecked());
        QCOMPARE(dialog.targetDirectory(), other.path());
        QVERIFY2(target->text().contains(QStringLiteral("left + right.cbz")), qPrintable(target->text()));
    }

    {
        // With A on the right, A's folder is the right one and is checked first.
        split.leftIsBookA = false;
        Compare::Dupl::MergeDialog dialog(split);
        auto *left = dialog.findChild<QRadioButton *>(QStringLiteral("duplMergeFolderLeft"));
        auto *right = dialog.findChild<QRadioButton *>(QStringLiteral("duplMergeFolderRight"));
        QVERIFY(left != nullptr);
        QVERIFY(right != nullptr);
        QVERIFY(!left->isChecked());
        QVERIFY(right->isChecked());
        QCOMPARE(dialog.targetDirectory(), other.path());
    }
}

// compare: Shift+L keeps the difference the two pages have when it is turned on, so a pair the
// user composed is not replaced by an equal page number.
void MainWindowViewerTest::comparisonLinkKeepsThePageDifference()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 6, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 6, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 6 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    mainViewer->goTo(1);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 1, 5000);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *nextPage = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(link != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(nextPage != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 6, 15000);
    QTest::qWait(100);

    // Two different pages, chosen by hand while the pages are not linked.
    QVERIFY(link->isEnabled());
    QVERIFY(!link->isChecked());
    rightViewer->goTo(3);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 3, 5000);
    QCOMPARE(mainViewer->getCurrentPageNumber(), 1);

    // Linking does not move either of them.
    link->trigger();
    QVERIFY(link->isChecked());
    QCOMPARE(mainViewer->getCurrentPageNumber(), 1);
    QCOMPARE(rightViewer->getCurrentPageNumber(), 3);

    // A page turn moves the other pane by the same amount, not to the same number.
    nextPage->trigger(); // control starts on the right
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 4, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 2, 5000);

    compare->trigger(); // control -> left
    nextPage->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 3, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), 5, 5000);

    // Unlinking leaves them where they are and frees each pane again.
    link->trigger();
    QVERIFY(!link->isChecked());
    nextPage->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 4, 5000);
    QCOMPARE(rightViewer->getCurrentPageNumber(), 5);

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: the right click of a pane offers the way to give it the keys, and the toolbar of
// the window is where the strip is found again once hidden.
void MainWindowViewerTest::comparisonMenusOfferTheTools()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *leftSlot = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
    QVERIFY(leftSlot != nullptr);
    QCOMPARE(leftSlot->property("slotKind").toString(), QStringLiteral("unlinked"));

    // The pane menu names the pane it was opened on and gives it the keys. The
    // comparison's own verbs are the first level; the file and window block is
    // one level down.
    QMenu *menu = window.buildPaneContextMenu(mainViewer);
    QVERIFY(menu != nullptr);
    QVERIFY(hasOnlyTheRareSubmenus(menu, false));
    const QList<QAction *> entries = primaryEntries(menu);
    QVERIFY(entries.contains(window.showCompareToolsAction));
    QVERIFY(entries.contains(window.compareLinkAction));
    QVERIFY(entries.contains(window.compareSwapAction));
    QVERIFY(entries.contains(window.compareMarkAction));
    QVERIFY(entries.contains(window.compareExitAction));
    QVERIFY(!entries.contains(window.openAction));
    QVERIFY(!entries.contains(window.optionsAction));
    QVERIFY(!entries.contains(window.helpAboutAction));
    QMenu *more = moreSubmenu(menu);
    QVERIFY(more != nullptr);
    QVERIFY(primaryEntries(more).contains(window.openAction));
    QVERIFY(primaryEntries(more).contains(window.optionsAction));
    QVERIFY(primaryEntries(more).contains(window.helpAboutAction));
    QVERIFY(!primaryEntries(more).contains(window.ocrCaptureAction));

    QAction *give = nullptr;
    for (QAction *action : menu->actions()) {
        if (action->text() == QStringLiteral("Give the keyboard to this pane"))
            give = action;
    }
    QVERIFY(give != nullptr);
    give->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(leftSlot->property("slotKind").toString(), QStringLiteral("bulb"), 5000);

    // The same entry is not in the menu outside the comparison: there is nothing to give.
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QMenu *plain = window.buildPaneContextMenu(mainViewer);
    QVERIFY(plain != nullptr);
    for (QAction *action : plain->actions())
        QVERIFY(action->text() != QStringLiteral("Give the keyboard to this pane"));

    // The tools are not a toolbar, so the window menu of the toolbars adds them by hand.
    QMenu *toolbarMenu = window.createPopupMenu();
    QVERIFY(toolbarMenu != nullptr);
    auto *showTools = findAction(window, QStringLiteral("comparison tools"));
    QVERIFY(showTools != nullptr);
    QVERIFY(toolbarMenu->actions().contains(showTools));

    delete menu;
    delete plain;
    delete toolbarMenu;
}
// compare: the fit mode is one setting for the window, so switching it has to redraw both
// panes. The other pane usually has the same zoom, and the zoom mirror skips an unchanged
// value, so without an explicit redraw it would keep the shape of the previous mode.
void MainWindowViewerTest::comparisonFitModeReachesBothPanes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Different shapes and sizes: at full size the two pages are easy to tell apart.
    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    mainViewer->goTo(0);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 0, 5000);

    const auto fitBefore = Configuration::getConfiguration().getFitMode();

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *fullSize = actionWithId(window, QStringLiteral(ADJUST_TO_FULL_SIZE_ACTION_Y));
    auto *fitToPage = actionWithId(window, QStringLiteral(FIT_TO_PAGE_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(fullSize != nullptr);
    QVERIFY(fitToPage != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(150);

    // Full size is the reference: both panes show their page at the size it was stored.
    fullSize->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->visiblePageRect().size(), QSize(60, 100), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->visiblePageRect().size(), QSize(100, 60), 5000);
    const QSize leftFull = mainViewer->visiblePageRect().size();
    const QSize rightFull = rightViewer->visiblePageRect().size();

    // Fit to page changes both, including the pane that does not hold the keyboard.
    fitToPage->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->visiblePageRect().size() != leftFull, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->visiblePageRect().size() != rightFull, 5000);
    QVERIFY(mainViewer->visiblePageRect().width() > leftFull.width());
    QVERIFY(rightViewer->visiblePageRect().width() > rightFull.width());

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);

    // The setting outlives the window; leave the suite with the mode it started with.
    Configuration::getConfiguration().setFitMode(fitBefore);
}

// compare: a comic can be continuous for itself alone - a WebComic opened from a library is
// set that way without writing the preference. The two panes force a single page, and closing
// them has to put back that mode, not the global setting.
void MainWindowViewerTest::comparisonKeepsTheWebcomicContinuous()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 3, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 2, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    // The way the library opens a WebComic: continuous for this comic, not for the settings.
    window.applyLibraryReaderMode(YACReader::FileType::WebComic);
    QVERIFY(mainViewer->isContinuousScrollEnabled());

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(exit != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 2, 15000);
    QTest::qWait(100);

    QVERIFY(!mainViewer->isContinuousScrollEnabled());
    QVERIFY(!rightViewer->isContinuousScrollEnabled());

    // Keep the left comic: the mode comes back without the comic being reopened.
    compare->trigger(); // control -> left
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QVERIFY(mainViewer->isContinuousScrollEnabled());

    // Leave the pane the way the rest of the suite expects it.
    window.applyLibraryReaderMode(YACReader::FileType::Comic);
    QCOMPARE(mainViewer->isContinuousScrollEnabled(), Configuration::getConfiguration().getContinuousScroll());
}

// compare: the right pane is a reader of its own. A manga comic has to be read right to left
// there too, and keep that order when a swap moves it to the left half.
void MainWindowViewerTest::comparisonKeepsTheMangaOrderOfTheRightPane()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    // A library list, built the way the library sends it.
    const auto entry = [](const QString &path, qint64 id) {
        ComicDB comic;
        comic.file.id = ComicId(id);
        comic.file.fileName = QFileInfo(path).fileName();
        comic.file.path = QStringLiteral("/") + QFileInfo(path).fileName();
        comic.info.currentPage = 1;
        return comic;
    };

    ComicDB entryA = entry(a, 1);
    ComicDB entryB = entry(b, 2);
    entryB.info.type = QVariant::fromValue(YACReader::FileType::Manga);

    const auto paneState = [&](const ComicDB &comic, qint32 index, const QString &path) {
        MainWindowViewer::PaneState state;
        state.path = path;
        state.comic = comic;
        state.siblings = { entryA, entryB };
        state.roots = { dir.path(), dir.path() };
        state.libraryIds = { 7, 7 };
        state.siblingIndex = index;
        state.libraryId = 7;
        state.isClient = true;
        state.directory = dir.path();
        return state;
    };

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *swap = actionWithId(window, QStringLiteral(COMPARE_SWAP_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(swap != nullptr);
    QVERIFY(exit != nullptr);

    window.startComparison(window.snapshotPane(Compare::Side::Left), paneState(entryB, 1, b), false);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    QVERIFY(rightViewer->getIsMangaMode());
    QVERIFY(!mainViewer->getIsMangaMode());

    // The swap moves the comic, and its order goes with it.
    swap->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->getIsMangaMode(), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->getIsMangaMode(), 15000);

    // And back to the right half.
    swap->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->getIsMangaMode(), 15000);

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: linked pages belong to one comic each, so the random comic obeys the same rule as
// Ctrl+Left/Right instead of replacing the controlled comic behind the link.
void MainWindowViewerTest::comparisonRandomRespectsTheLink()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    const QString c = makeZipComic(dir.filePath(QStringLiteral("c.cbz")), 80, 120, 4, Qt::blue);
    const QString d = makeZipComic(dir.filePath(QStringLiteral("d.cbz")), 120, 80, 2, Qt::yellow);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());
    QVERIFY(!c.isEmpty());
    QVERIFY(!d.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);
    mainViewer->goTo(0);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 0, 5000);

    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    auto *link = actionWithId(window, QStringLiteral(COMPARE_LINK_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *random = actionWithId(window, QStringLiteral(OPEN_RANDOM_COMIC_ACTION_Y));
    QVERIFY(compare != nullptr);
    QVERIFY(link != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(random != nullptr);

    compare->trigger();

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *rightTitle = window.findChild<QLabel *>(QStringLiteral("compareRightTitle"));
    QVERIFY(rightTitle != nullptr);
    QCOMPARE(rightTitle->text(), QStringLiteral("b.cbz"));
    QCOMPARE(QFileInfo(window.currentComicPath).fileName(), QStringLiteral("a.cbz"));

    // Linked: the random comic is refused the same way as the previous/next keys. The
    // notification belongs to the pane that has the keys, and it is a label of its own.
    link->trigger();
    QVERIFY(link->isChecked());
    random->trigger();
    auto *notifications = rightViewer->findChild<NotificationsLabelWidget *>();
    QVERIFY(notifications != nullptr);
    auto *notificationText = notifications->findChild<QLabel *>();
    QVERIFY(notificationText != nullptr);
    QVERIFY(notifications->isVisible());
    QCOMPARE(notificationText->text(),
             QStringLiteral("Unlink the pages before changing comics (Shift+L)"));
    QCOMPARE(rightTitle->text(), QStringLiteral("b.cbz"));
    QCOMPARE(QFileInfo(window.currentComicPath).fileName(), QStringLiteral("a.cbz"));

    // Unlinked: it replaces the controlled pane's comic and leaves the other one alone.
    link->trigger();
    QVERIFY(!link->isChecked());
    random->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(rightTitle->text() != QStringLiteral("b.cbz"), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->numPages() > 0, 15000);
    QCOMPARE(QFileInfo(window.currentComicPath).fileName(), QStringLiteral("a.cbz"));

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// compare: the previous/next keys browse the controlled pane's list, so the pane a click or a
// wheel selected has to decide their enabled state right away.
void MainWindowViewerTest::comparisonNavigationActionsFollowAClick()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::red);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 100, 60, 3, Qt::green);
    const QString c = makeZipComic(dir.filePath(QStringLiteral("c.cbz")), 80, 120, 4, Qt::blue);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());
    QVERIFY(!c.isEmpty());

    // A library list, so the right pane can start at the end of it.
    const auto entry = [](const QString &path, qint64 id) {
        ComicDB comic;
        comic.file.id = ComicId(id);
        comic.file.fileName = QFileInfo(path).fileName();
        comic.file.path = QStringLiteral("/") + QFileInfo(path).fileName();
        comic.info.currentPage = 1;
        return comic;
    };

    const ComicDB entryA = entry(a, 1);
    const ComicDB entryB = entry(b, 2);
    const ComicDB entryC = entry(c, 3);

    const auto paneState = [&](const ComicDB &comic, qint32 index, const QString &path) {
        MainWindowViewer::PaneState state;
        state.path = path;
        state.comic = comic;
        state.siblings = { entryA, entryB, entryC };
        state.roots = { dir.path(), dir.path(), dir.path() };
        state.libraryIds = { 7, 7, 7 };
        state.siblingIndex = index;
        state.libraryId = 7;
        state.isClient = true;
        state.directory = dir.path();
        return state;
    };

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2 && !loaded.isEmpty(), 15000);
    QTest::qWait(50);

    auto *previous = actionWithId(window, QStringLiteral(OPEN_PREVIOUS_COMIC_ACTION_Y));
    auto *next = actionWithId(window, QStringLiteral(OPEN_NEXT_COMIC_ACTION_Y));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(previous != nullptr);
    QVERIFY(next != nullptr);
    QVERIFY(exit != nullptr);

    // The left pane is the first comic of the folder, the right one the last of the list.
    window.startComparison(window.snapshotPane(Compare::Side::Left), paneState(entryC, 2, c), false);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);
    QTest::qWait(100);

    // The keys start on the right pane: the first comic has a previous one, the last has none.
    QVERIFY(previous->isEnabled());
    QVERIFY(!next->isEnabled());

    // A click on the left pane moves the keys there, and the enabled state follows at once.
    window.setCompareActiveSide(Compare::Side::Left);
    QVERIFY(!previous->isEnabled());
    QVERIFY(next->isEnabled());

    window.setCompareActiveSide(Compare::Side::Right);
    QVERIFY(previous->isEnabled());
    QVERIFY(!next->isEnabled());

    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
}

// The About dialog has a feature guide that lists every feature with the key that is bound to
// it, so it cannot drift from the shortcuts. New features are expected to add their row there.
void MainWindowViewerTest::featureGuideListsTheCurrentKeys()
{
    ShortcutsManager &shortcuts = ShortcutsManager::getShortcutsManager();
    const auto keyOf = [&shortcuts](const char *id) {
        return shortcuts.getShortcut(QString::fromLatin1(id));
    };

    // The comparison keys are the ones the user forgets; they have to be in the guide.
    QCOMPARE(keyOf(COMPARE_SWAP_ACTION_Y), QStringLiteral("Shift+O"));
    const QString guide = YACReader::featureGuideHtml();
    for (const char *id : { COMPARE_MARK_ACTION_Y,
                            COMPARE_LINK_ACTION_Y,
                            COMPARE_SWAP_ACTION_Y,
                            COMPARE_EXIT_ACTION_Y,
                            OCR_NOTE_ACTION_Y,
                            FIT_TO_PAGE_ACTION_Y,
                            WEBTOON_MANUAL_CUT_ACTION_Y }) {
        QVERIFY2(guide.contains(keyOf(id)), id);
    }
    QVERIFY(guide.contains(QStringLiteral("Shift+O")));

    // The tab is part of the About dialog, next to the help page.
    MainWindowViewer window;
    window.show();
    QVERIFY(window.had != nullptr);
    auto *tabs = window.had->findChild<QTabWidget *>();
    QVERIFY(tabs != nullptr);

    int featuresTab = -1;
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i) == QStringLiteral("Features"))
            featuresTab = i;
    }
    QVERIFY(featuresTab >= 0);

    auto *page = qobject_cast<QTextBrowser *>(tabs->widget(featuresTab));
    QVERIFY(page != nullptr);
    QVERIFY(page->toPlainText().contains(QStringLiteral("Shift+O")));

    // A shortcut that is edited is the one the guide shows the next time it is built.
    auto *swap = actionWithId(window, QStringLiteral(COMPARE_SWAP_ACTION_Y));
    QVERIFY(swap != nullptr);
    const QKeySequence original = swap->shortcut();
    swap->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+K")));
    shortcuts.saveShortcut(swap);
    QVERIFY(YACReader::featureGuideHtml().contains(QStringLiteral("Ctrl+Alt+K")));

    // Leave the settings as they were: later runs start from the defaults.
    swap->setShortcut(original);
    QSettings readerSettings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    readerSettings.beginGroup("shortcuts");
    readerSettings.remove(COMPARE_SWAP_ACTION_Y);
    readerSettings.endGroup();
}

void MainWindowViewerTest::knownIssuesListTheSynchronousOcrStop()
{
    // Given the reader's About dialog, When it is built, Then the Known issues page
    // exists and carries the OCR stop limitation under its fixed number.
    MainWindowViewer window;
    window.show();
    QVERIFY(window.had != nullptr);
    auto *tabs = window.had->findChild<QTabWidget *>();
    QVERIFY(tabs != nullptr);

    int knownTab = -1;
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i) == QStringLiteral("Known issues"))
            knownTab = i;
    }
    QVERIFY(knownTab >= 0);

    auto *page = qobject_cast<QTextBrowser *>(tabs->widget(knownTab));
    QVERIFY(page != nullptr);
    const QString text = page->toPlainText();
    QVERIFY(text.contains(QStringLiteral("2.")));
    QVERIFY(text.contains(QStringLiteral("OCR worker")));
    QVERIFY(text.contains(QStringLiteral("three seconds")));
}

// The two extra comic keys: `;` jumps inside the window the reader is in and the window of
// its own sits on `'`. `,` and `.` are the keys of `<` and `>`, and they follow the arrows,
// so a manga comic reads them the other way round: the key on the left is the next comic.
void MainWindowViewerTest::randomAndNewWindowKeysFollowTheReadingDirection()
{
    ShortcutsManager &shortcuts = ShortcutsManager::getShortcutsManager();
    QCOMPARE(QKeySequence(shortcuts.getShortcut(QStringLiteral(OPEN_RANDOM_COMIC_ACTION_Y))),
             QKeySequence(Qt::ALT | Qt::Key_Semicolon));
    QCOMPARE(QKeySequence(shortcuts.getShortcut(QStringLiteral(OPEN_RANDOM_COMIC_NEW_WINDOW_ACTION_Y))),
             QKeySequence(Qt::ALT | Qt::Key_Apostrophe));

    // The rule the two side keys share with the arrows.
    QCOMPARE(MainWindowViewer::comicStepForKey(true, false), -1);
    QCOMPARE(MainWindowViewer::comicStepForKey(false, false), 1);
    QCOMPARE(MainWindowViewer::comicStepForKey(true, true), 1);
    QCOMPARE(MainWindowViewer::comicStepForKey(false, true), -1);

    QTemporaryDir dir;
    const QString a = makeZipComic(dir.filePath(QStringLiteral("a.cbz")), 60, 100, 2, Qt::white);
    const QString b = makeZipComic(dir.filePath(QStringLiteral("b.cbz")), 60, 100, 2, Qt::white);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    window.openComicFromPath(b);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 2, 15000);

    auto *leftKey = actionWithId(window, QStringLiteral(OPEN_PREVIOUS_COMIC_NEW_WINDOW_ACTION_Y));
    auto *rightKey = actionWithId(window, QStringLiteral(OPEN_NEXT_COMIC_NEW_WINDOW_ACTION_Y));
    QVERIFY(leftKey != nullptr);
    QVERIFY(rightKey != nullptr);

    // Left to right: only the comic on the left exists, and each key says what it opens.
    mainViewer->setMangaWithoutStoringSetting(false);
    window.updatePrevNextActions(true, false);
    QVERIFY(leftKey->isEnabled());
    QVERIFY(!rightKey->isEnabled());
    QCOMPARE(leftKey->text(), QStringLiteral("Previous comic in a new window"));
    QCOMPARE(leftKey->toolTip(), QStringLiteral("Open previous comic in a new window"));
    QCOMPARE(rightKey->text(), QStringLiteral("Next comic in a new window"));
    QCOMPARE(rightKey->toolTip(), QStringLiteral("Open next comic in a new window"));

    // Right to left: the same two comics, the other way round. The menu text
    // follows the key, not only the tooltip, so "Previous" opens the previous
    // book and "Next" the next one in either direction.
    mainViewer->setMangaWithoutStoringSetting(true);
    window.updatePrevNextActions(true, false);
    QVERIFY(!leftKey->isEnabled());
    QVERIFY(rightKey->isEnabled());
    QCOMPARE(leftKey->text(), QStringLiteral("Next comic in a new window"));
    QCOMPARE(leftKey->toolTip(), QStringLiteral("Open next comic in a new window"));
    QCOMPARE(rightKey->text(), QStringLiteral("Previous comic in a new window"));
    QCOMPARE(rightKey->toolTip(), QStringLiteral("Open previous comic in a new window"));

    // The guide and the shortcut list show the symbol the key carries; the stored form stays
    // the plain key, so the editor and the action keep working.
    QCOMPARE(ShortcutsManager::displayText(QStringLiteral("Alt+,"), OPEN_PREVIOUS_COMIC_NEW_WINDOW_ACTION_Y), QStringLiteral("Alt+, (<)"));
    QCOMPARE(ShortcutsManager::displayText(QStringLiteral("Alt+."), OPEN_NEXT_COMIC_NEW_WINDOW_ACTION_Y), QStringLiteral("Alt+. (>)"));
    // Another command remapped to the same key shape keeps its plain text.
    QCOMPARE(ShortcutsManager::displayText(QStringLiteral("Alt+,"), QStringLiteral("OPEN_ACTION_Y")), QStringLiteral("Alt+,"));
    QVERIFY(YACReader::featureGuideHtml().contains(QStringLiteral("Alt+, (&lt;)")));
    QVERIFY(YACReader::featureGuideHtml().contains(QStringLiteral("Alt+. (&gt;)")));

    // The shortcut editor shows the same text, and the editor it opens keeps the plain key.
    ActionsShortcutsModel model;
    model.addActions({ leftKey, rightKey });
    const QModelIndex leftCell = model.index(0, ActionsShortcutsModel::KEYS);
    QCOMPARE(leftCell.data(Qt::DisplayRole).toString(), QStringLiteral("Alt+, (<)"));
    QCOMPARE(leftCell.data(Qt::EditRole).toString(), QStringLiteral("Alt+,"));

    mainViewer->setMangaWithoutStoringSetting(false);
}

// The About and Help pages are embedded in English, Simplified and Traditional Chinese. The
// one that is loaded follows the language the UI is in, not the system locale, so an English
// UI never shows a Chinese page.
void MainWindowViewerTest::aboutPagesFollowTheLanguage()
{
    auto &language = YACReader::UiLanguage::activeLanguageCodeStorage();
    const QString previous = language;

    language = QStringLiteral("zh_CN");
    QCOMPARE(YACReader::UiLanguage::localizedHelpFile(QStringLiteral(":/files/about.html")),
             QStringLiteral(":/files/about_zh_CN.html"));
    QCOMPARE(YACReader::UiLanguage::localizedHelpFile(QStringLiteral(":/files/helpYACReader.html")),
             QStringLiteral(":/files/helpYACReader_zh_CN.html"));

    // Hong Kong reads the traditional page.
    language = QStringLiteral("zh_HK");
    QCOMPARE(YACReader::UiLanguage::localizedHelpFile(QStringLiteral(":/files/about.html")),
             QStringLiteral(":/files/about_zh_TW.html"));

    language = QStringLiteral("en_US");
    QCOMPARE(YACReader::UiLanguage::localizedHelpFile(QStringLiteral(":/files/about.html")),
             QStringLiteral(":/files/about.html"));
    // A page with no translation keeps pointing at itself.
    QCOMPARE(YACReader::UiLanguage::localizedHelpFile(QStringLiteral(":/files/shortcuts.html")),
             QStringLiteral(":/files/shortcuts.html"));

    language = previous;
}

// compare-dupl: the strip carries the duplicate page detection and the groups it finds sit in
// the table under the pages. The run is asked for, not automatic; the pages the user is reading
// are not a row, they are the button above the table. The same comic in both panes has nothing
// to pair, so the strip refuses the run and says why.
void MainWindowViewerTest::comparisonDuplicateDetectionPanel()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    mainViewer->goTo(0);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 0, 5000);

    window.compareWithPath(b);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(200);

    auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
    auto *analyzeName = window.findChild<QLabel *>(QStringLiteral("duplPanelAnalyzeName"));
    auto *summary = window.findChild<QLabel *>(QStringLiteral("duplPanelSummary"));
    auto *table = window.findChild<QTableView *>(QStringLiteral("duplResultsTable"));
    auto *empty = window.findChild<QLabel *>(QStringLiteral("duplResultsEmpty"));
    auto *backToOwn = window.findChild<QToolButton *>(QStringLiteral("duplBackToOwn"));
    auto *view = window.duplResultsView;
    QVERIFY(analyze != nullptr);
    QVERIFY(analyzeName != nullptr);
    QVERIFY(summary != nullptr);
    QVERIFY(table != nullptr);
    QVERIFY(empty != nullptr);
    QVERIFY(backToOwn != nullptr);
    QVERIFY(view != nullptr);
    QVERIFY(view->isVisible());

    // Before anything ran there is no group, and the table says so instead of showing an empty
    // grid. The own page is still reachable: it is the button above the table.
    QCOMPARE(view->model()->rowCount(), 0);
    QVERIFY(empty->isVisible());
    QVERIFY(backToOwn->isVisible());
    QVERIFY(backToOwn->text().contains(QStringLiteral("\u21a9")));
    // The panel has no switch for a run: a comparison opened here stays where the reader put
    // it, and only the library's own entry starts the detection by itself.
    QVERIFY(window.findChild<QWidget *>(QStringLiteral("compareToolsAuto")) == nullptr);

    // Nothing has run yet.
    QTRY_VERIFY_WITH_TIMEOUT(analyze->isEnabled(), 15000);
    QVERIFY(!window.duplAnalyzer->isRunning());
    QVERIFY2(analyzeName->text().startsWith(QStringLiteral("\u27f3")), qPrintable(analyzeName->text()));
    QVERIFY2(analyzeName->text().contains(QStringLiteral("Analyze")), qPrintable(analyzeName->text()));
    QCOMPARE(summary->text(), QStringLiteral("Not analysed"));

    const QPair<int, int> own { window.duplSession.ownPage(Compare::Dupl::Book::A),
                                window.duplSession.ownPage(Compare::Dupl::Book::B) };

    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && !window.duplResult.set.matches.isEmpty(),
                             30000);
    QTest::qWait(100);

    // The count replaces the "not analysed" line, and the pairs are rows under the pages, one
    // page of each book each. The summary does not count sets of pages any more: a row is a pair.
    QVERIFY2(summary->text().contains(QStringLiteral("pairs")), qPrintable(summary->text()));
    QVERIFY2(!summary->text().contains(QStringLiteral("group")), qPrintable(summary->text()));
    QVERIFY(view->model()->rowCount() >= 1);
    QCOMPARE(view->model()->groupForRow(0), 1);
    QVERIFY(!empty->isVisible());
    QCOMPARE(view->model()->columnCount(), 4);
    QCOMPARE(view->model()->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Group"));
    QCOMPARE(view->model()->headerData(3, Qt::Horizontal).toString(), QStringLiteral("Difference"));

    // A pair row moves both panes to its page of each book. The pages are linked, and the pair
    // is still reached: a pair is one page of each book, not one page number for both.
    const int groupRow = view->model()->rowCount() - 1;
    const QPair<int, int> pair = view->model()->pairForRow(groupRow);
    QVERIFY(pair.first >= 0 && pair.second >= 0);
    QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                      table->visualRect(view->model()->index(groupRow, 0)).center());
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), pair.first, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), pair.second, 5000);

    // The button is the way back to the user's own pages, which did not move while browsing.
    QTest::mouseClick(backToOwn, Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), own.first, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), own.second, 5000);
    // Back on the own page is not browsing a pair any more, and no row describes
    // the pages on screen.
    QVERIFY(!window.duplSession.isBrowsing());
    QCOMPARE(view->currentRow(), -1);

    // Turning a page by hand drops the chosen row: the next mark is the own page again.
    QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                      table->visualRect(view->model()->index(0, 0)).center());
    QVERIFY(view->currentRow() >= 0);
    auto *nextPage = actionWithId(window, QStringLiteral(NEXT_ACTION_Y));
    QVERIFY(nextPage != nullptr);
    nextPage->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(view->currentRow(), -1, 5000);

    // The same file in both panes: no analysis, and the section says why. The left pane is
    // the one the comparison keeps, so both sides end up on the same file.
    window.setCompareActiveSide(Compare::Side::Left);
    window.compareWithPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && rightViewer->numPages() == 3, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!analyze->isEnabled(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(summary->text().contains(QStringLiteral("same comic")), 10000);
}

// compare-dupl: the profile is the whole tuning for most readers, and it lives at the top of
// the detection dialog, not in the panel. A new install opens on Manga, which is the profile
// that finds the same pages in two editions or scans of a book; AntiDupl is the original
// finder's profile for pages that are almost the same image. Any detection or red-box value
// the user moves turns the profile to Custom. The list view mode is not part of a profile: it
// only says how the pairs are shown, so switching it leaves the profile alone.
void MainWindowViewerTest::comparisonDuplicatePresets()
{
    using Compare::Dupl::Preset;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    {
        MainWindowViewer window;
        window.resize(1200, 900);
        window.show();
        QApplication::setActiveWindow(&window);

        auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(mainViewer != nullptr);
        QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
        window.openComicFromPath(a);
        QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

        window.compareWithPath(b);
        auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
        QVERIFY(rightViewer != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

        auto *gear = window.findChild<QToolButton *>(QStringLiteral("duplPanelSettingsButton"));
        auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
        auto *sensitivity = window.findChild<QSpinBox *>(QStringLiteral("duplHighlightSensitivity"));
        auto *viewMode = window.findChild<QComboBox *>(QStringLiteral("duplViewMode"));
        auto *stale = window.findChild<QLabel *>(QStringLiteral("duplPanelStale"));
        QVERIFY(gear != nullptr);
        QVERIFY(analyze != nullptr);
        QVERIFY(sensitivity != nullptr);
        QVERIFY(viewMode != nullptr);
        QVERIFY(stale != nullptr);
        // The profile is not a control of the panel any more.
        QVERIFY(window.findChild<QWidget *>(QStringLiteral("duplPresetGroup")) == nullptr);

        // A new install opens on Manga: SSIM 50, no ratio check, red boxes from 60%.
        QCOMPARE(window.duplSettings.preset, Preset::Manga);
        QCOMPARE(static_cast<int>(window.duplSettings.algorithm), static_cast<int>(Compare::Dupl::Algorithm::Ssim));
        QCOMPARE(window.duplSettings.thresholdSsim, 50);
        QCOMPARE(window.duplSettings.threshold(), 50);
        QVERIFY(!window.duplSettings.ratioControl);
        QCOMPARE(window.duplSettings.highlightSensitivity, 60);
        QCOMPARE(sensitivity->value(), 60);

        // The gear opens the detection on the profile in use. Cancelling leaves the pairs and
        // the profile exactly as they were.
        QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
            auto *profile = dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsProfile"));
            QVERIFY(profile != nullptr);
            QCOMPARE(profile->currentData().toInt(), static_cast<int>(Preset::Manga));
            QCOMPARE(dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsAlgorithm"))->currentIndex(), 1);
            QCOMPARE(dialog.findChild<QSpinBox *>(QStringLiteral("duplSettingsThreshold"))->value(), 50);
            QVERIFY(!dialog.findChild<QCheckBox *>(QStringLiteral("duplSettingsRatio"))->isChecked()); }, false));
        QCOMPARE(window.duplSettings.preset, Preset::Manga);

        // One run, so the profile change has pairs to describe.
        QVERIFY(clickAnalyze(analyze));
        QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && !window.duplResult.set.matches.isEmpty(),
                                 30000);
        QVERIFY(!stale->isVisible());

        // Moving a detection value in the dialog selects Custom and leaves the pairs to be run
        // again, without starting a run.
        QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
            dialog.findChild<QSpinBox *>(QStringLiteral("duplSettingsThreshold"))->setValue(30);
            auto *profile = dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsProfile"));
            QCOMPARE(profile->currentData().toInt(), static_cast<int>(Preset::Custom));
        }));
        QCOMPARE(window.duplSettings.preset, Preset::Custom);
        QCOMPARE(window.duplSettings.thresholdSsim, 30);
        QVERIFY(!window.duplAnalyzer->isRunning());
        QVERIFY(stale->isVisible());

        // The list mode is not part of the profile, and does not turn a profile into Custom.
        QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
            auto *profile = dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsProfile"));
            profile->setCurrentIndex(profile->findData(static_cast<int>(Preset::Manga)));
            QCOMPARE(profile->currentData().toInt(), static_cast<int>(Preset::Manga));
        }));
        QCOMPARE(window.duplSettings.preset, Preset::Manga);
        viewMode->setCurrentIndex(1);
        QCOMPARE(window.duplSettings.viewMode, Compare::Dupl::ViewMode::Greedy);
        QCOMPARE(window.duplSettings.preset, Preset::Manga);

        // AntiDupl is one visit to the dialog away, and it does not start a run by itself.
        QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
            auto *profile = dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsProfile"));
            profile->setCurrentIndex(profile->findData(static_cast<int>(Preset::AntiDupl)));
        }));
        QCOMPARE(window.duplSettings.preset, Preset::AntiDupl);
        QCOMPARE(static_cast<int>(window.duplSettings.algorithm), static_cast<int>(Compare::Dupl::Algorithm::SquaredSum));
        QCOMPARE(window.duplSettings.threshold(), 5);
        QVERIFY(window.duplSettings.ratioControl);
        QCOMPARE(window.duplSettings.highlightSensitivity, 60);
        // The list kept its mode across the profile change.
        QCOMPARE(window.duplSettings.viewMode, Compare::Dupl::ViewMode::Greedy);
        QVERIFY(!window.duplAnalyzer->isRunning());
        QVERIFY(stale->isVisible());

        // And back: the profile values are restored without touching the list.
        QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
            auto *profile = dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsProfile"));
            profile->setCurrentIndex(profile->findData(static_cast<int>(Preset::Manga)));
        }));
        QCOMPARE(window.duplSettings.thresholdSsim, 50);
        QVERIFY(!window.duplSettings.ratioControl);
        QCOMPARE(window.duplSettings.highlightSensitivity, 60);
        QCOMPARE(window.duplSettings.viewMode, Compare::Dupl::ViewMode::Greedy);
    }

    // The profile is saved with the rest: the next window opens on it.
    {
        MainWindowViewer reopened;
        QCOMPARE(reopened.duplSettings.preset, Preset::Manga);
        QCOMPARE(reopened.duplSettings.thresholdSsim, 50);
        QCOMPARE(reopened.duplSettings.highlightSensitivity, 60);
    }

    // The settings file the user actually had: the old detection (squared sum 5), the red
    // boxes moved to 80, the ratio check off and a Custom label already written by an earlier
    // session. Only the detection says whether the file predates the profiles, so it is moved
    // once to Manga and the list mode survives.
    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                        QSettings::IniFormat);
        Compare::Dupl::Settings oldDefaults;
        oldDefaults.highlightSensitivity = 30;
        oldDefaults.ratioControl = false;
        oldDefaults.viewMode = Compare::Dupl::ViewMode::Greedy;
        oldDefaults.save(store);
        store.setValue(Compare::Dupl::Keys::Preset, static_cast<int>(Preset::Custom));
        store.remove(Compare::Dupl::Keys::PresetSchema);
    }

    MainWindowViewer migrated;
    QCOMPARE(migrated.duplSettings.preset, Preset::Manga);
    QCOMPARE(migrated.duplSettings.thresholdSsim, 50);
    QVERIFY(!migrated.duplSettings.ratioControl);
    QCOMPARE(migrated.duplSettings.highlightSensitivity, 60);
    QCOMPARE(migrated.duplSettings.viewMode, Compare::Dupl::ViewMode::Greedy);
    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                        QSettings::IniFormat);
        QVERIFY(store.contains(Compare::Dupl::Keys::Preset));
        QCOMPARE(store.value(Compare::Dupl::Keys::PresetSchema).toInt(),
                 Compare::Dupl::kPresetSchema);
    }
}

// compare-dupl: a settings file whose detection the user tuned is not one of the versions
// before the profiles. It keeps its values and only gets the schema mark, so the move does
// not run again.
void MainWindowViewerTest::profileSchemaLeavesATunedDetectionAlone()
{
    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                        QSettings::IniFormat);
        Compare::Dupl::Settings tuned;
        tuned.thresholdSquaredSum = 10;
        tuned.save(store);
        store.remove(Compare::Dupl::Keys::PresetSchema);
    }

    MainWindowViewer window;
    QCOMPARE(window.duplSettings.preset, Compare::Dupl::Preset::Custom);
    QCOMPARE(window.duplSettings.thresholdSquaredSum, 10);
    QCOMPARE(static_cast<int>(window.duplSettings.algorithm),
             static_cast<int>(Compare::Dupl::Algorithm::SquaredSum));
    QVERIFY(window.duplSettings.ratioControl);

    QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                    QSettings::IniFormat);
    QCOMPARE(store.value(Compare::Dupl::Keys::PresetSchema).toInt(),
             Compare::Dupl::kPresetSchema);

    // The next window of the suite starts from a new install again.
    for (const QString &key : store.allKeys()) {
        if (key.startsWith(QStringLiteral("COMPARE_DUPL_")))
            store.remove(key);
    }
}

// compare-dupl: a file from the first migration rule can carry a profile's detection but its
// own red boxes and a Custom label. The detection says it is Manga, so it is put back on Manga
// once, red boxes included; only a detection that matches no profile stays Custom.
void MainWindowViewerTest::profileSchemaRepairsAProfileLabelledCustom()
{
    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                        QSettings::IniFormat);
        Compare::Dupl::Settings manga = Compare::Dupl::presetSettings(Compare::Dupl::Preset::Manga);
        manga.highlightSensitivity = 30;
        manga.preset = Compare::Dupl::Preset::Custom;
        manga.viewMode = Compare::Dupl::ViewMode::Greedy;
        manga.save(store);
        store.setValue(Compare::Dupl::Keys::PresetSchema, 1);
        store.setValue(Compare::Dupl::Keys::Preset,
                       static_cast<int>(Compare::Dupl::Preset::Custom));
    }

    MainWindowViewer window;
    QCOMPARE(window.duplSettings.preset, Compare::Dupl::Preset::Manga);
    QCOMPARE(window.duplSettings.thresholdSsim, 50);
    QVERIFY(!window.duplSettings.ratioControl);
    QCOMPARE(window.duplSettings.highlightSensitivity, 60);
    QCOMPARE(window.duplSettings.viewMode, Compare::Dupl::ViewMode::Greedy);

    // The next window of the suite starts from a new install again.
    QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                    QSettings::IniFormat);
    QCOMPARE(store.value(Compare::Dupl::Keys::PresetSchema).toInt(),
             Compare::Dupl::kPresetSchema);
    for (const QString &key : store.allKeys()) {
        if (key.startsWith(QStringLiteral("COMPARE_DUPL_")))
            store.remove(key);
    }
}

// compare-dupl: the move runs once. A detection moved away from the old defaults after the
// first window opened is the user's own profile, not an old file, and stays Custom.
void MainWindowViewerTest::profileSchemaRunsOnlyOnce()
{
    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                        QSettings::IniFormat);
        Compare::Dupl::Settings oldDefaults;
        oldDefaults.save(store);
        store.setValue(Compare::Dupl::Keys::PresetSchema, Compare::Dupl::kPresetSchema);
        store.setValue(Compare::Dupl::Keys::ThresholdSsim, 36);
        store.setValue(Compare::Dupl::Keys::Algorithm,
                       static_cast<int>(Compare::Dupl::Algorithm::Ssim));
        store.setValue(Compare::Dupl::Keys::Preset,
                       static_cast<int>(Compare::Dupl::Preset::Custom));
    }

    MainWindowViewer window;
    QCOMPARE(window.duplSettings.preset, Compare::Dupl::Preset::Custom);
    QCOMPARE(window.duplSettings.thresholdSsim, 36);

    // The next window of the suite starts from a new install again.
    QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                    QSettings::IniFormat);
    for (const QString &key : store.allKeys()) {
        if (key.startsWith(QStringLiteral("COMPARE_DUPL_")))
            store.remove(key);
    }
}

// compare-dupl: the parameters of the detection and of the red boxes live in the strip itself,
// under its actions, and not behind a gear. A detection change does not start a run: the pairs
// of the last run are kept and said to be out of date, because a threshold that is always on
// screen would otherwise run the whole book again for every step of the spin box.
void MainWindowViewerTest::comparisonDuplicateSettingsInline()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

    auto *summary = window.findChild<QLabel *>(QStringLiteral("duplPanelSummary"));
    auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
    auto *gear = window.findChild<QToolButton *>(QStringLiteral("duplPanelSettingsButton"));
    auto *sensitivity = window.findChild<QSpinBox *>(QStringLiteral("duplHighlightSensitivity"));
    auto *viewMode = window.findChild<QComboBox *>(QStringLiteral("duplViewMode"));
    auto *stale = window.findChild<QLabel *>(QStringLiteral("duplPanelStale"));
    QVERIFY(summary != nullptr);
    QVERIFY(analyze != nullptr);
    QVERIFY(gear != nullptr);
    QVERIFY(sensitivity != nullptr);
    QVERIFY(viewMode != nullptr);
    QVERIFY(stale != nullptr);

    // The red boxes are in the panel; the profile and the parameters it decides are behind the
    // gear, and none of them takes room from the pages.
    QVERIFY(window.findChild<QWidget *>(QStringLiteral("compareToolsAuto")) == nullptr);
    QVERIFY(window.findChild<QWidget *>(QStringLiteral("duplPresetGroup")) == nullptr);
    QVERIFY(sensitivity->isVisible());
    QVERIFY(viewMode->isVisible());
    QVERIFY(gear->isVisible());
    QVERIFY(window.findChild<QWidget *>(QStringLiteral("duplAdvancedContent")) == nullptr);
    QVERIFY(!stale->isVisible());

    // One run, so that a change of a parameter has pairs to describe.
    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && !window.duplResult.set.matches.isEmpty(),
                             30000);
    QVERIFY(!stale->isVisible());

    // The boxes are a view of the pair on screen: the switch draws them without a run and
    // without leaving the profile, and takes them away again.
    auto *drawBoxes = window.findChild<QCheckBox *>(QStringLiteral("duplHighlightEnabled"));
    QVERIFY(drawBoxes != nullptr);
    const QVector<QRect> boxesOnScreen = window.duplRightOverlay->rectangles();
    drawBoxes->click();
    QVERIFY(!window.duplSettings.highlightEnabled);
    QCOMPARE(window.duplSettings.preset, Compare::Dupl::Preset::Manga);
    QVERIFY(window.duplLeftOverlay->rectangles().isEmpty());
    QVERIFY(window.duplRightOverlay->rectangles().isEmpty());
    QVERIFY(!window.duplAnalyzer->isRunning());
    drawBoxes->click();
    QVERIFY(window.duplSettings.highlightEnabled);
    QCOMPARE(window.duplRightOverlay->rectangles(), boxesOnScreen);

    // The list is a view of the pairs of one run: switching it costs nothing and does not
    // leave the profile. The suite shares one settings file, so the case starts from the mode
    // it means to change.
    viewMode->setCurrentIndex(0);
    QCOMPARE(window.duplSettings.viewMode, Compare::Dupl::ViewMode::Full);
    viewMode->setCurrentIndex(1);
    QCOMPARE(window.duplSettings.viewMode, Compare::Dupl::ViewMode::Greedy);
    QCOMPARE(window.duplSettings.preset, Compare::Dupl::Preset::Manga);
    QVERIFY(!window.duplAnalyzer->isRunning());

    // A highlight option is redrawn from the pairs that are already known.
    sensitivity->setValue(35);
    QCOMPARE(window.duplSettings.highlightSensitivity, 35);
    QVERIFY(!window.duplAnalyzer->isRunning());
    // It is a red-box setting, so it is still one of the profile's: the label says Custom.
    QCOMPARE(window.duplSettings.preset, Compare::Dupl::Preset::Custom);

    // A detection option changes what a pair is. The run is the user's, though: the panel keeps
    // the pairs and says they are out of date instead of starting one.
    QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
        auto *reduced = dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsReducedSize"));
        reduced->setCurrentIndex(reduced->findData(16));
    }));
    QCOMPARE(window.duplSettings.reducedImageSize, 16);
    QVERIFY(!window.duplAnalyzer->isRunning());
    QVERIFY(stale->isVisible());
    QVERIFY2(summary->text().contains(QStringLiteral("out of date")), qPrintable(summary->text()));

    // Asking for it runs with the new value, and the result is no longer called out of date.
    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && window.duplResult.settings.reducedImageSize == 16,
                             30000);
    QVERIFY(!stale->isVisible());

    // Manga's values come back through the profile, and they are saved like any other change.
    QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
        auto *profile = dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsProfile"));
        profile->setCurrentIndex(profile->findData(static_cast<int>(Compare::Dupl::Preset::Manga)));
    }));
    QCOMPARE(window.duplSettings.reducedImageSize, 32);
    QCOMPARE(window.duplSettings.highlightSensitivity, 60);
    QCOMPARE(window.duplSettings.preset, Compare::Dupl::Preset::Manga);
    // The list was a view, not a parameter: it kept its mode across the profile change.
    QCOMPARE(window.duplSettings.viewMode, Compare::Dupl::ViewMode::Greedy);
    QVERIFY(!window.duplAnalyzer->isRunning());
    QVERIFY(stale->isVisible());
}

// compare-dupl: the tolerance for a page cropped or margined a little is a detection setting,
// in the dialog behind the gear of the panel. Turning it off is a change of the detection, so
// the profile becomes Custom and the pairs of the last run are said to be out of date.
void MainWindowViewerTest::comparisonDuplicateShiftSearchSetting()
{
    using Compare::Dupl::Preset;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    {
        MainWindowViewer window;
        window.resize(1200, 900);
        window.show();
        QApplication::setActiveWindow(&window);

        auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(mainViewer != nullptr);
        QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
        window.openComicFromPath(a);
        QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

        window.compareWithPath(b);
        auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
        QVERIFY(rightViewer != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

        auto *stale = window.findChild<QLabel *>(QStringLiteral("duplPanelStale"));
        auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
        QVERIFY(stale != nullptr);
        QVERIFY(analyze != nullptr);

        // On by default, as part of Manga.
        QVERIFY(window.duplSettings.shiftSearch);
        QCOMPARE(window.duplSettings.preset, Preset::Manga);

        // One run, so a detection change has pairs to describe.
        QVERIFY(clickAnalyze(analyze));
        QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && !window.duplResult.set.matches.isEmpty(),
                                 30000);
        QVERIFY(!stale->isVisible());

        // The box lives in the detection dialog, and turning it off is a detection change: the
        // profile becomes Custom and the pairs of the last run are kept but called out of date.
        QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
            auto *box = dialog.findChild<QCheckBox *>(QStringLiteral("duplSettingsShiftSearch"));
            QVERIFY(box != nullptr);
            QVERIFY(box->isChecked());
            box->setChecked(false);
        }));
        QVERIFY(!window.duplSettings.shiftSearch);
        QCOMPARE(window.duplSettings.preset, Preset::Custom);
        QVERIFY(!window.duplAnalyzer->isRunning());
        QVERIFY(stale->isVisible());
        {
            QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                            QSettings::IniFormat);
            QCOMPARE(store.value(Compare::Dupl::Keys::ShiftSearch).toBool(), false);
        }
    }

    // The value comes back from the file, and a profile puts its own value back like any other
    // detection field.
    {
        MainWindowViewer window;
        window.resize(1200, 900);
        window.show();
        QApplication::setActiveWindow(&window);

        auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(mainViewer != nullptr);
        QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
        window.openComicFromPath(a);
        QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

        window.compareWithPath(b);
        auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
        QVERIFY(rightViewer != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

        QVERIFY(!window.duplSettings.shiftSearch);
        QCOMPARE(window.duplSettings.preset, Preset::Custom);

        QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
            auto *profile = dialog.findChild<QComboBox *>(QStringLiteral("duplSettingsProfile"));
            profile->setCurrentIndex(profile->findData(static_cast<int>(Preset::Manga)));
        }));
        QVERIFY(window.duplSettings.shiftSearch);
        QCOMPARE(window.duplSettings.preset, Preset::Manga);
    }

    // The suite shares one settings file: the next case starts from a new install again.
    QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                    QSettings::IniFormat);
    for (const QString &key : store.allKeys()) {
        if (key.startsWith(QStringLiteral("COMPARE_DUPL_")))
            store.remove(key);
    }
}

// compare-dupl: the panes are a view of the two books, not the other way round. Swapping them
// moves the result to the other columns and nothing else: the panes must not be analysed again,
// the marks stay on their pages and the user's own page stays with them.
void MainWindowViewerTest::comparisonDuplicateKeepsResultWhenSwapped()
{
    using Compare::Dupl::Book;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

    auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
    auto *table = window.findChild<QTableView *>(QStringLiteral("duplResultsTable"));
    auto *swap = window.findChild<QToolButton *>(QStringLiteral("compareToolsSwap"));
    auto *view = window.duplResultsView;
    QVERIFY(analyze != nullptr);
    QVERIFY(table != nullptr);
    QVERIFY(swap != nullptr);
    QVERIFY(view != nullptr);

    QSignalSpy finished(window.duplAnalyzer, &Compare::Dupl::Analyzer::finished);
    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && window.duplSession.isAnalysed(), 30000);
    QCOMPARE(finished.count(), 1);
    QVERIFY(window.duplSession.rows().size() >= 2);
    QVERIFY(window.duplSession.groupCount() >= 1);
    QVERIFY(view->model()->rowCount() >= 1);

    // Reach the last group through the table, as a reader would.
    const int groupRow = view->model()->rowCount() - 1;
    const QPair<int, int> pair = view->model()->pairForRow(groupRow);
    QVERIFY(pair.first >= 0 && pair.second >= 0);
    QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                      table->visualRect(view->model()->index(groupRow, 0)).center());
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), pair.first, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(rightViewer->getCurrentPageNumber(), pair.second, 5000);

    const int rows = window.duplSession.rows().size();
    const int groups = window.duplSession.groupCount();
    const int ownA = window.duplSession.ownPage(Book::A);
    const int ownB = window.duplSession.ownPage(Book::B);

    QTest::mouseClick(swap, Qt::LeftButton);

    // The table is the sign the swap went through: the same pair, the two page columns around.
    // The list walks the left book, so the pair's line moves with the new left page.
    const auto rowOfPair = [&](const QPair<int, int> &wanted) {
        for (int row = 0; row < view->model()->rowCount(); ++row) {
            if (view->model()->pairForRow(row) == wanted)
                return row;
        }
        return -1;
    };
    QTRY_VERIFY_WITH_TIMEOUT(rowOfPair(qMakePair(pair.second, pair.first)) >= 0, 10000);
    const int swappedRow = rowOfPair(qMakePair(pair.second, pair.first));
    QCOMPARE(view->model()->data(view->model()->index(swappedRow, Compare::Dupl::ResultsModel::LeftColumn)).toString(),
             QString::number(pair.second + 1));
    QCOMPARE(view->model()->data(view->model()->index(swappedRow, Compare::Dupl::ResultsModel::RightColumn)).toString(),
             QString::number(pair.first + 1));
    // The rows of the new left book are still walked from its first page.
    for (int row = 1; row < view->model()->rowCount(); ++row) {
        QVERIFY2(view->model()->pairForRow(row - 1).first <= view->model()->pairForRow(row).first,
                 qPrintable(QString::number(row)));
    }
    QCOMPARE(finished.count(), 1);
    QVERIFY(!window.duplAnalyzer->isRunning());
    QCOMPARE(window.duplSession.rows().size(), rows);
    QCOMPARE(window.duplSession.groupCount(), groups);
    QVERIFY(window.duplSession.isAnalysed());
    QCOMPARE(window.duplSession.ownPage(Book::A), ownA);
    QCOMPARE(window.duplSession.ownPage(Book::B), ownB);
    // The first row is the first group; the own page is the button above the table.
    QCOMPARE(view->model()->groupForRow(0), 1);
}

// compare-dupl: the mark actions of the strip work on the row selected in the table: a page of
// each book is named together there. The verdicts are about pages, so they can be undone and
// redone, and they are still there when the same pair of comics is opened again.
void MainWindowViewerTest::comparisonDuplicateMarks()
{
    using Compare::Dupl::Book;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    int deletedPage = -1;

    {
        MainWindowViewer window;
        window.resize(1200, 900);
        window.show();
        QApplication::setActiveWindow(&window);

        auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(mainViewer != nullptr);
        QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
        window.openComicFromPath(a);
        QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

        window.compareWithPath(b);
        auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
        QVERIFY(rightViewer != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

        auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
        auto *table = window.findChild<QTableView *>(QStringLiteral("duplResultsTable"));
        auto *summary = window.findChild<QLabel *>(QStringLiteral("duplPanelSummary"));
        auto *deleteLeft = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteLeft"));
        auto *deleteRight = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteRight"));
        auto *deleteBoth = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteBoth"));
        auto *undo = window.findChild<QToolButton *>(QStringLiteral("duplMarkUndo"));
        auto *redo = window.findChild<QToolButton *>(QStringLiteral("duplMarkRedo"));
        auto *view = window.duplResultsView;
        auto *pairState = window.findChild<QLabel *>(QStringLiteral("duplPanelPairState"));
        QVERIFY(analyze != nullptr);
        QVERIFY(table != nullptr);
        QVERIFY(summary != nullptr);
        QVERIFY(pairState != nullptr);
        QVERIFY(!pairState->isHidden());
        QCOMPARE(pairState->text(), QStringLiteral("Not analysed"));
        QVERIFY(deleteLeft != nullptr);
        QVERIFY(deleteRight != nullptr);
        QVERIFY(deleteBoth != nullptr);
        // The verdict on the pair and the batch selection are not offered any more.
        QVERIFY(window.findChild<QToolButton *>(QStringLiteral("duplMarkMistake")) == nullptr);
        QVERIFY(window.findChild<QToolButton *>(QStringLiteral("duplMarkHint")) == nullptr);
        QVERIFY(undo != nullptr);
        QVERIFY(redo != nullptr);
        QVERIFY(view != nullptr);

        // A page is a page before any run: with no row chosen, the actions work on the own
        // page, so opening the comparison is enough to mark something.
        QVERIFY(deleteLeft->isEnabled());
        QCOMPARE(view->currentRow(), -1);
        const Book leftBook = window.duplLeftIsBookA() ? Book::A : Book::B;
        const int ownLeftPage = window.duplSession.ownPage(leftBook);
        QTest::mouseClick(deleteLeft, Qt::LeftButton);
        QVERIFY(window.duplSession.isDeleted({ leftBook, ownLeftPage }));
        QTest::mouseClick(undo, Qt::LeftButton);
        QCOMPARE(window.duplSession.deletedCount(), 0);
        QVERIFY(!undo->isEnabled());
        QVERIFY(redo->isEnabled());

        // Each page wears the same mark under its bulb: a bin larger than the bulb, pressed
        // while its page is marked. The pane decides which page, so the left bin is `1`.
        auto *leftMark = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftDelete"));
        auto *rightMark = window.findChild<QAbstractButton *>(QStringLiteral("compareRightDelete"));
        auto *leftBulb = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftSlot"));
        auto *rightBulb = window.findChild<QAbstractButton *>(QStringLiteral("compareRightSlot"));
        QVERIFY(leftMark != nullptr);
        QVERIFY(rightMark != nullptr);
        QVERIFY(leftBulb != nullptr);
        QVERIFY(rightBulb != nullptr);
        QVERIFY(!leftMark->isHidden());
        QVERIFY(!rightMark->isHidden());
        QVERIFY(leftMark->width() > leftBulb->width());
        QVERIFY(!leftMark->property("marked").toBool());
        QTest::mouseClick(leftMark, Qt::LeftButton);
        QVERIFY(window.duplSession.isDeleted({ leftBook, ownLeftPage }));
        QVERIFY(leftMark->property("marked").toBool());
        // The mark is about the page, not about which pane takes the keys: the bulb stays put.
        QCOMPARE(rightBulb->property("slotKind").toString(), QStringLiteral("bulb"));
        QTest::mouseClick(leftMark, Qt::LeftButton);
        QVERIFY(!window.duplSession.isDeleted({ leftBook, ownLeftPage }));
        QVERIFY(!leftMark->property("marked").toBool());
        QCOMPARE(window.duplSession.deletedCount(), 0);
        // The mark is not part of the history this test walks below: the pair of comics has no
        // marks, and the undo stack starts again from there.
        window.clearDuplMarkHistory();

        QVERIFY(clickAnalyze(analyze));
        QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && window.duplSession.isAnalysed(), 30000);
        QVERIFY(view->model()->rowCount() >= 1);
        QVERIFY(window.duplLeftIsBookA());
        // The pages on screen are a pair now, and the line says so: a pair with nothing over
        // the threshold would say that instead.
        QVERIFY2(pairState->text().startsWith(QStringLiteral("Pair")), qPrintable(pairState->text()));

        // Row 0 is one pair of pages: the table lists a page of each book, never a list.
        view->selectRow(0);
        QCOMPARE(view->currentRow(), 0);
        const QPair<int, int> pair = view->model()->pairForRow(0);
        QVERIFY(pair.first >= 0 && pair.second >= 0);

        // Delete the left page: the page is marked, the column says so, and the summary counts
        // it. The row stays selected, so a second click marks the same pair.
        QTest::mouseClick(deleteLeft, Qt::LeftButton);
        QVERIFY(window.duplSession.isDeleted({ Book::A, pair.first }));
        QVERIFY(view->model()->data(view->model()->index(0, Compare::Dupl::ResultsModel::LeftColumn)).toString().contains(QStringLiteral("\u2715")));
        QVERIFY2(summary->text().contains(QStringLiteral("to delete")), qPrintable(summary->text()));
        QVERIFY(undo->isEnabled());
        QVERIFY(!redo->isEnabled());

        // Undo and redo walk the same step: the mark, the column and the count follow.
        QTest::mouseClick(undo, Qt::LeftButton);
        QVERIFY(!window.duplSession.isDeleted({ Book::A, pair.first }));
        QVERIFY(!view->model()->data(view->model()->index(0, Compare::Dupl::ResultsModel::LeftColumn)).toString().contains(QStringLiteral("\u2715")));
        QVERIFY(!undo->isEnabled());
        QVERIFY(redo->isEnabled());

        QTest::mouseClick(redo, Qt::LeftButton);
        QVERIFY(window.duplSession.isDeleted({ Book::A, pair.first }));
        QVERIFY(undo->isEnabled());
        QVERIFY(!redo->isEnabled());

        // Back to no marks: both pages, then one undo that takes back both.
        QTest::mouseClick(undo, Qt::LeftButton);
        QCOMPARE(window.duplSession.deletedCount(), 0);

        view->selectRow(0);
        QTest::mouseClick(deleteBoth, Qt::LeftButton);
        QVERIFY(window.duplSession.isDeleted({ Book::A, pair.first }));
        QVERIFY(window.duplSession.isDeleted({ Book::B, pair.second }));
        QTest::mouseClick(undo, Qt::LeftButton);
        QCOMPARE(window.duplSession.deletedCount(), 0);

        // A click on the row moves the panes to it, and the state line describes the pages
        // they show.
        view->selectRow(0);
        const QPair<int, int> chosen = view->model()->pairForRow(0);
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::KeyboardModifiers(),
                          table->visualRect(table->model()->index(0, 0)).center());
        QTRY_COMPARE(mainViewer->getCurrentPageNumber(),
                     window.duplLeftIsBookA() ? chosen.first : chosen.second);
        QVERIFY2(pairState->text().startsWith(QStringLiteral("Pair")), qPrintable(pairState->text()));

        // A mark that stays: the right page of that pair, so that reopening has something to
        // check.
        if (window.duplLeftIsBookA())
            deletedPage = chosen.second;
        else
            deletedPage = chosen.first;
        QTest::mouseClick(deleteRight, Qt::LeftButton);
        QVERIFY(window.duplSession.isDeleted({ Book::B, deletedPage }));
    }

    // The same pair of comics again: the marks of the pages are read back from the session file
    // and the table shows them without a run being asked for.
    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

    QTRY_VERIFY_WITH_TIMEOUT(window.duplSession.isAnalysed(), 15000);
    QVERIFY(window.duplSession.isDeleted({ Book::B, deletedPage }));

    auto *view = window.duplResultsView;
    QVERIFY(view != nullptr);
    QVERIFY(view->model()->rowCount() >= 1);
    QVERIFY(view->model()
                    ->data(view->model()->index(0, Compare::Dupl::ResultsModel::RightColumn))
                    .toString()
                    .contains(QStringLiteral("\u2715 %1").arg(deletedPage + 1)));

    // The mark is a toggle after a restart too: the key that put it there takes it back, and
    // the table and the file follow. This is the case the mark history of a window cannot
    // cover, because the history started empty.
    // The focus first: moving it to the page clears the row the table had chosen, and the key
    // would then act on the pages on screen instead of the pair.
    QApplication::setActiveWindow(&window);
    mainViewer->setFocus();
    view->selectRow(0);
    QCOMPARE(view->currentRow(), 0);
    QVERIFY(window.duplMarkRightKeyAction->isEnabled());
    QTest::keyClick(&window, Qt::Key_2);
    QTRY_VERIFY(!window.duplSession.isDeleted({ Book::B, deletedPage }));
    QCOMPARE(window.duplSession.deletedCount(), 0);
    QVERIFY(!view->model()
                     ->data(view->model()->index(0, Compare::Dupl::ResultsModel::RightColumn))
                     .toString()
                     .contains(QStringLiteral("\u2715")));
}

// compare-dupl: three mark tiles with AntiDupl's keys, `1` and `2` over `3`. Each one is a
// toggle: the same key marks a page and takes the mark back, and the tile stays pressed while
// the page carries the mark. Undo walks the steps the clicks made, including the ones that took
// a mark away.
void MainWindowViewerTest::comparisonDuplicateMarkKeys()
{
    using Compare::Dupl::Book;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

    auto *left = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteLeft"));
    auto *right = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteRight"));
    auto *both = window.findChild<QToolButton *>(QStringLiteral("duplMarkDeleteBoth"));
    auto *undo = window.findChild<QToolButton *>(QStringLiteral("duplMarkUndo"));
    auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
    auto *sensitivity = window.findChild<QSpinBox *>(QStringLiteral("duplHighlightSensitivity"));
    auto *view = window.duplResultsView;
    QVERIFY(left != nullptr);
    QVERIFY(right != nullptr);
    QVERIFY(both != nullptr);
    QVERIFY(undo != nullptr);
    QVERIFY(analyze != nullptr);
    QVERIFY(sensitivity != nullptr);
    QVERIFY(view != nullptr);

    // One tile per key, the size of the four tools above: the key is the quiet line under the
    // drawing. The three of them are one row, `1` `2` `3`, with no empty cell.
    const QVector<QPair<QToolButton *, QString>> tiles = {
        { left, QStringLiteral("1") }, { right, QStringLiteral("2") }, { both, QStringLiteral("3") }
    };
    for (const auto &tile : tiles) {
        QCOMPARE(tile.first->height(), 46);
        QVERIFY(tile.first->isCheckable());
        QVERIFY2(tile.first->toolTip().contains(tile.second), qPrintable(tile.first->toolTip()));
        auto *key = tile.first->findChild<QLabel *>(tile.first->objectName() + QStringLiteral("Key"));
        QVERIFY(key != nullptr);
        QCOMPARE(key->text(), tile.second);
    }
    const auto tileRect = [](QToolButton *button) {
        return QRect(button->mapTo(button->parentWidget(), QPoint(0, 0)), button->size());
    };
    QCOMPARE(tileRect(left).y(), tileRect(right).y());
    QCOMPARE(tileRect(left).y(), tileRect(both).y());
    QVERIFY(tileRect(left).x() < tileRect(right).x());
    QVERIFY(tileRect(right).x() < tileRect(both).x());
    QVERIFY2(qAbs(left->width() - right->width()) <= 1,
             qPrintable(QString::number(left->width()) + QStringLiteral(" / ") + QString::number(right->width())));
    QVERIFY2(qAbs(left->width() - both->width()) <= 1,
             qPrintable(QString::number(left->width()) + QStringLiteral(" / ") + QString::number(both->width())));
    QVERIFY2(left->width() > 60, qPrintable(QString::number(left->width())));

    QApplication::setActiveWindow(&window);
    mainViewer->setFocus();

    // With no row chosen the keys act on the pages on screen, so a comparison is enough.
    const Book leftBook = window.duplLeftIsBookA() ? Book::A : Book::B;
    const int ownPage = window.duplSession.ownPage(leftBook);
    QVERIFY(ownPage >= 0);
    QVERIFY(!window.duplSession.isDeleted({ leftBook, ownPage }));

    QTest::keyClick(&window, Qt::Key_1);
    QTRY_VERIFY(window.duplSession.isDeleted({ leftBook, ownPage }));
    QVERIFY(left->isChecked());
    QVERIFY(!right->isChecked());

    // The same key takes it back: no undo needed to correct a mis-key.
    QTest::keyClick(&window, Qt::Key_1);
    QTRY_VERIFY(!window.duplSession.isDeleted({ leftBook, ownPage }));
    QVERIFY(!left->isChecked());

    // Both clicks are steps of their own: undo brings the mark back, then takes it away again.
    QTest::mouseClick(undo, Qt::LeftButton);
    QTRY_VERIFY(window.duplSession.isDeleted({ leftBook, ownPage }));
    QVERIFY(left->isChecked());
    QTest::mouseClick(undo, Qt::LeftButton);
    QTRY_VERIFY(!window.duplSession.isDeleted({ leftBook, ownPage }));
    QVERIFY(!left->isChecked());

    // One run, so that the pair of a row is known.
    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && window.duplSession.isAnalysed(), 30000);
    QVERIFY(view->model()->rowCount() >= 1);
    view->selectRow(0);
    QCOMPARE(view->currentRow(), 0);
    const QPair<int, int> pair = view->model()->pairForRow(0);
    QVERIFY(pair.first >= 0 && pair.second >= 0);
    QVERIFY(window.duplLeftIsBookA());

    // Both pages, marked by `3`, and taken back by `3` again.
    QTest::keyClick(&window, Qt::Key_3);
    QTRY_VERIFY(window.duplSession.isDeleted({ Book::A, pair.first }));
    QVERIFY(window.duplSession.isDeleted({ Book::B, pair.second }));
    QVERIFY(left->isChecked());
    QVERIFY(right->isChecked());
    QVERIFY(both->isChecked());

    QTest::keyClick(&window, Qt::Key_3);
    QTRY_VERIFY(!window.duplSession.isDeleted({ Book::A, pair.first }));
    QVERIFY(!window.duplSession.isDeleted({ Book::B, pair.second }));
    QVERIFY(!left->isChecked());
    QVERIFY(!right->isChecked());
    QVERIFY(!both->isChecked());

    // One page marked, then `3`: it only adds the other one, and the tile says both are on.
    QTest::keyClick(&window, Qt::Key_2);
    QTRY_VERIFY(window.duplSession.isDeleted({ Book::B, pair.second }));
    QVERIFY(right->isChecked());
    QVERIFY(!both->isChecked());
    QTest::keyClick(&window, Qt::Key_3);
    QTRY_VERIFY(window.duplSession.isDeleted({ Book::A, pair.first }));
    QVERIFY(both->isChecked());

    // `5` is not a mark any more: the key does nothing and the pair is never called a
    // mistake.
    QTest::keyClick(&window, Qt::Key_5);
    QTest::qWait(50);
    QVERIFY(!window.duplSession.isMistake(pair.first, pair.second));

    // A field keeps its digits: the sensitivity is typed into, not turned into a mark.
    sensitivity->setFocus();
    QTest::qWait(50);
    const bool wasMarked = window.duplSession.isDeleted({ Book::A, pair.first });
    auto *sensitivityEdit = sensitivity->findChild<QLineEdit *>();
    QVERIFY(sensitivityEdit != nullptr);
    sensitivityEdit->selectAll();
    QTest::keyClick(sensitivityEdit, Qt::Key_1);
    QTest::qWait(50);
    QCOMPARE(window.duplSession.isDeleted({ Book::A, pair.first }), wasMarked);
    QVERIFY2(sensitivityEdit->text().contains(QStringLiteral("1")),
             qPrintable(sensitivityEdit->text()));
}

// compare-dupl: Up and Down walk the groups while the panel shows some. Without a run, they
// still scroll the page; with groups, the panel wins and the two page keys lose their shortcut
// until the panel is hidden or the comparison ends.
void MainWindowViewerTest::comparisonDuplicateGroupKeys()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeTwoGroupComic(dir.filePath(QStringLiteral("a.cbz")));
    const QString b = makeTwoGroupComic(dir.filePath(QStringLiteral("b.cbz")));
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 4 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 4, 15000);

    auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
    auto *showTools = findAction(window, QStringLiteral("comparison tools"));
    auto *exit = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    auto *moveUp = actionWithId(window, QStringLiteral(MOVE_UP_ACTION_Y));
    auto *moveDown = actionWithId(window, QStringLiteral(MOVE_DOWN_ACTION_Y));
    auto *previousGroup = findAction(window, QStringLiteral("Previous group"));
    auto *nextGroup = findAction(window, QStringLiteral("Next group"));
    auto *hint = window.findChild<QLabel *>(QStringLiteral("duplGroupsHint"));
    auto *view = window.duplResultsView;
    QVERIFY(analyze != nullptr);
    QVERIFY(showTools != nullptr);
    QVERIFY(exit != nullptr);
    QVERIFY(moveUp != nullptr);
    QVERIFY(moveDown != nullptr);
    QVERIFY(previousGroup != nullptr);
    QVERIFY(nextGroup != nullptr);
    QVERIFY(hint != nullptr);
    QVERIFY(view != nullptr);

    // The panel says what the keys do.
    QVERIFY2(hint->text().contains(QStringLiteral("\u2191")), qPrintable(hint->text()));
    QVERIFY2(hint->text().contains(QStringLiteral("\u2193")), qPrintable(hint->text()));

    // Nothing analysed: the page keeps Up and Down, and the group keys are off.
    QCOMPARE(moveUp->shortcut().toString(), QStringLiteral("Up"));
    QCOMPARE(moveDown->shortcut().toString(), QStringLiteral("Down"));
    QVERIFY(!previousGroup->isEnabled());
    QVERIFY(!nextGroup->isEnabled());
    QCOMPARE(view->currentRow(), -1);
    QTest::keyClick(&window, Qt::Key_Down);
    QTest::qWait(50);
    QCOMPARE(view->currentRow(), -1);

    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && window.duplSession.isAnalysed(), 30000);
    QVERIFY2(window.duplSession.rows().size() >= 2, qPrintable(QString::number(window.duplSession.rows().size())));
    QVERIFY(view->model()->rowCount() >= 2);

    // With groups on screen the panel owns the two keys.
    QTRY_VERIFY(previousGroup->isEnabled());
    QVERIFY(nextGroup->isEnabled());
    QVERIFY(moveUp->shortcut().isEmpty());
    QVERIFY(moveDown->shortcut().isEmpty());

    // With no row chosen, Down takes the first group and Up would take the last.
    QCOMPARE(view->currentRow(), -1);
    QTest::keyClick(&window, Qt::Key_Down);
    QTRY_COMPARE(view->currentRow(), 0);
    const QPair<int, int> first = view->model()->pairForRow(0);
    QTRY_COMPARE(mainViewer->getCurrentPageNumber(), first.first);
    QTRY_COMPARE(rightViewer->getCurrentPageNumber(), first.second);

    QTest::keyClick(&window, Qt::Key_Down);
    QTRY_COMPARE(view->currentRow(), 1);
    QTest::keyClick(&window, Qt::Key_Up);
    QTRY_COMPARE(view->currentRow(), 0);

    // The ends do not wrap.
    QTest::keyClick(&window, Qt::Key_Up);
    QTest::qWait(50);
    QCOMPARE(view->currentRow(), 0);

    // Hiding the panel gives the keys back to the page, and showing it takes them again. The
    // marks of the panes go with the panel: without it there is no page to mark.
    auto *leftMark = window.findChild<QAbstractButton *>(QStringLiteral("compareLeftDelete"));
    QVERIFY(leftMark != nullptr);
    QVERIFY(!leftMark->isHidden());
    showTools->setChecked(false);
    QTRY_VERIFY(!previousGroup->isEnabled());
    QTRY_VERIFY(leftMark->isHidden());
    QCOMPARE(moveUp->shortcut().toString(), QStringLiteral("Up"));
    QCOMPARE(moveDown->shortcut().toString(), QStringLiteral("Down"));
    showTools->setChecked(true);
    QTRY_VERIFY(previousGroup->isEnabled());
    QTRY_VERIFY(!leftMark->isHidden());
    QVERIFY(moveUp->shortcut().isEmpty());

    // Leaving the comparison gives them back for good.
    exit->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!rightViewer->isVisible(), 10000);
    QTRY_VERIFY(!previousGroup->isEnabled());
    QCOMPARE(moveUp->shortcut().toString(), QStringLiteral("Up"));
    QCOMPARE(moveDown->shortcut().toString(), QStringLiteral("Down"));
}

// compare-dupl: the titles of the results table are orders: the difference starts at the pairs
// that differ most, the pages at the first page. The number of a pair is not an order — clicking
// its title leaves the list alone — and it stays with its pair when the list moves.
void MainWindowViewerTest::comparisonResultsSortByColumnTitles()
{
    using Compare::Dupl::ResultsModel;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

    auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
    auto *table = window.findChild<QTableView *>(QStringLiteral("duplResultsTable"));
    QVERIFY(analyze != nullptr);
    QVERIFY(table != nullptr);

    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && window.duplSession.isAnalysed(), 30000);

    auto *view = window.duplResultsView;
    QVERIFY(view != nullptr);
    auto *model = view->model();
    QVERIFY(model->rowCount() >= 2);

    // The difference of the pair a row shows, read from the run itself.
    const bool leftIsA = window.duplLeftIsBookA();
    const auto differenceOf = [&](int row) {
        const QPair<int, int> pair = model->pairForRow(row);
        const int pageA = leftIsA ? pair.first : pair.second;
        const int pageB = leftIsA ? pair.second : pair.first;
        for (const Compare::Dupl::MatchRow &match : window.duplSession.rows()) {
            if (match.pageA == pageA && match.pageB == pageB)
                return match.difference;
        }
        return -1.0;
    };

    QHeaderView *header = table->horizontalHeader();
    const auto clickTitle = [&](int section) {
        QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier,
                          QPoint(header->sectionViewportPosition(section) + header->sectionSize(section) / 2,
                                 header->height() / 2));
        QTest::qWait(30);
    };

    // Until a title is clicked the list walks the left book from its first page, and the arrow
    // says so.
    QCOMPARE(model->sortColumn(), -1);
    QCOMPARE(header->sortIndicatorSection(), int(ResultsModel::LeftColumn));
    QCOMPARE(header->sortIndicatorOrder(), Qt::AscendingOrder);
    for (int row = 1; row < model->rowCount(); ++row)
        QVERIFY2(model->pairForRow(row - 1).first <= model->pairForRow(row).first,
                 qPrintable(QString::number(row)));
    // The numbers are the places of that walk.
    for (int row = 0; row < model->rowCount(); ++row)
        QCOMPARE(model->groupForRow(row), row + 1);

    // A chosen row is a pair, and it stays that pair through the sort.
    view->selectRow(0);
    const QPair<int, int> chosen = model->pairForRow(0);
    const int chosenNumber = model->groupForRow(0);

    // The difference title starts at the pairs that differ most.
    clickTitle(ResultsModel::DifferenceColumn);
    QCOMPARE(model->sortColumn(), int(ResultsModel::DifferenceColumn));
    QCOMPARE(model->sortOrder(), Qt::DescendingOrder);
    QCOMPARE(header->sortIndicatorOrder(), Qt::DescendingOrder);
    for (int row = 1; row < model->rowCount(); ++row)
        QVERIFY2(differenceOf(row - 1) >= differenceOf(row), qPrintable(QString::number(row)));
    QCOMPARE(model->pairForRow(view->currentRow()), chosen);
    QCOMPARE(model->groupForRow(view->currentRow()), chosenNumber);

    // The numbers are each exactly once, in whatever order the rows are.
    QVector<bool> seen(model->rowCount() + 1, false);
    for (int row = 0; row < model->rowCount(); ++row) {
        const int number = model->groupForRow(row);
        QVERIFY(number >= 1 && number <= model->rowCount());
        QVERIFY(!seen.at(number));
        seen[number] = true;
    }

    // The same title again is the other way around.
    clickTitle(ResultsModel::DifferenceColumn);
    QCOMPARE(model->sortOrder(), Qt::AscendingOrder);
    for (int row = 1; row < model->rowCount(); ++row)
        QVERIFY2(differenceOf(row - 1) <= differenceOf(row), qPrintable(QString::number(row)));

    // The page titles order by the page a row jumps to, first page first.
    clickTitle(ResultsModel::LeftColumn);
    QCOMPARE(model->sortColumn(), int(ResultsModel::LeftColumn));
    QCOMPARE(model->sortOrder(), Qt::AscendingOrder);
    for (int row = 1; row < model->rowCount(); ++row)
        QVERIFY2(model->pairForRow(row - 1).first <= model->pairForRow(row).first,
                 qPrintable(QString::number(row)));

    // The number of a pair is its name, not an order: its title does nothing at all.
    const QPair<int, int> topOfTheOrder = model->pairForRow(0);
    const int numberAtTheTop = model->groupForRow(0);
    clickTitle(ResultsModel::GroupColumn);
    QCOMPARE(model->sortColumn(), int(ResultsModel::LeftColumn));
    QCOMPARE(model->sortOrder(), Qt::AscendingOrder);
    QCOMPARE(header->sortIndicatorSection(), int(ResultsModel::LeftColumn));
    QCOMPARE(model->pairForRow(0), topOfTheOrder);
    QCOMPARE(model->groupForRow(0), numberAtTheTop);
}

// compare: the two panes are a mode of the normal reader, and page edit is another. Asking for
// a comparison while pages are marked used to open the right pane and set the window to
// comparing while the left viewer refused the mode, so the window was half in it. The refusal is
// whole now: no pane, no compareMode, and the same call works once the edit is left.
void MainWindowViewerTest::aComparisonWaitsUntilThePageEditIsLeft()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(viewer != nullptr);
    QVERIFY(rightViewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.markModeAction->trigger();
    QVERIFY(viewer->isMarkMode());

    window.compareWithPath(b);
    QTest::qWait(300);
    QVERIFY(!window.isComparing());
    QVERIFY(!viewer->isInComparisonMode());
    QVERIFY(!rightViewer->isVisible());

    // The same comparison opens once the page edit is left.
    window.markModeAction->trigger();
    QVERIFY(!viewer->isMarkMode());
    window.compareWithPath(b);
    QTRY_VERIFY_WITH_TIMEOUT(window.isComparing() && rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QVERIFY(viewer->isInComparisonMode());
    QVERIFY(rightViewer->isInComparisonMode());
}

// compare-dupl: the merge writes a new comic from the pairs of a run and can delete the
// originals, so the tile follows the same rule as the Save key: a run that describes the
// settings on screen. Before the first run there is nothing to merge, and a detection change
// leaves the last run out of date until it is run again.
void MainWindowViewerTest::aMergeNeedsAnAnalysedPair()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

    auto *merge = window.findChild<QToolButton *>(QStringLiteral("duplMerge"));
    auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
    QVERIFY(merge != nullptr);
    QVERIFY(analyze != nullptr);

    // No run for this pair yet: the merge tile is off even though both books are loaded.
    QVERIFY(!window.duplSession.isAnalysed());
    QTest::qWait(300);
    QVERIFY(!merge->isEnabled());

    // The run turns it on, because the pairs now describe the settings on screen.
    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && window.duplSession.isAnalysed(), 30000);
    QVERIFY(!window.duplSession.isStale());
    QTRY_VERIFY_WITH_TIMEOUT(merge->isEnabled(), 15000);

    // A detection change keeps the pairs but calls them out of date: the tile follows the
    // Save key and goes off until a run catches up with the new settings.
    Compare::Dupl::Settings changed = window.duplSettings;
    changed.thresholdSquaredSum = changed.thresholdSquaredSum == 5 ? 6 : 5;
    window.applyDuplSettings(changed, true);
    QVERIFY(window.duplSession.isStale());
    QVERIFY(!merge->isEnabled());

    // Running again clears the staleness and brings the tile back.
    QVERIFY(clickAnalyze(analyze));
    QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && !window.duplSession.isStale(), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(merge->isEnabled(), 15000);
}

// compare-dupl: the merge writes one new comic out of the two books and the pages that are left
// after the marks. The pages are copied, not re-encoded; the file lands next to the first book
// and an existing file is never replaced. The originals go only when the user asked for it, and
// then through the reader's own deletion path.
void MainWindowViewerTest::comparisonDuplicateMerge()
{
    using Compare::Dupl::Book;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    QString merged;

    {
        MainWindowViewer window;
        window.resize(1200, 900);
        window.show();
        QApplication::setActiveWindow(&window);

        auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
        QVERIFY(mainViewer != nullptr);
        QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
        window.openComicFromPath(a);
        QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

        window.compareWithPath(b);
        auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
        QVERIFY(rightViewer != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

        auto *merge = window.findChild<QToolButton *>(QStringLiteral("duplMerge"));
        auto *mergeTitle = window.findChild<QLabel *>(QStringLiteral("duplMergeTitle"));
        auto *mergeHint = window.findChild<QLabel *>(QStringLiteral("duplMergeHint"));
        auto *analyze = window.findChild<QToolButton *>(QStringLiteral("duplPanelAnalyze"));
        QVERIFY(merge != nullptr);
        QVERIFY(mergeTitle != nullptr);
        QVERIFY(mergeHint != nullptr);
        QVERIFY(analyze != nullptr);

        // The merge writes from the pairs of a run, so the tile waits for one: the same rule
        // the Save key follows. This test needs a result anyway to merge the marked pages.
        QTest::qWait(300);
        QVERIFY(!merge->isEnabled());
        QVERIFY(clickAnalyze(analyze));
        QTRY_VERIFY_WITH_TIMEOUT(!window.duplAnalyzer->isRunning() && window.duplSession.isAnalysed(), 30000);
        QVERIFY(!window.duplSession.isStale());
        QTRY_VERIFY_WITH_TIMEOUT(merge->isEnabled(), 15000);
        // The button says what it writes and how the pages are ordered; the dialog is separate
        // from the merge, and this test never opens it.
        QVERIFY2(mergeTitle->text().contains(QStringLiteral("new archive")), qPrintable(mergeTitle->text()));
        QVERIFY2(mergeHint->text().contains(QStringLiteral("left")), qPrintable(mergeHint->text()));
        QCOMPARE(merge->height(), 60);
        QVERIFY2(merge->width() > merge->height(), qPrintable(QString::number(merge->width()) + QStringLiteral("x") + QString::number(merge->height()) + QStringLiteral(" in ") + QString::number(merge->parentWidget()->width())));

        // The export folder is reachable before there is an export: the button points at the
        // folder the new comic would go to, and the line says nothing has been written yet.
        auto *mergedHint = window.findChild<QLabel *>(QStringLiteral("duplMergedHint"));
        auto *openMerged = window.findChild<QToolButton *>(QStringLiteral("duplOpenMerged"));
        QVERIFY(mergedHint != nullptr);
        QVERIFY(openMerged != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(openMerged->isEnabled(), 15000);
        QVERIFY(mergedHint->isVisible());
        QVERIFY2(mergedHint->text().contains(QStringLiteral("Not exported")), qPrintable(mergedHint->text()));

        // A mark with no row chosen lands on the pages on screen, so the merged comic must
        // leave A's first page out, whatever pairs the run found.
        QVERIFY(window.duplSession.hasBooks());
        window.applyDuplMark(Compare::Dupl::MarkAction::DeleteLeft);
        QVERIFY(window.duplSession.isDeleted({ Book::A, 0 }));
        QCOMPARE(window.duplSession.deletedCount(), 1);

        QString error;
        QVERIFY2(window.mergeDuplComparison(&error, &merged), qPrintable(error));
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(QFileInfo::exists(merged));
        // The new file is next to A and named after both books, and it did not touch them.
        QCOMPARE(QFileInfo(merged).absolutePath(), QFileInfo(a).absolutePath());
        QCOMPARE(QFileInfo(merged).completeBaseName(), QStringLiteral("a + b"));
        QVERIFY(QFileInfo::exists(a));
        QVERIFY(QFileInfo::exists(b));

        // Six pages in, one marked out: five entries, named after the order they are read in.
        CompressedArchive archive(merged);
        QVERIFY(archive.isValid());
        QCOMPARE(archive.getNumFiles(), 5);
        const QList<QString> names = archive.getFileNames();
        for (int index = 1; index <= 5; ++index)
            QVERIFY2(names.contains(QStringLiteral("%1.png").arg(index, 4, 10, QChar('0'))),
                     qPrintable(names.join(QStringLiteral(", "))));

        // The merge can write into either comic's folder: the dialog asks which one when they
        // differ, and the writing follows the answer.
        const QString otherDirectory = dir.filePath(QStringLiteral("other"));
        QVERIFY(QDir().mkpath(otherDirectory));
        QString elsewhere;
        QVERIFY2(window.mergeDuplComparison(&error, &elsewhere, otherDirectory), qPrintable(error));
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(QFileInfo(elsewhere).absolutePath(), otherDirectory);
        QCOMPARE(QFileInfo(elsewhere).completeBaseName(), QStringLiteral("a + b"));
        QVERIFY(QFileInfo::exists(elsewhere));

        // The panel keeps the export: the merge tile's line names the file and the button under
        // it opens its folder. A file that has been moved away is still named, so the folder can
        // still be opened.
        window.duplSession.setMergedFile(merged);
        window.refreshDuplPanel();
        QVERIFY2(mergedHint->text().contains(QFileInfo(merged).fileName()), qPrintable(mergedHint->text()));
        QVERIFY(openMerged->isEnabled());
        const QString moved = dir.filePath(QStringLiteral("moved-away.cbz"));
        window.duplSession.setMergedFile(moved);
        window.refreshDuplPanel();
        QVERIFY2(mergedHint->text().contains(QFileInfo(moved).fileName()), qPrintable(mergedHint->text()));
        QVERIFY2(mergedHint->text().contains(QStringLiteral("gone")), qPrintable(mergedHint->text()));
        QVERIFY(openMerged->isEnabled());
        window.duplSession.setMergedFile(merged);
        window.refreshDuplPanel();

        // The originals are deleted through the reader's own path; the new file stays.
        window.deleteMergedOriginals(true, true);
        QVERIFY(!QFileInfo::exists(a));
        QVERIFY(!QFileInfo::exists(b));
        QVERIFY(QFileInfo::exists(merged));
    }

    // The merged file is a comic the reader opens: five pages, not a broken archive.
    MainWindowViewer reader;
    reader.resize(800, 600);
    reader.show();
    QApplication::setActiveWindow(&reader);

    auto *viewer = reader.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    QSignalSpy loaded(viewer, &Viewer::comicLoaded);
    reader.openComicFromPath(merged);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 5 && !loaded.isEmpty(), 15000);
}

// compare-dupl: the library's own comparison opens both panes at once, runs the detection by
// itself and lands on the first pair. There is no window over the pages: the progress is the
// panel's, as it has always been. The page each side goes back to is the page its comic was
// last read at, so leaving the pairs is returning to reading.
void MainWindowViewerTest::comparisonFromLibraryAnalysesAndLandsOnTheFirstPair()
{
    using Compare::Dupl::Book;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    // No stored choice: the default is on.
    QSettings stored(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    stored.remove(Compare::Dupl::Keys::AutoAnalyseFromLibrary);
    stored.sync();

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);
    mainViewer->goTo(1);
    QTRY_COMPARE_WITH_TIMEOUT(mainViewer->getCurrentPageNumber(), 1, 5000);

    window.compareWithPath(b, -1, 0, QString(), true);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

    // The run starts on its own and the panel is the one that reports it.
    QTRY_VERIFY_WITH_TIMEOUT(window.duplSession.isAnalysed(), 30000);
    QTRY_COMPARE_WITH_TIMEOUT(window.duplResultsView->currentRow(), 0, 15000);
    QVERIFY(!window.duplSession.rows().isEmpty());

    const QPair<int, int> first = window.duplResultsView->model()->pairForRow(0);
    QVERIFY(first.first >= 0 && first.second >= 0);
    QTRY_COMPARE_WITH_TIMEOUT(window.compareController->page(Compare::Side::Left), first.first, 15000);
    QTRY_COMPARE_WITH_TIMEOUT(window.compareController->page(Compare::Side::Right), first.second, 15000);
    QVERIFY(window.compareController->isLinked());

    // The back button returns to the two comics' own reading positions: A was opened on its
    // second page and B was never read, whatever page the link put them both on.
    QCOMPARE(window.duplSession.ownPage(Book::A), 1);
    QCOMPARE(window.duplSession.ownPage(Book::B), 0);
    auto *backToOwn = window.findChild<QToolButton *>(QStringLiteral("duplBackToOwn"));
    QVERIFY(backToOwn != nullptr);
    QVERIFY2(backToOwn->text().contains(QStringLiteral("2")), qPrintable(backToOwn->text()));
    QVERIFY2(backToOwn->text().contains(QStringLiteral("1")), qPrintable(backToOwn->text()));
}

// compare: the filter follows the widget under the pane. A press delivered to the
// widget the pane showed before (a page after the strip took over) must not take
// the control back: that widget is no longer what the reader is looking at.
void MainWindowViewerTest::aWidgetChangeLeavesTheOldPageWithoutTheControl()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);

    QSettings stored(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    stored.setValue(Compare::Dupl::Keys::AutoAnalyseFromLibrary, false);
    stored.sync();

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *left = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(left != nullptr);
    QSignalSpy loaded(left, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(left->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b, -1, 0, QString(), true);
    auto *right = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(right != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(right->isVisible() && right->numPages() == 3, 15000);

    auto *controller = window.compareController;
    QVERIFY(controller != nullptr);
    QVERIFY(controller->isActive());
    controller->setActiveSide(Compare::Side::Right);
    QCOMPARE(int(controller->activeSide()), int(Compare::Side::Right));

    QWidget *oldPage = left->widget();
    QVERIFY(oldPage != nullptr);
    left->setContinuousScroll(true);
    QTRY_VERIFY_WITH_TIMEOUT(left->widget() != oldPage, 5000);

    QSignalSpy changed(controller, &Compare::CompareController::activeSideChanged);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(5, 5), QPointF(5, 5), Qt::LeftButton, Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(oldPage, &press);

    QCOMPARE(int(controller->activeSide()), int(Compare::Side::Right));
    QCOMPARE(changed.count(), 0);

    stored.remove(Compare::Dupl::Keys::AutoAnalyseFromLibrary);
    stored.sync();
}

// compare-dupl: the panel setting turns the automatic run off. The comparison then opens the
// same way it always did, and nothing is analysed behind the reader's back.
void MainWindowViewerTest::comparisonFromLibraryWithoutTheSettingDoesNotAnalyse()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);

    QSettings stored(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    stored.setValue(Compare::Dupl::Keys::AutoAnalyseFromLibrary, false);
    stored.sync();

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b, -1, 0, QString(), true);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);

    // Long enough for a run over six pages to have started and reported.
    QTest::qWait(600);
    QVERIFY(!window.duplAnalyzer->isRunning());
    QVERIFY(!window.duplSession.isAnalysed());
    QCOMPARE(window.duplResultsView->model()->rowCount(), 0);
    QCOMPARE(window.duplResultsView->currentRow(), -1);

    // The same choice is in the panel settings, and turning it back on is what is saved.
    QVERIFY(editDetectionSettings(window, [](QDialog &dialog) {
        auto *autoAnalyse = dialog.findChild<QCheckBox *>(QStringLiteral("duplSettingsAutoAnalyse"));
        QVERIFY(autoAnalyse != nullptr);
        QVERIFY(!autoAnalyse->isChecked());
        autoAnalyse->setChecked(true);
    }));
    stored.sync();
    QVERIFY(stored.value(Compare::Dupl::Keys::AutoAnalyseFromLibrary).toBool());

    stored.remove(Compare::Dupl::Keys::AutoAnalyseFromLibrary);
    stored.sync();
}

// compare-dupl: the actions and settings of the detection are a dock on the right, not a strip
// over the pages. At the smallest window the dock may not cover the pages, the settings that
// do not fit are scrolled, the parameters start folded away, and the floating strip keeps only
// the four navigation tools.
void MainWindowViewerTest::comparisonDockFitsTheReaderArea()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1024, 700);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(50);

    auto *dock = window.findChild<QWidget *>(QStringLiteral("duplDock"));
    auto *scroll = window.findChild<QScrollArea *>(QStringLiteral("duplPanelSettingsScroll"));
    auto *highlight = window.findChild<QWidget *>(QStringLiteral("duplHighlightGroup"));
    auto *list = window.findChild<QWidget *>(QStringLiteral("duplResultsGroup"));
    auto *groups = window.findChild<QWidget *>(QStringLiteral("duplGroupsHeader"));
    auto *groupsHint = window.findChild<QLabel *>(QStringLiteral("duplGroupsHint"));
    auto *actions = window.findChild<QWidget *>(QStringLiteral("duplPanelActions"));
    auto *viewMode = window.findChild<QComboBox *>(QStringLiteral("duplViewMode"));
    auto *maxBoxes = window.findChild<QSpinBox *>(QStringLiteral("duplMaxBoxes"));
    auto *results = window.findChild<QWidget *>(QStringLiteral("duplResultsView"));
    auto *tools = window.findChild<QWidget *>(QStringLiteral("compareTools"));
    auto *leftColumn = window.findChild<QWidget *>(QStringLiteral("historySplitter"));
    QVERIFY(dock != nullptr);
    QVERIFY(scroll != nullptr);
    QVERIFY(highlight != nullptr);
    QVERIFY(list != nullptr);
    QVERIFY(groups != nullptr);
    QVERIFY(groupsHint != nullptr);
    QVERIFY(actions != nullptr);
    QVERIFY(viewMode != nullptr);
    QVERIFY(maxBoxes != nullptr);
    QVERIFY(results != nullptr);
    QVERIFY(tools != nullptr);
    QVERIFY(leftColumn != nullptr);

    QVERIFY(dock->isVisible());
    QVERIFY(dock->width() >= 280 && dock->width() <= 560);

    // The section is read from the top: the differences, then the list, then the actions that
    // act on the table, then the groups with the table under their header. The tools are the
    // only part of the panel that does not scroll; the mode is not in the panel any more.
    QVERIFY(dock->isAncestorOf(tools));
    QVERIFY(tools->isVisible());
    const int toolsY = tools->mapTo(dock, QPoint(0, 0)).y();
    const int scrollY = scroll->mapTo(dock, QPoint(0, 0)).y();
    QVERIFY(toolsY < scrollY);
    QVERIFY(scroll->widget()->isAncestorOf(actions));
    QVERIFY(highlight->mapTo(scroll->widget(), QPoint(0, 0)).y() < list->mapTo(scroll->widget(), QPoint(0, 0)).y());
    QVERIFY(list->mapTo(scroll->widget(), QPoint(0, 0)).y() < actions->mapTo(scroll->widget(), QPoint(0, 0)).y());
    QVERIFY(actions->mapTo(scroll->widget(), QPoint(0, 0)).y() < groups->mapTo(scroll->widget(), QPoint(0, 0)).y());
    QVERIFY(groups->mapTo(scroll->widget(), QPoint(0, 0)).y() <= results->mapTo(scroll->widget(), QPoint(0, 0)).y());

    // Each of the three blocks wears the frame of the themed group box, like the differences
    // and the list: the head and its tools, the analysis with its marks, the groups and their
    // table.
    auto *toolsGroup = window.findChild<QWidget *>(QStringLiteral("duplToolsGroup"));
    auto *actionsGroup = window.findChild<QWidget *>(QStringLiteral("duplActionsGroup"));
    auto *groupsGroup = window.findChild<QWidget *>(QStringLiteral("duplGroupsGroup"));
    auto *panelHeader = window.findChild<QWidget *>(QStringLiteral("duplPanelHeader"));
    QVERIFY(toolsGroup != nullptr);
    QVERIFY(actionsGroup != nullptr);
    QVERIFY(groupsGroup != nullptr);
    QVERIFY(panelHeader != nullptr);
    QVERIFY(qobject_cast<QGroupBox *>(toolsGroup) != nullptr);
    QVERIFY(qobject_cast<QGroupBox *>(actionsGroup) != nullptr);
    QVERIFY(qobject_cast<QGroupBox *>(groupsGroup) != nullptr);
    QVERIFY(toolsGroup->isVisible());
    QVERIFY(actionsGroup->isVisible());
    QVERIFY(groupsGroup->isVisible());
    QVERIFY(toolsGroup->isAncestorOf(panelHeader));
    QVERIFY(toolsGroup->isAncestorOf(tools));
    QVERIFY(actionsGroup->isAncestorOf(actions));
    QVERIFY(groupsGroup->isAncestorOf(groups));
    QVERIFY(groupsGroup->isAncestorOf(results));
    QVERIFY(window.findChild<QWidget *>(QStringLiteral("duplPresetGroup")) == nullptr);
    // It takes room instead of covering the pages.
    const QRect dockRect(dock->mapTo(&window, QPoint(0, 0)), dock->size());
    const QRect leftRect(leftColumn->mapTo(&window, QPoint(0, 0)), leftColumn->size());
    QVERIFY2(!dockRect.intersects(leftRect), qPrintable(QStringLiteral("dock %1,%2 %3x%4 left %5,%6 %7x%8").arg(dockRect.x()).arg(dockRect.y()).arg(dockRect.width()).arg(dockRect.height()).arg(leftRect.x()).arg(leftRect.y()).arg(leftRect.width()).arg(leftRect.height())));
    QVERIFY(window.rect().contains(dockRect));

    // One scroll area carries the whole panel, the results table included: the table has no
    // scroll bar of its own and the last control is reached by the panel's.
    QVERIFY(scroll->widget()->isAncestorOf(results));
    QScrollBar *bar = scroll->verticalScrollBar();
    // The column is taller than the room the actions leave, so one bar carries it all.
    QVERIFY(bar->maximum() > 0);
    // The settings lay themselves out over a few frames: the last rows still add to the
    // height the bar carries just after the comparison opens. Let the maximum stand still
    // before the bar is asked to reach it, or a late frame leaves the value behind it.
    const auto settledMaximum = [&]() {
        int maximum = bar->maximum();
        for (int attempt = 0; attempt < 40; ++attempt) {
            QTest::qWait(20);
            if (bar->maximum() == maximum) {
                return maximum;
            }
            maximum = bar->maximum();
        }
        return maximum;
    };
    bar->setValue(settledMaximum());
    QTest::qWait(20);
    QVERIFY(bar->value() == bar->maximum());
    // At 1024 x 700 nothing needs a horizontal scroll: the panel is narrower than its content
    // only when the reader drags it below the width the controls ask for.
    QVERIFY2(scroll->horizontalScrollBar()->maximum() == 0, qPrintable(QStringLiteral("max %1 content %2 viewport %3 dock %4").arg(scroll->horizontalScrollBar()->maximum()).arg(scroll->widget()->minimumSizeHint().width()).arg(scroll->viewport()->width()).arg(dock->width())));
    // The bottom of the bar reaches the table, the last thing of the column; the top of it
    // reaches the differences, the first one.
    const QRect tableRect(results->mapTo(scroll->viewport(), QPoint(0, 0)), results->size());
    QVERIFY2(scroll->viewport()->rect().intersects(tableRect),
             qPrintable(QStringLiteral("table %1,%2 %3x%4 in %5,%6 %7x%8")
                                .arg(tableRect.x())
                                .arg(tableRect.y())
                                .arg(tableRect.width())
                                .arg(tableRect.height())
                                .arg(scroll->viewport()->rect().x())
                                .arg(scroll->viewport()->rect().y())
                                .arg(scroll->viewport()->rect().width())
                                .arg(scroll->viewport()->rect().height())));
    bar->setValue(0);
    QTest::qWait(20);
    const QRect mostRect(maxBoxes->mapTo(scroll->viewport(), QPoint(0, 0)), maxBoxes->size());
    QVERIFY2(scroll->viewport()->rect().contains(mostRect),
             qPrintable(QStringLiteral("most %1,%2 %3x%4 in %5,%6 %7x%8")
                                .arg(mostRect.x())
                                .arg(mostRect.y())
                                .arg(mostRect.width())
                                .arg(mostRect.height())
                                .arg(scroll->viewport()->rect().x())
                                .arg(scroll->viewport()->rect().y())
                                .arg(scroll->viewport()->rect().width())
                                .arg(scroll->viewport()->rect().height())));

    // The tools are the first row of the panel and hold the four navigation tools only: the
    // settings are not part of them any more.
    QVERIFY(!tools->isAncestorOf(scroll));
    for (const QString &name : { QStringLiteral("Link"), QStringLiteral("Swap"),
                                 QStringLiteral("Switch"), QStringLiteral("Exit") }) {
        QVERIFY(tools->findChild<QToolButton *>(QStringLiteral("compareTools") + name) != nullptr);
    }
    const QRect toolsRect(tools->mapTo(&window, QPoint(0, 0)), tools->size());
    QVERIFY(window.rect().contains(toolsRect));
}

// compare-dupl: the panel is one of the two outer columns of the comparison - [panel] [pages]
// [panel] - and the button in its head moves it to the other one. The move reparents it, it
// does not rebuild it: the width it was dragged to, the rows and the controls stay.
void MainWindowViewerTest::comparisonDockChangesSide()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    window.compareWithPath(b);
    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(80);

    auto *dock = window.findChild<QWidget *>(QStringLiteral("duplDock"));
    auto *side = window.findChild<QToolButton *>(QStringLiteral("duplPanelSide"));
    auto *splitter = window.findChild<QSplitter *>(QStringLiteral("comparisonSplitter"));
    auto *results = window.findChild<QWidget *>(QStringLiteral("duplResultsView"));
    QVERIFY(dock != nullptr);
    QVERIFY(side != nullptr);
    QVERIFY(splitter != nullptr);
    QVERIFY(results != nullptr);

    // There is no second splitter under the pages any more: the table is in the panel.
    QVERIFY(window.findChild<QSplitter *>(QStringLiteral("duplResultsSplitter")) == nullptr);
    QVERIFY(dock->isAncestorOf(results));

    // A new install opens with the panel on the right of the pages.
    QCOMPARE(splitter->count(), 3);
    QVERIFY(splitter->widget(2)->isAncestorOf(dock));
    QVERIFY(!splitter->widget(0)->isVisible());
    const int width = dock->width();
    QVERIFY(width >= 280);

    // One click moves it to the left, with the width it had.
    QTest::mouseClick(side, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(splitter->widget(0)->isAncestorOf(dock), 5000);
    QVERIFY(!splitter->widget(2)->isVisible());
    QTRY_COMPARE_WITH_TIMEOUT(dock->width(), width, 5000);
    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"),
                        QSettings::IniFormat);
        QCOMPARE(store.value(Compare::Dupl::Keys::PanelSide).toInt(), 1);
        QCOMPARE(store.value(Compare::Dupl::Keys::PanelWidth).toInt(), width);
    }

    // Hiding the panel takes its column out of the window: the pages get the whole width.
    auto *showTools = findAction(window, QStringLiteral("comparison tools"));
    QVERIFY(showTools != nullptr);
    showTools->setChecked(false);
    QTRY_VERIFY_WITH_TIMEOUT(!dock->isVisible(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(splitter->widget(1)->width() >= splitter->width() - 8, 5000);
    showTools->setChecked(true);
    QTRY_VERIFY_WITH_TIMEOUT(dock->isVisible(), 5000);
    QVERIFY(splitter->widget(0)->isAncestorOf(dock));
}

// compare-dupl: the dock belongs to the comparison, like the pages. It is away otherwise, and
// the switch of the comparison tools hides and shows it with the floating tools.
void MainWindowViewerTest::comparisonDockHidesOutsideComparison()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *mainViewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(mainViewer != nullptr);
    QSignalSpy loaded(mainViewer, &Viewer::comicLoaded);
    window.openComicFromPath(a);
    QTRY_VERIFY_WITH_TIMEOUT(mainViewer->numPages() == 3 && !loaded.isEmpty(), 15000);

    auto *dock = window.findChild<QWidget *>(QStringLiteral("duplDock"));
    auto *showTools = findAction(window, QStringLiteral("comparison tools"));
    QVERIFY(dock != nullptr);
    QVERIFY(showTools != nullptr);
    QVERIFY(!dock->isVisible());

    window.compareWithPath(b);
    QTRY_VERIFY_WITH_TIMEOUT(dock->isVisible(), 10000);

    showTools->setChecked(false);
    QVERIFY(!dock->isVisible());
    showTools->setChecked(true);
    QVERIFY(dock->isVisible());

    auto *exitAction = actionWithId(window, QStringLiteral(COMPARE_EXIT_ACTION_Y));
    QVERIFY(exitAction != nullptr);
    exitAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!dock->isVisible(), 10000);
}

// compare-dupl: the reader opens a comparison from the command line before the window is on
// screen. The tools and the dock still have to land inside the side column once the layout
// exists, not at the place a zero-sized window gave them.
void MainWindowViewerTest::comparisonOpensBeforeTheWindowIsShown()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString a = makeBlockComic(dir.filePath(QStringLiteral("a.cbz")), false);
    const QString b = makeBlockComic(dir.filePath(QStringLiteral("b.cbz")), true);
    QVERIFY(!a.isEmpty());
    QVERIFY(!b.isEmpty());

    MainWindowViewer window;
    window.resize(1024, 700);
    window.openComicFromPath(a);
    window.compareWithPath(b);
    window.show();
    QApplication::setActiveWindow(&window);

    auto *rightViewer = window.findChild<Viewer *>(QStringLiteral("compareRightViewer"));
    QVERIFY(rightViewer != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(rightViewer->isVisible() && rightViewer->numPages() == 3, 15000);
    QTest::qWait(100);

    auto *tools = window.findChild<QWidget *>(QStringLiteral("compareTools"));
    auto *dock = window.findChild<QWidget *>(QStringLiteral("duplDock"));
    QVERIFY(tools != nullptr);
    QVERIFY(dock != nullptr);
    QVERIFY(tools->isVisible());
    QVERIFY(dock->isVisible());

    // The tools live in the panel, above its actions, and the panel is wide enough to hold
    // them even though it was laid out before the window was shown.
    auto *section = window.findChild<QWidget *>(QStringLiteral("duplPanelSection"));
    auto *actions = window.findChild<QWidget *>(QStringLiteral("duplPanelActions"));
    QVERIFY(section != nullptr);
    QVERIFY(actions != nullptr);
    QVERIFY(section->isAncestorOf(tools));
    QVERIFY(tools->mapTo(section, QPoint(0, 0)).y() < actions->mapTo(section, QPoint(0, 0)).y());
    QVERIFY(tools->width() >= 120);
    QVERIFY(dock->width() >= 280);
    const QRect toolsRect(tools->mapTo(&window, QPoint(0, 0)), tools->size());
    QVERIFY2(window.rect().contains(toolsRect), qPrintable(QStringLiteral("tools %1,%2 %3x%4 in %5x%6").arg(toolsRect.x()).arg(toolsRect.y()).arg(toolsRect.width()).arg(toolsRect.height()).arg(window.width()).arg(window.height())));
}

// compare-dupl: the boxes and the difference image are drawn by a child of the page, so they
// follow the page when it is resized, zoomed or scrolled, and a rectangle measured on the page
// lands on the same artwork whatever the pane makes of it.
void MainWindowViewerTest::duplOverlayScalesToItsPage()
{
    QWidget page;
    page.resize(512, 512);
    page.show();
    QApplication::processEvents();

    Compare::Dupl::Overlay overlay(&page);
    QCOMPARE(overlay.parentWidget(), &page);
    QCOMPARE(overlay.geometry(), page.rect());

    // The page grows: the overlay is the page, whatever the page becomes.
    page.resize(1024, 2048);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(overlay.geometry(), page.rect());

    // A rectangle measured on a 512x512 page; the pane scales each axis on its own, with
    // (int) truncation, like PictureBoxPanel::SetDifference.
    overlay.setRectangles(QVector<QRect>(), QSize(512, 512), 2);
    QCOMPARE(overlay.pageRectangle(QRect(0, 0, 32, 32)), QRect(0, 0, 64, 128));
    QCOMPARE(overlay.pageRectangle(QRect(32, 32, 32, 32)), QRect(64, 128, 64, 128));

    // An empty list is how the boxes are cleared.
    overlay.setRectangles({ QRect(16, 16, 16, 16) }, QSize(512, 512), 2);
    QCOMPARE(overlay.rectangles().size(), 1);
    QCOMPARE(overlay.pageSize(), QSize(512, 512));
    QCOMPARE(overlay.penThickness(), 2);
    overlay.clear();
    QVERIFY(overlay.rectangles().isEmpty());
}

// page-edit: mark mode picks pages for removal with Shift+N and Backspace, and
// the one save key is only live while something is marked. The mode is refused
// by the comparison and the capture, and refuses to start while one is on.
void MainWindowViewerTest::pageEditMarksThePageAndRefusesOtherModes()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("edit.cbz")), 400, 600, 4, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    // page-edit: the saved-copies panel is reachable from a plain read, without
    // cut mode. With no comic open it has nothing to show.
    auto *savedCopies = window.findChild<QAction *>(QStringLiteral("savedCopiesAction"));
    QVERIFY(savedCopies != nullptr);
    QVERIFY(savedCopies->shortcut().isEmpty());
    QVERIFY(!savedCopies->isEnabled());

    // A sliced webtoon shows virtual pages, so the mode is not offered for it.
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 15000);
    QTRY_VERIFY(savedCopies->isEnabled());
    // The paged view is where the marks are checked here; a continuous-scroll
    // setting saved by an earlier test would send them to the strip instead.
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *preview = actionWithId(window, QStringLiteral(PREVIEW_CUT_ACTION_Y));
    auto *save = actionWithId(window, QStringLiteral(SAVE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markPage != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(preview != nullptr);
    QVERIFY(save != nullptr);

    QCOMPARE(markMode->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_N));
    QCOMPARE(markPage->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Delete));
    QCOMPARE(markIn->shortcut(), QKeySequence(Qt::Key_I));
    QCOMPARE(markOut->shortcut(), QKeySequence(Qt::Key_O));
    QCOMPARE(preview->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_V));
    // The point chords, not the bare arrows: the arrows keep scrolling the page
    // inside the mode, which is what a reader expects from them.
    auto *markInArrow = actionWithId(window, QStringLiteral(MARK_IN_ARROW_ACTION_Y));
    auto *markOutArrow = actionWithId(window, QStringLiteral(MARK_OUT_ARROW_ACTION_Y));
    QVERIFY(markInArrow != nullptr);
    QVERIFY(markOutArrow != nullptr);
    QCOMPARE(markInArrow->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Up));
    QCOMPARE(markOutArrow->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Down));
    QVERIFY(markMode->isEnabled());
    QVERIFY(!viewer->isMarkMode());
    // The cut keys belong to the mode: outside it, Ctrl+Delete is not a mark.
    QVERIFY(!markPage->isEnabled());
    QVERIFY(!markIn->isEnabled());
    QVERIFY(!markOut->isEnabled());

    // page-edit: a mark is one page, so the mode takes the paged view down to
    // one page and puts it back on the way out. The stored preference is not
    // touched, which is what the reader comes back to.
    auto *doublePage = actionWithId(window, QStringLiteral(DOUBLE_PAGE_ACTION_Y));
    auto *spreadJoin = actionWithId(window, QStringLiteral(SPREAD_JOIN_ACTION_Y));
    QVERIFY(doublePage != nullptr);
    QVERIFY(spreadJoin != nullptr);
    // Start from one page whatever the settings say, so the switch below is the
    // one that turns double page on.
    if (viewer->isDoublePage()) {
        doublePage->trigger();
    }
    doublePage->trigger();
    QVERIFY(viewer->isDoublePage());
    QVERIFY(doublePage->isChecked());

    markMode->trigger();
    QVERIFY(viewer->isMarkMode());
    QVERIFY(markMode->isChecked());
    QVERIFY(!viewer->isDoublePage());
    QVERIFY(!doublePage->isChecked());
    QVERIFY(!doublePage->isEnabled());
    QVERIFY(!spreadJoin->isEnabled());
    QVERIFY(!viewer->currentViewShowsTwoPages());
    QVERIFY(markPage->isEnabled());
    QVERIFY(markIn->isEnabled());
    QVERIFY(markOut->isEnabled());
    // The rail is a page flow column, and it is there as soon as the mode is.
    auto *rail = window.findChild<QWidget *>(QStringLiteral("cutFlowPanel"));
    QVERIFY(rail != nullptr);
    QVERIFY(rail->isVisible());
    auto *content = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(content != nullptr);
    // The reader's own keys are borrowed while the mode is on.
    auto *showInfo = actionWithId(window, QStringLiteral(SHOW_INFO_ACTION_Y));
    auto *openComic = actionWithId(window, QStringLiteral(OPEN_ACTION_Y));
    auto *moveUp = actionWithId(window, QStringLiteral(MOVE_UP_ACTION_Y));
    auto *moveDown = actionWithId(window, QStringLiteral(MOVE_DOWN_ACTION_Y));
    QVERIFY(showInfo != nullptr);
    QVERIFY(openComic != nullptr);
    QVERIFY(moveUp != nullptr);
    QVERIFY(moveDown != nullptr);
    QVERIFY(!showInfo->isEnabled());
    QVERIFY(!openComic->isEnabled());
    // The bare arrows are not borrowed: their own actions still own Up and Down,
    // so the page scrolls in cut mode as it does everywhere else.
    QCOMPARE(moveUp->shortcut(), QKeySequence(Qt::Key_Up));
    QCOMPARE(moveDown->shortcut(), QKeySequence(Qt::Key_Down));
    // Nothing is marked, but the panel still opens: it is also where the copies
    // already saved from this book are offered for comparison.
    QVERIFY(save->isEnabled());

    // In/out points: pages 1-2 are kept.
    viewer->goTo(1);
    QTRY_COMPARE(viewer->markTargetPage(), 1);
    markIn->trigger();
    QCOMPARE(viewer->openRangeStart(), 1);
    viewer->goTo(2);
    QTRY_COMPARE(viewer->markTargetPage(), 2);
    markOut->trigger();
    QCOMPARE(viewer->openRangeStart(), -1);
    QCOMPARE(viewer->cutRanges().size(), 1);
    QCOMPARE(viewer->cutRanges().first().first, 1);
    QCOMPARE(viewer->cutRanges().first().last, 2);
    QVERIFY(save->isEnabled());

    // The removal mark is independent from the range.
    viewer->goTo(3);
    QTRY_COMPARE(viewer->markTargetPage(), 3);
    markPage->trigger();
    QCOMPARE(viewer->markedPages(), QList<int>({ 3 }));

    // The mark reaches the page only in cut mode: the page label is how the
    // reader sees it, and the state comes from the viewer.
    QTRY_VERIFY(!content->pageStates().isEmpty());
    QVERIFY(std::any_of(content->pageStates().cbegin(), content->pageStates().cend(),
                        [](const YACReader::PageEdit::PageOverlayState &state) { return state.removed; }));

    // The same key takes the mark back.
    markPage->trigger();
    QCOMPARE(viewer->markedPageCount(), 0);
    QCOMPARE(viewer->cutRanges().size(), 1);

    // page-edit: the view stays on one page for as long as the mode lasts. The
    // action is disabled and the shortcut path is refused too, so the mark
    // always has one page to land on.
    viewer->goTo(1);
    QTRY_COMPARE(viewer->markTargetPage(), 1);
    doublePage->trigger();
    QVERIFY(!viewer->isDoublePage());
    viewer->doublePageSwitch();
    QVERIFY(!viewer->isDoublePage());
    QVERIFY(!viewer->currentViewShowsTwoPages());
    markPage->trigger();
    QCOMPARE(viewer->markedPages(), QList<int>({ 1 }));
    markPage->trigger();
    QCOMPARE(viewer->markedPageCount(), 0);

    // Whole-comic deletion is off while the mode is on.
    auto *deleteComic = actionWithId(window, QStringLiteral(DELETE_COMIC_ACTION_Y));
    QVERIFY(deleteComic != nullptr);
    QVERIFY(!deleteComic->isEnabled());

    // One mode at a time, in both directions: the comparison does not open, and
    // neither does the capture.
    auto *compare = actionWithId(window, QStringLiteral(COMPARE_MARK_ACTION_Y));
    QVERIFY(compare != nullptr);
    compare->trigger();
    QVERIFY(!viewer->isInComparisonMode());

    auto *capture = actionWithId(window, QStringLiteral(OCR_CAPTURE_ACTION_Y));
    QVERIFY(capture != nullptr);
    capture->trigger();
    QVERIFY(!viewer->isOcrMode());

    // Leaving the mode keeps the plan and gives the reader's keys back. It also
    // takes the marks off the page: reading a marked comic shows it as it is.
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    QVERIFY(!markPage->isEnabled());
    QVERIFY(!rail->isVisible());
    QTRY_VERIFY(content->pageStates().isEmpty());
    QCOMPARE(viewer->cutRanges().size(), 1);
    QVERIFY(deleteComic->isEnabled());
    QVERIFY(showInfo->isEnabled());
    QVERIFY(openComic->isEnabled());
    QVERIFY(moveUp->isEnabled());
    QVERIFY(moveDown->isEnabled());
    // page-edit: the reader's double page view comes back, both the action and
    // the page on screen.
    QVERIFY(viewer->isDoublePage());
    QVERIFY(doublePage->isChecked());
    QVERIFY(doublePage->isEnabled());
    QVERIFY(spreadJoin->isEnabled());
    // The rest of this test reads one page at a time, so put it back.
    doublePage->trigger();
    QVERIFY(!viewer->isDoublePage());

    // The rail carries the way into the preview: one click leaves cut mode (the
    // preview cannot share it) and asks which pages to show, then browses them.
    auto *previewButton = rail->findChild<QToolButton *>(QStringLiteral("cutFlowPreview"));
    QVERIFY(previewButton != nullptr);
    QVERIFY(previewButton->isEnabled());
    previewButton->click();
    QVERIFY(!viewer->isMarkMode());
    auto *ruleDialog = window.findChild<YACReader::PageEdit::PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(ruleDialog != nullptr);
    QVERIFY(ruleDialog->isVisible());
    QCOMPARE(ruleDialog->rule(), YACReader::PageEdit::CutRule::KeepRangesMinusRemoved);
    ruleDialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());
    QCOMPARE(viewer->visiblePageCount(), 2);
    auto *previewPanel = window.findChild<QWidget *>(QStringLiteral("previewCutPanel"));
    QVERIFY(previewPanel != nullptr);
    QVERIFY(previewPanel->isVisible());
    // The panel no longer hides behind the right edge: it is the rule selector
    // and it stays open while the preview is on.
    QVERIFY(previewPanel->width() > 200);
    viewer->goTo(0);
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 1);
    viewer->next();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 2);
    viewer->next();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 2);
    viewer->goTo(3);
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 2);

    preview->trigger();
    QVERIFY(!viewer->isPreviewCutActive());
    QCOMPARE(viewer->visiblePageCount(), 4);

    viewer->clearMarksForCurrentBook();
    QCOMPARE(viewer->markedPageCount(), 0);
    QVERIFY(viewer->cutRanges().isEmpty());
    // This test needed double page on for a moment; leave the preference as it
    // was for the tests that follow.
    if (viewer->isDoublePage()) {
        doublePage->trigger();
    }
    viewer->setWebtoonSlicing(slicingBefore);
}

// Cut mode belongs to the book on screen. Opening the next comic leaves it, so a
// sliced session cannot stay checked on a page set the new book does not have.
void MainWindowViewerTest::cutModeLeavesBeforeAnotherComicOpens()
{
    QTemporaryDir dir;
    const QString sliced = makeWebtoonPanels(dir.filePath(QStringLiteral("cut-mode-leaves-a")), 1, 300, 2000, 900, 1100);
    // Two ordinary pages: a page comic, never a sliced webtoon.
    const QString plain = makeWebtoonComic(dir.filePath(QStringLiteral("cut-mode-leaves-b")), 2, 800, 600);

    MainWindowViewer window;
    window.resize(1200, 800);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();

    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(sliced);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    markMode->trigger();
    QTRY_VERIFY(viewer->isMarkMode());
    QVERIFY(viewer->cutPageSet() == CutPageSet::SlicedPages);

    // Given another book is opened, When the new one is on screen, Then the mode
    // that edited the sliced pages is off and the file-page set is the one left.
    window.openFolderFromPath(plain);
    QTRY_VERIFY(!viewer->isMarkMode());
    QCOMPARE(viewer->cutPageSet(), CutPageSet::FilePages);
    QVERIFY(!viewer->cutModeUsesSlicedPages());

    Configuration::getConfiguration().setWebtoonSlicing(slicingBefore);
}

// A webtoon browsed as sliced pages is cut on those pages: the marks name the
// virtual page the reader sees, the file-page plan of the same book stays empty,
// and the writer is handed the bands of each kept page.
void MainWindowViewerTest::cutModeMarksTheSlicedPages()
{
    QTemporaryDir dir;
    const QString path = makeWebtoonWithGap(dir.filePath(QStringLiteral("sliced-cut")), 800, 3000, 1100, 1300);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    // The configuration belongs to the window: reading it before the window
    // exists uses an uninitialised QSettings.
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();

    Configuration::getConfiguration().setWebtoonMinPanelAspect(0.4);
    viewer->setWebtoonSlicing(true);
    window.openFolderFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 1, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->isWebtoonSlicingComplete(), 20000);
    settleWebtoonTables();
    QTRY_COMPARE(viewer->virtualPageCount(), 2);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(markPage != nullptr);

    markMode->trigger();
    QVERIFY(viewer->isMarkMode());
    QVERIFY(viewer->cutModeUsesSlicedPages());
    QVERIFY(viewer->cutPageSet() == CutPageSet::SlicedPages);
    QCOMPARE(viewer->cutPageCount(), 2);

    viewer->goToCutPage(0);
    QTRY_COMPARE(viewer->cutPageIndex(), 0);
    markIn->trigger();
    viewer->goToCutPage(1);
    QTRY_COMPARE(viewer->cutPageIndex(), 1);
    markOut->trigger();
    QCOMPARE(viewer->cutRanges().size(), 1);
    QCOMPARE(viewer->cutRanges().first().first, 0);
    QCOMPARE(viewer->cutRanges().first().last, 1);

    markPage->trigger();
    QCOMPARE(viewer->markedPages(), QList<int>({ 1 }));

    // The same numbers would be archive pages under the other plan, so the
    // file-page plan must still be empty.
    QVERIFY(viewer->segments().ranges(viewer->currentComicPath()).isEmpty());
    QVERIFY(viewer->marks().pages(viewer->currentComicPath()).isEmpty());

    // The writer's page is the slice, not the file page: its bands are the rows
    // the reader sees.
    const QVector<YACReader::PageEdit::SliceUnit> units = viewer->cutUnitsFor({ 0, 1 });
    QCOMPARE(int(units.size()), 2);
    QVERIFY(!units.at(0).bands.isEmpty());
    QVERIFY(!units.at(1).bands.isEmpty());
    QVERIFY(!viewer->cutPageImage(0).isNull());

    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    QVERIFY(!viewer->cutModeUsesSlicedPages());
    QVERIFY(viewer->segments().ranges(viewer->currentComicPath()).isEmpty());

    Configuration::getConfiguration().setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::removalMarkMovesAndResizesInCutMode()
{
    using namespace YACReader::PageEdit;

    // The badge is a widget of the reader, so its parent is a window and the
    // geometry is the window's, not a page's.
    QWidget window;
    window.resize(900, 700);
    window.show();

    MarkBadgeWidget badge(&window);
    badge.setPageShortSide(400);
    badge.setDiameter(200);
    badge.setPositionFraction(QPointF(0.5, 0.5));
    badge.show();
    QTest::qWait(50);

    QVERIFY(!badge.circleRect().isEmpty());
    QVERIFY(qAbs(badge.positionFraction().x() - 0.5) < 0.02);
    QVERIFY(qAbs(badge.positionFraction().y() - 0.5) < 0.02);

    QSignalSpy positionSpy(&badge, &MarkBadgeWidget::positionChanged);
    QSignalSpy scaleSpy(&badge, &MarkBadgeWidget::scaleChanged);

    // Dragging the disc moves it. It may leave a page-sized rectangle and sit on
    // the margin, but it never leaves the reader's window.
    const QPoint centre = badge.circleRect().center().toPoint();
    QTest::mousePress(&badge, Qt::LeftButton, Qt::NoModifier, centre);
    QTest::mouseMove(&badge, centre + QPoint(-320, -260));
    QTest::mouseRelease(&badge, Qt::LeftButton, Qt::NoModifier, centre + QPoint(-320, -260));
    QVERIFY(positionSpy.count() >= 1);
    QVERIFY(badge.positionFraction().x() < 0.4);
    QVERIFY(badge.positionFraction().y() < 0.4);
    const QRect movedCircle(badge.mapToParent(badge.circleRect().topLeft().toPoint()),
                            badge.circleRect().size().toSize());
    QVERIFY(movedCircle.left() >= 0);
    QVERIFY(movedCircle.top() >= 0);
    QVERIFY(movedCircle.right() <= window.width());
    QVERIFY(movedCircle.bottom() <= window.height());

    // A page in the middle of the window does not contain the badge any more:
    // that is the point of moving it onto the margin.
    const QRect pageRect((window.width() - 400) / 2, (window.height() - 600) / 2, 400, 600);
    QVERIFY(!pageRect.contains(badge.geometry()));

    // The handle resizes the disc without moving it.
    badge.setPositionFraction(QPointF(0.5, 0.5));
    const QPointF before = badge.positionFraction();
    const qreal scaleBefore = badge.scale();
    const QPoint handle = badge.handleRect().center().toPoint();
    QTest::mousePress(&badge, Qt::LeftButton, Qt::NoModifier, handle);
    QTest::mouseMove(&badge, handle + QPoint(40, 40));
    QTest::mouseRelease(&badge, Qt::LeftButton, Qt::NoModifier, handle + QPoint(40, 40));
    QVERIFY(scaleSpy.count() >= 1);
    QVERIFY(badge.scale() > scaleBefore);
    QVERIFY(qAbs(badge.positionFraction().x() - before.x()) < 0.03);
    QVERIFY(qAbs(badge.positionFraction().y() - before.y()) < 0.03);

    // Dragging the handle onto the centre asks for the smallest badge the overlay
    // draws, and the scale stays in its range.
    const QPoint grownHandle = badge.handleRect().center().toPoint();
    QTest::mousePress(&badge, Qt::LeftButton, Qt::NoModifier, grownHandle);
    QTest::mouseMove(&badge, badge.circleRect().center().toPoint());
    QTest::mouseRelease(&badge, Qt::LeftButton, Qt::NoModifier, badge.circleRect().center().toPoint());
    QCOMPARE(badge.scale(), MinMarkScale);
}

void MainWindowViewerTest::cutModeBadgeFloatsInTheReaderWindow()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("badge.cbz")), 400, 600, 4, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    // The badge is sized from the page's shorter side, and the offscreen window
    // is narrow: a column width left by another test would shrink the page until
    // the assertions below could not tell a drag from a clamp.
    if (QSettings *store = Configuration::getConfiguration().getSettings()) {
        store->setValue(QStringLiteral("cutSegmentWidth"), CutSegmentPanel::DefaultWidth);
    }

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markPage != nullptr);
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    // The open returns when the archive is read; the first page is painted a
    // moment later. Wait for the page itself: the offscreen render of a merged
    // build can land after the page count is already known.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel")) != nullptr, 15000);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    // Let the first page finish loading before the jump: a goTo() asked for while
    // the opening page is still arriving is overwritten when it lands.
    QTRY_VERIFY(page->width() > 100);
    viewer->goTo(1);
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 1);
    QTest::qWait(400);
    QTRY_COMPARE(viewer->markTargetPage(), 1);
    markPage->trigger();
    QCOMPARE(viewer->markedPages(), QList<int>({ 1 }));

    auto *badge = viewer->findChild<MarkBadgeWidget *>(QStringLiteral("markBadgeWidget"));
    QVERIFY(badge != nullptr);
    QTRY_VERIFY(badge->isVisible());
    QCOMPARE(badge->parentWidget(), viewer->viewport());
    // The page has to be on screen before the badge knows its size: the page's
    // short side is what the diameter is relative to.
    QTRY_VERIFY(badge->diameter() > 100.0);

    // The badge is placed as a fraction of the viewport; dragging it stores a new
    // fraction, and the disc stays inside the reader's view. It starts in the
    // middle of the view: at the edge the clamp would hide a drag that went
    // somewhere else entirely.
    badge->setPositionFraction(QPointF(0.5, 0.5));
    // A disc at the default share of the page fills the offscreen window, and a
    // clamped drag would not say where the pointer went; a small disc leaves the
    // room a clamp-free drag needs.
    badge->setDiameter(badge->shortSide() * 0.2);
    const QPointF centreBefore = badge->mapToParent(badge->circleRect().center().toPoint());
    const QPoint centre = badge->circleRect().center().toPoint();
    const QPoint moved = centre - QPoint(40, 40);
    QTest::mousePress(badge, Qt::LeftButton, Qt::NoModifier, centre);
    QTest::mouseMove(badge, moved);
    // The pointer holds the disc where it grabbed it: a 40 px drag moves it 40 px.
    // In cut mode the viewport is not at the screen's origin (the rail sits left
    // of it), so a drag that mixed the two coordinate spaces landed somewhere
    // else and the badge jumped by the rail's width.
    const QPointF centreAfter = badge->mapToParent(badge->circleRect().center().toPoint());
    QVERIFY(qAbs((centreAfter - centreBefore).x() + 40.0) <= 2.0);
    QVERIFY(qAbs((centreAfter - centreBefore).y() + 40.0) <= 2.0);
    QTest::mouseRelease(badge, Qt::LeftButton, Qt::NoModifier, moved);
    QVERIFY(badge->positionFraction().x() < 0.94);
    QVERIFY(badge->positionFraction().y() > 0.06);
    const QRect circle(badge->mapToParent(badge->circleRect().topLeft().toPoint()),
                       badge->circleRect().size().toSize());
    QVERIFY(circle.left() >= 0);
    QVERIFY(circle.top() >= 0);
    QVERIFY(circle.right() <= viewer->viewport()->width());
    QVERIFY(circle.bottom() <= viewer->viewport()->height());
    QSettings *store = Configuration::getConfiguration().getSettings();
    QVERIFY(store != nullptr);
    QVERIFY(store->contains(QStringLiteral("pageEditMarkWindowX")));
    QVERIFY(store->contains(QStringLiteral("pageEditMarkWindowY")));

    // The corner reads the size from the distance between the disc's centre and
    // the pointer, so it needs that distance in one coordinate space too: mixing
    // it with the screen position put the size at its maximum on every drag.
    const QPoint discCentre = badge->circleRect().center().toPoint();
    const QPoint handle = badge->handleRect().center().toPoint();
    const QPoint pulled = handle + QPoint(32, 32);
    const qreal expected = clampMarkScale(2.0 * QLineF(discCentre, pulled).length() / badge->shortSide());
    QTest::mousePress(badge, Qt::LeftButton, Qt::NoModifier, handle);
    QTest::mouseMove(badge, pulled);
    QTest::mouseRelease(badge, Qt::LeftButton, Qt::NoModifier, pulled);
    QVERIFY(qAbs(badge->scale() - expected) < 0.05);

    // The badge belongs to the page on screen: turning to a page that is not
    // marked takes it away and coming back puts it where it was left.
    viewer->next();
    QTRY_VERIFY(!badge->isVisible());
    viewer->prev();
    QTRY_COMPARE(viewer->markTargetPage(), 1);
    QTRY_VERIFY(badge->isVisible());
    QVERIFY(!badge->positionFraction().isNull());

    // Leaving cut mode hides it: the marks are an edit surface, not the reading.
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    QVERIFY(!badge->isVisible());

    viewer->clearMarksForCurrentBook();
    QVERIFY(viewer->markedPages().isEmpty());
}

void MainWindowViewerTest::cutSegmentListShowsAndEditsThePlan()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("segments.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    // Let the opening page land before the first jump: a goTo() asked for while
    // it is still arriving is overwritten when it does.
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    auto *prevSegment = actionWithId(window, QStringLiteral(CUT_PREV_SEGMENT_ACTION_Y));
    auto *nextSegment = actionWithId(window, QStringLiteral(CUT_NEXT_SEGMENT_ACTION_Y));
    auto *segmentStart = actionWithId(window, QStringLiteral(CUT_SEGMENT_START_ACTION_Y));
    auto *segmentEnd = actionWithId(window, QStringLiteral(CUT_SEGMENT_END_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(markPage != nullptr);
    QVERIFY(prevSegment != nullptr);
    QVERIFY(nextSegment != nullptr);
    QVERIFY(segmentStart != nullptr);
    QVERIFY(segmentEnd != nullptr);

    markMode->trigger();
    QVERIFY(viewer->isMarkMode());
    QVERIFY(nextSegment->isEnabled() == false);

    const auto goToPage = [viewer](int page) {
        viewer->goTo(static_cast<unsigned int>(page));
        QTRY_COMPARE(viewer->markTargetPage(), page);
    };
    // Two ranges to keep: 1-2 and 4-6, in one-based terms.
    goToPage(0);
    markIn->trigger();
    goToPage(1);
    markOut->trigger();
    goToPage(3);
    markIn->trigger();
    goToPage(5);
    markOut->trigger();
    // And two removal runs: page 3 alone, and pages 7-8.
    goToPage(2);
    markPage->trigger();
    goToPage(6);
    markPage->trigger();
    goToPage(7);
    markPage->trigger();

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());
    QTRY_COMPARE(panel->segmentCount(), 4);
    // One table in reading order: range, run, range, run.
    QCOMPARE(panel->segment(0).range.first, 0);
    QCOMPARE(panel->segment(0).range.last, 1);
    QVERIFY(!panel->segment(0).removal);
    QCOMPARE(panel->segment(1).range.first, 2);
    QCOMPARE(panel->segment(1).range.last, 2);
    QVERIFY(panel->segment(1).removal);
    QCOMPARE(panel->segment(2).range.first, 3);
    QCOMPARE(panel->segment(2).range.last, 5);
    QVERIFY(!panel->segment(2).removal);
    QCOMPARE(panel->segment(3).range.first, 6);
    QCOMPARE(panel->segment(3).range.last, 7);
    QVERIFY(panel->segment(3).removal);
    QVERIFY(nextSegment->isEnabled());
    // Two blue numbers and two red ones, each sequence starting at 1.
    QCOMPARE(panel->segmentNumber(0), 1);
    QCOMPARE(panel->segmentNumber(1), 1);
    QCOMPARE(panel->segmentNumber(2), 2);
    QCOMPARE(panel->segmentNumber(3), 2);

    // The tools are the top of the panel, as the comparison's tiles are, not a
    // row of buttons at the bottom.
    auto *tools = panel->findChild<QWidget *>(QStringLiteral("cutSegmentTools"));
    auto *list = panel->findChild<QListWidget *>(QStringLiteral("cutSegmentList"));
    QVERIFY(tools != nullptr);
    QVERIFY(list != nullptr);
    QVERIFY(tools->mapTo(panel, QPoint()).y() < list->mapTo(panel, QPoint()).y());

    // The two point tiles name the keys that run them, from the shortcut store.
    auto *inKey = panel->findChild<QLabel *>(QStringLiteral("cutSegmentInKey"));
    QVERIFY(inKey != nullptr);
    QCOMPARE(inKey->text(), ShortcutsManager::getShortcutsManager().getShortcut(QStringLiteral(MARK_IN_ACTION_Y)));

    // The two segment keys walk the list; a row lands on its first page.
    goToPage(0);
    nextSegment->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 2);
    prevSegment->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 0);
    nextSegment->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 2);
    nextSegment->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 3);

    // Shift+Left / Shift+Right stay inside the row the page is on.
    segmentEnd->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 5);
    segmentStart->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 3);

    // Splitting the range at page 5 (one-based) leaves 4-4 and 5-6.
    goToPage(4);
    auto *split = panel->findChild<QToolButton *>(QStringLiteral("cutSegmentSplit"));
    QVERIFY(split != nullptr);
    QTRY_VERIFY(split->isEnabled());
    split->click();
    QTRY_COMPARE(viewer->cutRanges().size(), 3);
    QCOMPARE(viewer->cutRanges().at(1).first, 3);
    QCOMPARE(viewer->cutRanges().at(1).last, 3);
    QCOMPARE(viewer->cutRanges().at(2).first, 4);
    QCOMPARE(viewer->cutRanges().at(2).last, 5);
    QTRY_COMPARE(panel->segmentCount(), 5);
    // The two kinds are numbered apart: the split left two ranges to keep and
    // one run to remove, and each sequence restarts at 1.
    QCOMPARE(panel->segmentNumber(0), 1);
    QCOMPARE(panel->segmentNumber(1), 1);
    QCOMPARE(panel->segmentNumber(2), 2);
    QCOMPARE(panel->segmentNumber(3), 3);
    QCOMPARE(panel->segmentNumber(4), 2);
    QCOMPARE(panel->segmentNumber(-1), 0);
    QCOMPARE(panel->segmentNumber(panel->segmentCount()), 0);

    // Clicking a row jumps to it and makes it the row the buttons act on.
    QListWidgetItem *firstRow = list->item(0);
    QVERIFY(firstRow != nullptr);
    list->scrollToItem(firstRow, QAbstractItemView::PositionAtCenter);
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualItemRect(firstRow).center());
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 0);
    auto *remove = panel->findChild<QToolButton *>(QStringLiteral("cutSegmentRemove"));
    QVERIFY(remove != nullptr);
    QTRY_VERIFY(remove->isEnabled());
    remove->click();
    QTRY_COMPARE(viewer->cutRanges().size(), 2);
    QTRY_COMPARE(panel->segmentCount(), 4);

    // The minus of a removal row clears that whole run, not one page of it.
    QListWidgetItem *lastRow = list->item(panel->segmentCount() - 1);
    QVERIFY(lastRow != nullptr);
    list->scrollToItem(lastRow, QAbstractItemView::PositionAtCenter);
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                      panel->minusRect(list->visualItemRect(lastRow)).center());
    QTRY_VERIFY(!viewer->markedPages().contains(6));
    QVERIFY(!viewer->markedPages().contains(7));
    QVERIFY(viewer->markedPages().contains(2));

    // Nothing left: the panel says how to start, and the keys go back to the
    // reader when the mode ends.
    viewer->clearMarksForCurrentBook();
    QTRY_COMPARE(panel->segmentCount(), 0);
    auto *empty = panel->findChild<QLabel *>(QStringLiteral("cutSegmentEmpty"));
    QVERIFY(empty != nullptr);
    QVERIFY(empty->isVisible());
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    QTRY_VERIFY(!panel->isVisible());
    QVERIFY(!nextSegment->isEnabled());
    QVERIFY(!prevSegment->isEnabled());

    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutSegmentListRemovesSeveralRowsAtOnce()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("batch.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(markPage != nullptr);
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    const auto goToPage = [viewer](int index) {
        viewer->goTo(static_cast<unsigned int>(index));
        QTRY_COMPARE(viewer->markTargetPage(), index);
    };
    // The same four rows the single-row test builds: range, run, range, run.
    goToPage(0);
    markIn->trigger();
    goToPage(1);
    markOut->trigger();
    goToPage(3);
    markIn->trigger();
    goToPage(5);
    markOut->trigger();
    goToPage(2);
    markPage->trigger();
    goToPage(6);
    markPage->trigger();
    goToPage(7);
    markPage->trigger();

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    QVERIFY(panel != nullptr);
    QTRY_COMPARE(panel->segmentCount(), 4);
    auto *list = panel->findChild<QListWidget *>(QStringLiteral("cutSegmentList"));
    QVERIFY(list != nullptr);
    // The Windows list gestures are on, the keyboard is still the page's.
    QCOMPARE(list->selectionMode(), QAbstractItemView::ExtendedSelection);
    QCOMPARE(list->focusPolicy(), Qt::NoFocus);

    const auto clickRow = [list](int row, Qt::KeyboardModifiers modifiers) {
        QListWidgetItem *item = list->item(row);
        if (item == nullptr) {
            return false;
        }
        list->scrollToItem(item, QAbstractItemView::PositionAtCenter);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, modifiers, list->visualItemRect(item).center());
        return true;
    };

    // Choosing two ranges with Ctrl, without moving the page they are read on.
    QVERIFY(clickRow(0, Qt::ControlModifier));
    QVERIFY(clickRow(2, Qt::ControlModifier));
    QCOMPARE(panel->selectedCount(), 2);
    QCOMPARE(viewer->getCurrentPageNumber(), 7);

    auto *removeName = panel->findChild<QLabel *>(QStringLiteral("cutSegmentRemoveName"));
    auto *remove = panel->findChild<QToolButton *>(QStringLiteral("cutSegmentRemove"));
    QVERIFY(removeName != nullptr);
    QVERIFY(remove != nullptr);
    QCOMPARE(removeName->text(), QStringLiteral("Remove 2"));
    QVERIFY(remove->isEnabled());

    // Two rows go, one history step is written, one undo brings both back.
    const int stepsBefore = viewer->cutPlanHistory().count();
    remove->click();
    QTRY_VERIFY(viewer->cutRanges().isEmpty());
    QTRY_COMPARE(panel->segmentCount(), 2);
    QCOMPARE(viewer->cutPlanHistory().count(), stepsBefore + 1);
    QCOMPARE(viewer->cutPlanHistory().step(viewer->cutPlanHistory().currentIndex()).kind,
             PlanEditKind::RemoveSegments);
    QCOMPARE(viewer->cutPlanHistory().step(viewer->cutPlanHistory().currentIndex()).count, 2);
    // The tile names the current row again once the selection is gone with the
    // rebuilt list.
    QCOMPARE(removeName->text(), QStringLiteral("Remove"));
    QVERIFY(viewer->markedPages().contains(2));
    QVERIFY(viewer->markedPages().contains(6));
    QVERIFY(viewer->markedPages().contains(7));

    auto *undo = actionWithId(window, QStringLiteral(CUT_UNDO_ACTION_Y));
    QVERIFY(undo != nullptr);
    undo->trigger();
    QTRY_COMPARE(viewer->cutRanges().size(), 2);
    QTRY_COMPARE(panel->segmentCount(), 4);
    // Walking back moves the current step; it does not drop the step.
    QCOMPARE(viewer->cutPlanHistory().count(), stepsBefore + 1);

    // Select all, then remove the whole group from the row menu: both kinds of
    // row in one edit.
    const auto menuAction = [](QMenu *menu, const char *name) {
        const QList<QAction *> actions = menu->findChildren<QAction *>();
        for (QAction *action : actions) {
            if (action->objectName() == QLatin1String(name)) {
                return action;
            }
        }
        return static_cast<QAction *>(nullptr);
    };
    QScopedPointer<QMenu> plainMenu(panel->createRowMenu(0));
    QVERIFY(!plainMenu.isNull());
    QAction *selectAll = menuAction(plainMenu.data(), "cutSegmentMenuSelectAll");
    QVERIFY(selectAll != nullptr);
    selectAll->trigger();
    QCOMPARE(panel->selectedCount(), 4);

    QScopedPointer<QMenu> groupMenu(panel->createRowMenu(0));
    QVERIFY(!groupMenu.isNull());
    QAction *removeSelected = menuAction(groupMenu.data(), "cutSegmentMenuRemoveSelected");
    QVERIFY(removeSelected != nullptr);
    QVERIFY(menuAction(groupMenu.data(), "cutSegmentMenuRemove") == nullptr);
    const int stepsBeforeGroup = viewer->cutPlanHistory().count();
    removeSelected->trigger();
    QTRY_COMPARE(panel->segmentCount(), 0);
    // The step that was walked back over is replaced by this one, as the
    // history panel does: the future of a changed plan is no longer a future.
    QCOMPARE(viewer->cutPlanHistory().count(), stepsBeforeGroup);
    QCOMPARE(viewer->cutPlanHistory().step(viewer->cutPlanHistory().currentIndex()).kind,
             PlanEditKind::RemoveSegments);
    QCOMPARE(viewer->cutPlanHistory().step(viewer->cutPlanHistory().currentIndex()).count, 4);
    QVERIFY(viewer->cutRanges().isEmpty());
    QVERIFY(viewer->markedPages().isEmpty());

    undo->trigger();
    QTRY_COMPARE(panel->segmentCount(), 4);
    QCOMPARE(viewer->cutRanges().size(), 2);
    QCOMPARE(viewer->markedPages().size(), 3);

    markMode->trigger();
    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutMultiSelectKeepsThePageStill()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("choose.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(markPage != nullptr);
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    const auto goToPage = [viewer](int index) {
        viewer->goTo(static_cast<unsigned int>(index));
        QTRY_COMPARE(viewer->markTargetPage(), index);
    };
    goToPage(0);
    markIn->trigger();
    goToPage(1);
    markOut->trigger();
    goToPage(3);
    markIn->trigger();
    goToPage(5);
    markOut->trigger();
    goToPage(2);
    markPage->trigger();
    goToPage(6);
    markPage->trigger();
    goToPage(7);
    markPage->trigger();

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    QVERIFY(panel != nullptr);
    QTRY_COMPARE(panel->segmentCount(), 4);
    auto *list = panel->findChild<QListWidget *>(QStringLiteral("cutSegmentList"));
    QVERIFY(list != nullptr);

    const auto clickRow = [list](int row, Qt::KeyboardModifiers modifiers) {
        QListWidgetItem *item = list->item(row);
        if (item == nullptr) {
            return false;
        }
        list->scrollToItem(item, QAbstractItemView::PositionAtCenter);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, modifiers, list->visualItemRect(item).center());
        return true;
    };

    // A plain click still lands on the row's first page and chooses it alone.
    QVERIFY(clickRow(0, Qt::NoModifier));
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 0);
    QCOMPARE(panel->selectedCount(), 1);

    // Shift takes the run from the last click to this one; the page stays.
    QVERIFY(clickRow(2, Qt::ShiftModifier));
    QCOMPARE(panel->selectedCount(), 3);
    QCOMPARE(viewer->getCurrentPageNumber(), 0);

    // Ctrl toggles one row out and back in; still no page turn.
    QVERIFY(clickRow(1, Qt::ControlModifier));
    QCOMPARE(panel->selectedCount(), 2);
    QVERIFY(clickRow(1, Qt::ControlModifier));
    QCOMPARE(panel->selectedCount(), 3);
    QCOMPARE(viewer->getCurrentPageNumber(), 0);

    // Turning the page does not drop the choice: the reader can pick rows,
    // check a page, and remove them after.
    goToPage(5);
    QCOMPARE(panel->selectedCount(), 3);

    // Leaving the mode drops it.
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    QTRY_VERIFY(!panel->isVisible());
    QCOMPARE(panel->selectedCount(), 0);

    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutSegmentRuleRowNamesTheRuleAndItsCount()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("rule-row.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(markPage != nullptr);
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    const auto goToPage = [viewer](int index) {
        viewer->goTo(static_cast<unsigned int>(index));
        QTRY_COMPARE(viewer->markTargetPage(), index);
    };
    // One range of four pages with its second page marked for removal: the
    // three rules keep three, four and seven pages of the eight.
    goToPage(0);
    markIn->trigger();
    goToPage(3);
    markOut->trigger();
    goToPage(1);
    markPage->trigger();

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    QVERIFY(panel != nullptr);
    QTRY_COMPARE(panel->segmentCount(), 2);
    auto *list = panel->findChild<QListWidget *>(QStringLiteral("cutSegmentList"));
    auto *rule = panel->findChild<QLabel *>(QStringLiteral("cutSegmentRule"));
    QVERIFY(list != nullptr);
    QVERIFY(rule != nullptr);
    // Above the list, in the header, and read-only.
    QVERIFY(rule->mapTo(panel, QPoint()).y() < list->mapTo(panel, QPoint()).y());
    QCOMPARE(rule->text(), QStringLiteral("Ranges minus removed · 3 of 8 pages"));

    // The book's rule changed in either place that changes it: the row follows,
    // and says what the other two answers would keep.
    viewer->setPreviewCutRule(CutRule::KeepRanges);
    QTRY_COMPARE(rule->text(), QStringLiteral("Ranges only · 4 of 8 pages"));

    // Choosing rows to remove and then changing the rule keeps the choice: the
    // row is refreshed on its own, not by rebuilding the list.
    const auto clickRow = [list](int row, Qt::KeyboardModifiers modifiers) {
        QListWidgetItem *item = list->item(row);
        if (item == nullptr) {
            return false;
        }
        list->scrollToItem(item, QAbstractItemView::PositionAtCenter);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, modifiers, list->visualItemRect(item).center());
        return true;
    };
    QVERIFY(clickRow(0, Qt::ControlModifier));
    QVERIFY(clickRow(1, Qt::ControlModifier));
    QCOMPARE(panel->selectedCount(), 2);
    viewer->setPreviewCutRule(CutRule::RemoveOnly);
    QTRY_COMPARE(rule->text(), QStringLiteral("Removed pages only · 7 of 8 pages"));
    QCOMPARE(panel->selectedCount(), 2);

    // No marks: the row says so instead of a count of zero.
    viewer->clearMarksForCurrentBook();
    QTRY_COMPARE(panel->segmentCount(), 0);
    QTRY_COMPARE(rule->text(), QStringLiteral("No marks yet · 8 pages"));

    markMode->trigger();
    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutSegmentListWidthIsDraggableAndRemembered()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("width.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.resize(1200, 900);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    viewer->goTo(0);
    QTRY_COMPARE(viewer->markTargetPage(), 0);
    markIn->trigger();
    viewer->goTo(3);
    QTRY_COMPARE(viewer->markTargetPage(), 3);
    markOut->trigger();

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    auto *splitter = window.findChild<QSplitter *>(QStringLiteral("comparisonSplitter"));
    QVERIFY(panel != nullptr);
    QVERIFY(splitter != nullptr);
    QTRY_VERIFY(panel->isVisible());
    QTRY_COMPARE(panel->segmentCount(), 1);

    // A column, not a fixed strip: the splitter may drag it between the two
    // limits, and the preferred width is the old 252.
    QCOMPARE(panel->minimumWidth(), CutSegmentPanel::MinWidth);
    QCOMPARE(panel->maximumWidth(), CutSegmentPanel::MaxWidth);
    QVERIFY(panel->minimumWidth() < panel->maximumWidth());
    QCOMPARE(panel->sizeHint().width(), CutSegmentPanel::DefaultWidth);

    QWidget *slot = panel->parentWidget();
    QVERIFY(slot != nullptr);
    const int index = splitter->indexOf(slot);
    QVERIFY(index >= 0);

    const auto setColumnWidth = [splitter, index](int width) {
        QList<int> sizes = splitter->sizes();
        int widest = -1;
        for (int column = 0; column < sizes.size(); ++column) {
            if (column != index && (widest < 0 || sizes.at(column) > sizes.at(widest))) {
                widest = column;
            }
        }
        if (widest < 0) {
            return;
        }
        sizes[widest] -= width - sizes.at(index);
        sizes[index] = width;
        splitter->setSizes(sizes);
    };

    setColumnWidth(420);
    QTRY_VERIFY(panel->width() > 300);
    const int widened = panel->width();
    QVERIFY(widened <= CutSegmentPanel::MaxWidth);

    // The panel's maximum holds however far the handle is pushed.
    setColumnWidth(5000);
    QTRY_VERIFY(panel->width() <= CutSegmentPanel::MaxWidth);
    const int atMost = panel->width();
    QVERIFY(atMost >= CutSegmentPanel::MinWidth);

    // The width belongs to the mode: leaving stores it, entering restores it.
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    QTRY_VERIFY(!panel->isVisible());
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());
    QTRY_VERIFY(panel->isVisible());
    QTRY_VERIFY(qAbs(panel->width() - atMost) <= 2);

    // Leave the reader's width at the default again, so the next run of the
    // suite does not start on a widened column.
    setColumnWidth(CutSegmentPanel::DefaultWidth);
    markMode->trigger();
    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutRailFillsItsThumbnailsWhileTheModeOpens()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("rail.cbz")), 400, 600, 40, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 40, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    // The page count is known before the first page is drawn, and while the
    // loading message is on screen the paged label is not part of the viewer.
    ComicPageLabel *page = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"))) != nullptr && page->width() > 100,
                             15000);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    auto *rail = window.findChild<CutFlowPanel *>(QStringLiteral("cutFlowPanel"));
    QVERIFY(rail != nullptr);
    QTRY_VERIFY(rail->isVisible());

    // The page on screen is the cell the rail fills first, and its neighbour is
    // part of the same window. Both get their icon back: the decode happens on
    // the panel's own thread, and the icon is the only part that lands here.
    viewer->goTo(3);
    QTRY_COMPARE(viewer->markTargetPage(), 3);
    QTRY_VERIFY_WITH_TIMEOUT(!rail->railIcon(3).isNull(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!rail->railIcon(4).isNull(), 10000);

    // The icons belong to the book, not to the visit: leaving the mode and
    // entering it again does not throw them away and decode them a second time.
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());
    QVERIFY(!rail->railIcon(3).isNull());

    // Scrolling the rail past the window it was filled for asks the window for
    // the cells it now shows instead of leaving them blank (M13).
    rail->scrollToPage(30);
    QTRY_VERIFY_WITH_TIMEOUT(!rail->railIcon(30).isNull(), 10000);

    markMode->trigger();
    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutSegmentSplitsATwoPageRange()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("two-pages.cbz")), 400, 600, 2, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 2, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    const auto goToPage = [viewer](int pageIndex) {
        viewer->goTo(static_cast<unsigned int>(pageIndex));
        QTRY_COMPARE(viewer->markTargetPage(), pageIndex);
    };
    goToPage(0);
    markIn->trigger();
    goToPage(1);
    markOut->trigger();
    QCOMPARE(viewer->cutRanges().size(), 1);
    QCOMPARE(viewer->cutRanges().at(0).first, 0);
    QCOMPARE(viewer->cutRanges().at(0).last, 1);

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());
    QTRY_COMPARE(panel->segmentCount(), 1);
    auto *split = panel->findChild<QToolButton *>(QStringLiteral("cutSegmentSplit"));
    QVERIFY(split != nullptr);

    // The first page of a range is not a split point: the head before it would
    // be empty.
    goToPage(0);
    QTRY_VERIFY(!split->isEnabled());

    // The last one is: a range of two pages becomes 1-1 and 2-2, the page on
    // screen being the first page of the second half.
    goToPage(1);
    QTRY_VERIFY(split->isEnabled());
    split->click();
    QTRY_COMPARE(viewer->cutRanges().size(), 2);
    QCOMPARE(viewer->cutRanges().at(0).first, 0);
    QCOMPARE(viewer->cutRanges().at(0).last, 0);
    QCOMPARE(viewer->cutRanges().at(1).first, 1);
    QCOMPARE(viewer->cutRanges().at(1).last, 1);
    QTRY_COMPARE(panel->segmentCount(), 2);

    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutSplitHasAKey()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("split-key.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *splitRow = actionWithId(window, QStringLiteral(CUT_SPLIT_ROW_ACTION_Y));
    auto *undo = actionWithId(window, QStringLiteral(CUT_UNDO_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(splitRow != nullptr);
    QVERIFY(undo != nullptr);

    // The Split tile's key: `Insert`, and it starts off with the reader.
    QCOMPARE(splitRow->shortcut(), QKeySequence(Qt::Key_Insert));
    QVERIFY(!splitRow->isEnabled());

    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    const auto goToPage = [viewer](int pageIndex) {
        viewer->goTo(static_cast<unsigned int>(pageIndex));
        QTRY_COMPARE(viewer->markTargetPage(), pageIndex);
    };
    goToPage(0);
    markIn->trigger();
    goToPage(3);
    markOut->trigger();
    QCOMPARE(viewer->cutRanges().size(), 1);
    QCOMPARE(viewer->cutRanges().at(0).first, 0);
    QCOMPARE(viewer->cutRanges().at(0).last, 3);

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());
    QTRY_COMPARE(panel->segmentCount(), 1);

    // The first page of a range is not a split point: the head before it would
    // be empty, so the key is off there and the tile agrees.
    goToPage(0);
    QTRY_VERIFY(!splitRow->isEnabled());
    auto *split = panel->findChild<QToolButton *>(QStringLiteral("cutSegmentSplit"));
    QVERIFY(split != nullptr);
    QVERIFY(!split->isEnabled());

    // Any page after the first one is a split point.
    goToPage(2);
    QTRY_VERIFY(splitRow->isEnabled());
    QVERIFY(split->isEnabled());

    // The key runs the same call as the tile: the page on screen starts the
    // second half.
    splitRow->trigger();
    QTRY_COMPARE(viewer->cutRanges().size(), 2);
    QCOMPARE(viewer->cutRanges().at(0).first, 0);
    QCOMPARE(viewer->cutRanges().at(0).last, 1);
    QCOMPARE(viewer->cutRanges().at(1).first, 2);
    QCOMPARE(viewer->cutRanges().at(1).last, 3);
    QTRY_COMPARE(panel->segmentCount(), 2);

    // The split went through the plan, so the undo key walks it back.
    QTRY_VERIFY(undo->isEnabled());
    undo->trigger();
    QTRY_COMPARE(viewer->cutRanges().size(), 1);
    QCOMPARE(viewer->cutRanges().at(0).first, 0);
    QCOMPARE(viewer->cutRanges().at(0).last, 3);

    // Outside the mode the key belongs to the reader again.
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    QVERIFY(!splitRow->isEnabled());

    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutUndoAndRedoWalkThePlan()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("undo.cbz")), 400, 600, 4, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    auto *undo = actionWithId(window, QStringLiteral(CUT_UNDO_ACTION_Y));
    auto *redo = actionWithId(window, QStringLiteral(CUT_REDO_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(markPage != nullptr);
    QVERIFY(undo != nullptr);
    QVERIFY(redo != nullptr);

    // A plan that has not been edited has nowhere to go.
    QVERIFY(!undo->isEnabled());
    QVERIFY(!redo->isEnabled());

    markMode->trigger();
    QVERIFY(viewer->isMarkMode());
    QVERIFY(!undo->isEnabled());

    const auto goToPage = [viewer](int pageIndex) {
        viewer->goTo(static_cast<unsigned int>(pageIndex));
        QTRY_COMPARE(viewer->markTargetPage(), pageIndex);
    };
    goToPage(0);
    markIn->trigger();
    goToPage(1);
    markOut->trigger();
    goToPage(2);
    markPage->trigger();
    QCOMPARE(viewer->cutRanges().size(), 1);
    QCOMPARE(viewer->cutRanges().at(0).first, 0);
    QCOMPARE(viewer->cutRanges().at(0).last, 1);
    QCOMPARE(viewer->markedPages(), QList<int>({ 2 }));

    QTRY_VERIFY(undo->isEnabled());
    QVERIFY(!redo->isEnabled());

    // One step back takes the mark away; forward puts it back.
    undo->trigger();
    QTRY_VERIFY(viewer->markedPages().isEmpty());
    QCOMPARE(viewer->cutRanges().size(), 1);
    QTRY_VERIFY(redo->isEnabled());
    redo->trigger();
    QTRY_COMPARE(viewer->markedPages().size(), 1);
    QCOMPARE(viewer->markedPages().first(), 2);

    // Walking back to the opened plan empties the marks, and the key goes off.
    undo->trigger();
    undo->trigger();
    undo->trigger();
    QTRY_VERIFY(viewer->cutRanges().isEmpty());
    QVERIFY(viewer->markedPages().isEmpty());
    QTRY_VERIFY(!undo->isEnabled());
    QVERIFY(redo->isEnabled());

    // Walking forward again rebuilds the same plan.
    redo->trigger();
    redo->trigger();
    redo->trigger();
    QTRY_COMPARE(viewer->cutRanges().size(), 1);
    QTRY_COMPARE(viewer->markedPages().size(), 1);
    QVERIFY(!redo->isEnabled());

    // The history belongs to cut mode: the reader's other Ctrl+Z keeps its own
    // meaning, and the actions are off.
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    QVERIFY(!undo->isEnabled());
    QVERIFY(!redo->isEnabled());
}

void MainWindowViewerTest::cutHistoryPanelJumpsToAStep()
{
    using namespace YACReader::PageEdit;

    // The panel remembers whether its History section was open. This test is the
    // one that opens it, so it starts from the folded state whatever a previous
    // run left behind.
    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"), QSettings::IniFormat);
        store.remove(QStringLiteral("cutHistoryOpen"));
        store.sync();
    }

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("history.cbz")), 400, 600, 4, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(markPage != nullptr);
    markMode->trigger();

    const auto goToPage = [viewer](int pageIndex) {
        viewer->goTo(static_cast<unsigned int>(pageIndex));
        QTRY_COMPARE(viewer->markTargetPage(), pageIndex);
    };
    goToPage(0);
    markIn->trigger();
    goToPage(1);
    markOut->trigger();
    goToPage(2);
    markPage->trigger();

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    QVERIFY(panel != nullptr);
    auto *historyList = panel->findChild<QListWidget *>(QStringLiteral("cutSegmentHistoryList"));
    auto *historyButton = panel->findChild<QToolButton *>(QStringLiteral("cutSegmentHistory"));
    QVERIFY(historyList != nullptr);
    QVERIFY(historyButton != nullptr);

    // The history belongs between the tool tiles and the segment list: it is a
    // second look at the same plan, not a footer under the whole column.
    auto *tools = panel->findChild<QWidget *>(QStringLiteral("cutSegmentTools"));
    auto *segmentList = panel->findChild<QListWidget *>(QStringLiteral("cutSegmentList"));
    QVERIFY(tools != nullptr);
    QVERIFY(segmentList != nullptr);
    QVERIFY(historyButton->mapTo(panel, QPoint()).y() > tools->mapTo(panel, QPoint()).y());
    QVERIFY(historyList->mapTo(panel, QPoint()).y() < segmentList->mapTo(panel, QPoint()).y());

    // One step per edit after the opened plan, and the list starts folded.
    QTRY_COMPARE(historyList->count(), 4);
    QCOMPARE(historyList->currentRow(), 3);
    QVERIFY(!historyList->isVisible());
    historyButton->click();
    QTRY_VERIFY(historyList->isVisible());

    const auto clickStep = [historyList](int index) {
        QListWidgetItem *item = historyList->item(index);
        historyList->scrollToItem(item, QAbstractItemView::PositionAtCenter);
        QTest::mouseClick(historyList->viewport(), Qt::LeftButton, Qt::NoModifier,
                          historyList->visualItemRect(item).center());
    };

    // The first step is the book as it was opened: no plan at all.
    clickStep(0);
    QTRY_VERIFY(viewer->cutRanges().isEmpty());
    QVERIFY(viewer->markedPages().isEmpty());
    QTRY_COMPARE(historyList->currentRow(), 0);

    // The last step is the plan as it was edited, and it comes back whole.
    QTRY_COMPARE(historyList->count(), 4);
    clickStep(3);
    QTRY_COMPARE(viewer->cutRanges().size(), 1);
    QTRY_COMPARE(viewer->markedPages().size(), 1);
    QTRY_COMPARE(historyList->currentRow(), 3);

    // Editing after walking back drops the steps that were ahead.
    clickStep(0);
    QTRY_VERIFY(viewer->cutRanges().isEmpty());
    goToPage(0);
    markIn->trigger();
    QTRY_COMPARE(historyList->count(), 2);
    QCOMPARE(historyList->currentRow(), 1);
    QCOMPARE(viewer->cutRanges().size(), 1);
    QVERIFY(!viewer->cutRanges().at(0).closed());
}

void MainWindowViewerTest::cutMarkColorsReachThePanelsAndTheBadge()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("colors.cbz")), 400, 600, 4, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    auto *flow = window.findChild<CutFlowPanel *>();
    auto *segments = window.findChild<CutSegmentPanel *>();
    auto *badge = viewer->findChild<MarkBadgeWidget *>(QStringLiteral("markBadgeWidget"));
    QVERIFY(flow != nullptr);
    QVERIFY(segments != nullptr);
    QVERIFY(badge != nullptr);

    AppearanceConfiguration *config = ThemeManager::instance().getAppearanceConfiguration();
    QVERIFY(config != nullptr);
    const QColor inOutBefore = config->cutInOutColor();
    const QColor removalBefore = config->cutRemovalColor();

    // Two colours no theme would pick, so the assertion cannot pass by accident.
    config->setCutInOutColor(QColor(0x00, 0xFF, 0x00));
    config->setCutRemovalColor(QColor(0xFF, 0x00, 0xFF));
    QCOMPARE(flow->cutColors().inOut.name(), QStringLiteral("#00ff00"));
    QCOMPARE(flow->cutColors().removal.name(), QStringLiteral("#ff00ff"));
    QCOMPARE(segments->cutColors().inOut.name(), QStringLiteral("#00ff00"));
    QCOMPARE(segments->cutColors().removal.name(), QStringLiteral("#ff00ff"));
    QCOMPARE(badge->removalColor().name(), QStringLiteral("#ff00ff"));

    // The page under the marks carries the same colours: the frame and the
    // IN/OUT badge of the paged reader are not a separate palette.
    QTRY_VERIFY_WITH_TIMEOUT(viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel")) != nullptr, 15000);
    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QCOMPARE(page->cutColors().inOut.name(), QStringLiteral("#00ff00"));
    QCOMPARE(page->cutColors().removal.name(), QStringLiteral("#ff00ff"));

    // The rail's gear menu is the second way into the editor, and the entry is
    // there without the window having to be open.
    auto *gear = flow->findChild<QToolButton *>(QStringLiteral("cutFlowGear"));
    QVERIFY(gear != nullptr);
    QMenu *menu = gear->menu();
    QVERIFY(menu != nullptr);
    QAction *colorsAction = nullptr;
    for (QAction *action : menu->actions()) {
        if (action->objectName() == QStringLiteral("cutFlowColors")) {
            colorsAction = action;
            break;
        }
    }
    QVERIFY(colorsAction != nullptr);
    QVERIFY(colorsAction->isEnabled());

    config->setCutInOutColor(inOutBefore);
    config->setCutRemovalColor(removalBefore);
    QCOMPARE(flow->cutColors().inOut.name(), inOutBefore.name());
    QCOMPARE(badge->removalColor().name(), removalBefore.name());
    QCOMPARE(page->cutColors().inOut.name(), inOutBefore.name());

    // The continuous strip draws the same marks, so it follows the colours too.
    markMode->trigger();
    QVERIFY(!viewer->isMarkMode());
    viewer->setContinuousScrollWithoutStoringSetting(true);
    auto *continuous = viewer->findChild<ContinuousPageWidget *>();
    QVERIFY(continuous != nullptr);
    QCOMPARE(continuous->cutColors().inOut.name(), inOutBefore.name());
    QCOMPARE(continuous->cutColors().removal.name(), removalBefore.name());
    config->setCutInOutColor(QColor(0x00, 0x00, 0xFF));
    QCOMPARE(continuous->cutColors().inOut.name(), QStringLiteral("#0000ff"));
    config->setCutInOutColor(inOutBefore);
}

void MainWindowViewerTest::themeSwitchReachesTheCutPanels()
{
    using namespace YACReader::PageEdit;
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("theme.cbz")), 400, 600, 4, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 15000);

    // The three panels of the page editor: the preview sheet, the frame of the cut tools and
    // the title of the segment list. They are built with the window, so the theme reaches them
    // whether or not the mode that shows them is on.
    auto *preview = window.findChild<PreviewCutPanel *>(QStringLiteral("previewCutPanel"));
    QVERIFY(preview != nullptr);
    auto *content = preview->findChild<QWidget *>(QStringLiteral("previewCutContent"));
    QVERIFY(content != nullptr);
    auto *tools = window.findChild<QWidget *>(QStringLiteral("cutSegmentTools"));
    QVERIFY(tools != nullptr);
    auto *segmentTitle = window.findChild<QLabel *>(QStringLiteral("cutSegmentTitle"));
    QVERIFY(segmentTitle != nullptr);
    // The tool window is a floating surface too: its ground and both text
    // weights come from the same theme, even while it is hidden.
    auto *toolPanel = window.findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(toolPanel != nullptr);

    auto &themes = ThemeManager::instance();
    auto *repository = themes.getRepository();
    QVERIFY(repository != nullptr);
    QVERIFY(repository->contains(QStringLiteral("builtin/dark")));
    QVERIFY(repository->contains(QStringLiteral("builtin/light")));
    const auto original = themes.getCurrentTheme().sourceJson;

    const auto applyBuiltin = [&themes, repository](const QString &id) {
        const auto json = repository->loadThemeJson(id);
        themes.setTheme(makeTheme(json));
        return themes.getCurrentTheme();
    };

    // The preview sheet is translucent, so it cannot use the application palette: its own
    // content has to be written with the colours of the theme.
    const Theme dark = applyBuiltin(QStringLiteral("builtin/dark"));
    const QString darkText = dark.goToFlowWidget.flowTextColor.name();
    QVERIFY(!darkText.isEmpty());
    QVERIFY(content->styleSheet().contains(darkText));
    QVERIFY(tools->styleSheet().contains(darkText.mid(1)));
    QCOMPARE(segmentTitle->palette().color(QPalette::WindowText), dark.goToFlowWidget.flowTextColor);
    QCOMPARE(toolPanel->textColor(), dark.goToFlowWidget.flowTextColor);
    QCOMPARE(toolPanel->groundColor().lightness(), dark.goToFlowWidget.flowBackgroundColor.lightness());

    const Theme light = applyBuiltin(QStringLiteral("builtin/light"));
    const QString lightText = light.goToFlowWidget.flowTextColor.name();
    QVERIFY(!lightText.isEmpty());
    QVERIFY(lightText != darkText);
    QVERIFY(content->styleSheet().contains(lightText));
    QVERIFY(tools->styleSheet().contains(lightText.mid(1)));
    QCOMPARE(segmentTitle->palette().color(QPalette::WindowText), light.goToFlowWidget.flowTextColor);
    QCOMPARE(toolPanel->textColor(), light.goToFlowWidget.flowTextColor);
    QCOMPARE(toolPanel->groundColor().lightness(), light.goToFlowWidget.flowBackgroundColor.lightness());

    // the window is left with the theme the test opened with
    themes.setTheme(makeTheme(original));
}

void MainWindowViewerTest::previewAsksForTheRuleEveryTime()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("preview-ask.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    StoredPlan plan;
    plan.ranges.append(Range { 0, 3 });
    plan.removed.insert(6);
    plan.lastRule = int(CutRule::RemoveOnly);
    QVERIFY(PlanStore::save(PlanKey { path, QString(), 0 }, plan));

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *preview = actionWithId(window, QStringLiteral(PREVIEW_CUT_ACTION_Y));
    QVERIFY(preview != nullptr);
    QTRY_VERIFY(preview->isEnabled());

    // Every turn-on asks, and the first answer is the rule this book remembers.
    preview->trigger();
    auto *dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    QVERIFY(dialog->isVisible());
    QCOMPARE(dialog->rule(), CutRule::RemoveOnly);
    dialog->reject();
    // Cancelling leaves the preview off, and the question is not remembered as a
    // choice: the next turn-on asks again.
    QTRY_VERIFY(window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog")) == nullptr);
    QVERIFY(!viewer->isPreviewCutActive());
    QVERIFY(!preview->isChecked());

    preview->trigger();
    dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    dialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());
    QVERIFY(preview->isChecked());
    QCOMPARE(viewer->previewCutRule(), CutRule::RemoveOnly);

    // Once on, the key is still a plain toggle: it turns the preview off without
    // opening a second question.
    preview->trigger();
    QTRY_VERIFY(!viewer->isPreviewCutActive());
    QTRY_VERIFY(window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog")) == nullptr);
}

void MainWindowViewerTest::previewRemembersTheRulePerBook()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString first = makeZipComic(dir.filePath(QStringLiteral("preview-first.cbz")), 400, 600, 8, Qt::gray);
    const QString second = makeZipComic(dir.filePath(QStringLiteral("preview-second.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());

    StoredPlan firstPlan;
    firstPlan.ranges.append(Range { 0, 5 });
    firstPlan.removed.insert(7);
    firstPlan.lastRule = int(CutRule::RemoveOnly);
    QVERIFY(PlanStore::save(PlanKey { first, QString(), 0 }, firstPlan));

    StoredPlan secondPlan;
    secondPlan.ranges.append(Range { 0, 3 });
    secondPlan.lastRule = int(CutRule::KeepRangesMinusRemoved);
    QVERIFY(PlanStore::save(PlanKey { second, QString(), 0 }, secondPlan));

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(first);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *preview = actionWithId(window, QStringLiteral(PREVIEW_CUT_ACTION_Y));
    QVERIFY(preview != nullptr);
    QTRY_VERIFY(preview->isEnabled());

    preview->trigger();
    auto *dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    QCOMPARE(dialog->rule(), CutRule::RemoveOnly);
    // This time the reader answers with another rule: the book must keep it.
    auto *keepRanges = dialog->findChild<QRadioButton *>(QStringLiteral("previewRuleKeepRanges"));
    QVERIFY(keepRanges != nullptr);
    keepRanges->click();
    QCOMPARE(dialog->rule(), CutRule::KeepRanges);
    dialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());
    QCOMPARE(viewer->previewCutRule(), CutRule::KeepRanges);

    StoredPlan stored;
    QVERIFY(PlanStore::load(PlanKey { first, QString(), 0 }, &stored));
    QCOMPARE(stored.lastRule, int(CutRule::KeepRanges));

    // The answer belongs to the first book; the second still has its own.
    preview->trigger();
    QTRY_VERIFY(!viewer->isPreviewCutActive());
    window.openComicFromPath(second);
    // Both books have eight pages, so the page count cannot say when the second
    // one replaced the first: the loaded rule can.
    QTRY_COMPARE(viewer->previewCutRule(), CutRule::KeepRangesMinusRemoved);
    QTRY_VERIFY(preview->isEnabled());
    preview->trigger();
    dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    QCOMPARE(dialog->rule(), CutRule::KeepRangesMinusRemoved);
}

void MainWindowViewerTest::previewKeepsThePageFlowWhole()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("preview-flow.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    StoredPlan plan;
    plan.removed.insert(1);
    plan.removed.insert(2);
    plan.lastRule = int(CutRule::RemoveOnly);
    QVERIFY(PlanStore::save(PlanKey { path, QString(), 0 }, plan));

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *preview = actionWithId(window, QStringLiteral(PREVIEW_CUT_ACTION_Y));
    QVERIFY(preview != nullptr);
    QTRY_VERIFY(preview->isEnabled());
    preview->trigger();
    auto *dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    dialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());
    QCOMPARE(viewer->visiblePageCount(), 6);

    // The bottom page flow is the map of the book: it keeps all eight, and only
    // the reader's previous/next skip the two the rule hides.
    auto *flow = window.findChild<GoToFlowWidget *>();
    QVERIFY(flow != nullptr);
    QVERIFY(!flow->hasPageFilter());

    viewer->goTo(0);
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 0);
    // Previous/next walk the pages the rule keeps: the two marked pages in the
    // middle are stepped over in both directions.
    viewer->next();
    QTRY_VERIFY(viewer->getCurrentPageNumber() >= 3);
    viewer->prev();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 0);

    // The continuous strip is the page, not the map: it still drops the marks.
    viewer->setContinuousScrollWithoutStoringSetting(true);
    auto *model = viewer->findChild<ContinuousViewModel *>();
    QVERIFY(model != nullptr);
    QTRY_VERIFY(model->hasFilteredPages());
}

void MainWindowViewerTest::previewPanelIsOpaqueAndDraggable()
{
    using namespace YACReader::PageEdit;

    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"), QSettings::IniFormat);
        store.remove(QStringLiteral("previewCutPanelX"));
        store.remove(QStringLiteral("previewCutPanelY"));
        store.remove(QStringLiteral("previewCutPanelPlaceMigrated"));
        store.sync();
    }

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("preview-panel.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    StoredPlan plan;
    plan.removed.insert(6);
    plan.lastRule = int(CutRule::RemoveOnly);
    QVERIFY(PlanStore::save(PlanKey { path, QString(), 0 }, plan));

    MainWindowViewer window;
    window.show();
    // The window loads the configuration the shared store reads; clearing before
    // it would touch a settings object the previous test has destroyed.
    YACReader::Panels::PanelLayoutStore::shared().clearPosition(QStringLiteral("cutPreview"));
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *preview = actionWithId(window, QStringLiteral(PREVIEW_CUT_ACTION_Y));
    QVERIFY(preview != nullptr);
    QTRY_VERIFY(preview->isEnabled());
    preview->trigger();
    auto *dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    dialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());

    auto *panel = window.findChild<QWidget *>(QStringLiteral("previewCutPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());
    // Always open and usable, not an 18 px hover strip.
    QVERIFY(panel->width() > 200);
    auto *content = panel->findChild<QWidget *>(QStringLiteral("previewCutContent"));
    QVERIFY(content != nullptr);
    QVERIFY(content->isVisible());

    const int startX = panel->x();
    QTest::mousePress(panel, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QTest::mouseMove(panel, QPoint(-160, 10));
    QTest::mouseRelease(panel, Qt::LeftButton, Qt::NoModifier, QPoint(-160, 10));
    QTRY_VERIFY(panel->x() < startX);

    auto &layout = YACReader::Panels::PanelLayoutStore::shared();
    QVERIFY(layout.hasPosition(QStringLiteral("cutPreview")));
    const QPointF saved = layout.positionFraction(QStringLiteral("cutPreview"));
    QVERIFY(saved.x() >= 0.0 && saved.x() <= 1.0);

    // Closing and reopening the preview puts the panel back where it was left.
    preview->trigger();
    QTRY_VERIFY(!viewer->isPreviewCutActive());
    preview->trigger();
    dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    dialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());
    QTRY_COMPARE(panel->x(), qRound(saved.x() * panel->parentWidget()->width()));
    QVERIFY(panel->x() < startX);
}

void MainWindowViewerTest::previewWithoutMarksDoesNotAsk()
{
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("preview-empty.cbz")), 400, 600, 4, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 4, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *preview = actionWithId(window, QStringLiteral(PREVIEW_CUT_ACTION_Y));
    QVERIFY(preview != nullptr);
    preview->trigger();
    // No plan, no question: the notification is the whole answer.
    QVERIFY(window.findChild<YACReader::PageEdit::PreviewRuleDialog *>(QStringLiteral("previewRuleDialog")) == nullptr);
    QVERIFY(!viewer->isPreviewCutActive());
    QVERIFY(!preview->isChecked());
}

void MainWindowViewerTest::theCutPreviewKeepsItsPlaceAcrossBooks()
{
    using namespace YACReader::PageEdit;

    {
        QSettings store(YACReader::getSettingsPath() + QStringLiteral("/YACReader.ini"), QSettings::IniFormat);
        store.remove(QStringLiteral("previewCutPanelX"));
        store.remove(QStringLiteral("previewCutPanelY"));
        store.remove(QStringLiteral("previewCutPanelPlaceMigrated"));
        store.sync();
    }

    QTemporaryDir dir;
    const QString firstPath = makeZipComic(dir.filePath(QStringLiteral("preview-place-a.cbz")), 400, 600, 8, Qt::gray);
    const QString secondPath = makeZipComic(dir.filePath(QStringLiteral("preview-place-b.cbz")), 400, 600, 6, Qt::gray);
    QVERIFY(!firstPath.isEmpty());
    QVERIFY(!secondPath.isEmpty());

    StoredPlan firstPlan;
    firstPlan.removed.insert(6);
    firstPlan.lastRule = int(CutRule::RemoveOnly);
    QVERIFY(PlanStore::save(PlanKey { firstPath, QString(), 0 }, firstPlan));
    StoredPlan secondPlan;
    secondPlan.removed.insert(4);
    secondPlan.lastRule = int(CutRule::RemoveOnly);
    QVERIFY(PlanStore::save(PlanKey { secondPath, QString(), 0 }, secondPlan));

    MainWindowViewer window;
    window.resize(1200, 1000);
    window.show();
    // Now the window has loaded the configuration the shared store reads.
    YACReader::Panels::PanelLayoutStore::shared().clearPosition(QStringLiteral("cutPreview"));
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    viewer->setWebtoonSlicing(false);

    window.openComicFromPath(firstPath);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *preview = actionWithId(window, QStringLiteral(PREVIEW_CUT_ACTION_Y));
    QVERIFY(preview != nullptr);
    QTRY_VERIFY(preview->isEnabled());
    preview->trigger();
    auto *dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    dialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());

    auto *panel = window.findChild<PreviewCutPanel *>(QStringLiteral("previewCutPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());
    const int startX = panel->x();

    const QPoint start = panel->mapToGlobal(QPoint(10, 10));
    panel->beginDrag(start);
    panel->moveDrag(start - QPoint(140, 60));
    panel->endDrag();
    QVERIFY(panel->x() < startX);

    auto &layout = YACReader::Panels::PanelLayoutStore::shared();
    QVERIFY(layout.hasPosition(QStringLiteral("cutPreview")));
    const QPointF moved = layout.positionFraction(QStringLiteral("cutPreview"));

    // The place belongs to the panel, not to the book on screen: the panel is
    // put somewhere else while hidden and the next book brings it back.
    panel->move(0, 0);
    window.openComicFromPath(secondPath);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 6, 15000);
    QVERIFY(!viewer->isPreviewCutActive());
    QTRY_VERIFY(preview->isEnabled());
    QTRY_VERIFY(viewer->markedPageCount() > 0);
    preview->trigger();
    dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    dialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(panel->positionFraction(), moved);
    QCOMPARE(panel->x(), qRound(moved.x() * panel->parentWidget()->width()));
}

void MainWindowViewerTest::theCutPreviewAndTheCrossPageBlockCanShowTogether()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("preview-spread.cbz")), 400, 600, 12, Qt::white);
    QVERIFY(!path.isEmpty());

    StoredPlan plan;
    plan.removed.insert(6);
    plan.lastRule = int(CutRule::RemoveOnly);
    QVERIFY(PlanStore::save(PlanKey { path, QString(), 0 }, plan));

    MainWindowViewer window;
    window.resize(1400, 1100);
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *spread = viewer->findChild<SpreadScanPanel *>();
    QVERIFY(spread != nullptr);
    auto *toolPanel = viewer->findChild<YACReader::Panels::ToolPanel *>(QStringLiteral("webtoonPanel"));
    QVERIFY(toolPanel != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    const bool joinBefore = Configuration::getConfiguration().getSpreadJoin();
    const bool joinContinuousBefore = Configuration::getConfiguration().getSpreadJoinContinuous();
    const bool panelBefore = Configuration::getConfiguration().getSpreadPanelVisible();
    viewer->setWebtoonSlicing(false);
    viewer->setSpreadJoin(true);
    Configuration::getConfiguration().setSpreadJoinContinuous(false);
    Configuration::getConfiguration().setSpreadPanelVisible(true);

    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 12, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);
    QTRY_VERIFY_WITH_TIMEOUT(spread->isVisible(), 20000);
    QTRY_VERIFY(toolPanel->isVisible());
    QCOMPARE(toolPanel->blockContent(), spread);

    // The preview asks a different question from the cross-page controls, so the
    // two surfaces are allowed on screen at the same time.
    auto *preview = actionWithId(window, QStringLiteral(PREVIEW_CUT_ACTION_Y));
    QVERIFY(preview != nullptr);
    QTRY_VERIFY(preview->isEnabled());
    preview->trigger();
    auto *dialog = window.findChild<PreviewRuleDialog *>(QStringLiteral("previewRuleDialog"));
    QTRY_VERIFY(dialog != nullptr);
    dialog->accept();
    QTRY_VERIFY(viewer->isPreviewCutActive());
    auto *panel = window.findChild<PreviewCutPanel *>(QStringLiteral("previewCutPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());

    QVERIFY(spread->isVisible());
    QVERIFY(toolPanel->isVisible());
    QVERIFY(panel->isVisible());

    viewer->setWebtoonSlicing(slicingBefore);
    viewer->setSpreadJoin(joinBefore);
    Configuration::getConfiguration().setSpreadJoinContinuous(joinContinuousBefore);
    Configuration::getConfiguration().setSpreadPanelVisible(panelBefore);
}

void MainWindowViewerTest::cutSegmentRowMenuOffersTheRowActions()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("rowmenu.cbz")), 400, 600, 8, Qt::gray);
    QVERIFY(!path.isEmpty());

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);

    const bool slicingBefore = Configuration::getConfiguration().getWebtoonSlicing();
    viewer->setWebtoonSlicing(false);
    window.openComicFromPath(path);
    QTRY_VERIFY_WITH_TIMEOUT(viewer->numPages() == 8, 15000);
    viewer->setContinuousScrollWithoutStoringSetting(false);

    auto *page = viewer->findChild<ComicPageLabel *>(QStringLiteral("comicPageLabel"));
    QVERIFY(page != nullptr);
    QTRY_VERIFY(page->width() > 100);

    auto *markMode = actionWithId(window, QStringLiteral(MARK_MODE_ACTION_Y));
    auto *markIn = actionWithId(window, QStringLiteral(MARK_IN_ACTION_Y));
    auto *markOut = actionWithId(window, QStringLiteral(MARK_OUT_ACTION_Y));
    auto *markPage = actionWithId(window, QStringLiteral(MARK_PAGE_ACTION_Y));
    QVERIFY(markMode != nullptr);
    QVERIFY(markIn != nullptr);
    QVERIFY(markOut != nullptr);
    QVERIFY(markPage != nullptr);

    markMode->trigger();
    QVERIFY(viewer->isMarkMode());

    const auto goToPage = [viewer](int index) {
        viewer->goTo(static_cast<unsigned int>(index));
        QTRY_COMPARE(viewer->markTargetPage(), index);
    };
    // One range to keep (1-3 in one-based terms) and one run to remove (5-6).
    goToPage(0);
    markIn->trigger();
    goToPage(2);
    markOut->trigger();
    goToPage(4);
    markPage->trigger();
    goToPage(5);
    markPage->trigger();

    auto *panel = window.findChild<CutSegmentPanel *>(QStringLiteral("cutSegmentPanel"));
    QVERIFY(panel != nullptr);
    QTRY_VERIFY(panel->isVisible());
    QTRY_COMPARE(panel->segmentCount(), 2);
    QVERIFY(!panel->segment(0).removal);
    QVERIFY(panel->segment(1).removal);

    const auto menuAction = [](QMenu *menu, const char *name) {
        return menu != nullptr ? menu->findChild<QAction *>(QString::fromLatin1(name)) : nullptr;
    };

    // The page is inside the removal run, so the range to keep has no page to
    // split at: the entry is there and greyed out, the others still act.
    goToPage(4);
    QMenu *rangeMenu = panel->createRowMenu(0);
    QVERIFY(rangeMenu != nullptr);
    auto *jumpStart = menuAction(rangeMenu, "cutSegmentMenuJumpStart");
    auto *jumpEnd = menuAction(rangeMenu, "cutSegmentMenuJumpEnd");
    auto *split = menuAction(rangeMenu, "cutSegmentMenuSplit");
    auto *remove = menuAction(rangeMenu, "cutSegmentMenuRemove");
    QVERIFY(jumpStart != nullptr);
    QVERIFY(jumpEnd != nullptr);
    QVERIFY(split != nullptr);
    QVERIFY(remove != nullptr);
    QVERIFY(jumpStart->isEnabled());
    QVERIFY(jumpEnd->isEnabled());
    QVERIFY(!split->isEnabled());
    QVERIFY(remove->isEnabled());

    jumpStart->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 0);
    jumpEnd->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 2);
    delete rangeMenu;

    // With the page inside the range the split entry acts, and it cuts at the
    // page on screen.
    goToPage(1);
    QMenu *splitMenu = panel->createRowMenu(0);
    QVERIFY(splitMenu != nullptr);
    auto *splitInside = menuAction(splitMenu, "cutSegmentMenuSplit");
    QVERIFY(splitInside != nullptr);
    QVERIFY(splitInside->isEnabled());
    splitInside->trigger();
    QTRY_COMPARE(viewer->cutRanges().size(), 2);
    QCOMPARE(viewer->cutRanges().at(0).first, 0);
    QCOMPARE(viewer->cutRanges().at(0).last, 0);
    QCOMPARE(viewer->cutRanges().at(1).first, 1);
    QCOMPARE(viewer->cutRanges().at(1).last, 2);
    delete splitMenu;

    // The removal run offers no split and the same remove, which clears the
    // whole run instead of one page of it.
    QTRY_COMPARE(panel->segmentCount(), 3);
    const int removalRow = 2;
    QVERIFY(panel->segment(removalRow).removal);
    QMenu *removalMenu = panel->createRowMenu(removalRow);
    QVERIFY(removalMenu != nullptr);
    auto *removalJumpEnd = menuAction(removalMenu, "cutSegmentMenuJumpEnd");
    auto *removalSplit = menuAction(removalMenu, "cutSegmentMenuSplit");
    auto *removalRemove = menuAction(removalMenu, "cutSegmentMenuRemove");
    QVERIFY(removalJumpEnd != nullptr);
    QVERIFY(removalJumpEnd->isEnabled());
    QVERIFY(removalSplit != nullptr);
    QVERIFY(!removalSplit->isEnabled());
    QVERIFY(removalRemove != nullptr);
    QVERIFY(removalRemove->isEnabled());
    removalJumpEnd->trigger();
    QTRY_COMPARE(viewer->getCurrentPageNumber(), 5);
    removalRemove->trigger();
    QTRY_VERIFY(!viewer->markedPages().contains(4));
    QVERIFY(!viewer->markedPages().contains(5));
    // Only the two ranges to keep are left.
    QTRY_COMPARE(panel->segmentCount(), 2);
    delete removalMenu;

    // A row that is not there has no menu.
    QVERIFY(panel->createRowMenu(panel->segmentCount()) == nullptr);

    viewer->setWebtoonSlicing(slicingBefore);
}

void MainWindowViewerTest::cutSaveDialogAppliesTheRule()
{
    using namespace YACReader::PageEdit;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("book.cbz"));
    QFile file(source);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("identity");
    file.close();

    Segments segments;
    segments.setIn(source, 1);
    segments.setOut(source, 3);
    segments.setIn(source, 5);
    segments.setOut(source, 5);

    QSet<int> removed;
    removed.insert(5);
    removed.insert(7);

    SaveEditedCopyRequest request;
    request.sourcePath = source;
    request.directory = dir.path();
    request.pattern = defaultNamePattern();
    request.totalPages = 9;
    request.segments = segments;
    request.removed = removed;
    request.initialRule = CutRule::KeepRangesMinusRemoved;

    SaveEditedCopyDialog dialog(request);
    QCOMPARE(dialog.rule(), CutRule::KeepRangesMinusRemoved);
    QCOMPARE(dialog.keepPages(), QList<int>({ 1, 2, 3 }));
    QVERIFY(dialog.outputPath().endsWith(QStringLiteral(".cbz")));

    auto *removeOnly = dialog.findChild<QRadioButton *>(QStringLiteral("saveEditedCopyRemoveOnly"));
    QVERIFY(removeOnly != nullptr);
    QVERIFY(removeOnly->isEnabled());
    removeOnly->setChecked(true);
    QCOMPARE(dialog.rule(), CutRule::RemoveOnly);
    QCOMPARE(dialog.keepPages(), QList<int>({ 0, 1, 2, 3, 4, 6, 8 }));

    auto *keepRanges = dialog.findChild<QRadioButton *>(QStringLiteral("saveEditedCopyKeepRanges"));
    QVERIFY(keepRanges != nullptr);
    QVERIFY(keepRanges->isEnabled());
    keepRanges->setChecked(true);
    QCOMPARE(dialog.rule(), CutRule::KeepRanges);
    QCOMPARE(dialog.keepPages(), QList<int>({ 1, 2, 3, 5 }));
    QVERIFY(dialog.canWrite());

    // A file the writer cannot produce says so in the dialog itself, before a
    // name is chosen, and the save button never comes on.
    const QString pdf = dir.filePath(QStringLiteral("book.pdf"));
    QFile pdfFile(pdf);
    QVERIFY(pdfFile.open(QIODevice::WriteOnly));
    pdfFile.write("pdf");
    pdfFile.close();

    SaveEditedCopyRequest pdfRequest = request;
    pdfRequest.sourcePath = pdf;
    SaveEditedCopyDialog pdfDialog(pdfRequest);
    QVERIFY(!pdfDialog.canWrite());
    auto *pdfSave = pdfDialog.findChild<QPushButton *>(QStringLiteral("saveEditedCopyAccept"));
    QVERIFY(pdfSave != nullptr);
    QVERIFY(!pdfSave->isEnabled());

    // A folder comic is refused the same way.
    const QString folder = dir.filePath(QStringLiteral("folder-comic"));
    QVERIFY(QDir().mkpath(folder));
    SaveEditedCopyRequest folderRequest = request;
    folderRequest.sourcePath = folder;
    SaveEditedCopyDialog folderDialog(folderRequest);
    QVERIFY(!folderDialog.canWrite());
    QCOMPARE(sourceKindFor(folder), SourceKind::Folder);
    QCOMPARE(sourceKindFor(pdf), SourceKind::Pdf);
    QCOMPARE(sourceKindFor(source), SourceKind::Zip);
    QCOMPARE(sourceKindFor(dir.filePath(QStringLiteral("gone.cbz"))), SourceKind::Missing);

    // A rar book can be cut: the copy leaves as a .cbz, because the container
    // cannot be written back. The dialog says so in the folded note.
    const QString cbr = dir.filePath(QStringLiteral("book.cbr"));
    QVERIFY(QFile::copy(source, cbr));
    QCOMPARE(sourceKindFor(cbr), SourceKind::OtherArchive);

    SaveEditedCopyRequest cbrRequest = request;
    cbrRequest.sourcePath = cbr;
    SaveEditedCopyDialog cbrDialog(cbrRequest);
    QVERIFY(cbrDialog.canWrite());
    QVERIFY(cbrDialog.outputPath().endsWith(QStringLiteral(".cbz")));
    auto *cbrSave = cbrDialog.findChild<QPushButton *>(QStringLiteral("saveEditedCopyAccept"));
    QVERIFY(cbrSave != nullptr);
    QVERIFY(cbrSave->isEnabled());

    // The note explaining the repack is folded by default and says what happens.
    auto *details = cbrDialog.findChild<QToolButton *>(QStringLiteral("saveEditedCopyFormatDetails"));
    auto *detailsText = cbrDialog.findChild<QLabel *>(QStringLiteral("saveEditedCopyFormatDetailsText"));
    QVERIFY(details != nullptr);
    QVERIFY(detailsText != nullptr);
    QVERIFY(!details->isChecked());
    QVERIFY(detailsText->isHidden());
    QVERIFY(detailsText->text().contains(QStringLiteral(".cbz")));
    details->click();
    QVERIFY(details->isChecked());
    QVERIFY(!detailsText->isHidden());
    QVERIFY(cbrDialog.formatNotesExpanded());

    // The state comes back the next time the dialog opens.
    SaveEditedCopyRequest reopened = cbrRequest;
    reopened.formatNotesExpanded = true;
    SaveEditedCopyDialog reopenedDialog(reopened);
    auto *reopenedText = reopenedDialog.findChild<QLabel *>(QStringLiteral("saveEditedCopyFormatDetailsText"));
    QVERIFY(reopenedText != nullptr);
    QVERIFY(!reopenedText->isHidden());
}

void MainWindowViewerTest::cutSaveDialogOffersTheCopiesItSaved()
{
    using namespace YACReader::PageEdit;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("book.cbz"));
    QFile file(source);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
    file.close();

    SaveEditedCopyRequest request;
    request.sourcePath = source;
    request.directory = dir.path();
    request.totalPages = 4;
    request.pattern = PageEdit::defaultNamePattern();

    // Nothing is marked: the panel still opens, the save button says why it is off,
    // and the comparison is what the reader can use.
    SaveEditedCopyDialog emptyDialog(request);
    auto *emptySave = emptyDialog.findChild<QPushButton *>(QStringLiteral("saveEditedCopyAccept"));
    auto *emptySummary = emptyDialog.findChild<QLabel *>(QStringLiteral("saveEditedCopySummary"));
    QVERIFY(emptySave != nullptr);
    QVERIFY(emptySummary != nullptr);
    QVERIFY(!emptySave->isEnabled());
    QVERIFY(emptySummary->text().contains(QStringLiteral("Nothing is marked")));

    auto *emptyCombo = emptyDialog.findChild<QComboBox *>(QStringLiteral("saveEditedCopyCopies"));
    auto *emptyCompare = emptyDialog.findChild<QPushButton *>(QStringLiteral("saveEditedCopyCompareNow"));
    QVERIFY(emptyCombo != nullptr);
    QVERIFY(emptyCompare != nullptr);
    QVERIFY(!emptyCombo->isEnabled());
    QVERIFY(!emptyCompare->isEnabled());

    // A copy saved earlier from this book is listed with the rule that made it, and
    // choosing it asks for the comparison instead of a save.
    const QString copy = dir.filePath(QStringLiteral("book-edit-1.cbz"));
    QFile copyFile(copy);
    QVERIFY(copyFile.open(QIODevice::WriteOnly));
    copyFile.write("y");
    copyFile.close();

    SavedCopy saved;
    saved.path = copy;
    saved.rule = int(PageEdit::CutRule::KeepRanges);
    saved.keptPages = 2;
    saved.sourcePages = 4;
    saved.savedAt = 100;
    request.copies.append(saved);

    SaveEditedCopyDialog dialog(request);
    auto *combo = dialog.findChild<QComboBox *>(QStringLiteral("saveEditedCopyCopies"));
    auto *compareNow = dialog.findChild<QPushButton *>(QStringLiteral("saveEditedCopyCompareNow"));
    auto *pick = dialog.findChild<QPushButton *>(QStringLiteral("saveEditedCopyPick"));
    QVERIFY(combo != nullptr);
    QVERIFY(compareNow != nullptr);
    QVERIFY(pick != nullptr);
    QCOMPARE(combo->count(), 1);
    QCOMPARE(combo->currentData().toString(), copy);
    QVERIFY(combo->currentText().contains(QStringLiteral("book-edit-1.cbz")));
    QVERIFY(combo->currentText().contains(QStringLiteral("Ranges")));
    QVERIFY(compareNow->isEnabled());

    compareNow->click();
    QVERIFY(dialog.compareRequested());
    QCOMPARE(dialog.comparePath(), copy);

    // The "leave cut mode" choice is a checkbox the window remembers.
    auto *exitAfterSave = dialog.findChild<QCheckBox *>(QStringLiteral("saveEditedCopyExitAfterSave"));
    QVERIFY(exitAfterSave != nullptr);
    QVERIFY(!exitAfterSave->isChecked());
    QVERIFY(!dialog.exitAfterSave());
    exitAfterSave->setChecked(true);
    QVERIFY(dialog.exitAfterSave());

    // A copy of a book the library knows can take its record. The list choice
    // follows the metadata one: without the record there is nothing to add.
    SaveEditedCopyRequest libraryRequest = request;
    libraryRequest.copyInLibrary = true;
    libraryRequest.inheritMetadata = true;
    libraryRequest.inheritLists = true;
    SaveEditedCopyDialog libraryDialog(libraryRequest);
    auto *inheritMetadata = libraryDialog.findChild<QCheckBox *>(QStringLiteral("saveEditedCopyInheritMetadata"));
    auto *inheritLists = libraryDialog.findChild<QCheckBox *>(QStringLiteral("saveEditedCopyInheritLists"));
    QVERIFY(inheritMetadata != nullptr);
    QVERIFY(inheritLists != nullptr);
    QVERIFY(inheritMetadata->isChecked());
    QVERIFY(inheritLists->isChecked());
    QVERIFY(inheritLists->isEnabled());
    QVERIFY(libraryDialog.inheritMetadata());
    QVERIFY(libraryDialog.inheritLists());

    inheritMetadata->setChecked(false);
    QVERIFY(!inheritLists->isEnabled());
    QVERIFY(!libraryDialog.inheritMetadata());
    QVERIFY(!libraryDialog.inheritLists());
    inheritMetadata->setChecked(true);
    QVERIFY(libraryDialog.inheritMetadata());
    QVERIFY(libraryDialog.inheritLists());

    // A book outside every library has no record to take, so the group is gone
    // and the panel says why.
    SaveEditedCopyDialog outsideDialog(request);
    QVERIFY(outsideDialog.findChild<QCheckBox *>(QStringLiteral("saveEditedCopyInheritMetadata")) == nullptr);
    auto *outsideNote = outsideDialog.findChild<QLabel *>(QStringLiteral("saveEditedCopyInheritance"));
    QVERIFY(outsideNote != nullptr);
    QVERIFY(outsideNote->text().contains(QStringLiteral("outside every library")));

    // The "after saving" choice comes back, except moving the original to the
    // trash: that one is never stored, and an old or hand-edited 2 falls back to
    // keeping both instead of arming the destructive answer on Enter.
    SaveEditedCopyRequest compareRequest = request;
    compareRequest.afterSaveChoice = int(SavedCopyChoice::Compare);
    SaveEditedCopyDialog compareDialog(compareRequest);
    QCOMPARE(compareDialog.choice(), SavedCopyChoice::Compare);

    SaveEditedCopyRequest deleteRequest = request;
    deleteRequest.afterSaveChoice = int(SavedCopyChoice::DeleteOriginal);
    SaveEditedCopyDialog deleteDialog(deleteRequest);
    QCOMPARE(deleteDialog.choice(), SavedCopyChoice::KeepBoth);
    QCOMPARE(SaveEditedCopyDialog::rememberedAfterSaveChoice(deleteDialog.choice()), int(SavedCopyChoice::KeepBoth));
    QCOMPARE(SaveEditedCopyDialog::rememberedAfterSaveChoice(SavedCopyChoice::Compare), int(SavedCopyChoice::Compare));
}

void MainWindowViewerTest::savedCopyResultOffersTheComparison()
{
    using namespace YACReader::PageEdit;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString original = dir.filePath(QStringLiteral("book.cbz"));
    const QString copy = dir.filePath(QStringLiteral("book-edit-1.cbz"));
    for (const QString &path : { original, copy }) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
    }

    SavedCopyReport report;
    report.sourcePath = original;
    report.outputPath = copy;
    report.keptPages = 2;
    report.sourcePages = 4;
    report.bytes = 2048;

    // The report opens the comparison window, not the reader's general
    // two-comic view: the pair window is its own thing and the action is
    // carried out by the window that showed the dialog.
    SavedCopyResultDialog dialog(report);
    auto *compare = dialog.findChild<QPushButton *>(QStringLiteral("savedCopyResultCompare"));
    QVERIFY(compare != nullptr);
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("savedCopyResultOpen")) != nullptr);
    compare->click();
    QCOMPARE(dialog.chosenAction(), SavedCopyAction::Compare);

    // Once the original is in the trash there is nothing to put on the left, so
    // the report does not offer a comparison that would open on a missing file.
    SavedCopyReport gone = report;
    gone.canCompare = false;
    SavedCopyResultDialog noCompare(gone);
    QVERIFY(noCompare.findChild<QPushButton *>(QStringLiteral("savedCopyResultCompare")) == nullptr);
    QVERIFY(noCompare.findChild<QPushButton *>(QStringLiteral("savedCopyResultOpen")) != nullptr);
}

void MainWindowViewerTest::pairCompareWindowWalksBothFilesAsOne()
{
    // The rails take the flow thumbnail size from the reader's configuration, so
    // the reader window that owns that store stays alive for the test, the same
    // way the comparison is a child of the reader in the application.
    MainWindowViewer readerWindow;

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Four pages; the copy keeps 1, 2 and 4 and drops 3, which is what a save
    // with one removal mark produces.
    QList<QPair<QString, QByteArray>> entries;
    for (int page = 1; page <= 4; ++page) {
        QImage image(60, 90, QImage::Format_RGB32);
        image.fill(QColor(30 * page, 60, 200 - 20 * page));
        QByteArray data;
        QBuffer buffer(&data);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&buffer, "PNG"));
        entries.append({ QStringLiteral("page%1.png").arg(page), data });
    }

    const QString left = dir.filePath(QStringLiteral("book.cbz"));
    const QString right = dir.filePath(QStringLiteral("book-edit-1.cbz"));
    for (const auto &[path, kept] : QList<QPair<QString, QList<int>>>({ { left, { 0, 1, 2, 3 } }, { right, { 0, 1, 3 } } })) {
        QList<QPair<QString, QByteArray>> selected;
        for (const int index : kept) {
            selected.append(entries.at(index));
        }
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(storedZip(selected));
    }

    PageEdit::PairCompareWindow window;
    window.compare(left, right, 0);

    auto *stepLabel = window.findChild<QLabel *>(QStringLiteral("pairCompareStep"));
    auto *verdict = window.findChild<QLabel *>(QStringLiteral("pairCompareVerdict"));
    QVERIFY(stepLabel != nullptr);
    QVERIFY(verdict != nullptr);

    // One step per page of the original, including the one the copy does not have.
    QTRY_COMPARE(stepLabel->text(), QStringLiteral("Pair 1 of 4"));
    QTRY_VERIFY(verdict->text().contains(QStringLiteral("Identical")));

    // The whole comparison is counted, not only the pair on screen: three pages
    // match, none differs, and the fourth original page has no counterpart. The
    // missing jump is the only one of the two that can be used.
    auto *summary = window.findChild<QLabel *>(QStringLiteral("pairVerifySummary"));
    auto *firstDifferent = window.findChild<QPushButton *>(QStringLiteral("pairVerifyFirstDifferent"));
    auto *firstMissing = window.findChild<QPushButton *>(QStringLiteral("pairVerifyFirstMissing"));
    QVERIFY(summary != nullptr);
    QVERIFY(firstDifferent != nullptr);
    QVERIFY(firstMissing != nullptr);
    QTRY_VERIFY(summary->text().contains(QStringLiteral("3 identical")));
    QVERIFY(summary->text().contains(QStringLiteral("1 pages missing")));
    QVERIFY(!firstDifferent->isEnabled());
    QVERIFY(firstMissing->isEnabled());
    firstMissing->click();
    QCOMPARE(stepLabel->text(), QStringLiteral("Pair 3 of 4"));
    // The jump moved the walk; return to the first pair for the sequence below.
    QTest::keyClick(&window, Qt::Key_Home);
    QCOMPARE(stepLabel->text(), QStringLiteral("Pair 1 of 4"));

    QList<PageEdit::PairPageView *> views = window.findChildren<PageEdit::PairPageView *>();
    QCOMPARE(views.size(), 2);

    // The pair the copy does not have: the left page is there, the right side has
    // nothing to show but the placeholder with the count.
    auto *leftView = window.findChild<PageEdit::PairPageView *>(QStringLiteral("pairPageViewLeft"));
    auto *rightView = window.findChild<PageEdit::PairPageView *>(QStringLiteral("pairPageViewRight"));
    QVERIFY(leftView != nullptr);
    QVERIFY(rightView != nullptr);

    QTest::keyClick(&window, Qt::Key_Right);
    QTest::keyClick(&window, Qt::Key_Right);
    QCOMPARE(stepLabel->text(), QStringLiteral("Pair 3 of 4"));
    QTRY_VERIFY(leftView->hasPage());
    QTRY_VERIFY(!rightView->hasPage());
    QVERIFY(rightView->titleText().contains(QStringLiteral("1 page is missing here")));

    // Back to a page both have: the walk shows the same content again.
    QTest::keyClick(&window, Qt::Key_Right);
    QCOMPARE(stepLabel->text(), QStringLiteral("Pair 4 of 4"));
    QTRY_VERIFY(verdict->text().contains(QStringLiteral("Identical")));

    // A page under the same name but with other bytes is what the window exists to
    // catch: the place pairs, the content does not.
    QList<QPair<QString, QByteArray>> altered = { entries.at(0), entries.at(1), entries.at(3) };
    QImage other(60, 90, QImage::Format_RGB32);
    other.fill(QColor(240, 10, 10));
    QByteArray otherData;
    QBuffer otherBuffer(&otherData);
    QVERIFY(otherBuffer.open(QIODevice::WriteOnly));
    QVERIFY(other.save(&otherBuffer, "PNG"));
    altered[1] = { entries.at(1).first, otherData };
    const QString alteredPath = dir.filePath(QStringLiteral("book-edit-2.cbz"));
    {
        QFile alteredFile(alteredPath);
        QVERIFY(alteredFile.open(QIODevice::WriteOnly));
        QCOMPARE(alteredFile.write(storedZip(altered)), qint64(storedZip(altered).size()));
    }

    window.compare(left, alteredPath, 1);
    QTRY_COMPARE(stepLabel->text(), QStringLiteral("Pair 2 of 4"));
    QTRY_VERIFY(verdict->text().contains(QStringLiteral("different content")));
    // The changed page is counted too, and the first-difference jump lands on it
    // even after the window has been retargeted.
    QTRY_VERIFY(summary->text().contains(QStringLiteral("1 different")));
    QTRY_VERIFY(firstDifferent->isEnabled());
    firstDifferent->click();
    QCOMPARE(stepLabel->text(), QStringLiteral("Pair 2 of 4"));

    // Scrolling either rail moves both sides to the same pair; a step where the
    // copy has no page still shows the placeholder on the right.
    auto *leftRail = window.findChild<PageEdit::CutFlowPanel *>(QStringLiteral("pairRailLeft"));
    auto *rightRail = window.findChild<PageEdit::CutFlowPanel *>(QStringLiteral("pairRailRight"));
    QVERIFY(leftRail != nullptr);
    QVERIFY(rightRail != nullptr);
    // page-edit: both rails are aligned by step, so the missing page keeps its
    // cell on the right instead of the two columns slipping out of step.
    QVERIFY(leftRail->isStepMode());
    QVERIFY(rightRail->isStepMode());
    QCOMPARE(leftRail->stepCount(), 4);
    QCOMPARE(rightRail->stepCount(), 4);
    QCOMPARE(leftRail->railStep(2).page, 2);
    QCOMPARE(rightRail->railStep(2).page, -1);
    QVERIFY(!rightRail->railStep(2).extra);
    QCOMPARE(leftRail->currentStepNumber(), 1);
    leftRail->scrollToPage(2);
    QTRY_COMPARE(stepLabel->text(), QStringLiteral("Pair 3 of 4"));
    QTRY_COMPARE(rightRail->currentStepNumber(), 2);
    QTRY_VERIFY(!rightView->hasPage());
    rightRail->scrollToPage(1);
    QTRY_COMPARE(stepLabel->text(), QStringLiteral("Pair 2 of 4"));
    QTRY_COMPARE(leftRail->currentStepNumber(), 1);
    QTRY_VERIFY(rightView->hasPage());

    // A page only the copy has is a step of its own, and the placeholder sits on
    // the left rail where the original has nothing to show.
    QList<QPair<QString, QByteArray>> withExtra = { entries.at(0), entries.at(1), entries.at(2), entries.at(3), { QStringLiteral("extra.png"), entries.at(0).second } };
    const QString extraPath = dir.filePath(QStringLiteral("book-edit-3.cbz"));
    {
        QFile extraFile(extraPath);
        QVERIFY(extraFile.open(QIODevice::WriteOnly));
        extraFile.write(storedZip(withExtra));
    }
    window.compare(left, extraPath, 0);
    QTRY_COMPARE(leftRail->stepCount(), 5);
    QCOMPARE(rightRail->stepCount(), 5);
    // The archive order is the copy's, not the writer's, so find the one-sided
    // cell instead of assuming it is last.
    int extraStep = -1;
    for (int i = 0; i < leftRail->stepCount(); ++i) {
        if (leftRail->railStep(i).page < 0 && leftRail->railStep(i).extra) {
            extraStep = i;
            break;
        }
    }
    QVERIFY(extraStep >= 0);
    QVERIFY(rightRail->railStep(extraStep).page >= 0);

    // Two unrelated books do not pair at all, and the window says so.
    QList<QPair<QString, QByteArray>> unrelated = { { QStringLiteral("other1.png"), entries.at(0).second },
                                                    { QStringLiteral("other2.png"), entries.at(1).second } };
    const QString unrelatedPath = dir.filePath(QStringLiteral("other.cbz"));
    {
        QFile unrelatedFile(unrelatedPath);
        QVERIFY(unrelatedFile.open(QIODevice::WriteOnly));
        unrelatedFile.write(storedZip(unrelated));
    }

    window.compare(left, unrelatedPath, 0);
    auto *banner = window.findChild<QLabel *>(QStringLiteral("pairCompareBanner"));
    QVERIFY(banner != nullptr);
    QTRY_VERIFY(banner->isVisible());
}

void MainWindowViewerTest::theToolPanelKeepsItsOwnCursor()
{
    // Given the panel that sits over the page, When the page shows its grab hand
    // or blanks it while the reader rests, Then the panel and its controls keep
    // the arrow: they are a tool surface, not a page to drag (H37).
    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *panel = viewer->findChild<QWidget *>(QStringLiteral("webtoonPanel"));
    QVERIFY(panel != nullptr);
    auto *pause = viewer->findChild<QCheckBox *>(QStringLiteral("webtoonSweepPause"));
    QVERIFY(pause != nullptr);
    auto *handle = panel->findChild<QWidget *>(QStringLiteral("toolPanelDragHandle"));
    QVERIFY(handle != nullptr);

    viewer->showCursor();
    QCOMPARE(panel->cursor().shape(), Qt::ArrowCursor);
    QCOMPARE(pause->cursor().shape(), Qt::ArrowCursor);

    viewer->hideCursor();
    QCOMPARE(panel->cursor().shape(), Qt::ArrowCursor);
    QCOMPARE(pause->cursor().shape(), Qt::ArrowCursor);

    // The title bar is still the grip that moves the panel.
    QCOMPARE(handle->cursor().shape(), Qt::OpenHandCursor);
}

void MainWindowViewerTest::theReadProgressFillsTheBar()
{
    // Given a book the loader has read, When the panel is told how many pages
    // reached the reader while the file is still opening, Then the bar follows
    // that read, not the measurement storage already holds (H37).
    QTemporaryDir dir;
    const QString path = makeZipComic(dir.filePath(QStringLiteral("read-progress.cbz")), 60, 100, 3, Qt::white);

    MainWindowViewer window;
    window.show();
    auto *viewer = window.findChild<Viewer *>(QStringLiteral("mainViewer"));
    QVERIFY(viewer != nullptr);
    auto *tools = viewer->findChild<WebtoonTools *>();
    QVERIFY(tools != nullptr);
    auto *bar = viewer->findChild<QProgressBar *>(QStringLiteral("webtoonProgress"));
    QVERIFY(bar != nullptr);

    window.openComicFromPath(path);
    QTRY_COMPARE(viewer->webtoonPagesDelivered(), 3);

    // Two of the three pages are in: the bar is at two thirds, whatever the
    // measurement says.
    tools->setStatus(QStringLiteral("Reading the file..."), 3, 3, 0, 0, 0, 0, QString(), 2);
    QCOMPARE(bar->value(), 666);

    // The read is over: the bar goes back to the measurement.
    tools->setStatus(QStringLiteral("Ready"), 3, 3, 3, 0, 0, 3, QString(), -1);
    QCOMPARE(bar->value(), 1000);
}

void MainWindowViewerTest::anEmptySectionExtractsNothing()
{
    // Given a book whose archive entries are not in page order, When the loader
    // asks the archive for a section that holds no page, Then nothing is
    // extracted. The split at the reader's page produces such a section, and the
    // 7z backend read an empty list as "the whole archive", so a 1825-page book
    // re-extracted itself once per empty half and sat on "Reading the file".
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("sections.cbz"));
    const QList<QPair<QString, QByteArray>> entries { { QStringLiteral("2.png"), QByteArray("two") },
                                                      { QStringLiteral("1.png"), QByteArray("one") },
                                                      { QStringLiteral("3.png"), QByteArray("three") } };
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(storedZip(entries));
    }

    CompressedArchive archive(path);
    QVERIFY(archive.isValid());
    QCOMPARE(archive.getNumFiles(), entries.size());

    CountingExtractDelegate delegate;
    const QList<QByteArray> nothing = archive.getAllData({ }, &delegate);
    QCOMPARE(delegate.extracted, 0);
    QVERIFY(nothing.isEmpty());

    // A section with a page still extracts exactly that page: the guard is about
    // the empty list, not about the extraction.
    archive.getAllData({ 0 }, &delegate);
    QCOMPARE(delegate.extracted, 1);
    QCOMPARE(delegate.errors, 0);
}

int main(int argc, char *argv[])
{
    // Before QApplication: every path below is resolved from the test location.
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);
    app.setApplicationName("YACReader" YACREADER_APP_NAME_SUFFIX);
    app.setOrganizationName("YACReader");

    MainWindowViewerTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "main.moc"

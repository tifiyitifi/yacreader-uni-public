#include "compare/dupl/dupl_analyzer.h"
#include "compare/dupl/dupl_comparer.h"
#include "compare/dupl/dupl_difference.h"
#include "compare/dupl/dupl_export.h"
#include "compare/dupl/dupl_export_plan.h"
#include "compare/dupl/dupl_export_settings.h"
#include "compare/dupl/dupl_feature.h"
#include "compare/dupl/dupl_matcher.h"
#include "compare/dupl/dupl_merge.h"
#include "compare/dupl/dupl_results_model.h"
#include "compare/dupl/dupl_session.h"
#include "compare/dupl/dupl_session_store.h"
#include "compare/dupl/dupl_settings.h"
#include "compare/dupl/dupl_snapshot_page_source.h"
#include "zip_writer.h"

#include <QBuffer>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QSettings>
#include <QTemporaryDir>
#include <QVector>
#include <QtTest>

#include <algorithm>
#include <cstring>

using namespace YACReader::Compare::Dupl;
using YACReader::ZipWriter;

namespace {

QImage solidPage(int width, int height, int value)
{
    QImage image(width, height, QImage::Format_Grayscale8);
    for (int y = 0; y < height; ++y) {
        std::memset(image.scanLine(y), value, static_cast<size_t>(width));
    }
    return image;
}

// Paints a block over a copy of the page. The copy detaches on scanLine().
QImage withBlock(const QImage &source, const QRect &rect, int value)
{
    QImage image = source;
    for (int y = rect.top(); y <= rect.bottom() && y < image.height(); ++y) {
        std::memset(image.scanLine(y) + rect.left(), value, static_cast<size_t>(rect.width()));
    }
    return image;
}

QImage coloredPage(int width, int height, int red, int green, int blue)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(qRgb(red, green, blue));
    return image;
}

// A deterministic page with no structure the comparer could latch onto.
QImage noisePage(int width, int height, quint32 seed)
{
    QImage image(width, height, QImage::Format_Grayscale8);
    quint32 state = seed;
    for (int y = 0; y < height; ++y) {
        uchar *line = image.scanLine(y);
        for (int x = 0; x < width; ++x) {
            state = state * 1664525u + 1013904223u;
            line[x] = static_cast<uchar>(state >> 24);
        }
    }
    return image;
}

// A white page with the given picture pasted on it, at `at`. The margin around the picture is
// what a scan of the same page carries, and what the content box has to look through.
QImage pageWith(const QSize &size, const QImage &picture, const QPoint &at)
{
    QImage image(size, QImage::Format_Grayscale8);
    image.fill(255);
    for (int y = 0; y < picture.height(); ++y) {
        std::memcpy(image.scanLine(at.y() + y) + at.x(), picture.constScanLine(y),
                    static_cast<size_t>(picture.width()));
    }
    return image;
}

// A book whose pages are whatever the test puts in it.
class FakeSource : public PageSource
{
public:
    explicit FakeSource(QVector<QImage> pages)
        : pages(std::move(pages))
    {
    }

    int pageCount() const override { return pages.size(); }
    QImage pageImage(int page) override { return pages.value(page); }

private:
    QVector<QImage> pages;
};

}

class CompareDuplTest : public QObject
{
    Q_OBJECT

private slots:
    void identicalPagesCompareEqual();
    void smallChangeStaysBelowThreshold();
    void differentPagesAreRejected();
    void fastThumbnailPrunesFirst();
    void ratioControlRejectsTransposedPage();
    void sizeControlRequiresEqualDimensions();
    void typeControlRequiresEqualTypes();
    void ignoreFrameMasksTheBorder();
    void ssimAcceptsNearIdenticalAndRejectsDifferent();
    void shiftToleranceFindsACroppedPage();
    void shiftToleranceKeepsTheDirectResult();
    void shiftToleranceStaysWithinTheGates();
    void shiftToleranceDoesNotRescueDifferentPages();
    void shiftSearchIsPartOfTheDetection();
    void pixelDifferenceNeedsEqualHashAndSize();
    void sizeFilterUsesTheMinimumAndMaximum();
    void paramsMatchAntiDuplBudgets();
    void reducedSizeSnapsToTheOfferedValues();
    void ignoreFrameWidthIsAPercentage();
    void settingsClampIntoTheirRanges();
    void settingsRoundTripThroughQSettings();
    void presetsHaveTheDecidedValues();
    void presetSurvivesTheSettingsFile();

    void differenceOfIdenticalPagesIsEmpty();
    void differenceIgnoresMarginsAndCrop();
    void differenceIgnoresAStrayMark();
    void differenceFindsARedrawnBlock();
    void differenceCapsTheBoxes();
    void differenceSensitivityIsMonotonic();
    void differenceThresholdFollowsTheSensitivity();
    void contentBoxFallsBackToThePage();
    void differenceMapsBoxesBackToEachPage();
    void differenceKeepsARedrawnPanelToOneBox();
    void selectedCellsNeedStrongPixels();
    void selectedCellsIgnoreAFaintCell();

    void matchBooksListsTheKnownPairs();
    void matchBooksToleratesACroppedPage();
    void greedyLockKeepsOnePagePerSide();
    void greedyLockPrefersTheCloserPage();
    void matchOrderIsStable();
    void emptyBookGivesNoPairs();

    void analyzeBuildsTheFeaturesOfBothBooks();
    void analyzeSkipsMissingAndSmallPages();
    void analyzeReportsProgressAndCanBeCancelled();
    void analyzerReportsFromTheCallersThread();
    void aCancelledRunDeliversNothing();
    void snapshotSourceDecodesAndReleasesItsPages();
    void snapshotSourceReportsMissingPages();

    void sessionGroupsChainIntoOne();
    void sessionGroupsAreNumberedInReadingOrder();
    void sessionPairsAreFoundInBookOrderOnly();
    void sessionMarksSurviveANewRun();
    void sessionKeepsSaveAndDeleteMarksApart();
    void selectedBookPagesFollowExportContent();
    void exportedMergedOrderFallsBackWithoutCurrentRun();
    void exportedOrderFollowsTheManualOrderNotTheAnalysis();
    void defaultMergeOrderPrefersTheLeftPage();
    void exportedPageNamesUseTheExportCountWidth();
    void runtimeExportPlanSurvivesInProcessOnly();
    void exportSettingsKeepThreeSetsApart();
    void invalidExportSettingsFallBackToTheDeclaredDefaults();
    void exportPathsFollowTheSlotAndNeverOverwrite();
    void sessionGroupsCanLeaveOutMistakes();
    void sessionStoreRoundTrip();
    void sessionStoreTurnsThePairAround();
    void sameNamesInDifferentFoldersGetTheirOwnSession();

    void resultsModelStartsWithTheFirstPair();
    void resultsModelListsThePairsInPaneOrder();
    void resultsModelShowsAPairPerRow();
    void resultsModelMarksDeletedPagesAndTheMistakeRow();
    void resultsModelSortsByDifferenceBothWays();
    void resultsModelSortsPagesByNumber();
    void resultsModelKeepsTheOrderAcrossARebuild();

    void mergedPageOrderPlacesGroupsWhereTheyAreRead();
    void mergedPageOrderDropsTheMarkedPages();
    void mergedPageOrderCutsTheMistakePairs();
    void mergedPageOrderOrdersGroupsAroundTheLockedPair();
    void suffixOfSniffsTheImageType();
    void zipWriterWritesAStoredArchive();
    void mergedFilePathDoesNotOverwrite();
};

void CompareDuplTest::identicalPagesCompareEqual()
{
    Settings settings;
    const QImage page = noisePage(320, 480, 42);
    const Feature first = buildFeature(page, settings);
    const Feature second = buildFeature(page, settings);

    QVERIFY(first.valid);
    QCOMPARE(first.side, 32);
    QCOMPARE(first.main.size(), 32 * 32);
    QCOMPARE(first.pixelHash, second.pixelHash);

    const CompareOutcome outcome = compare(first, second, settings);
    QVERIFY(outcome.accepted);
    QCOMPARE(outcome.difference, 0.0);
}

void CompareDuplTest::smallChangeStaysBelowThreshold()
{
    Settings settings;
    const QImage page = solidPage(256, 256, 128);
    const Feature first = buildFeature(page, settings);
    // 32x32 pixels of a 256x256 page is exactly 4x4 pixels of the 32x32 thumbnail.
    const Feature changed = buildFeature(withBlock(page, QRect(0, 0, 32, 32), 118), settings);

    QVERIFY(first.pixelHash != changed.pixelHash);

    const CompareOutcome outcome = compare(first, changed, settings);
    QVERIFY(outcome.accepted);
    QVERIFY2(outcome.difference > 0.0, qPrintable(QString::number(outcome.difference)));
    QVERIFY2(outcome.difference <= settings.threshold(), qPrintable(QString::number(outcome.difference)));
}

void CompareDuplTest::differentPagesAreRejected()
{
    Settings settings;
    const Feature first = buildFeature(noisePage(256, 256, 1), settings);
    const Feature second = buildFeature(noisePage(256, 256, 2), settings);

    QVERIFY(!compare(first, second, settings).accepted);
}

void CompareDuplTest::fastThumbnailPrunesFirst()
{
    Settings settings;
    const Feature first = buildFeature(solidPage(256, 256, 128), settings);
    Feature second = first;
    // The reduced images are equal; only the 4x4 thumbnail differs, which is exactly the
    // pair the fast pruning of adImageComparer.cpp:170-174 is there to throw away.
    second.fast.fill(0);

    QVERIFY(!compare(first, second, settings).accepted);
}

void CompareDuplTest::ratioControlRejectsTransposedPage()
{
    Settings settings;
    const Feature wide = buildFeature(solidPage(400, 600, 128), settings);
    const Feature tall = buildFeature(solidPage(600, 400, 128), settings);
    const Feature half = buildFeature(solidPage(200, 300, 128), settings);

    // adImageData.cpp:160-175 with ratioResolution 32: 32 - 400*32/600 and its negative.
    QCOMPARE(wide.ratio, 11);
    QCOMPARE(tall.ratio, -11);
    QCOMPARE(half.ratio, 11);

    QVERIFY(!compare(wide, tall, settings).accepted);
    // The same shape at half the size has the same ratio and passes; sizeControl is off.
    QVERIFY(compare(wide, half, settings).accepted);

    Settings withoutRatio = settings;
    withoutRatio.ratioControl = false;
    QVERIFY(compare(wide, tall, withoutRatio).accepted);
}

void CompareDuplTest::sizeControlRequiresEqualDimensions()
{
    Settings settings;
    settings.sizeControl = true;
    const Feature wide = buildFeature(solidPage(400, 600, 128), settings);
    const Feature half = buildFeature(solidPage(200, 300, 128), settings);

    QVERIFY(!compare(wide, half, settings).accepted);

    settings.sizeControl = false;
    QVERIFY(compare(wide, half, settings).accepted);
}

void CompareDuplTest::typeControlRequiresEqualTypes()
{
    Settings settings;
    settings.typeControl = true;
    const QImage page = solidPage(256, 256, 128);
    Feature first = buildFeature(page, settings);
    Feature second = buildFeature(page, settings);
    first.imageType = 1;
    second.imageType = 2;

    QVERIFY(!compare(first, second, settings).accepted);

    settings.typeControl = false;
    QVERIFY(compare(first, second, settings).accepted);
}

void CompareDuplTest::ignoreFrameMasksTheBorder()
{
    Settings settings;
    Feature base;
    base.side = settings.reducedImageSize;
    base.sourceSize = QSize(320, 480);
    base.main.fill(128, base.side * base.side);
    finalizeFeature(base, settings);
    base.valid = true;

    // A variant that only differs in the outer ring of four thumbnail pixels, the frame a
    // scan has around the artwork.
    Feature ring = base;
    for (int y = 0; y < ring.side; ++y) {
        for (int x = 0; x < ring.side; ++x) {
            if (x < 4 || y < 4 || x >= ring.side - 4 || y >= ring.side - 4) {
                ring.main[y * ring.side + x] = 0;
            }
        }
    }
    finalizeFeature(ring, settings);
    ring.pixelHash = base.pixelHash + 1;

    QVERIFY(!compare(base, ring, settings).accepted);

    // 12% of 32 is 3.84, and AntiDupl rounds the frame up to 4 pixels.
    Settings withFrame = settings;
    withFrame.ignoreFrameWidth = 12;
    QCOMPARE(withFrame.ignoreFramePixels(), 4);

    finalizeFeature(base, withFrame);
    finalizeFeature(ring, withFrame);
    const CompareOutcome outcome = compare(base, ring, withFrame);
    QVERIFY(outcome.accepted);
    QVERIFY2(qAbs(outcome.difference - 0.0001) < 1e-9, qPrintable(QString::number(outcome.difference)));
}

void CompareDuplTest::ssimAcceptsNearIdenticalAndRejectsDifferent()
{
    Settings settings;
    settings.algorithm = Algorithm::Ssim;

    const QImage page = solidPage(256, 256, 128);
    const Feature first = buildFeature(page, settings);
    const Feature same = buildFeature(page, settings);

    const CompareOutcome identical = compare(first, same, settings);
    QVERIFY(identical.accepted);
    QCOMPARE(identical.difference, 0.0);

    const Feature changed = buildFeature(withBlock(page, QRect(0, 0, 32, 32), 118), settings);
    const CompareOutcome near = compare(first, changed, settings);
    QVERIFY(near.accepted);
    QVERIFY2(near.difference > 0.0, qPrintable(QString::number(near.difference)));
    QVERIFY2(near.difference <= settings.threshold(), qPrintable(QString::number(near.difference)));

    const Feature noise = buildFeature(noisePage(256, 256, 9), settings);
    QVERIFY(!compare(first, noise, settings).accepted);
}

// compare-dupl: the same picture on the same page, put down a few pixels away, is a pair at
// that offset and a different page without it. 24 pixels of a 400 pixel page are the 1.9
// pixels the 32 pixel thumbnail can still resolve.
void CompareDuplTest::shiftToleranceFindsACroppedPage()
{
    Settings settings;
    const QImage picture = solidPage(160, 160, 0);
    const QImage page = pageWith(QSize(400, 400), picture, QPoint(120, 120));
    const QImage shiftedPage = pageWith(QSize(400, 400), picture, QPoint(144, 120));

    const Feature first = buildFeature(page, settings);
    const Feature shifted = buildFeature(shiftedPage, settings);
    QVERIFY(first.valid);
    QVERIFY(shifted.valid);
    QCOMPARE(first.sourceSize, shifted.sourceSize);
    QCOMPARE(first.ratio, shifted.ratio);

    // The direct comparison sees the moved edge and gives up.
    QVERIFY(!compare(first, shifted, settings).accepted);

    // The tolerance finds it at that offset, with a difference the threshold accepts.
    const CompareOutcome tolerant = compareTolerant(first, shifted, settings);
    QVERIFY(tolerant.accepted);
    QVERIFY2(tolerant.difference <= settings.threshold(),
             qPrintable(QString::number(tolerant.difference)));

    // The setting is what turns it off, and off means the direct comparison alone.
    Settings without = settings;
    without.shiftSearch = false;
    QVERIFY(!compareTolerant(first, shifted, without).accepted);
}

// compare-dupl: the tolerance only adds pairs. A pair the direct comparison accepts comes back
// with exactly the same difference, so the results of an earlier run do not move.
void CompareDuplTest::shiftToleranceKeepsTheDirectResult()
{
    Settings settings;
    const QImage page = solidPage(256, 256, 128);
    const Feature first = buildFeature(page, settings);
    const Feature changed = buildFeature(withBlock(page, QRect(0, 0, 32, 32), 118), settings);

    const CompareOutcome direct = compare(first, changed, settings);
    const CompareOutcome tolerant = compareTolerant(first, changed, settings);
    QVERIFY(direct.accepted);
    QVERIFY(tolerant.accepted);
    QCOMPARE(tolerant.difference, direct.difference);
}

// compare-dupl: an offset does not jump the gates of the comparison. Another shape, another
// size under the size check, another type: no small move makes those the same page.
void CompareDuplTest::shiftToleranceStaysWithinTheGates()
{
    Settings settings;
    const Feature wide = buildFeature(solidPage(400, 600, 128), settings);
    const Feature tall = buildFeature(solidPage(600, 400, 128), settings);
    QVERIFY(!compareTolerant(wide, tall, settings).accepted);

    Settings sized = settings;
    sized.sizeControl = true;
    const Feature half = buildFeature(solidPage(200, 300, 128), settings);
    QVERIFY(!compareTolerant(wide, half, sized).accepted);

    Settings typed = settings;
    typed.typeControl = true;
    Feature first = buildFeature(solidPage(256, 256, 128), settings);
    Feature second = first;
    first.imageType = 1;
    second.imageType = 2;
    QVERIFY(!compareTolerant(first, second, typed).accepted);
}

// compare-dupl: two pages that have nothing to do with each other stay apart. The tolerance is
// for a page that is already close, not for a search through every pair.
void CompareDuplTest::shiftToleranceDoesNotRescueDifferentPages()
{
    Settings settings;
    const Feature first = buildFeature(noisePage(256, 256, 1), settings);
    const Feature second = buildFeature(noisePage(256, 256, 2), settings);
    QVERIFY(!compareTolerant(first, second, settings).accepted);
}

// compare-dupl: the tolerance is part of the detection, so it decides whether the pairs of the
// last run still describe the settings. The red boxes are not: they draw pairs already found.
void CompareDuplTest::shiftSearchIsPartOfTheDetection()
{
    Settings settings;
    QVERIFY(settings.shiftSearch);
    QVERIFY(sameDetection(settings, settings));

    Settings moved = settings;
    moved.shiftSearch = false;
    QVERIFY(!sameDetection(settings, moved));

    moved = settings;
    moved.highlightSensitivity = 30;
    QVERIFY(sameDetection(settings, moved));
}

void CompareDuplTest::pixelDifferenceNeedsEqualHashAndSize()
{
    Settings settings;
    const Feature first = buildFeature(solidPage(256, 256, 128), settings);

    QCOMPARE(pixelDifference(first, first, 0.0), 0.0);

    Feature otherHash = first;
    otherHash.pixelHash = first.pixelHash + 1;
    QCOMPARE(pixelDifference(first, otherHash, 0.0), 0.0001);
    // A metric above the floor survives.
    QCOMPARE(pixelDifference(first, otherHash, 2.5), 2.5);

    Feature otherSize = first;
    otherSize.sourceSize = QSize(1, 1);
    QCOMPARE(pixelDifference(first, otherSize, 0.0), 0.0001);
}

void CompareDuplTest::sizeFilterUsesTheMinimumAndMaximum()
{
    Settings settings;
    QCOMPARE(settings.minimalImageSize, 64);
    QCOMPARE(settings.maximalImageSize, 8196);

    QVERIFY(!sizeAccepted(QSize(40, 40), settings));
    QVERIFY(sizeAccepted(QSize(64, 64), settings));
    QVERIFY(sizeAccepted(QSize(400, 600), settings));
    QVERIFY(!sizeAccepted(QSize(9000, 400), settings));
}

void CompareDuplTest::paramsMatchAntiDuplBudgets()
{
    Settings settings;
    const CompareParams params = paramsFor(settings);
    // (5 * 255)^2 / 100^2 = 162, the integer division of adImageComparer.cpp:48-49.
    QCOMPARE(params.threshold, 5);
    QCOMPARE(params.fastThreshold, quint64(16 * 162));
    QCOMPARE(params.mainThreshold, quint64(1024 * 162));
    QCOMPARE(params.maxDifference, quint64(255 * 255 * 1024));

    Settings withFrame = settings;
    withFrame.ignoreFrameWidth = 12;
    const CompareParams masked = paramsFor(withFrame);
    QCOMPARE(masked.ignoreFrame, 4);
    QCOMPARE(masked.mainThreshold, quint64(24 * 24 * 162));
    QCOMPARE(masked.maxDifference, quint64(255 * 255 * 24 * 24));

    // SSIM has its own threshold scale, so the budget follows the SSIM value.
    settings.algorithm = Algorithm::Ssim;
    QCOMPARE(paramsFor(settings).threshold, 20);
    // SSIM never uses the fast pruning, so its budget is irrelevant but still computed.
    QCOMPARE(paramsFor(settings).fastThreshold, quint64(16 * ((20 * 255) * (20 * 255) / 10000)));
}

void CompareDuplTest::reducedSizeSnapsToTheOfferedValues()
{
    QCOMPARE(snapReducedImageSize(16), 16);
    QCOMPARE(snapReducedImageSize(20), 16);
    QCOMPARE(snapReducedImageSize(25), 32);
    QCOMPARE(snapReducedImageSize(32), 32);
    QCOMPARE(snapReducedImageSize(50), 64);
    QCOMPARE(snapReducedImageSize(100), 128);
    QCOMPARE(snapReducedImageSize(4000), 128);
    QCOMPARE(snapReducedImageSize(-5), 16);
}

void CompareDuplTest::ignoreFrameWidthIsAPercentage()
{
    QCOMPARE(ignoreFramePixelsFor(32, 0), 0);
    QCOMPARE(ignoreFramePixelsFor(32, 12), 4);
    QCOMPARE(ignoreFramePixelsFor(128, 12), 16);
    QCOMPARE(ignoreFramePixelsFor(16, 12), 2);
    QCOMPARE(ignoreFramePixelsFor(64, 3), 2);

    Settings settings;
    settings.reducedImageSize = 128;
    settings.ignoreFrameWidth = 12;
    QCOMPARE(settings.ignoreFramePixels(), 16);
}

void CompareDuplTest::settingsClampIntoTheirRanges()
{
    Settings settings;
    settings.algorithm = Algorithm::Ssim;
    settings.thresholdSquaredSum = 99;
    settings.thresholdSsim = -5;
    settings.reducedImageSize = 100;
    settings.ignoreFrameWidth = 99;
    settings.ratioResolution = 1000;
    settings.highlightSensitivity = 123;
    settings.maxBoxes = 0;
    settings.penThickness = 999;

    settings.clamp();

    QCOMPARE(settings.thresholdSquaredSum, 15);
    QCOMPARE(settings.thresholdSsim, 0);
    QCOMPARE(settings.reducedImageSize, 128);
    QCOMPARE(settings.ignoreFrameWidth, 12);
    QCOMPARE(settings.ratioResolution, 128);
    QCOMPARE(settings.highlightSensitivity, 100);
    QCOMPARE(settings.maxBoxes, 1);
    QCOMPARE(settings.penThickness, 20);

    // The threshold accessor follows the selected algorithm.
    QCOMPARE(settings.threshold(), 0);
    settings.setThreshold(51);
    QCOMPARE(settings.thresholdSsim, 50);
    settings.setThreshold(-4);
    QCOMPARE(settings.thresholdSsim, 0);
}

void CompareDuplTest::settingsRoundTripThroughQSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("dupl.ini"));

    Settings written;
    written.algorithm = Algorithm::Ssim;
    written.thresholdSsim = 33;
    written.reducedImageSize = 64;
    written.ignoreFrameWidth = 9;
    written.ratioControl = false;
    written.highlightSensitivity = 37;
    written.maxBoxes = 12;
    written.penThickness = 3;
    written.shiftSearch = false;
    written.viewMode = ViewMode::Greedy;
    {
        QSettings store(path, QSettings::IniFormat);
        written.save(store);
    }

    Settings loaded;
    {
        QSettings store(path, QSettings::IniFormat);
        loaded.load(store);
    }

    QCOMPARE(static_cast<int>(loaded.algorithm), static_cast<int>(Algorithm::Ssim));
    QCOMPARE(loaded.thresholdSsim, 33);
    QCOMPARE(loaded.reducedImageSize, 64);
    QCOMPARE(loaded.ignoreFrameWidth, 9);
    QCOMPARE(loaded.ratioControl, false);
    QCOMPARE(loaded.highlightSensitivity, 37);
    QCOMPARE(loaded.maxBoxes, 12);
    QCOMPARE(loaded.penThickness, 3);
    QCOMPARE(loaded.shiftSearch, false);
    QCOMPARE(static_cast<int>(loaded.viewMode), static_cast<int>(ViewMode::Greedy));
    // The values are no profile's, so the label comes back as Custom rather than as the
    // AntiDupl name the written Settings still carried.
    QCOMPARE(static_cast<int>(loaded.preset), static_cast<int>(Preset::Custom));

    // A missing file gives AntiDupl's defaults.
    Settings defaults;
    QSettings empty(directory.filePath(QStringLiteral("empty.ini")), QSettings::IniFormat);
    defaults.load(empty);
    QCOMPARE(defaults.thresholdSquaredSum, 5);
    QCOMPARE(static_cast<int>(defaults.algorithm), static_cast<int>(Algorithm::SquaredSum));
    QCOMPARE(defaults.reducedImageSize, 32);
    QCOMPARE(defaults.highlightSensitivity, 60);
    QCOMPARE(defaults.maxBoxes, 32);
}

void CompareDuplTest::presetsHaveTheDecidedValues()
{
    // Settings() keeps meaning AntiDupl: the strip's default is chosen by the window, not by
    // changing what a default-constructed struct is.
    const Settings antiDupl;
    QCOMPARE(static_cast<int>(antiDupl.preset), static_cast<int>(Preset::AntiDupl));
    QCOMPARE(static_cast<int>(antiDupl.algorithm), static_cast<int>(Algorithm::SquaredSum));
    QCOMPARE(antiDupl.thresholdSquaredSum, 5);
    QVERIFY(antiDupl.ratioControl);
    QCOMPARE(antiDupl.highlightSensitivity, 60);
    QCOMPARE(antiDupl.maxBoxes, 32);
    QVERIFY(antiDupl.shiftSearch);
    QVERIFY(matchesPreset(antiDupl, Preset::AntiDupl));
    QVERIFY(!matchesPreset(antiDupl, Preset::Manga));

    const Settings manga = presetSettings(Preset::Manga);
    QCOMPARE(static_cast<int>(manga.preset), static_cast<int>(Preset::Manga));
    QCOMPARE(static_cast<int>(manga.algorithm), static_cast<int>(Algorithm::Ssim));
    QCOMPARE(manga.thresholdSsim, 50);
    QCOMPARE(manga.reducedImageSize, 32);
    QCOMPARE(manga.ignoreFrameWidth, 0);
    QVERIFY(!manga.ratioControl);
    QVERIFY(!manga.sizeControl);
    QVERIFY(!manga.typeControl);
    QCOMPARE(manga.highlightSensitivity, 60);
    QCOMPARE(manga.maxBoxes, 32);
    QVERIFY(manga.shiftSearch);
    QVERIFY(matchesPreset(manga, Preset::Manga));
    QVERIFY(!matchesPreset(manga, Preset::AntiDupl));
    // Custom has no values of its own, so nothing matches it.
    QVERIFY(!matchesPreset(manga, Preset::Custom));
    QVERIFY(!matchesPreset(antiDupl, Preset::Custom));

    // One moved field leaves the profile. Every field a profile owns counts, detection and
    // red boxes alike.
    Settings moved = manga;
    moved.thresholdSsim = 36;
    QVERIFY(!matchesPreset(moved, Preset::Manga));
    moved = manga;
    moved.ratioControl = true;
    QVERIFY(!matchesPreset(moved, Preset::Manga));
    moved = manga;
    moved.highlightSensitivity = 40;
    QVERIFY(!matchesPreset(moved, Preset::Manga));
    moved = manga;
    moved.maxBoxes = 64;
    QVERIFY(!matchesPreset(moved, Preset::Manga));
    moved = manga;
    moved.penThickness = 3;
    QVERIFY(!matchesPreset(moved, Preset::Manga));
    moved = manga;
    moved.shiftSearch = false;
    QVERIFY(!matchesPreset(moved, Preset::Manga));

    // The things a profile does not own: how the pairs are shown, and the label itself.
    moved = manga;
    moved.viewMode = ViewMode::Greedy;
    QVERIFY(matchesPreset(moved, Preset::Manga));
    moved = manga;
    moved.highlightEnabled = false;
    QVERIFY(matchesPreset(moved, Preset::Manga));
    moved = antiDupl;
    moved.viewMode = ViewMode::Greedy;
    QVERIFY(matchesPreset(moved, Preset::AntiDupl));
    moved = manga;
    moved.preset = Preset::AntiDupl;
    QVERIFY(matchesPreset(moved, Preset::Manga));
}

void CompareDuplTest::presetSurvivesTheSettingsFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("preset.ini"));

    {
        QSettings store(path, QSettings::IniFormat);
        presetSettings(Preset::Manga).save(store);
    }

    Settings loaded;
    {
        QSettings store(path, QSettings::IniFormat);
        loaded.load(store);
    }
    QCOMPARE(static_cast<int>(loaded.preset), static_cast<int>(Preset::Manga));
    QVERIFY(matchesPreset(loaded, Preset::Manga));
    QCOMPARE(loaded.thresholdSsim, 50);
    QCOMPARE(loaded.highlightSensitivity, 60);
    QCOMPARE(loaded.maxBoxes, 32);

    // A saved profile whose values were edited behind its back is not that profile: the label
    // comes back as Custom instead of claiming values the file no longer carries.
    {
        QSettings store(path, QSettings::IniFormat);
        store.setValue(Keys::ThresholdSsim, 12);
    }
    Settings edited;
    {
        QSettings store(path, QSettings::IniFormat);
        edited.load(store);
    }
    QCOMPARE(static_cast<int>(edited.preset), static_cast<int>(Preset::Custom));
    QCOMPARE(edited.thresholdSsim, 12);

    // A file with no profile at all (the versions before the dropdown) loads the caller's
    // defaults, so the window can use the AntiDupl values it finds to migrate.
    QSettings empty(directory.filePath(QStringLiteral("empty.ini")), QSettings::IniFormat);
    Settings fresh = presetSettings(Preset::Manga);
    fresh.load(empty, presetSettings(Preset::Manga));
    QCOMPARE(static_cast<int>(fresh.preset), static_cast<int>(Preset::Manga));
    QVERIFY(matchesPreset(fresh, Preset::Manga));

    // The old AntiDupl values in a file with no profile key: that is what the window's
    // one-time migration looks for. The check is the detection alone, so a file whose red
    // boxes or ratio check the user moved is still old.
    Settings oldDefaults;
    oldDefaults.highlightSensitivity = 30;
    oldDefaults.ratioControl = false;
    QVERIFY(looksLikeTheOldAntiDuplDefaults(oldDefaults));
    QVERIFY(looksLikeTheOldAntiDuplDefaults(Settings()));
    oldDefaults.save(empty);
    empty.remove(Keys::Preset);
    Settings migrated;
    migrated.load(empty, presetSettings(Preset::Manga));
    QVERIFY(looksLikeTheOldAntiDuplDefaults(migrated));

    // A tuned detection is not old, whatever the rest holds.
    Settings tuned = Settings();
    tuned.thresholdSquaredSum = 10;
    QVERIFY(!looksLikeTheOldAntiDuplDefaults(tuned));
    tuned.thresholdSquaredSum = 5;
    tuned.reducedImageSize = 64;
    QVERIFY(!looksLikeTheOldAntiDuplDefaults(tuned));
    tuned.reducedImageSize = 32;
    tuned.thresholdSsim = 12;
    QVERIFY(looksLikeTheOldAntiDuplDefaults(tuned));
    tuned.algorithm = Algorithm::Ssim;
    QVERIFY(!looksLikeTheOldAntiDuplDefaults(tuned));
}

void CompareDuplTest::differenceOfIdenticalPagesIsEmpty()
{
    Settings settings;
    const QImage page = noisePage(320, 480, 7);

    const Difference difference = measureDifference(page, page, settings);
    QVERIFY(difference.measured);
    QVERIFY(difference.leftBoxes.isEmpty());
    QVERIFY(difference.rightBoxes.isEmpty());
    // An identical page has nothing to show.
}

void CompareDuplTest::differenceIgnoresMarginsAndCrop()
{
    Settings settings;
    const QImage art = noisePage(300, 400, 11);
    // The same picture on two scans, placed differently: the paper was cropped differently,
    // the artwork was not. The boxes lived on the grid of the stretched square before, so
    // this pair was a field of boxes.
    const QImage left = pageWith(QSize(400, 520), art, QPoint(40, 60));
    const QImage right = pageWith(QSize(520, 640), art, QPoint(120, 140));

    const Difference difference = measureDifference(left, right, settings);
    QVERIFY(difference.measured);
    QVERIFY(difference.leftBoxes.isEmpty());
    QVERIFY(difference.rightBoxes.isEmpty());
    // Both crops are the artwork, so their shape is the same even though the pages are not.
    QCOMPARE(difference.aspectDriftPercent, 0);
}

void CompareDuplTest::differenceIgnoresAStrayMark()
{
    Settings settings;
    const QImage art = noisePage(300, 400, 13);
    QImage left = pageWith(QSize(400, 520), art, QPoint(40, 60));
    // A speck of dust in the corner of one scan, far from the artwork. It must not move the
    // crop: a crop that followed it would stretch the page and misalign everything.
    left = withBlock(left, QRect(5, 5, 2, 2), 0);

    const QImage right = pageWith(QSize(400, 520), art, QPoint(40, 60));
    const Difference difference = measureDifference(left, right, settings);
    QVERIFY(difference.measured);
    QVERIFY(difference.leftBoxes.isEmpty());
}

void CompareDuplTest::differenceFindsARedrawnBlock()
{
    Settings settings;
    const QImage art = noisePage(300, 400, 17);
    const QImage left = pageWith(QSize(300, 400), art, QPoint(0, 0));
    // The same page with one panel drawn again: a textured area filled flat. The grey is the
    // same as the texture it replaced, so a difference of grey alone sees nothing; the
    // fragment similarity of AntiDupl reported nothing here, and this is what replaced it.
    const QImage right = withBlock(left, QRect(100, 150, 100, 100), 128);

    const Difference difference = measureDifference(left, right, settings);
    QVERIFY(difference.measured);
    QCOMPARE(difference.leftBoxes.size(), 1);
    const QRect box = difference.leftBoxes.first();
    QVERIFY2(box.contains(QPoint(150, 200)),
             qPrintable(QStringLiteral("box %1,%2 %3x%4").arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height())));
    QCOMPARE(difference.rightBoxes.size(), 1);
}

void CompareDuplTest::differenceCapsTheBoxes()
{
    Settings settings;
    settings.maxBoxes = 8;
    const QImage art = noisePage(400, 500, 19);
    const QImage left = pageWith(QSize(400, 500), art, QPoint(0, 0));

    QImage right = left;
    int blocks = 0;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 5; ++column) {
            const QPoint at(15 + column * 75, 15 + row * 125);
            right = withBlock(right, QRect(at, QSize(40, 40)), 128);
            ++blocks;
        }
    }
    QCOMPARE(blocks, 20);

    // Twenty places changed and eight allowed: the loudest are kept. AntiDupl dropped the
    // whole page instead, which is how a translated edition ended up with no boxes at all.
    const Difference difference = measureDifference(left, right, settings);
    QVERIFY(difference.measured);
    QCOMPARE(difference.leftBoxes.size(), 8);
    QCOMPARE(difference.rightBoxes.size(), 8);
}

void CompareDuplTest::differenceSensitivityIsMonotonic()
{
    const QImage art = noisePage(300, 400, 23);
    const QImage left = pageWith(QSize(300, 400), art, QPoint(0, 0));
    // The same strokes, lifted by 120 grey levels: the shape is untouched and only the tone
    // moved. The sensitivity is then the one value that decides whether they are shown.
    QImage right = art;
    for (int row = 0; row < 3; ++row) {
        const QRect block(40, 40 + row * 110, 60, 60);
        for (int y = block.top(); y <= block.bottom(); ++y) {
            uchar *line = right.scanLine(y);
            for (int x = block.left(); x <= block.right(); ++x) {
                line[x] = static_cast<uchar>(qMin(255, static_cast<int>(line[x]) + 120));
            }
        }
    }

    Settings faint;
    faint.highlightSensitivity = 20;
    const Difference few = measureDifference(left, right, faint);

    Settings strong;
    strong.highlightSensitivity = 90;
    const Difference many = measureDifference(left, right, strong);

    QVERIFY(many.leftBoxes.size() >= few.leftBoxes.size());
    QVERIFY(!many.leftBoxes.isEmpty());
    QVERIFY(few.leftBoxes.isEmpty());
}

void CompareDuplTest::differenceThresholdFollowsTheSensitivity()
{
    // 160 - 1.4 * sensitivity, kept between 16 and 160 grey levels.
    QCOMPARE(differenceThresholdFor(0), 160);
    QCOMPARE(differenceThresholdFor(60), 76);
    QCOMPARE(differenceThresholdFor(100), 20);
    // A hand-edited file cannot push the threshold out of the range the mask can use.
    QCOMPARE(differenceThresholdFor(-20), 160);
    QCOMPARE(differenceThresholdFor(400), 20);
}

void CompareDuplTest::contentBoxFallsBackToThePage()
{
    // A blank page has no artwork to crop to: the whole page is the frame.
    const ContentBox blank = pageContentBox(solidPage(320, 480, 255));
    QVERIFY(!blank.found);
    QCOMPARE(blank.rect, QRect(0, 0, 320, 480));

    const QImage art = noisePage(200, 260, 5);
    const QImage page = pageWith(QSize(320, 480), art, QPoint(60, 110));
    const ContentBox found = pageContentBox(page);
    QVERIFY(found.found);
    QVERIFY(found.rect.contains(QRect(60, 110, 200, 260)));
    QVERIFY(found.rect.width() < 320);
    QVERIFY(found.rect.height() < 480);
}

void CompareDuplTest::differenceMapsBoxesBackToEachPage()
{
    Settings settings;
    const QImage art = noisePage(300, 400, 37);
    const QImage leftBase = pageWith(QSize(400, 520), art, QPoint(30, 40));
    const QImage rightBase = pageWith(QSize(500, 640), art, QPoint(120, 150));

    // One panel drawn again, differently in each scan: the same place in the artwork, a dark
    // fill in one and a light one in the other.
    const QImage left = withBlock(leftBase, QRect(130, 190, 100, 100), 60);
    const QImage right = withBlock(rightBase, QRect(220, 300, 100, 100), 200);

    const Difference difference = measureDifference(left, right, settings);
    QVERIFY(difference.measured);
    QCOMPARE(difference.leftBoxes.size(), 1);
    QCOMPARE(difference.rightBoxes.size(), 1);
    // Each box sits on that page's draw of the panel, not on the same normalized place: the
    // two pages do not have the same size or the same crop.
    QVERIFY(difference.leftBoxes.first().contains(QPoint(180, 240)));
    QVERIFY(difference.rightBoxes.first().contains(QPoint(270, 350)));
}

void CompareDuplTest::differenceKeepsARedrawnPanelToOneBox()
{
    Settings settings;
    const QImage art = noisePage(300, 400, 47);
    const QImage left = pageWith(QSize(300, 400), art, QPoint(0, 0));
    // A panel drawn again over most of the page: one box around the panel, not the four
    // quarters the page collapses into when the boxes follow the shape of the mask.
    const QImage right = withBlock(left, QRect(60, 80, 140, 180), 20);

    const Difference difference = measureDifference(left, right, settings);
    QVERIFY(difference.measured);
    QCOMPARE(difference.leftBoxes.size(), 1);
    QVERIFY(difference.leftBoxes.first().contains(QPoint(130, 170)));
}

void CompareDuplTest::selectedCellsNeedStrongPixels()
{
    const QVector<quint8> blank(kDifferenceSide * kDifferenceSide, 0);
    QCOMPARE(selectedCells(blank, 76).size(), 32 * 32);
    QCOMPARE(selectedCells(blank, 76).count(1), 0);

    // 21 pixels of a 16 x 16 cell is 8.2 percent, over the rule; 20 is 7.8, under it. The
    // average of the cell is 9 levels either way, nowhere near the threshold, so a rule that
    // looked at the average would miss both.
    QVector<quint8> sparse(kDifferenceSide * kDifferenceSide, 0);
    for (int x = 0; x < 16; ++x) {
        sparse[x] = 120;
    }
    for (int x = 0; x < 5; ++x) {
        sparse[kDifferenceSide + x] = 120;
    }
    QVector<quint8> cells = selectedCells(sparse, 76);
    QCOMPARE(cells.at(0), quint8(1));
    QCOMPARE(cells.at(1), quint8(0));

    sparse[kDifferenceSide + 4] = 0;
    cells = selectedCells(sparse, 76);
    QCOMPARE(cells.at(0), quint8(0));

    // A square that differs from edge to edge is every cell.
    const QVector<quint8> everywhere(kDifferenceSide * kDifferenceSide, 200);
    QCOMPARE(selectedCells(everywhere, 76).count(1), 32 * 32);
}

void CompareDuplTest::selectedCellsIgnoreAFaintCell()
{
    // The threshold is strict: a cell whose pixels sit exactly on it has no strong pixel.
    const QVector<quint8> faint(kDifferenceSide * kDifferenceSide, 76);
    QCOMPARE(selectedCells(faint, 76).count(1), 0);
    // A hand-edited score map cannot select a cell that does not have the size of the square.
    QCOMPARE(selectedCells(QVector<quint8>(16 * 16, 255), 76).count(1), 0);
}

void CompareDuplTest::matchBooksListsTheKnownPairs()
{
    Settings settings;
    QVector<Feature> left;
    QVector<Feature> right;
    for (int i = 0; i < 3; ++i) {
        const QImage page = solidPage(240, 360, 40 + i * 60);
        left.append(buildFeature(page, settings));
        right.append(buildFeature(page, settings));
    }

    const MatchSet set = matchBooks(left, right, settings);
    QCOMPARE(set.matches.size(), 3);
    QCOMPARE(set.lockedCount, 3);
    for (int i = 0; i < 3; ++i) {
        QCOMPARE(set.matches.at(i).leftPage, i);
        QCOMPARE(set.matches.at(i).rightPage, i);
        QCOMPARE(set.matches.at(i).difference, 0.0);
        QVERIFY(set.matches.at(i).locked);
    }
}

void CompareDuplTest::matchBooksToleratesACroppedPage()
{
    Settings settings;
    const QImage picture = solidPage(160, 160, 0);
    const QImage page = pageWith(QSize(400, 400), picture, QPoint(120, 120));
    const QImage shiftedPage = pageWith(QSize(400, 400), picture, QPoint(144, 120));

    const QVector<Feature> left { buildFeature(page, settings) };
    const QVector<Feature> right { buildFeature(shiftedPage, settings) };

    const MatchSet set = matchBooks(left, right, settings);
    QCOMPARE(set.matches.size(), 1);
    QCOMPARE(set.matches.at(0).leftPage, 0);
    QCOMPARE(set.matches.at(0).rightPage, 0);
    QVERIFY(set.matches.at(0).locked);

    Settings without = settings;
    without.shiftSearch = false;
    QVERIFY(matchBooks(left, right, without).matches.isEmpty());
}

void CompareDuplTest::greedyLockKeepsOnePagePerSide()
{
    Settings settings;
    const Feature repeated = buildFeature(solidPage(240, 360, 128), settings);
    const QVector<Feature> left { repeated, repeated };
    const QVector<Feature> right { repeated };

    const MatchSet set = matchBooks(left, right, settings);
    // Both pages of the left book are the same page as the one on the right: the full list
    // has two candidates, the greedy view keeps only the first.
    QCOMPARE(set.matches.size(), 2);
    QCOMPARE(set.lockedCount, 1);
    QVERIFY(set.matches.at(0).locked);
    QCOMPARE(set.matches.at(0).leftPage, 0);
    QVERIFY(!set.matches.at(1).locked);
    QCOMPARE(set.matches.at(1).leftPage, 1);
}

void CompareDuplTest::greedyLockPrefersTheCloserPage()
{
    Settings settings;
    const Feature exact = buildFeature(solidPage(240, 360, 128), settings);
    // Nudge one thumbnail pixel, so the second page is accepted too but is not the exact one.
    Feature nearMatch = exact;
    nearMatch.main[0] = static_cast<quint8>(qBound(0, static_cast<int>(nearMatch.main[0]) + 5, 255));
    nearMatch.pixelHash += 1;
    finalizeFeature(nearMatch, settings);
    nearMatch.valid = true;

    const QVector<Feature> left { nearMatch, exact };
    const QVector<Feature> right { exact };

    const MatchSet set = matchBooks(left, right, settings);
    QCOMPARE(set.matches.size(), 2);
    QCOMPARE(set.lockedCount, 1);
    // Closest first: the identical pair wins even though the near match comes first in the book.
    QCOMPARE(set.matches.at(0).leftPage, 1);
    QCOMPARE(set.matches.at(0).difference, 0.0);
    QVERIFY(set.matches.at(0).locked);
    QCOMPARE(set.matches.at(1).leftPage, 0);
    QVERIFY(set.matches.at(1).difference > 0.0);
    QVERIFY(!set.matches.at(1).locked);
}

void CompareDuplTest::matchOrderIsStable()
{
    Settings settings;
    const Feature repeated = buildFeature(solidPage(240, 360, 128), settings);
    const QVector<Feature> left { repeated, repeated, repeated };
    const QVector<Feature> right { repeated, repeated };

    const MatchSet first = matchBooks(left, right, settings);
    const MatchSet second = matchBooks(left, right, settings);
    QCOMPARE(first.matches.size(), second.matches.size());
    QCOMPARE(first.lockedCount, second.lockedCount);
    for (int i = 0; i < first.matches.size(); ++i) {
        QCOMPARE(first.matches.at(i).leftPage, second.matches.at(i).leftPage);
        QCOMPARE(first.matches.at(i).rightPage, second.matches.at(i).rightPage);
        QCOMPARE(first.matches.at(i).locked, second.matches.at(i).locked);
    }
}

void CompareDuplTest::emptyBookGivesNoPairs()
{
    Settings settings;
    const QVector<Feature> left { buildFeature(solidPage(240, 360, 128), settings) };
    QVERIFY(matchBooks(left, QVector<Feature>(), settings).matches.isEmpty());
    QVERIFY(matchBooks(QVector<Feature>(), left, settings).matches.isEmpty());
}

void CompareDuplTest::analyzeBuildsTheFeaturesOfBothBooks()
{
    Settings settings;
    const QVector<QImage> leftPages { solidPage(240, 360, 40), solidPage(240, 360, 160) };
    const QVector<QImage> rightPages { solidPage(240, 360, 40), solidPage(240, 360, 160) };
    FakeSource left(leftPages);
    FakeSource right(rightPages);

    const AnalysisResult result = analyze(left, right, settings);
    QCOMPARE(result.leftPages, 2);
    QCOMPARE(result.rightPages, 2);
    QCOMPARE(result.totalPages, 4);
    QCOMPARE(result.decodedPages, 4);
    QCOMPARE(result.skippedPages, 0);
    QVERIFY(!result.cancelled);
    QCOMPARE(result.set.matches.size(), 2);
    QCOMPARE(result.set.lockedCount, 2);
}

void CompareDuplTest::analyzeSkipsMissingAndSmallPages()
{
    Settings settings;
    // A page that is not there and a page under the minimum size are both skipped, and the
    // pages after them keep their raw page numbers.
    const QVector<QImage> leftPages { QImage(), solidPage(32, 32, 128), solidPage(240, 360, 128) };
    const QVector<QImage> rightPages { solidPage(240, 360, 128) };
    FakeSource left(leftPages);
    FakeSource right(rightPages);

    const AnalysisResult result = analyze(left, right, settings);
    QCOMPARE(result.decodedPages, 4); // three left pages and one right page
    QCOMPARE(result.skippedPages, 2);
    QCOMPARE(result.set.matches.size(), 1);
    QCOMPARE(result.set.matches.first().leftPage, 2);
    QCOMPARE(result.set.matches.first().rightPage, 0);
}

void CompareDuplTest::analyzeReportsProgressAndCanBeCancelled()
{
    Settings settings;
    const QVector<QImage> leftPages { solidPage(240, 360, 40), solidPage(240, 360, 160) };
    const QVector<QImage> rightPages { solidPage(240, 360, 40), solidPage(240, 360, 160) };
    FakeSource left(leftPages);
    FakeSource right(rightPages);

    QVector<QPair<int, int>> seen;
    const AnalysisResult full = analyze(left, right, settings, [&seen](int decoded, int total) {
        seen.append({ decoded, total });
        return true;
    });
    QCOMPARE(seen.size(), 4);
    QCOMPARE(seen.last().first, 4);
    QCOMPARE(seen.last().second, 4);
    QVERIFY(!full.cancelled);

    // The progress callback is also the cancel point: returning false stops the run.
    int calls = 0;
    const AnalysisResult stopped = analyze(left, right, settings, [&calls](int, int) {
        ++calls;
        return false;
    });
    QCOMPARE(calls, 1);
    QVERIFY(stopped.cancelled);
    QVERIFY(stopped.set.matches.isEmpty());
}

void CompareDuplTest::analyzerReportsFromTheCallersThread()
{
    Settings settings;
    Analyzer analyzer;
    QSignalSpy finished(&analyzer, &Analyzer::finished);
    QSignalSpy progressed(&analyzer, &Analyzer::progressed);

    const QVector<QImage> leftPages { solidPage(240, 360, 40), solidPage(240, 360, 160) };
    const QVector<QImage> rightPages { solidPage(240, 360, 40), solidPage(240, 360, 160) };
    analyzer.start(std::make_unique<FakeSource>(leftPages), std::make_unique<FakeSource>(rightPages), settings,
                   QStringLiteral("a.cbz"), QStringLiteral("b.cbz"));
    QVERIFY(analyzer.isRunning());

    QTRY_VERIFY_WITH_TIMEOUT(!analyzer.isRunning(), 10000);
    QCOMPARE(finished.count(), 1);
    QVERIFY(!progressed.isEmpty());
    QCOMPARE(analyzer.result().set.matches.size(), 2);
    QCOMPARE(analyzer.result().leftPath, QStringLiteral("a.cbz"));
    QCOMPARE(analyzer.result().rightPath, QStringLiteral("b.cbz"));
}

void CompareDuplTest::aCancelledRunDeliversNothing()
{
    // Given a run that was started for one pair of books,
    // When it is cancelled before its queued delivery reaches the caller,
    // Then no result is reported: the window may already show another pair.
    Settings settings;
    Analyzer analyzer;
    QSignalSpy finished(&analyzer, &Analyzer::finished);

    const QVector<QImage> leftPages { solidPage(240, 360, 40), solidPage(240, 360, 160) };
    const QVector<QImage> rightPages { solidPage(240, 360, 40), solidPage(240, 360, 160) };
    analyzer.start(std::make_unique<FakeSource>(leftPages), std::make_unique<FakeSource>(rightPages), settings,
                   QStringLiteral("a.cbz"), QStringLiteral("b.cbz"));
    QVERIFY(analyzer.isRunning());

    analyzer.cancel();
    QVERIFY(!analyzer.isRunning());
    QTest::qWait(100);
    QCOMPARE(finished.count(), 0);
}

void CompareDuplTest::snapshotSourceDecodesAndReleasesItsPages()
{
    const QImage original = coloredPage(40, 60, 10, 20, 30);
    QByteArray encoded;
    QBuffer buffer(&encoded);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(original.save(&buffer, "BMP"));
    buffer.close();

    SnapshotPageSource source(QVector<QByteArray> { encoded });
    QCOMPARE(source.pageCount(), 1);

    const QImage decoded = source.pageImage(0);
    QCOMPARE(decoded.size(), original.size());
    QCOMPARE(decoded.pixelColor(0, 0), original.pixelColor(0, 0));

    // A page is handed out once and dropped: a second read is a skip, not a copy, which is
    // what keeps the run from holding the whole book in memory.
    QVERIFY(source.pageImage(0).isNull());
}

void CompareDuplTest::snapshotSourceReportsMissingPages()
{
    // An empty entry is a page the reader had not encoded yet; garbage is a damaged one.
    SnapshotPageSource source(QVector<QByteArray> { QByteArray(), QByteArray("not an image") });
    QCOMPARE(source.pageCount(), 2);
    QVERIFY(source.pageImage(0).isNull());
    QVERIFY(source.pageImage(1).isNull());
    QVERIFY(source.pageImage(-1).isNull());
    QVERIFY(source.pageImage(2).isNull());
}

namespace {

Match pair(int left, int right, double difference = 0.5, bool locked = true)
{
    Match match;
    match.leftPage = left;
    match.rightPage = right;
    match.difference = difference;
    match.locked = locked;
    return match;
}

// A real file, because the session names its books by their resolved path and their size and
// date.
QString touchFile(const QTemporaryDir &dir, const QString &name)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QByteArray(64, 'x'));
    return path;
}

void fillBooks(Session &session, const QString &first, const QString &second)
{
    session.setBooks(first, 20, second, 30);
}

}

// compare-dupl: two pages are in one group when a chain of accepted pairs joins them, not only
// when they are paired with each other. A page can be the best match of several pages of the
// other book, so a chain is the normal case, not an edge case.
void CompareDuplTest::sessionGroupsChainIntoOne()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    session.setRows({ pair(5, 3), pair(7, 3) }, Settings(), 0);

    QCOMPARE(session.groupCount(), 1);
    QCOMPARE(session.rows().size(), 2);
    // The group holds the three pages, A first and ascending, then B.
    const QVector<PageRef> group = session.groups().at(0);
    QCOMPARE(group.size(), 3);
    QCOMPARE(group.at(0).book, Book::A);
    QCOMPARE(group.at(0).page, 5);
    QCOMPARE(group.at(1).book, Book::A);
    QCOMPARE(group.at(1).page, 7);
    QCOMPARE(group.at(2).book, Book::B);
    QCOMPARE(group.at(2).page, 3);

    // Both pairs are in group 1: the group is the pages, not the pair that found them.
    QCOMPARE(session.rows().at(0).group, 1);
    QCOMPARE(session.rows().at(1).group, 1);
}

void CompareDuplTest::sessionGroupsAreNumberedInReadingOrder()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    // Given out of order on purpose: the pairs arrive closest first, not in page order.
    session.setRows({ pair(12, 12), pair(3, 3) }, Settings(), 0);

    QCOMPARE(session.groupCount(), 2);
    // Group 1 is the one whose first page is read first.
    QCOMPARE(session.groups().at(0).at(0).page, 3);
    QCOMPARE(session.groups().at(1).at(0).page, 12);
    QCOMPARE(session.findPair(3, 3)->group, 1);
    QCOMPARE(session.findPair(12, 12)->group, 2);
}

void CompareDuplTest::sessionPairsAreFoundInBookOrderOnly()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    session.setRows({ pair(5, 3) }, Settings(), 0);

    QVERIFY(session.isPair(5, 3));
    // (3, 5) is A3 against B5, another pair entirely: a swap of the panes must not make it
    // look like the same one.
    QVERIFY(!session.isPair(3, 5));
    QVERIFY(session.findPair(5, 3) != nullptr);
    QVERIFY(session.findPair(5, 3)->locked);
}

void CompareDuplTest::sessionMarksSurviveANewRun()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    session.setRows({ pair(5, 3) }, Settings(), 0);
    session.setDeleted({ Book::A, 5 }, true);
    session.setMistake(5, 3, true);

    // Another run, with other settings and other pairs: the marks are about the pages.
    Settings other;
    other.thresholdSquaredSum = 2;
    session.setRows({ pair(5, 4), pair(8, 9) }, other, 0);

    QVERIFY(session.isDeleted({ Book::A, 5 }));
    QVERIFY(!session.isDeleted({ Book::B, 5 }));
    QVERIFY(session.isMistake(5, 3));
    QVERIFY(!session.isMistake(5, 4));
    QCOMPARE(session.skippedPages(), 0);
    QCOMPARE(session.settings().thresholdSquaredSum, 2);
}

// compare-dupl: a page is deleted, saved or unmarked; saving a deleted page changes the mark
// instead of keeping both, and clearing it leaves the page unmarked.
void CompareDuplTest::sessionKeepsSaveAndDeleteMarksApart()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    const PageRef page { Book::A, 5 };
    session.setDeleted(page, true);
    QVERIFY(session.isDeleted(page));
    QVERIFY(!session.isSaved(page));

    session.setSaved(page, true);
    QVERIFY(!session.isDeleted(page));
    QVERIFY(session.isSaved(page));
    QCOMPARE(session.savedCount(), 1);

    session.setSaved(page, false);
    QVERIFY(!session.isDeleted(page));
    QVERIFY(!session.isSaved(page));
    QCOMPARE(session.savedCount(), 0);

    session.setSaved(page, true);
    session.setDeleted(page, true);
    QVERIFY(session.isDeleted(page));
    QVERIFY(!session.isSaved(page));

    // A set of pages loaded as both keeps deletion and drops the conflicting save; the other
    // saved page survives.
    const PageRef other { Book::B, 2 };
    session.setDeletedPages({ page });
    session.setSavedPages({ page, other });
    QVERIFY(session.isDeleted(page));
    QVERIFY(!session.isSaved(page));
    QVERIFY(session.isSaved(other));
    QVERIFY(session.hasMarks());

    session.clearBooks();
    QVERIFY(!session.hasMarks());
}

// compare-dupl: the content rule decides separately which pages of one book an export keeps.
void CompareDuplTest::selectedBookPagesFollowExportContent()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    session.setSaved({ Book::A, 0 }, true);
    session.setSaved({ Book::A, 2 }, true);
    session.setDeleted({ Book::A, 1 }, true);
    session.setSaved({ Book::B, 1 }, true);
    session.setDeleted({ Book::B, 0 }, true);

    const QVector<PageRef> savedA = selectedBookPages(session, Book::A, ExportContent::SavedOnly);
    QCOMPARE(savedA.size(), 2);
    QCOMPARE(savedA.at(0).page, 0);
    QCOMPARE(savedA.at(1).page, 2);

    const QVector<PageRef> keptA = selectedBookPages(session, Book::A, ExportContent::NotDeleted);
    QCOMPARE(keptA.size(), 19);
    QCOMPARE(keptA.at(0).page, 0);
    QCOMPARE(keptA.at(1).page, 2);
    QVERIFY(std::none_of(keptA.cbegin(), keptA.cend(), [](const PageRef &ref) { return ref.page == 1; }));

    const QVector<PageRef> savedB = selectedBookPages(session, Book::B, ExportContent::SavedOnly);
    QCOMPARE(savedB.size(), 1);
    QCOMPARE(savedB.at(0).page, 1);
    QCOMPARE(selectedBookPages(session, Book::B, ExportContent::NotDeleted).size(), 29);
}

// compare-dupl: a current analysis still orders a merged export around its groups; without a
// current run the export keeps the left book then the right book, because the marks alone
// decide what it contains.
// compare-dupl: the merged export is independent of the analysis. With no manual order the
// pages interleave by original page number, the left page first on a tie; an analysed pair,
// a stale run and no run at all all produce the same sequence.
void CompareDuplTest::exportedMergedOrderFallsBackWithoutCurrentRun()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    session.setRows({ pair(2, 1) }, Settings(), 0);
    session.setSaved({ Book::A, 3 }, true);
    session.setSaved({ Book::B, 1 }, true);

    QVector<PageRef> order = exportedMergedPageOrder(session, Book::A, ExportContent::SavedOnly);
    QCOMPARE(order.size(), 2);
    QCOMPARE(order.at(0).book, Book::B);
    QCOMPARE(order.at(0).page, 1);
    QCOMPARE(order.at(1).book, Book::A);
    QCOMPARE(order.at(1).page, 3);

    session.setStale(true);
    order = exportedMergedPageOrder(session, Book::A, ExportContent::SavedOnly);
    QCOMPARE(order.size(), 2);
    QCOMPARE(order.at(0).book, Book::B);
    QCOMPARE(order.at(0).page, 1);
    QCOMPARE(order.at(1).book, Book::A);
    QCOMPARE(order.at(1).page, 3);

    Session fresh;
    fresh.setBooks(session.bookPath(Book::A), 20, session.bookPath(Book::B), 30);
    fresh.setSaved({ Book::A, 3 }, true);
    fresh.setDeleted({ Book::A, 0 }, true);
    const QVector<PageRef> kept = exportedMergedPageOrder(fresh, Book::A, ExportContent::NotDeleted);
    QCOMPARE(kept.size(), 49);
    QCOMPARE(kept.at(0).book, Book::B);
    QCOMPARE(kept.at(0).page, 0);
    QCOMPARE(kept.at(1).book, Book::A);
    QCOMPARE(kept.at(1).page, 1);
    QCOMPARE(kept.at(2).book, Book::B);
    QCOMPARE(kept.at(2).page, 1);
    QCOMPARE(kept.at(3).book, Book::A);
    QCOMPARE(kept.at(3).page, 2);
}

// compare-dupl: a manual move replaces the default order, regardless of any analysis groups.
void CompareDuplTest::exportedOrderFollowsTheManualOrderNotTheAnalysis()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    session.setRows({ pair(0, 0), pair(1, 1) }, Settings(), 0);

    QVector<PageRef> manual = session.exportOrder();
    if (manual.isEmpty()) {
        manual = defaultMergedPageOrder(session, Book::A);
        session.setExportOrder(manual);
    }
    // Put B5 in front of A0 and drop both unselected pages through SavedOnly.
    manual.removeAll({ Book::B, 5 });
    manual.prepend({ Book::B, 5 });
    session.setExportOrder(manual);
    session.setSaved({ Book::A, 0 }, true);
    session.setSaved({ Book::B, 5 }, true);

    const QVector<PageRef> order = exportedMergedPageOrder(session, Book::A, ExportContent::SavedOnly);
    QCOMPARE(order.size(), 2);
    QCOMPARE(order.at(0).book, Book::B);
    QCOMPARE(order.at(0).page, 5);
    QCOMPARE(order.at(1).book, Book::A);
    QCOMPARE(order.at(1).page, 0);
}

// compare-dupl: the default order interleaves the two books by page number and puts the left
// book first when both have the same page; the longer book keeps going alone.
void CompareDuplTest::defaultMergeOrderPrefersTheLeftPage()
{
    QTemporaryDir directory;
    Session session;
    Session leftSmaller;
    const QString a = touchFile(directory, QStringLiteral("a.cbz"));
    const QString b = touchFile(directory, QStringLiteral("b.cbz"));

    session.setBooks(a, 3, b, 5);
    QVector<PageRef> order = defaultMergedPageOrder(session, Book::A);
    QCOMPARE(order.size(), 8);
    QCOMPARE(order.at(0), (PageRef { Book::A, 0 }));
    QCOMPARE(order.at(1), (PageRef { Book::B, 0 }));
    QCOMPARE(order.at(2), (PageRef { Book::A, 1 }));
    QCOMPARE(order.at(3), (PageRef { Book::B, 1 }));
    QCOMPARE(order.at(4), (PageRef { Book::A, 2 }));
    QCOMPARE(order.at(5), (PageRef { Book::B, 2 }));
    QCOMPARE(order.at(6), (PageRef { Book::B, 3 }));
    QCOMPARE(order.at(7), (PageRef { Book::B, 4 }));

    leftSmaller.setBooks(a, 3, b, 5);
    order = defaultMergedPageOrder(leftSmaller, Book::B);
    QCOMPARE(order.at(0), (PageRef { Book::B, 0 }));
    QCOMPARE(order.at(1), (PageRef { Book::A, 0 }));
    QCOMPARE(order.at(4), (PageRef { Book::B, 2 }));
    QCOMPARE(order.at(5), (PageRef { Book::A, 2 }));
    QCOMPARE(order.at(6), (PageRef { Book::B, 3 }));
}

// compare-dupl: numbered export entries use exactly enough digits for the exported page count,
// never fewer than two.
void CompareDuplTest::exportedPageNamesUseTheExportCountWidth()
{
    QCOMPARE(exportedPageName(1, 9, QStringLiteral(".jpg")), QStringLiteral("01.jpg"));
    QCOMPARE(exportedPageName(7, 10, QStringLiteral(".png")), QStringLiteral("07.png"));
    QCOMPARE(exportedPageName(10, 10, QStringLiteral(".jpg")), QStringLiteral("10.jpg"));
    QCOMPARE(exportedPageName(1, 100, QStringLiteral(".webp")), QStringLiteral("001.webp"));
    QCOMPARE(exportedPageName(99, 100, QStringLiteral(".jpg")), QStringLiteral("099.jpg"));
    QCOMPARE(exportedPageName(100, 100, QStringLiteral(".jpg")), QStringLiteral("100.jpg"));
    QCOMPARE(exportedPageName(1, 1000, QStringLiteral(".jpg")), QStringLiteral("0001.jpg"));
    QCOMPARE(exportedPageName(1200, 1200, QStringLiteral(".jpg")), QStringLiteral("1200.jpg"));
}

// compare-dupl: the export plan (marks, order, exported files) lives for the running application
// only. Closing and reopening the same pair in the process finds it; a fresh session after the
// runtime store is gone and the session file reloads gets no marks or order back.
void CompareDuplTest::runtimeExportPlanSurvivesInProcessOnly()
{
    forgetRuntimeExportPlans();
    QTemporaryDir directory;
    const QString a = touchFile(directory, QStringLiteral("a.cbz"));
    const QString b = touchFile(directory, QStringLiteral("b.cbz"));

    Session session;
    session.setBooks(a, 20, b, 30);
    session.setDeleted({ Book::A, 5 }, true);
    session.setSaved({ Book::B, 3 }, true);
    QVector<PageRef> order = defaultMergedPageOrder(session, Book::A);
    const int last = order.size() - 1;
    std::swap(order[0], order[last]);
    session.setExportOrder(order);
    session.setExportedFiles({ directory.filePath(QStringLiteral("a + b.cbz")) });
    saveRuntimeExportPlan(session);

    Session reopened;
    reopened.setBooks(a, 20, b, 30);
    applyRuntimeExportPlan(reopened);
    QVERIFY(reopened.isDeleted({ Book::A, 5 }));
    QVERIFY(reopened.isSaved({ Book::B, 3 }));
    QCOMPARE(reopened.exportOrder(), order);
    QCOMPARE(reopened.exportedFiles().size(), 1);

    // The same pair with the other book first keeps the marks on their books and the order
    // turned to the new A/B numbering.
    Session swapped;
    swapped.setBooks(b, 30, a, 20);
    applyRuntimeExportPlan(swapped);
    QVERIFY(swapped.isDeleted({ Book::B, 5 }));
    QVERIFY(swapped.isSaved({ Book::A, 3 }));
    QCOMPARE(swapped.exportOrder().size(), order.size());
    QCOMPARE(swapped.exportOrder().at(0).book, Book::A);

    const QString file = sessionFilePath(directory.filePath(QStringLiteral("dupl")), a, b);
    QVERIFY(saveSession(session, file));
    forgetRuntimeExportPlans();
    Session fresh;
    fresh.setBooks(a, 20, b, 30);
    QVERIFY(loadSession(fresh, file));
    QVERIFY(!fresh.isDeleted({ Book::A, 5 }));
    QVERIFY(!fresh.isSaved({ Book::B, 3 }));
    QVERIFY(fresh.exportOrder().isEmpty());
    QVERIFY(fresh.exportedFiles().isEmpty());
}

// compare-dupl: the three settings sets are loaded and saved independently, with the layout and
// content choice kept beside them.
void CompareDuplTest::exportSettingsKeepThreeSetsApart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("YACReader.ini"));

    ExportPreferences written;
    written.layout = ExportLayout::Separate;
    written.content = ExportContent::SavedOnly;
    written.destination(ExportSlot::Left).directory = directory.filePath(QStringLiteral("left"));
    written.destination(ExportSlot::Left).fileName = QStringLiteral("left export.cbz");
    written.destination(ExportSlot::Right).directory = directory.filePath(QStringLiteral("right"));
    written.destination(ExportSlot::Right).fileName = QStringLiteral("right export.cbz");
    written.destination(ExportSlot::Merged).directory = directory.filePath(QStringLiteral("merged"));
    written.destination(ExportSlot::Merged).fileName = QStringLiteral("both.cbz");
    {
        QSettings store(path, QSettings::IniFormat);
        written.save(store);
        store.sync();
    }

    ExportPreferences read;
    {
        QSettings store(path, QSettings::IniFormat);
        read.load(store);
    }
    QCOMPARE(read.layout, ExportLayout::Separate);
    QCOMPARE(read.content, ExportContent::SavedOnly);
    QCOMPARE(read.destination(ExportSlot::Left).directory, written.destination(ExportSlot::Left).directory);
    QCOMPARE(read.destination(ExportSlot::Left).fileName, written.destination(ExportSlot::Left).fileName);
    QCOMPARE(read.destination(ExportSlot::Right).directory, written.destination(ExportSlot::Right).directory);
    QCOMPARE(read.destination(ExportSlot::Right).fileName, written.destination(ExportSlot::Right).fileName);
    QCOMPARE(read.destination(ExportSlot::Merged).directory, written.destination(ExportSlot::Merged).directory);
    QCOMPARE(read.destination(ExportSlot::Merged).fileName, written.destination(ExportSlot::Merged).fileName);

    // A fresh file is the old default: one merged archive of every page not deleted, all three
    // destinations automatic.
    ExportPreferences fresh;
    QCOMPARE(fresh.layout, ExportLayout::Merged);
    QCOMPARE(fresh.content, ExportContent::NotDeleted);
    for (ExportSlot slot : { ExportSlot::Left, ExportSlot::Right, ExportSlot::Merged }) {
        QVERIFY(fresh.destination(slot).directory.isEmpty());
        QVERIFY(fresh.destination(slot).fileName.isEmpty());
    }
}

void CompareDuplTest::invalidExportSettingsFallBackToTheDeclaredDefaults()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("YACReader.ini"));
    {
        QSettings store(path, QSettings::IniFormat);
        store.setValue(QString::fromLatin1(ExportKeys::Layout), QStringLiteral("auto"));
        store.setValue(QString::fromLatin1(ExportKeys::Content), QStringLiteral("auto"));
        store.sync();
    }

    ExportPreferences preferences;
    preferences.layout = ExportLayout::Separate;
    preferences.content = ExportContent::SavedOnly;
    {
        QSettings store(path, QSettings::IniFormat);
        preferences.load(store);
    }
    QCOMPARE(preferences.layout, ExportLayout::Merged);
    QCOMPARE(preferences.content, ExportContent::NotDeleted);
}

// compare-dupl: automatic names follow the slot, custom names gain ".cbz", and a free name is
// never an existing file or one another archive of the same export already reserved.
void CompareDuplTest::exportPathsFollowTheSlotAndNeverOverwrite()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("left")));
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("right")));
    const QString left = directory.filePath(QStringLiteral("left/a.cbz"));
    const QString right = directory.filePath(QStringLiteral("right/b.cbz"));

    QCOMPARE(defaultExportDirectory(ExportSlot::Left, left, right), QFileInfo(left).absolutePath());
    QCOMPARE(defaultExportDirectory(ExportSlot::Right, left, right), QFileInfo(right).absolutePath());
    QCOMPARE(defaultExportDirectory(ExportSlot::Merged, left, right), QFileInfo(left).absolutePath());
    QCOMPARE(defaultExportFileName(ExportSlot::Left, left, right), QStringLiteral("a (export).cbz"));
    QCOMPARE(defaultExportFileName(ExportSlot::Right, left, right), QStringLiteral("b (export).cbz"));
    QCOMPARE(defaultExportFileName(ExportSlot::Merged, left, right), QStringLiteral("a + b.cbz"));

    ExportDestination custom;
    custom.directory = QDir(directory.path()).filePath(QStringLiteral("chosen"));
    custom.fileName = QStringLiteral("saved pages");
    QCOMPARE(resolvedExportDirectory(custom, ExportSlot::Left, left, right), QDir::cleanPath(custom.directory));
    QCOMPARE(resolvedExportFileName(custom, ExportSlot::Left, left, right), QStringLiteral("saved pages.cbz"));
    custom.fileName = QStringLiteral("already.CBZ");
    QCOMPARE(resolvedExportFileName(custom, ExportSlot::Merged, left, right), QStringLiteral("already.CBZ"));

    QVERIFY(exportFileNameIsValid(QString()));
    QVERIFY(exportFileNameIsValid(QStringLiteral("a b.cbz")));
    QVERIFY(!exportFileNameIsValid(QStringLiteral("a/b.cbz")));
    QVERIFY(!exportFileNameIsValid(QStringLiteral("a:b.cbz")));
    QVERIFY(!exportFileNameIsValid(QStringLiteral("..")));

    const QString folder = QDir(directory.path()).filePath(QStringLiteral("out"));
    QVERIFY(QDir().mkpath(folder));
    QCOMPARE(freeExportFilePath(folder, QStringLiteral("a + b.cbz")), QDir(folder).filePath(QStringLiteral("a + b.cbz")));
    QFile existing(QDir(folder).filePath(QStringLiteral("a + b.cbz")));
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.close();
    QCOMPARE(freeExportFilePath(folder, QStringLiteral("a + b.cbz")), QDir(folder).filePath(QStringLiteral("a + b (2).cbz")));
    const QSet<QString> reserved { QDir(folder).filePath(QStringLiteral("a + b (2).cbz")).toLower() };
    QCOMPARE(freeExportFilePath(folder, QStringLiteral("a + b.cbz"), reserved),
             QDir(folder).filePath(QStringLiteral("a + b (3).cbz")));
}

void CompareDuplTest::sessionGroupsCanLeaveOutMistakes()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    // A5—B3 and A7—B9 are two pairs, joined into one group by A7—B3.
    session.setRows({ pair(5, 3), pair(7, 9), pair(7, 3) }, Settings(), 0);
    QCOMPARE(session.groupCount(), 1);
    QCOMPARE(session.groups().at(0).size(), 4);

    // The table keeps the group every pair forms: calling one pair a mistake must not renumber
    // the rows under the user.
    session.setMistake(7, 3, true);
    QCOMPARE(session.groupCount(), 1);

    // The merged comic cuts that pair, so the two pairs it joined are two groups again.
    const QVector<QVector<PageRef>> groups = session.groupPages(true);
    QCOMPARE(groups.size(), 2);
    QCOMPARE(groups.at(0).size(), 2);
    QCOMPARE(groups.at(0).at(0).book, Book::A);
    QCOMPARE(groups.at(0).at(0).page, 5);
    QCOMPARE(groups.at(0).at(1).book, Book::B);
    QCOMPARE(groups.at(0).at(1).page, 3);
    QCOMPARE(groups.at(1).at(0).book, Book::A);
    QCOMPARE(groups.at(1).at(0).page, 7);
    QCOMPARE(groups.at(1).at(1).book, Book::B);
    QCOMPARE(groups.at(1).at(1).page, 9);

    // Dropping the verdict puts the group back together without a new run.
    session.setMistake(7, 3, false);
    QCOMPARE(session.groupPages(true).size(), 1);
}

void CompareDuplTest::sessionStoreRoundTrip()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString a = touchFile(directory, QStringLiteral("a.cbz"));
    const QString b = touchFile(directory, QStringLiteral("b.cbz"));

    Session written;
    written.setBooks(a, 20, b, 30);
    Settings settings;
    settings.thresholdSquaredSum = 3;
    settings.shiftSearch = false;
    settings.viewMode = ViewMode::Greedy;
    written.setRows({ pair(5, 3), pair(7, 3) }, settings, 2);
    written.setDeleted({ Book::A, 5 }, true);
    written.setDeleted({ Book::B, 3 }, true);
    written.setSaved({ Book::A, 6 }, true);
    written.setSaved({ Book::B, 4 }, true);
    written.setMistake(7, 3, true);
    written.setOwnPage(Book::A, 12);
    written.setOwnPage(Book::B, 41);
    written.setBrowsing(true);
    written.setSelectedRow(1);
    written.setStale(true);
    written.setExportedFiles({ directory.filePath(QStringLiteral("a + b.cbz")),
                               directory.filePath(QStringLiteral("a (export).cbz")) });

    const QString file = sessionFilePath(directory.filePath(QStringLiteral("dupl")), a, b);
    QVERIFY(saveSession(written, file));
    QVERIFY(QFileInfo::exists(file));
    // The name of the file does not depend on the order: the two books are a pair.
    QCOMPARE(file, sessionFilePath(directory.filePath(QStringLiteral("dupl")), b, a));

    Session read;
    read.setBooks(a, 20, b, 30);
    QVERIFY(loadSession(read, file));

    QCOMPARE(read.bookPath(Book::A), a);
    QCOMPARE(read.pageCount(Book::B), 30);
    QCOMPARE(read.rows().size(), 2);
    QCOMPARE(read.rows().at(0).pageA, 5);
    QCOMPARE(read.rows().at(0).pageB, 3);
    QCOMPARE(read.groupCount(), 1);
    QCOMPARE(read.settings().thresholdSquaredSum, 3);
    QCOMPARE(read.settings().shiftSearch, false);
    QCOMPARE(read.settings().viewMode, ViewMode::Greedy);
    QCOMPARE(read.skippedPages(), 2);
    // Marks and export records are runtime data now: the persisted analysis session never
    // brings them back after a full restart.
    QVERIFY(!read.isDeleted({ Book::A, 5 }));
    QVERIFY(!read.isDeleted({ Book::B, 3 }));
    QVERIFY(!read.isSaved({ Book::A, 6 }));
    QVERIFY(!read.isSaved({ Book::B, 4 }));
    QVERIFY(read.isMistake(7, 3));
    QCOMPARE(read.ownPage(Book::A), 12);
    QCOMPARE(read.ownPage(Book::B), 41);
    QVERIFY(read.isBrowsing());
    QCOMPARE(read.selected(), 1);
    QVERIFY(read.isStale());
    QVERIFY(read.mergedFile().isEmpty());
    QVERIFY(read.exportedFiles().isEmpty());
    QVERIFY(!read.hasExportOrder());
}

void CompareDuplTest::sessionStoreTurnsThePairAround()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString a = touchFile(directory, QStringLiteral("a.cbz"));
    const QString b = touchFile(directory, QStringLiteral("b.cbz"));

    Session written;
    written.setBooks(a, 20, b, 30);
    written.setRows({ pair(5, 3) }, Settings(), 0);
    written.setDeleted({ Book::A, 5 }, true);
    written.setDeleted({ Book::B, 3 }, true);
    written.setMistake(5, 3, true);
    written.setOwnPage(Book::A, 12);
    written.setOwnPage(Book::B, 41);

    const QString file = sessionFilePath(directory.filePath(QStringLiteral("dupl")), a, b);
    QVERIFY(saveSession(written, file));

    // The user opens the same pair with the other comic on the left: the pairs, the marks and
    // the own pages belong to the books, so they come back on their book, not on the side.
    Session read;
    read.setBooks(b, 30, a, 20);
    QVERIFY(loadSession(read, file));

    QCOMPARE(read.rows().size(), 1);
    QCOMPARE(read.rows().at(0).pageA, 3);
    QCOMPARE(read.rows().at(0).pageB, 5);
    QVERIFY(!read.isDeleted({ Book::B, 5 }));
    QVERIFY(!read.isDeleted({ Book::A, 5 }));
    QVERIFY(read.isMistake(3, 5));
    QCOMPARE(read.ownPage(Book::A), 41);
    QCOMPARE(read.ownPage(Book::B), 12);

    // A different pair of comics is not read into this one.
    Session other;
    other.setBooks(touchFile(directory, QStringLiteral("c.cbz")), 10,
                   touchFile(directory, QStringLiteral("d.cbz")), 10);
    QVERIFY(!loadSession(other, file));
}

// compare-dupl: a session belongs to two files, not to two names. The same
// `book.cbz` in another folder is another comic, even with the same bytes and
// timestamp.
void CompareDuplTest::sameNamesInDifferentFoldersGetTheirOwnSession()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("first")));
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("second")));
    const QString first = touchFile(directory, QStringLiteral("first/book.cbz"));
    const QString second = touchFile(directory, QStringLiteral("second/book.cbz"));

    // Same bytes and the same timestamp: only the folder tells them apart.
    QFile firstFile(first);
    QFile secondFile(second);
    QVERIFY(firstFile.open(QIODevice::ReadWrite));
    QVERIFY(secondFile.open(QIODevice::ReadWrite));
    const QDateTime stamp = QDateTime::fromSecsSinceEpoch(1700000000);
    QVERIFY(firstFile.setFileTime(stamp, QFileDevice::FileModificationTime));
    QVERIFY(secondFile.setFileTime(stamp, QFileDevice::FileModificationTime));
    firstFile.close();
    secondFile.close();

    const QFileInfo firstInfo(first);
    const QFileInfo secondInfo(second);
    QCOMPARE(firstInfo.size(), secondInfo.size());
    QCOMPARE(firstInfo.lastModified(), secondInfo.lastModified());
    QCOMPARE(firstInfo.fileName(), secondInfo.fileName());

    QVERIFY(sessionBookKey(first) != sessionBookKey(second));

    const QString other = touchFile(directory, QStringLiteral("other.cbz"));
    QVERIFY(sessionFilePath(directory.filePath(QStringLiteral("dupl")), first, other) !=
            sessionFilePath(directory.filePath(QStringLiteral("dupl")), second, other));
}

// compare-dupl: the table lists the pairs of the run, from 1, one page of each book per row. The
// page the user is reading is not a row: the view above the table offers it as the way back.
void CompareDuplTest::resultsModelStartsWithTheFirstPair()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    session.setOwnPage(Book::A, 4);
    session.setOwnPage(Book::B, 9);

    // Before anything ran there is no pair to list, and no row to click.
    ResultsModel model;
    model.setSession(session, true, ViewMode::Full);
    QCOMPARE(model.rowCount(), 0);

    session.setRows({ pair(5, 3, 0.4), pair(7, 3, 0.2) }, Settings(), 0);
    model.setSession(session, true, ViewMode::Full);

    // Two pairs, two rows: a page that pairs with several pages is a row with each of them.
    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(model.groupForRow(0), 1);
    QCOMPARE(model.data(model.index(0, ResultsModel::GroupColumn)).toString(), QStringLiteral("1"));
    QCOMPARE(model.data(model.index(0, ResultsModel::LeftColumn)).toString(), QStringLiteral("6"));
    QCOMPARE(model.data(model.index(0, ResultsModel::RightColumn)).toString(), QStringLiteral("4"));
    QCOMPARE(model.pairForRow(0), qMakePair(5, 3));
    QCOMPARE(model.pairForRow(1), qMakePair(7, 3));
    // The difference is the one of that pair, not the best of a set of pages.
    QCOMPARE(model.data(model.index(1, ResultsModel::DifferenceColumn)).toString(),
             QStringLiteral("\u2713 0.20"));
}

// compare-dupl: two pages against three are six rows, each with a page of each side. That is what
// makes one pair at a time readable and markable. The greedy view keeps only the locked pairs.
void CompareDuplTest::resultsModelShowsAPairPerRow()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    session.setRows({ pair(0, 0, 0.10, true), pair(0, 1, 0.20, false), pair(0, 2, 0.30, false),
                      pair(1, 0, 0.40, false), pair(1, 1, 0.50, true), pair(1, 2, 0.60, false) },
                    Settings(), 0);

    ResultsModel model;
    model.setSession(session, true, ViewMode::Full);
    QCOMPARE(model.rowCount(), 6);
    for (int row = 0; row < 6; ++row)
        QCOMPARE(model.groupForRow(row), row + 1);
    QCOMPARE(model.data(model.index(0, ResultsModel::LeftColumn)).toString(), QStringLiteral("1"));
    QCOMPARE(model.data(model.index(0, ResultsModel::RightColumn)).toString(), QStringLiteral("1"));
    QCOMPARE(model.data(model.index(5, ResultsModel::LeftColumn)).toString(), QStringLiteral("2"));
    QCOMPARE(model.data(model.index(5, ResultsModel::RightColumn)).toString(), QStringLiteral("3"));

    // One page each: the two pairs the pass locked, numbered again from 1.
    model.setSession(session, true, ViewMode::Greedy);
    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(model.groupForRow(0), 1);
    QCOMPARE(model.groupForRow(1), 2);
    QCOMPARE(model.pairForRow(0), qMakePair(0, 0));
    QCOMPARE(model.pairForRow(1), qMakePair(1, 1));
    QCOMPARE(model.data(model.index(1, ResultsModel::DifferenceColumn)).toString(),
             QStringLiteral("\u2713 0.50"));
}

// compare-dupl: one row per pair, its pages in the columns of the panes, and the pair it jumps
// to turned around when the books change sides.
void CompareDuplTest::resultsModelListsThePairsInPaneOrder()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    session.setRows({ pair(5, 3, 0.2), pair(7, 3, 0.4), pair(9, 8, 0.7) }, Settings(), 0);

    ResultsModel model;
    model.setSession(session, true, ViewMode::Full);

    QCOMPARE(model.rowCount(), 3);
    QCOMPARE(model.groupForRow(2), 3);
    QCOMPARE(model.data(model.index(2, ResultsModel::LeftColumn)).toString(), QStringLiteral("10"));
    QCOMPARE(model.data(model.index(2, ResultsModel::RightColumn)).toString(), QStringLiteral("9"));
    // The difference is a value with a check, on the right of the page columns.
    QCOMPARE(model.data(model.index(1, ResultsModel::DifferenceColumn)).toString(),
             QStringLiteral("\u2713 0.40"));
    QCOMPARE(model.data(model.index(1, ResultsModel::DifferenceColumn), Qt::TextAlignmentRole).toInt(),
             int(Qt::AlignRight | Qt::AlignVCenter));
    QCOMPARE(model.pairForRow(2), qMakePair(9, 8));

    // Swapped: the same rows, the columns around.
    model.setSession(session, false, ViewMode::Full);
    QCOMPARE(model.data(model.index(2, ResultsModel::LeftColumn)).toString(), QStringLiteral("9"));
    QCOMPARE(model.data(model.index(2, ResultsModel::RightColumn)).toString(), QStringLiteral("10"));
    QCOMPARE(model.pairForRow(2), qMakePair(8, 9));
}

// compare-dupl: a page marked for deletion is prefixed with a cross wherever it appears, and a
// pair called not a duplicate is struck out instead of disappearing: the row is still the way to
// look at that pair again.
void CompareDuplTest::resultsModelMarksDeletedPagesAndTheMistakeRow()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    session.setRows({ pair(5, 3, 0.4), pair(7, 3, 0.2) }, Settings(), 0);
    session.setDeleted({ Book::A, 5 }, true);
    session.setDeleted({ Book::B, 3 }, true);
    session.setMistake(7, 3, true);

    ResultsModel model;
    model.setSession(session, true, ViewMode::Full);

    QCOMPARE(model.rowCount(), 2);
    // The mark is about the page, so the same right page is crossed in both rows.
    QCOMPARE(model.data(model.index(0, ResultsModel::LeftColumn)).toString(), QStringLiteral("\u2715 6"));
    QCOMPARE(model.data(model.index(0, ResultsModel::RightColumn)).toString(), QStringLiteral("\u2715 4"));
    QCOMPARE(model.data(model.index(1, ResultsModel::LeftColumn)).toString(), QStringLiteral("8"));
    QCOMPARE(model.data(model.index(1, ResultsModel::RightColumn)).toString(), QStringLiteral("\u2715 4"));

    // The pair called not a duplicate is the one greyed and struck out; the pair itself is
    // still what the row jumps to.
    const QFont struck = model.data(model.index(1, ResultsModel::GroupColumn), Qt::FontRole).value<QFont>();
    QVERIFY(struck.strikeOut());
    QVERIFY(model.data(model.index(1, ResultsModel::GroupColumn), Qt::ForegroundRole).isValid());
    const QFont kept = model.data(model.index(0, ResultsModel::GroupColumn), Qt::FontRole).value<QFont>();
    QVERIFY(!kept.strikeOut());
    QCOMPARE(model.pairForRow(1), qMakePair(7, 3));

    // No row paints a background: the highlighted selection of the table is the only colour.
    QVERIFY(!model.data(model.index(0, ResultsModel::GroupColumn), Qt::BackgroundRole).isValid());
    QVERIFY(!model.data(model.index(0, ResultsModel::LeftColumn), Qt::BackgroundRole).isValid());
}

// compare-dupl: the list starts in the reading order of the left book, and asking for another
// order by the difference does not renumber the pairs: the number travels with its pair, so the
// sorted list shows 2, 3, 1 and not a new 1, 2, 3.
void CompareDuplTest::resultsModelSortsByDifferenceBothWays()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    // The run found the middle pair first: the order it happened to find them in is not the
    // order the list shows.
    session.setRows({ pair(2, 2, 0.10), pair(0, 0, 0.40), pair(4, 3, 0.30) }, Settings(), 0);

    ResultsModel model;
    model.setSession(session, true, ViewMode::Full);

    // Until an order is asked for the rows walk the left book from its first page, and the
    // numbers are the places of that walk.
    QCOMPARE(model.sortColumn(), -1);
    QCOMPARE(model.pairForRow(0), qMakePair(0, 0));
    QCOMPARE(model.groupForRow(0), 1);
    QCOMPARE(model.pairForRow(1), qMakePair(2, 2));
    QCOMPARE(model.groupForRow(1), 2);
    QCOMPARE(model.pairForRow(2), qMakePair(4, 3));
    QCOMPARE(model.groupForRow(2), 3);

    model.sort(ResultsModel::DifferenceColumn, Qt::AscendingOrder);
    QCOMPARE(model.sortColumn(), int(ResultsModel::DifferenceColumn));
    QCOMPARE(model.sortOrder(), Qt::AscendingOrder);
    QCOMPARE(model.pairForRow(0), qMakePair(2, 2));
    QCOMPARE(model.pairForRow(1), qMakePair(4, 3));
    QCOMPARE(model.pairForRow(2), qMakePair(0, 0));
    // The numbers of the walk, carried along: 2, 3, 1.
    QCOMPARE(model.groupForRow(0), 2);
    QCOMPARE(model.groupForRow(1), 3);
    QCOMPARE(model.groupForRow(2), 1);

    // The other way around: the pair that differs most first, the numbers still its own.
    model.sort(ResultsModel::DifferenceColumn, Qt::DescendingOrder);
    QCOMPARE(model.pairForRow(0), qMakePair(0, 0));
    QCOMPARE(model.groupForRow(0), 1);
    QCOMPARE(model.pairForRow(2), qMakePair(2, 2));

    // The group column is the order of the walk itself.
    model.sort(ResultsModel::GroupColumn, Qt::AscendingOrder);
    QCOMPARE(model.pairForRow(0), qMakePair(0, 0));
    QCOMPARE(model.groupForRow(0), 1);
    QCOMPARE(model.groupForRow(2), 3);
}

// compare-dupl: the page columns sort by the page a row jumps to, not by the text the row
// shows: a page marked for deletion reads with a cross in front of it.
void CompareDuplTest::resultsModelSortsPagesByNumber()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    // A page marked for deletion reads "✕ 10" and would sort before "2" as text; the column
    // sorts the page it jumps to.
    session.setRows({ pair(9, 1, 0.5), pair(1, 2, 0.5), pair(0, 0, 0.5) }, Settings(), 0);
    session.setDeleted({ Book::A, 9 }, true);

    ResultsModel model;
    model.setSession(session, true, ViewMode::Full);
    model.sort(ResultsModel::LeftColumn, Qt::AscendingOrder);

    QCOMPARE(model.data(model.index(2, ResultsModel::LeftColumn)).toString(), QStringLiteral("\u2715 10"));
    QCOMPARE(model.pairForRow(0), qMakePair(0, 0));
    QCOMPARE(model.pairForRow(1), qMakePair(1, 2));
    QCOMPARE(model.pairForRow(2), qMakePair(9, 1));

    // The right column reads the page of the other book, in either direction.
    model.sort(ResultsModel::RightColumn, Qt::DescendingOrder);
    QCOMPARE(model.pairForRow(0), qMakePair(1, 2));
    QCOMPARE(model.pairForRow(1), qMakePair(9, 1));
    QCOMPARE(model.pairForRow(2), qMakePair(0, 0));
}

// compare-dupl: marking a page rebuilds the table from the session, and the order the user
// chose has to survive that as well as the row itself.
void CompareDuplTest::resultsModelKeepsTheOrderAcrossARebuild()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    session.setRows({ pair(0, 0, 0.40), pair(1, 1, 0.10) }, Settings(), 0);

    ResultsModel model;
    model.setSession(session, true, ViewMode::Full);
    model.sort(ResultsModel::DifferenceColumn, Qt::DescendingOrder);
    QCOMPARE(model.pairForRow(0), qMakePair(0, 0));

    // The row the user chose is the pair, and it follows that pair through an order change.
    const QPersistentModelIndex chosen(model.index(0, ResultsModel::LeftColumn));
    model.sort(ResultsModel::DifferenceColumn, Qt::AscendingOrder);
    QCOMPARE(model.pairForRow(chosen.row()), qMakePair(0, 0));

    // A mark deletes and refills the model: the order is the one that was asked for.
    session.setDeleted({ Book::A, 0 }, true);
    model.setSession(session, true, ViewMode::Full);
    QCOMPARE(model.sortColumn(), int(ResultsModel::DifferenceColumn));
    QCOMPARE(model.sortOrder(), Qt::AscendingOrder);
    QCOMPARE(model.pairForRow(0), qMakePair(1, 1));
    QCOMPARE(model.pairForRow(1), qMakePair(0, 0));
    QCOMPARE(model.groupForRow(1), 1);
}

// compare-dupl: the merged comic keeps the order the books are read in. A group is placed where
// its first page is read and its pages go next to each other; a page no pair names keeps its
// place.
void CompareDuplTest::mergedPageOrderPlacesGroupsWhereTheyAreRead()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    // A2 and B1 are the same page: the pair is placed at A2, and B1 does not appear again when
    // the scan reaches B.
    session.setRows({ pair(2, 1) }, Settings(), 0);
    QVector<PageRef> order = mergedPageOrder(session, Book::A);
    QCOMPARE(order.size(), 50);
    QCOMPARE(order.at(0).book, Book::A);
    QCOMPARE(order.at(0).page, 0);
    QCOMPARE(order.at(2).book, Book::A);
    QCOMPARE(order.at(2).page, 2);
    QCOMPARE(order.at(3).book, Book::B);
    QCOMPARE(order.at(3).page, 1);
    QCOMPARE(order.at(4).book, Book::A);
    QCOMPARE(order.at(4).page, 3);
    QCOMPARE(order.at(20).page, 19);
    QCOMPARE(order.at(21).book, Book::B);
    QCOMPARE(order.at(21).page, 0);
    QCOMPARE(order.at(22).page, 2);

    // No pair at all: the merged comic is A followed by B, the same rule with nothing to place.
    session.clearRows();
    order = mergedPageOrder(session, Book::A);
    QCOMPARE(order.size(), 50);
    QCOMPARE(order.at(19).book, Book::A);
    QCOMPARE(order.at(19).page, 19);
    QCOMPARE(order.at(20).book, Book::B);
    QCOMPARE(order.at(20).page, 0);
}

// compare-dupl: a page marked for deletion is simply absent from the merged comic; a group
// whose pages are all marked contributes nothing where the scan would have placed it.
void CompareDuplTest::mergedPageOrderDropsTheMarkedPages()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    session.setRows({ pair(2, 1) }, Settings(), 0);

    session.setDeleted({ Book::B, 1 }, true);
    QVector<PageRef> order = mergedPageOrder(session, Book::A);
    QCOMPARE(order.size(), 49);
    // The group keeps its place, but only A2 is left in it.
    QCOMPARE(order.at(2).book, Book::A);
    QCOMPARE(order.at(2).page, 2);
    QCOMPARE(order.at(3).book, Book::A);
    QCOMPARE(order.at(3).page, 3);

    session.setDeleted({ Book::A, 2 }, true);
    order = mergedPageOrder(session, Book::A);
    QCOMPARE(order.size(), 48);
    // The whole group is gone: A3 takes its place and B1 does not come back at B.
    QCOMPARE(order.at(2).book, Book::A);
    QCOMPARE(order.at(2).page, 3);
    QCOMPARE(order.at(19).book, Book::B);
    QCOMPARE(order.at(19).page, 0);
    for (const PageRef &page : order)
        QVERIFY(!(page.book == Book::B && page.page == 1));
}

// compare-dupl: a pair called not a duplicate is a cut edge for the merge, not for the table.
// The pages it joined are placed where they are read, not as one group.
void CompareDuplTest::mergedPageOrderCutsTheMistakePairs()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));
    session.setRows({ pair(5, 3), pair(7, 3) }, Settings(), 0);
    QCOMPARE(session.groupPages(false).size(), 1);

    // With the pair kept, A5, B3 and A7 are one block at A5: the locked pair is the anchor,
    // A5 and B3 are both at distance zero and the left book comes first, then A7 follows.
    QVector<PageRef> order = mergedPageOrder(session, Book::A);
    QCOMPARE(order.at(5).book, Book::A);
    QCOMPARE(order.at(5).page, 5);
    QCOMPARE(order.at(6).book, Book::B);
    QCOMPARE(order.at(6).page, 3);
    QCOMPARE(order.at(7).book, Book::A);
    QCOMPARE(order.at(7).page, 7);
    QCOMPARE(order.at(8).book, Book::A);
    QCOMPARE(order.at(8).page, 6);

    // Calling A7—B3 not a duplicate leaves A5—B3 as one pair and A7 on its own: A7 stays at its
    // place in A, and B3 is still placed once, next to A5.
    session.setMistake(7, 3, true);
    QCOMPARE(session.groupPages(false).size(), 1);
    order = mergedPageOrder(session, Book::A);
    QCOMPARE(order.at(5).page, 5);
    QCOMPARE(order.at(6).book, Book::B);
    QCOMPARE(order.at(6).page, 3);
    QCOMPARE(order.at(7).book, Book::A);
    QCOMPARE(order.at(7).page, 6);
    QCOMPARE(order.at(8).book, Book::A);
    QCOMPARE(order.at(8).page, 7);
}

// compare-dupl: the pages of a group are ordered around the pair the greedy pass locked, not
// around the lowest page of the group: earlier pages first, later ones after, so a page that
// only appears in one of the two books stays next to the frame it belongs to. Two pages at the
// same distance from the anchor keep the left-to-right order of the panes, which is why the
// same pair with the books swapped writes the other order.
void CompareDuplTest::mergedPageOrderOrdersGroupsAroundTheLockedPair()
{
    QTemporaryDir directory;
    Session session;
    fillBooks(session, touchFile(directory, QStringLiteral("a.cbz")),
              touchFile(directory, QStringLiteral("b.cbz")));

    // A2 and A4 both pair with B5. The unlocked pair comes first in the list, but the anchor is
    // the locked one: A4 and B5, both at distance zero.
    session.setRows({ pair(2, 5, 1.5, false), pair(4, 5, 0.2, true) }, Settings(), 0);
    QCOMPARE(session.groupPages(true).size(), 1);

    QVector<PageRef> order = mergedPageOrder(session, Book::A);
    QCOMPARE(order.size(), 50);
    // The block is placed where the scan reaches its first page, A2.
    QCOMPARE(order.at(2).book, Book::A);
    QCOMPARE(order.at(2).page, 2);
    // At distance zero the left book comes first: A4, then B5.
    QCOMPARE(order.at(3).book, Book::A);
    QCOMPARE(order.at(3).page, 4);
    QCOMPARE(order.at(4).book, Book::B);
    QCOMPARE(order.at(4).page, 5);
    // A3 names no pair, so it keeps its place after the block.
    QCOMPARE(order.at(5).book, Book::A);
    QCOMPARE(order.at(5).page, 3);

    // With B on the left the scan reaches B5 after B0 to B4, and A4 and B5 are now tied the
    // other way: the block is A2, B5, A4.
    order = mergedPageOrder(session, Book::B);
    QCOMPARE(order.size(), 50);
    QCOMPARE(order.at(4).book, Book::B);
    QCOMPARE(order.at(4).page, 4);
    QCOMPARE(order.at(5).book, Book::A);
    QCOMPARE(order.at(5).page, 2);
    QCOMPARE(order.at(6).book, Book::B);
    QCOMPARE(order.at(6).page, 5);
    QCOMPARE(order.at(7).book, Book::A);
    QCOMPARE(order.at(7).page, 4);
}

// compare-dupl: the extension of a page comes from its bytes, because the reader exposes no
// entry names and a PDF page is rendered to an image without a name at all.
void CompareDuplTest::suffixOfSniffsTheImageType()
{
    QCOMPARE(suffixOf(QByteArray::fromHex("ffd8ffe000104a464946")), QStringLiteral(".jpg"));
    QCOMPARE(suffixOf(QByteArray::fromHex("89504e470d0a1a0a")), QStringLiteral(".png"));
    QCOMPARE(suffixOf(QByteArray::fromHex("524946460000000057454250")), QStringLiteral(".webp"));
    QCOMPARE(suffixOf(QByteArray::fromHex("000000186674797061766966")), QStringLiteral(".avif"));
    QCOMPARE(suffixOf(QByteArray::fromHex("000000186674797061766973")), QStringLiteral(".avif"));
    QCOMPARE(suffixOf(QByteArray("GIF89a")), QStringLiteral(".gif"));
    QCOMPARE(suffixOf(QByteArray("BM1234")), QStringLiteral(".bmp"));
    // Not an image this writer knows: the reader still gets a page it can try to open.
    QCOMPARE(suffixOf(QByteArray("not an image")), QStringLiteral(".jpg"));
    QCOMPARE(suffixOf(QByteArray()), QStringLiteral(".jpg"));
}

// compare-dupl: the merged comic is a zip of stored entries written by hand; it has to be a
// readable zip, not only a file called .cbz.
void CompareDuplTest::zipWriterWritesAStoredArchive()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QList<QPair<QString, QByteArray>> entries = {
        { QStringLiteral("0001.jpg"), QByteArray("first page") },
        { QStringLiteral("0002.png"), QByteArray::fromHex("89504e470d0a1a0a") },
        { QStringLiteral("0003.jpg"), QByteArray() },
    };

    const QString path = directory.filePath(QStringLiteral("merged.cbz"));
    ZipWriter writer;
    QVERIFY(writer.open(path));
    for (const auto &[name, bytes] : entries)
        QVERIFY2(writer.addFile(name, bytes), qPrintable(name));
    QVERIFY(writer.close());

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray archive = file.readAll();
    QVERIFY(archive.startsWith("PK\x03\x04"));

    // The local headers come first, one after the other, and their names and sizes say what
    // was written. The method is 0: the pages are stored, not compressed again.
    QBuffer buffer;
    buffer.setData(archive);
    QVERIFY(buffer.open(QIODevice::ReadOnly));
    QDataStream in(&buffer);
    in.setByteOrder(QDataStream::LittleEndian);
    for (const auto &[name, data] : entries) {
        quint32 signature = 0;
        quint16 version = 0;
        quint16 flags = 0;
        quint16 method = 0;
        quint16 time = 0;
        quint16 date = 0;
        quint32 crc = 0;
        quint32 compressed = 0;
        quint32 uncompressed = 0;
        quint16 nameLength = 0;
        quint16 extraLength = 0;
        in >> signature >> version >> flags >> method >> time >> date >> crc >> compressed >> uncompressed >> nameLength >> extraLength;
        QCOMPARE(signature, quint32(0x04034b50));
        QCOMPARE(method, quint16(0));
        QCOMPARE(flags & 0x0800, quint16(0x0800));
        QCOMPARE(compressed, quint32(data.size()));
        QCOMPARE(uncompressed, quint32(data.size()));

        QByteArray storedName(int(nameLength), Qt::Uninitialized);
        QCOMPARE(in.readRawData(storedName.data(), int(nameLength)), int(nameLength));
        QCOMPARE(storedName, name.toUtf8());
        QByteArray extra(int(extraLength), Qt::Uninitialized);
        in.readRawData(extra.data(), int(extraLength));
        QByteArray stored(int(compressed), Qt::Uninitialized);
        QCOMPARE(in.readRawData(stored.data(), int(compressed)), int(compressed));
        QCOMPARE(stored, data);
    }

    // The end record counts the entries and points at the central directory.
    QVERIFY(archive.size() >= 22);
    QDataStream end(archive.mid(archive.size() - 22));
    end.setByteOrder(QDataStream::LittleEndian);
    quint32 endSignature = 0;
    quint16 disk = 0;
    quint16 centralDisk = 0;
    quint16 entriesThisDisk = 0;
    quint16 entriesTotal = 0;
    quint32 centralSize = 0;
    quint32 centralOffset = 0;
    quint16 commentLength = 0;
    end >> endSignature >> disk >> centralDisk >> entriesThisDisk >> entriesTotal >> centralSize >> centralOffset >> commentLength;
    QCOMPARE(endSignature, quint32(0x06054b50));
    QCOMPARE(entriesThisDisk, quint16(entries.size()));
    QCOMPARE(entriesTotal, quint16(entries.size()));
    QCOMPARE(commentLength, quint16(0));
    QVERIFY(centralOffset + centralSize <= quint32(archive.size() - 22));

    // Every entry is in the central directory too, with the same name and method.
    QBuffer centralBuffer;
    centralBuffer.setData(archive);
    QVERIFY(centralBuffer.open(QIODevice::ReadOnly));
    QVERIFY(centralBuffer.seek(centralOffset));
    QDataStream central(&centralBuffer);
    central.setByteOrder(QDataStream::LittleEndian);
    for (const auto &[name, data] : entries) {
        quint32 signature = 0;
        quint16 madeBy = 0;
        quint16 needed = 0;
        quint16 flags = 0;
        quint16 method = 0;
        quint16 time = 0;
        quint16 date = 0;
        quint32 crc = 0;
        quint32 compressed = 0;
        quint32 uncompressed = 0;
        quint16 nameLength = 0;
        quint16 extraLength = 0;
        quint16 comment = 0;
        quint16 diskStart = 0;
        quint16 internalAttributes = 0;
        quint32 externalAttributes = 0;
        quint32 localOffset = 0;
        central >> signature >> madeBy >> needed >> flags >> method >> time >> date >> crc >> compressed >> uncompressed >> nameLength >> extraLength >> comment >> diskStart >> internalAttributes >> externalAttributes >> localOffset;
        QCOMPARE(signature, quint32(0x02014b50));
        QCOMPARE(method, quint16(0));
        QCOMPARE(compressed, quint32(data.size()));
        QCOMPARE(uncompressed, quint32(data.size()));

        QByteArray storedName(int(nameLength), Qt::Uninitialized);
        QCOMPARE(central.readRawData(storedName.data(), int(nameLength)), int(nameLength));
        QCOMPARE(storedName, name.toUtf8());
        QByteArray extra(int(extraLength), Qt::Uninitialized);
        central.readRawData(extra.data(), int(extraLength));
        QByteArray storedComment(int(comment), Qt::Uninitialized);
        central.readRawData(storedComment.data(), int(comment));
        Q_UNUSED(localOffset);
    }
}

// compare-dupl: the merged file never takes the place of an existing comic next to A.
void CompareDuplTest::mergedFilePathDoesNotOverwrite()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString a = touchFile(directory, QStringLiteral("a.cbz"));
    const QString b = touchFile(directory, QStringLiteral("b.cbz"));

    const QString first = mergedFilePath(a, b);
    QCOMPARE(first, directory.filePath(QStringLiteral("a + b.cbz")));
    QVERIFY(!QFileInfo::exists(first));

    // A file with that name, and then another: the counter keeps going.
    QFile existing(first);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.close();
    QCOMPARE(mergedFilePath(a, b), directory.filePath(QStringLiteral("a + b (2).cbz")));

    QFile second(directory.filePath(QStringLiteral("a + b (2).cbz")));
    QVERIFY(second.open(QIODevice::WriteOnly));
    second.close();
    QCOMPARE(mergedFilePath(a, b), directory.filePath(QStringLiteral("a + b (3).cbz")));

    // The same name, in the folder the user picked: the two comics need not live together, so
    // the merge cannot be tied to A's folder.
    QTemporaryDir other;
    QVERIFY(other.isValid());
    QCOMPARE(mergedFilePathIn(other.path(), a, b), other.filePath(QStringLiteral("a + b.cbz")));
    QFile taken(other.filePath(QStringLiteral("a + b.cbz")));
    QVERIFY(taken.open(QIODevice::WriteOnly));
    taken.close();
    QCOMPARE(mergedFilePathIn(other.path(), a, b), other.filePath(QStringLiteral("a + b (2).cbz")));
    // A's own folder is what the old entry point means, and it is still untouched by the other.
    QCOMPARE(mergedFilePath(a, b), directory.filePath(QStringLiteral("a + b (3).cbz")));
}

QTEST_MAIN(CompareDuplTest)
#include "main.moc"

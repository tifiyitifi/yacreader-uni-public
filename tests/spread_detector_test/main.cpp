#include "spread_join/spread_compose.h"
#include "spread_join/spread_detector.h"
#include "spread_join/spread_scanner.h"

#include <QByteArray>
#include <QImage>
#include <QPainter>
#include <QStringList>
#include <QtTest>

#include <cmath>

using namespace SpreadJoin;

namespace {

constexpr int kPageWidth = 240;
constexpr int kPageHeight = 240;

// A smooth two dimensional pattern: every column carries a real vertical
// profile, and neighbouring columns are close but not identical, like line art.
QImage patternImage(double phase, int width = kPageWidth, int height = kPageHeight)
{
    QImage image(width, height, QImage::Format_Grayscale8);
    for (int y = 0; y < height; ++y) {
        uchar *line = image.scanLine(y);
        for (int x = 0; x < width; ++x) {
            const double value = 128.0 + 70.0 * std::sin(x * 0.055 + y * 0.011 + phase) + 40.0 * std::cos(y * 0.047 - x * 0.019 + phase * 1.7);
            line[x] = static_cast<uchar>(qBound(0.0, value, 255.0));
        }
    }
    return image;
}

QImage addMargin(QImage image, int margin, bool onTheRight)
{
    if (margin <= 0) {
        return image;
    }
    QImage result(image.width() + margin, image.height(), image.format());
    result.fill(255);
    QPainter painter(&result);
    painter.drawImage(onTheRight ? QPoint(0, 0) : QPoint(margin, 0), image);
    return result;
}

QImage leftHalf(const QImage &image)
{
    return image.copy(0, 0, image.width() / 2, image.height());
}

QImage rightHalf(const QImage &image)
{
    return image.copy(image.width() / 2, 0, image.width() / 2, image.height());
}

PageShape portrait()
{
    PageShape shape;
    shape.width = 1000;
    shape.height = 1500;
    shape.known = true;
    return shape;
}

PageShape landscape()
{
    PageShape shape;
    shape.width = 1500;
    shape.height = 1000;
    shape.known = true;
    return shape;
}

PageShape unknown()
{
    return PageShape();
}

QString unitsToString(const QVector<QVector<int>> &units)
{
    QStringList groups;
    for (const QVector<int> &unit : units) {
        QStringList pages;
        for (int page : unit) {
            pages << QString::number(page);
        }
        groups << "(" + pages.join(',') + ")";
    }
    return groups.join("");
}

QVector<PairState> pairsWithSpreads(int pageCount, const QVector<int> &spreadStarts)
{
    QVector<PairState> pairs(qMax(0, pageCount - 1), PairState::NotSpread);
    for (int start : spreadStarts) {
        if (start >= 0 && start < pairs.size()) {
            pairs[start] = PairState::Spread;
        }
    }
    return pairs;
}

QVector<PageShape> allPortrait(int pageCount)
{
    return QVector<PageShape>(pageCount, portrait());
}

// Everything the thresholds are tuned on, in one line, for a failing assertion.
QString diagnostics(const SpreadAnalysis &analysis)
{
    return QString("score=%1 correlation=%2 gradient=%3 ratio=%4 seam=%5 local=%6 repeat=%7/%8 content=%9/%10 trim=%11/%12 overlap=%13 side=%14")
            .arg(analysis.score)
            .arg(analysis.correlation)
            .arg(analysis.gradientCorrelation)
            .arg(analysis.ratio)
            .arg(analysis.seamDifference)
            .arg(analysis.localDifference)
            .arg(analysis.repeatA)
            .arg(analysis.repeatB)
            .arg(analysis.aHasContent)
            .arg(analysis.bHasContent)
            .arg(analysis.trimA)
            .arg(analysis.trimB)
            .arg(analysis.overlap)
            .arg(static_cast<int>(analysis.seamSide));
}

// The complete picture, and the two files cut out of it with a strip of shared
// pixels: this is how a digital export that duplicated the seam looks. When
// `aOnLeft` is false the files are stored in the wrong order, which happens when
// the pages are exported in the order they were drawn.
struct OverlappingPages {
    QImage pageA;
    QImage pageB;
};

OverlappingPages overlappingPages(const QImage &wide, int pageWidth, int overlap, bool aOnLeft)
{
    const QImage left = wide.copy(0, 0, pageWidth, wide.height());
    const QImage right = wide.copy(pageWidth - overlap, 0, pageWidth, wide.height());
    if (aOnLeft) {
        return { left, right };
    }
    return { right, left };
}

QImage paintInnerEdge(QImage page, int width, bool onTheRight)
{
    QPainter painter(&page);
    painter.fillRect(onTheRight ? QRect(page.width() - width, 0, width, page.height())
                                : QRect(0, 0, width, page.height()),
                     Qt::white);
    return page;
}

} // namespace

class SpreadDetectorTest : public QObject
{
    Q_OBJECT

private slots:
    // --- seam detection -----------------------------------------------------

    void splitWithPaperMarginsIsContinuous()
    {
        const QImage base = patternImage(0.0);
        const QImage a = addMargin(leftHalf(base), 10, true);
        const QImage b = addMargin(rightHalf(base), 10, false);

        const SpreadAnalysis result = analyzeHorizontalSeam(a, b);

        QVERIFY(result.continuous);
        QCOMPARE(result.trimA, 10);
        QCOMPARE(result.trimB, 10);
        QVERIFY(result.aHasContent);
        QVERIFY(result.bHasContent);
        QVERIFY2(result.gradientCorrelation >= 0.25f, qPrintable(QString::number(result.gradientCorrelation)));
    }

    void splitWithoutMarginsIsContinuous()
    {
        const QImage base = patternImage(0.0);
        const QImage a = leftHalf(base);
        const QImage b = rightHalf(base);

        const SpreadAnalysis result = analyzeHorizontalSeam(a, b);

        QVERIFY(result.continuous);
        QCOMPARE(result.trimA, 0);
        QCOMPARE(result.trimB, 0);
    }

    void reversedPaperSpreadIsDetected()
    {
        // A right-to-left scan stores its halves in reading order: the second
        // file holds the left half. The paper margins sit on B's right and A's
        // left, which the old detector never measured.
        const QImage base = patternImage(0.0);
        const QImage a = addMargin(rightHalf(base), 10, false);
        const QImage b = addMargin(leftHalf(base), 10, true);

        const SpreadAnalysis result = analyzeHorizontalSeam(a, b);

        QVERIFY2(result.continuous, qPrintable(diagnostics(result)));
        QCOMPARE(result.seamSide, SeamSide::BOnLeft);
        QCOMPARE(result.trimA, 10);
        QCOMPARE(result.trimB, 10);
    }

    void reversedPaperSpreadSurvivesBalance()
    {
        // The Izanai 02-03 sample is BOnLeft with no shared strip: the Balanced
        // preset has to keep it while it rejects the white-edge false join.
        const QImage base = patternImage(0.0);
        const QImage a = addMargin(rightHalf(base), 10, false);
        const QImage b = addMargin(leftHalf(base), 10, true);

        const DetectorParams balanced = detectorParamsForSensitivity(Sensitivity::Balanced);
        const SpreadAnalysis result = analyzeHorizontalSeam(a, b, QSize(), QSize(), balanced);

        QVERIFY2(result.continuous, qPrintable(diagnostics(result)));
        QCOMPARE(result.seamSide, SeamSide::BOnLeft);
    }

    // spread-join: a manual join picks a side, and each side has its own trims.
    // Flipping the order must not reuse the margins measured on the other edges.
    void seamCandidatesKeepTheGeometryOfEachSide()
    {
        const QImage base = patternImage(0.0);
        const QImage other = patternImage(2.9);
        QImage a = other.copy(0, 0, kPageWidth / 2, kPageHeight);
        QImage b = base.copy(kPageWidth / 2, 0, kPageWidth / 2, kPageHeight);
        a = addMargin(a, 10, true); // paper on A's right edge
        b = addMargin(b, 10, false); // paper on B's left edge

        const SeamCandidates candidates = analyzeSeamCandidates(a, b);

        // The artwork does not continue across the seam, so neither order passes.
        QVERIFY(!candidates.aOnLeft.analysis.continuous);
        QVERIFY(!candidates.bOnLeft.analysis.continuous);
        QCOMPARE(candidates.preferred, SeamSide::None);

        // A on the left measures A's right and B's left.
        QCOMPARE(candidates.aOnLeft.analysis.trimA, 10);
        QCOMPARE(candidates.aOnLeft.analysis.trimB, 10);
        // B on the left measures B's right and A's left, which are not paper.
        QCOMPARE(candidates.bOnLeft.analysis.trimA, 0);
        QCOMPARE(candidates.bOnLeft.analysis.trimB, 0);
    }

    void sensitivityMapping()
    {
        const DetectorParams loose = DetectorParams();
        QCOMPARE(loose.minGradientCorrelation, 0.18);
        QCOMPARE(loose.maxRatio, 1.90);
        QCOMPARE(loose.maxSeamDifference, 72);
        QCOMPARE(loose.minScore, 0.55);
        QCOMPARE(loose.minRepeatDistance, 2.0);
        QCOMPARE(loose.minContentRowsPercent, 10);

        const DetectorParams strict = detectorParamsForSensitivity(Sensitivity::Strict);
        QCOMPARE(strict.minGradientCorrelation, 0.50);
        QCOMPARE(strict.maxRatio, 1.15);
        QCOMPARE(strict.maxSeamDifference, 22);
        QCOMPARE(strict.minScore, 0.75);
        QCOMPARE(strict.minRepeatDistance, 6.0);
        QCOMPARE(strict.minContentRowsPercent, 25);

        const DetectorParams balanced = detectorParamsForSensitivity(Sensitivity::Balanced);
        QCOMPARE(balanced.minGradientCorrelation, 0.42);
        QCOMPARE(balanced.maxRatio, 1.35);
        QCOMPARE(balanced.maxSeamDifference, 56);
        QCOMPARE(balanced.minScore, 0.66);
        QCOMPARE(balanced.minRepeatDistance, 4.0);
        QCOMPARE(balanced.minContentRowsPercent, 15);

        const DetectorParams custom = detectorParamsForSensitivity(Sensitivity::Custom);
        QCOMPARE(custom.minGradientCorrelation, balanced.minGradientCorrelation);
        QCOMPARE(custom.maxRatio, balanced.maxRatio);

        QCOMPARE(sensitivityFromInt(0), Sensitivity::Strict);
        QCOMPARE(sensitivityFromInt(1), Sensitivity::Balanced);
        QCOMPARE(sensitivityFromInt(2), Sensitivity::Loose);
        QCOMPARE(sensitivityFromInt(3), Sensitivity::Custom);
        QCOMPARE(sensitivityFromInt(99), Sensitivity::Balanced);
    }

    void unrelatedPagesAreNotContinuous()
    {
        const QImage base = patternImage(0.0);
        const QImage other = patternImage(2.9);
        const QImage a = addMargin(leftHalf(base), 12, true);
        const QImage b = addMargin(leftHalf(other), 12, false);

        const SpreadAnalysis result = analyzeHorizontalSeam(a, b);

        QVERIFY(!result.continuous);
        // The paper margin is still measured: it is useful to know even when the
        // pages are not a single picture.
        QCOMPARE(result.trimA, 12);
        QCOMPARE(result.trimB, 12);
    }

    void identicalPagesAreNotASpread()
    {
        // Columns that do not vary horizontally would look like a perfect seam.
        QImage gradient(kPageWidth, kPageHeight, QImage::Format_Grayscale8);
        for (int y = 0; y < kPageHeight; ++y) {
            const uchar value = static_cast<uchar>(qBound(0, y * 255 / kPageHeight, 255));
            uchar *line = gradient.scanLine(y);
            for (int x = 0; x < kPageWidth; ++x) {
                line[x] = value;
            }
        }

        const SpreadAnalysis result = analyzeHorizontalSeam(gradient, gradient);
        QVERIFY(!result.continuous);
    }

    void pagesOfDifferentHeightAreNotJoined()
    {
        const QImage base = patternImage(0.0);
        const QImage a = leftHalf(base);
        QImage b = rightHalf(base).copy(0, 0, base.width() / 2, base.height() * 9 / 10);

        const SpreadAnalysis result = analyzeHorizontalSeam(a, b);
        QVERIFY(!result.continuous);
    }

    void blankPagesAreNotContinuous()
    {
        QImage a(kPageWidth / 2, kPageHeight, QImage::Format_Grayscale8);
        QImage b(kPageWidth / 2, kPageHeight, QImage::Format_Grayscale8);
        a.fill(255);
        b.fill(255);

        const SpreadAnalysis result = analyzeHorizontalSeam(a, b);
        QVERIFY(!result.continuous);
    }

    void periodicBackgroundIsNotASpread()
    {
        // Squared paper (and screentone) repeats itself, so the edge of one page
        // matches the edge of an unrelated page exactly. Without the periodicity
        // gate this pair scores like a real spread.
        const auto gridPage = [](const QRect &shape) {
            QImage page(kPageWidth / 2, kPageHeight, QImage::Format_RGB32);
            page.fill(Qt::white);
            QPainter painter(&page);
            painter.setPen(QColor(150, 150, 150));
            for (int x = 0; x < page.width(); x += 9) {
                painter.drawLine(x, 0, x, page.height());
            }
            for (int y = 0; y < page.height(); y += 9) {
                painter.drawLine(0, y, page.width(), y);
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            painter.drawRect(shape);
            return page;
        };

        const SpreadAnalysis result = analyzeHorizontalSeam(gridPage(QRect(20, 20, 40, 40)),
                                                            gridPage(QRect(30, 150, 30, 40)));
        QVERIFY2(!result.continuous, qPrintable(diagnostics(result)));
        QVERIFY(result.repeatA < 2.0f);
    }

    void overlappingSpreadIsDetected()
    {
        // A digital export can duplicate the strip at the seam: page A's right
        // edge and page B's left edge then carry the same 60 pixels. The seam
        // comparison alone cannot see that, because the two adjacent columns are
        // 60 pixels apart in the picture.
        constexpr int pageWidth = 1200;
        constexpr int pageHeight = 1800;
        constexpr int overlap = 60;
        const QImage wide = patternImage(0.0, pageWidth * 2 - overlap, pageHeight);
        const OverlappingPages pages = overlappingPages(wide, pageWidth, overlap, true);

        const SpreadAnalysis result = analyzeHorizontalSeam(pages.pageA, pages.pageB);

        QVERIFY2(result.continuous, qPrintable(diagnostics(result)));
        QCOMPARE(result.seamSide, SeamSide::AOnLeft);
        QVERIFY2(result.overlap >= 57 && result.overlap <= 63, qPrintable(QString::number(result.overlap)));
        // The shared strip is the geometry: nothing is paper, so nothing is cut.
        QCOMPARE(result.trimA, 0);
        QCOMPARE(result.trimB, 0);
    }

    void reversedOverlappingSpreadIsDetected()
    {
        // The same picture with the two files stored in the other order. The
        // analysis has to report where the seam is instead of assuming the first
        // page belongs on the left: one comic can mix both orders.
        constexpr int pageWidth = 1200;
        constexpr int pageHeight = 1800;
        constexpr int overlap = 60;
        const QImage wide = patternImage(0.0, pageWidth * 2 - overlap, pageHeight);
        const OverlappingPages pages = overlappingPages(wide, pageWidth, overlap, false);

        const SpreadAnalysis result = analyzeHorizontalSeam(pages.pageA, pages.pageB);

        QVERIFY2(result.continuous, qPrintable(diagnostics(result)));
        QCOMPARE(result.seamSide, SeamSide::BOnLeft);
        QVERIFY2(result.overlap >= 57 && result.overlap <= 63, qPrintable(QString::number(result.overlap)));
    }

    void paperAtTheInnerEdgesIsNotAnOverlap()
    {
        // The trap that made a pixel difference alone unusable: two white margins
        // match perfectly and score lower than a real spread. The band has to
        // hold artwork.
        constexpr int pageWidth = 1200;
        constexpr int pageHeight = 1800;
        const QImage a = paintInnerEdge(patternImage(0.0, pageWidth, pageHeight), 100, true);
        const QImage b = paintInnerEdge(patternImage(2.9, pageWidth, pageHeight), 100, false);

        const SpreadAnalysis result = analyzeHorizontalSeam(a, b);

        QVERIFY2(!result.continuous, qPrintable(diagnostics(result)));
        QCOMPARE(result.overlap, 0);
    }

    void similarCompositionIsNotAnOverlap()
    {
        // Two pages of the same scene look alike overall, but the pixels are not
        // the same pixels. This is the pair a mean difference alone can miss.
        constexpr int pageWidth = 1200;
        constexpr int pageHeight = 1800;
        const QImage a = patternImage(0.0, pageWidth, pageHeight);
        const QImage b = patternImage(2.9, pageWidth, pageHeight);

        const SpreadAnalysis result = analyzeHorizontalSeam(a, b);

        QVERIFY2(!result.continuous, qPrintable(diagnostics(result)));
    }

    void aPeriodicEdgeIsNotAnOverlap()
    {
        // Screentone and squared paper repeat their own columns, so sliding one
        // page over the other eventually matches them exactly. The repetition
        // gate rejects that even when the band carries real dark and light.
        const auto gridPage = [](int shift) {
            QImage page(1200, 1800, QImage::Format_RGB32);
            page.fill(Qt::white);
            QPainter painter(&page);
            painter.setPen(QColor(120, 120, 120));
            for (int x = shift; x < page.width(); x += 9) {
                painter.drawLine(x, 0, x, page.height());
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            painter.drawRect(QRect(200 + shift, 300, 300, 700));
            return page;
        };

        const SpreadAnalysis result = analyzeHorizontalSeam(gridPage(0), gridPage(4));

        QVERIFY2(!result.continuous, qPrintable(diagnostics(result)));
    }

    void downscaledPagesReportTrimsInStoredPixels()
    {
        // The scanner decodes at a reduced size; the trim has to be reported in
        // the pixels of the stored page, or the renderer would cut too little.
        const QImage base = patternImage(0.0, 1200, 1200);
        const QImage storedA = addMargin(leftHalf(base), 40, true);
        const QImage storedB = addMargin(rightHalf(base), 40, false);

        // The scanner keeps the aspect: the analysis images are a quarter wide.
        const QImage scaledA = storedA.scaledToHeight(300, Qt::SmoothTransformation);
        const QImage scaledB = storedB.scaledToHeight(300, Qt::SmoothTransformation);

        const SpreadAnalysis result = analyzeHorizontalSeam(scaledA, scaledB, storedA.size(), storedB.size());

        QVERIFY2(result.continuous, qPrintable(diagnostics(result)));
        // 40 stored pixels of a 640 pixel page. In the analysis image that is
        // about 9 pixels, so a trim reported as 9 would cut a quarter of it.
        QVERIFY2(result.trimA >= 36 && result.trimA <= 44, qPrintable(QString::number(result.trimA)));
        QVERIFY2(result.trimB >= 36 && result.trimB <= 44, qPrintable(QString::number(result.trimB)));
    }

    void veryWideMarginsAreNotJoined()
    {
        // The paper margin is the safety limit of the cut, and the search for
        // content stops there too: a page whose inner margin is wider is left
        // alone instead of being cut into the artwork. That is a missed spread,
        // never a damaged page.
        const QImage base = patternImage(0.0, 1000, 1000);
        const QImage storedA = addMargin(leftHalf(base), 300, true);
        const QImage storedB = addMargin(rightHalf(base), 300, false);

        const SpreadAnalysis result = analyzeHorizontalSeam(storedA, storedB);

        QVERIFY2(!result.continuous, qPrintable(diagnostics(result)));
        QVERIFY(result.trimA <= storedA.width() / 10 + 1);
        QVERIFY(result.trimB <= storedB.width() / 10 + 1);
    }

    // --- grouping -----------------------------------------------------------

    void pageBeforeASpreadStandsAlone()
    {
        // The case the feature exists for: 4 and 5 are one picture.
        const auto units = buildUnits(allPortrait(9), pairsWithSpreads(9, { 3 }), false);
        QCOMPARE(unitsToString(units), QString("(0,1)(2)(3,4)(5,6)(7,8)"));
    }

    void twoSpreadsInARow()
    {
        const auto units = buildUnits(allPortrait(9), pairsWithSpreads(9, { 3, 5 }), false);
        QCOMPARE(unitsToString(units), QString("(0,1)(2)(3,4)(5,6)(7,8)"));
    }

    void coverAloneWithEvenAndOddSpreads()
    {
        // Cover alone shifts the parity: the spread may pair naturally or need
        // the page before it to step aside.
        const auto natural = buildUnits(allPortrait(9), pairsWithSpreads(9, { 3 }), true);
        QCOMPARE(unitsToString(natural), QString("(0)(1,2)(3,4)(5,6)(7,8)"));

        const auto shifted = buildUnits(allPortrait(9), pairsWithSpreads(9, { 2 }), true);
        QCOMPARE(unitsToString(shifted), QString("(0)(1)(2,3)(4,5)(6,7)(8)"));
    }

    void withoutSpreadsTheGroupingIsTheReadersOwn()
    {
        // The option is on by default, so a comic without spreads must come out
        // exactly as before: covers alone, then pairs of portrait pages.
        QVector<PageShape> pages = allPortrait(9);
        const auto units = buildUnits(pages, pairsWithSpreads(9, { }), true);
        QCOMPARE(unitsToString(units), QString("(0)(1,2)(3,4)(5,6)(7,8)"));
    }

    void landscapePagesStandAloneAndResetThePairing()
    {
        QVector<PageShape> pages = allPortrait(8);
        pages[2] = landscape();
        const auto units = buildUnits(pages, pairsWithSpreads(8, { }), false);
        // 1 and 2 cannot pair, so 1 stands alone too and the pairs restart at 3.
        QCOMPARE(unitsToString(units), QString("(0,1)(2)(3,4)(5,6)(7)"));
    }

    void rotationChangesWhatCountsAsPortrait()
    {
        // Double page mode pairs pages that are taller than wide in storage; the
        // viewer rotation swaps width and height in the buffer, so it must not
        // change the grouping.
        QVector<PageShape> pages = allPortrait(4);
        pages[1] = landscape();
        QCOMPARE(unitsToString(buildUnits(pages, pairsWithSpreads(4, { }), false)), QString("(0)(1)(2,3)"));
    }

    void spreadOnALandscapePairIsIgnored()
    {
        QVector<PageShape> pages = allPortrait(5);
        pages[2] = landscape();
        const auto units = buildUnits(pages, pairsWithSpreads(5, { 2 }), false);
        QCOMPARE(unitsToString(units), QString("(0,1)(2)(3,4)"));
    }

    void shortComicsAreHandled()
    {
        QCOMPARE(unitsToString(buildUnits(allPortrait(1), { }, false)), QString("(0)"));
        QCOMPARE(unitsToString(buildUnits(allPortrait(2), pairsWithSpreads(2, { }), false)), QString("(0,1)"));
        QCOMPARE(unitsToString(buildUnits(allPortrait(2), pairsWithSpreads(2, { }), true)), QString("(0)(1)"));
        QCOMPARE(unitsToString(buildUnits(allPortrait(3), pairsWithSpreads(3, { 0 }), false)), QString("(0,1)(2)"));
    }

    void unknownShapesNeverPair()
    {
        QVector<PageShape> pages { unknown(), unknown(), portrait(), portrait() };
        const auto units = buildUnits(pages, QVector<PairState>(3, PairState::NotSpread), false);
        QCOMPARE(unitsToString(units), QString("(0)(1)(2,3)"));
    }

    // spread-join: a pair the reader joined by hand is made whatever the scan
    // reached and whatever the page shapes are.
    void aForcedPairIsMadeOnLandscapePages()
    {
        QVector<PageShape> pages = allPortrait(5);
        pages[2] = landscape();
        const auto units = buildUnits(pages, pairsWithSpreads(5, { 2 }), false, { 2 });
        QCOMPARE(unitsToString(units), QString("(0,1)(2,3)(4)"));
    }

    void aForcedPairIsMadeOnUnknownPages()
    {
        QVector<PageShape> pages = allPortrait(6);
        pages[3] = unknown();
        pages[4] = unknown();
        // The pair at 3 is above the scanned prefix, so its shape is unknown.
        const auto units = buildUnits(pages, pairsWithSpreads(6, { 3 }), false, { 3 });
        QCOMPARE(unitsToString(units), QString("(0,1)(2)(3,4)(5)"));
    }

    // spread-join: the scan reads a header before decoding, so that a page which
    // cannot be half of a spread costs a header parse instead of a full decode.
    void spreadHalfCandidatesNeedAPortraitShape()
    {
        const DetectorParams params;
        QVERIFY(couldBeSpreadHalf(QSize(800, 1200), params));
        QVERIFY(couldBeSpreadHalf(QSize(800, 2000), params));
        // A webtoon strip: what used to keep the scan on one core for minutes.
        QVERIFY(!couldBeSpreadHalf(QSize(800, 10082), params));
        // Landscape halves are never paired either.
        QVERIFY(!couldBeSpreadHalf(QSize(1500, 1000), params));
        QVERIFY(!couldBeSpreadHalf(QSize(1000, 1000), params));
        // An invalid size means the backend could not answer: decode to find out.
        QVERIFY(couldBeSpreadHalf(QSize(), params));
        QVERIFY(couldBeSpreadHalf(QSize(0, 1000), params));
    }

    void spreadHalfThresholdFollowsTheParams()
    {
        DetectorParams params;
        params.maxSpreadHalfAspect = 3.0;
        QVERIFY(couldBeSpreadHalf(QSize(800, 2400), params));
        QVERIFY(!couldBeSpreadHalf(QSize(800, 2401), params));

        params.maxSpreadHalfAspect = 1.2;
        QVERIFY(!couldBeSpreadHalf(QSize(800, 1200), params));
    }

    // spread-join: the geometry both pipelines share.
    void composedSpreadDropsTheSharedStripOnce()
    {
        QImage leftImage(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        leftImage.fill(Qt::red);
        QImage rightImage(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        rightImage.fill(Qt::blue);

        const QImage composed = composeSpread(leftImage, rightImage, 0, true, 0, 0, 24);
        QCOMPARE(composed.size(), QSize(kPageWidth * 2 - 24, kPageHeight));
        QCOMPARE(composed.pixelColor(kPageWidth - 1, kPageHeight / 2), QColor(Qt::red));
        QCOMPARE(composed.pixelColor(kPageWidth, kPageHeight / 2), QColor(Qt::blue));
    }

    void composedSpreadFollowsTheDetectedOrder()
    {
        QImage leftImage(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        leftImage.fill(Qt::red);
        QImage rightImage(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        rightImage.fill(Qt::blue);

        // B owns the left edge this time, which is what a reversed digital export
        // needs.
        const QImage composed = composeSpread(leftImage, rightImage, 0, false, 0, 0, 24);
        QCOMPARE(composed.size(), QSize(kPageWidth * 2 - 24, kPageHeight));
        QCOMPARE(composed.pixelColor(0, kPageHeight / 2), QColor(Qt::blue));
        QCOMPARE(composed.pixelColor(composed.width() - 1, kPageHeight / 2), QColor(Qt::red));
    }

    void composedSpreadTrimsThePaperMargins()
    {
        QImage leftImage(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        leftImage.fill(Qt::red);
        QImage rightImage(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        rightImage.fill(Qt::blue);

        const QImage composed = composeSpread(leftImage, rightImage, 0, true, 10, 16, 0);
        QCOMPARE(composed.size(), QSize(kPageWidth * 2 - 26, kPageHeight));
    }

    void composedSpreadTrimsReversedPaperMargins()
    {
        // B on the left: B's inner edge is its right, A's is its left. Trimming
        // the wrong side leaves the white of the margins at the seam.
        QImage pageA(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        pageA.fill(Qt::red);
        QPainter painterA(&pageA);
        painterA.fillRect(QRect(0, 0, 20, kPageHeight), Qt::white);
        QImage pageB(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        pageB.fill(Qt::blue);
        QPainter painterB(&pageB);
        painterB.fillRect(QRect(kPageWidth - 20, 0, 20, kPageHeight), Qt::white);

        const QImage composed = composeSpread(pageA, pageB, 0, false, 20, 20, 0);
        QCOMPARE(composed.size(), QSize(kPageWidth * 2 - 40, kPageHeight));
        const int seam = kPageWidth - 20;
        QCOMPARE(composed.pixelColor(seam - 1, kPageHeight / 2), QColor(Qt::blue));
        QCOMPARE(composed.pixelColor(seam, kPageHeight / 2), QColor(Qt::red));
    }

    void rotatedSpreadStacksTheHalves()
    {
        QImage leftImage(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        leftImage.fill(Qt::red);
        QImage rightImage(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        rightImage.fill(Qt::blue);

        // At 90 degrees the seam is horizontal, so the halves stack.
        const QImage composed = composeSpread(leftImage, rightImage, 90, true, 0, 0, 0);
        QCOMPARE(composed.width(), kPageWidth);
        QCOMPARE(composed.height(), kPageHeight * 2);
    }

    void rotated180ReversedSpreadTrimsTheInnerEdges()
    {
        // A scan read upside down: the buffer is rotated 180, so a page's stored
        // left edge is on the screen right. BOnLeft with the paper margins on the
        // stored inner edges is the case the trim mapping used to get wrong.
        QImage pageA(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        pageA.fill(Qt::red);
        QPainter painterA(&pageA);
        painterA.fillRect(QRect(0, 0, 20, kPageHeight), Qt::white);
        QImage pageB(kPageWidth, kPageHeight, QImage::Format_ARGB32);
        pageB.fill(Qt::blue);
        QPainter painterB(&pageB);
        painterB.fillRect(QRect(kPageWidth - 20, 0, 20, kPageHeight), Qt::white);

        // 180 degrees: the stored right half (A) lands on the screen left, and
        // the stored left half (B) on the screen right.
        const QImage composed = composeSpread(pageA, pageB, 180, false, 20, 20, 0);
        QCOMPARE(composed.size(), QSize(kPageWidth * 2 - 40, kPageHeight));
        const int seam = kPageWidth - 20;
        QCOMPARE(composed.pixelColor(seam - 1, kPageHeight / 2), QColor(Qt::red));
        QCOMPARE(composed.pixelColor(seam, kPageHeight / 2), QColor(Qt::blue));
    }
    // spread-join: a page the decoder cannot read is still answered. The scan is the prefix
    // the grouping waits for, so one silent page stops every page after it: the scan never
    // reaches the next page and the reader keeps "finding spreads" for the rest of the book.
    void scannerReportsAPageItCannotDecode()
    {
        SpreadScanner scanner;
        QList<int> pages;
        bool everyShapeUnknown = true;
        QObject::connect(&scanner, &SpreadScanner::pageScanned, &scanner,
                         [&pages, &everyShapeUnknown](int page, const PageShape &shape, bool, const SpreadAnalysis &) {
                             pages.append(page);
                             everyShapeUnknown = everyShapeUnknown && !shape.known;
                         });

        const QByteArray unreadable("not an image");
        for (int page = 0; page < 10; ++page)
            scanner.enqueue(page, unreadable, page > 0 ? unreadable : QByteArray());

        QTRY_COMPARE_WITH_TIMEOUT(pages.size(), 10, 10000);
        QCOMPARE(pages, QList<int>({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 }));
        QVERIFY(everyShapeUnknown);
    }
};

QTEST_GUILESS_MAIN(SpreadDetectorTest)

#include "main.moc"

#include "webtoon/webtoon_background.h"
#include "webtoon/webtoon_detector.h"
#include "webtoon/webtoon_scanner.h"
#include "webtoon/webtoon_slicer.h"
#include "webtoon/webtoon_state.h"
#include "webtoon/webtoon_transform.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QtTest>

#include <cmath>
#include <utility>

using namespace Webtoon;

namespace {

PageShape page(int width, int height)
{
    PageShape shape;
    shape.width = width;
    shape.height = height;
    return shape;
}

// A smooth, structured image: the bands are never flat, so the seam test has
// something to compare.
QImage pattern(int width, int height, double phase)
{
    QImage image(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const double value = 128.0 + 70.0 * std::sin(x * 0.09 + phase) + 40.0 * std::cos(y * 0.11 - phase);
            const int level = qBound(0, int(value), 255);
            line[x] = qRgb(level, level, level);
        }
    }
    return image;
}

// A run with no content measurement: the uniform grid the reader falls back to
// while the book is being measured.
QVector<BandedSlice> uniformRun(const QVector<QSize> &pages, int first, int last)
{
    return sliceRun(pages, QVector<QVector<Gap>>(), QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                    QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), QVector<int>(), QVector<QPoint>(), first,
                    last, SliceSettings());
}

QVector<quint8> flatQuiet(int height, quint8 value)
{
    return QVector<quint8>((height + kQuietBandRows - 1) / kQuietBandRows, value);
}

QVector<quint8> flatDominant(int height, quint8 value)
{
    return QVector<quint8>((height + kQuietBandRows - 1) / kQuietBandRows, value);
}

// The share of paper of every band of a single-page fixture, in percent.
QVector<quint8> flatPaper(int height, quint8 value)
{
    return QVector<quint8>((height + kQuietBandRows - 1) / kQuietBandRows, value);
}

// The ink of every analysis row of a page, as the measurement stores it (see
// `State::ink`): one byte per row of the image the scanner decoded, `scale`
// stored rows each.
QVector<quint8> flatInk(int storedHeight, qreal scale, quint8 value)
{
    const int rows = qMax(1, int(std::ceil(qreal(storedHeight) / scale)));
    return QVector<quint8>(rows, value);
}

// Where the ink of every analysis row sits, as the measurement stores it: one
// mask of sixteenths per analysis row.
QVector<quint16> flatInkBins(int storedHeight, qreal scale, quint16 value)
{
    const int rows = qMax(1, int(std::ceil(qreal(storedHeight) / scale)));
    return QVector<quint16>(rows, value);
}

// The page the balloon-white fixtures share: a drawing above, a balloon whose
// frame box grew over it, and a drawing below. The frame is 1152..1504 while the
// balloon's own white is 1248..1455 and the words are 1296..1408, so the frame's
// top sits 96 rows inside the drawing above.
struct OneBalloonPage {
    QVector<QSize> pages { QSize(800, 2600) };
    QVector<QVector<Gap>> gaps;
    QVector<QVector<quint8>> quiet { flatQuiet(2600, 120) };
    QVector<QVector<quint8>> dominant { flatDominant(2600, 30) };
    QVector<QVector<quint8>> pair { flatDominant(2600, 35) };
    QVector<QVector<quint8>> neutral { flatDominant(2600, 10) };
    QVector<PageArtwork> artwork { PageArtwork() };
    QVector<QVector<quint8>> ink { flatInk(2600, 4.0, 0) };
    QVector<qreal> scale { 4.0 };
    SliceSettings settings;

    OneBalloonPage()
    {
        artwork[0].paper = flatPaper(2600, 0);
        artwork[0].fill = flatDominant(2600, 0);
        // The balloon's white: rows 1248..1455, one tone of paper.
        for (int band = 1248 / kQuietBandRows; band <= 1455 / kQuietBandRows; ++band) {
            quiet[0][band] = 2;
            dominant[0][band] = 95;
            pair[0][band] = 85;
            neutral[0][band] = 95;
            artwork[0].paper[band] = 99;
            artwork[0].fill[band] = 255;
        }
        // The words, and the frame grown over the drawing above them.
        TextRegion caption { 1296, 1408 };
        caption.frameTop = 1152;
        caption.frameBottom = 1504;
        artwork[0].balloons = { caption };
        // Row ink: the drawing above the balloon is inked, and the balloon's
        // white carries only its two side lines, which the whole-row ink counts.
        for (int row = 0; row < 1248; ++row) {
            ink[0][int(row / 4.0)] = 60;
        }
        for (int row = 1248; row < 1456; ++row) {
            ink[0][int(row / 4.0)] = 8;
        }
        settings.maxPageAspect = 0; // the separator is what is under test
    }

    // Where the ink sits: the balloon's two sides at 200 and 600, one sixteenth
    // each on the white rows, and a wide drawing elsewhere.
    void withOutlineBins()
    {
        artwork[0].inkBins = flatInkBins(2600, 4.0, 0);
        for (int row = 0; row < 1248; ++row) {
            artwork[0].inkBins[int(row / 4.0)] = 0xFFFF;
        }
        for (int row = 1248; row < 1456; ++row) {
            artwork[0].inkBins[int(row / 4.0)] = 0x1010;
        }
    }

    QVector<BandedSlice> run() const
    {
        return sliceRun(pages, gaps, quiet, dominant, pair, neutral, QVector<int>(), QVector<QPoint>(), 0, 0,
                        settings, nullptr, nullptr, artwork, QVector<QVector<Gap>>(), ink, scale);
    }
};

// The run cut with the row ink of every page. `compressed` receives the runs the
// page dropped, the same list `visibleRanges` walks.
QVector<BandedSlice> inkRun(const QVector<QSize> &pages, const QVector<QVector<Gap>> &gaps,
                            const QVector<QVector<quint8>> &quiet, const QVector<PageArtwork> &artwork,
                            const QVector<QVector<quint8>> &ink, const QVector<qreal> &scale,
                            const SliceSettings &settings, QVector<SliceOrigin> *origins = nullptr,
                            QVector<QPair<int, int>> *compressed = nullptr)
{
    return sliceRun(pages, gaps, quiet, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                    QVector<QVector<quint8>>(), QVector<int>(), QVector<QPoint>(), 0, int(pages.size()) - 1, 0,
                    settings, origins, nullptr, artwork, QVector<QVector<Gap>>(), compressed, ink, scale);
}

QVector<BandedSlice> measuredRun(const QVector<QSize> &pages,
                                 const QVector<QVector<Gap>> &gaps,
                                 const QVector<QVector<quint8>> &quiet,
                                 const QVector<int> &seams = QVector<int>(),
                                 const QVector<QPoint> &forcedSplits = QVector<QPoint>(),
                                 const SliceSettings &settings = SliceSettings(),
                                 const QVector<QVector<quint8>> &dominant = QVector<QVector<quint8>>(),
                                 const QVector<QVector<quint8>> &dominantPair = QVector<QVector<quint8>>(),
                                 const QVector<QVector<quint8>> &neutral = QVector<QVector<quint8>>())
{
    return sliceRun(pages, gaps, quiet, dominant, dominantPair, neutral, seams, forcedSplits, 0,
                    int(pages.size()) - 1, settings);
}

// The run cut with the artwork measurement: the balloons a cut must not cross and
// the coarse edge layout that says whether a drawing continues across a row.
QVector<BandedSlice> artworkRun(const QVector<QSize> &pages, const QVector<QVector<Gap>> &gaps,
                                const QVector<QVector<quint8>> &quiet, const QVector<PageArtwork> &artwork,
                                const SliceSettings &settings, QVector<SliceOrigin> *origins = nullptr,
                                QVector<RejectedCut> *rejections = nullptr)
{
    return sliceRun(pages, gaps, quiet, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                    QVector<QVector<quint8>>(), QVector<int>(), QVector<QPoint>(), 0, int(pages.size()) - 1,
                    settings, origins, rejections, artwork);
}

// The artwork measurement plus the colour profiles the dialogue tests need: a
// caller that hands in both, like the reader does.
QVector<BandedSlice> profileRun(const QVector<QSize> &pages, const QVector<QVector<Gap>> &gaps,
                                const QVector<QVector<quint8>> &quiet, const QVector<QVector<quint8>> &dominant,
                                const QVector<QVector<quint8>> &pair, const QVector<QVector<quint8>> &neutral,
                                const QVector<PageArtwork> &artwork, const SliceSettings &settings)
{
    return sliceRun(pages, gaps, quiet, dominant, pair, neutral, QVector<int>(), QVector<QPoint>(), 0,
                    int(pages.size()) - 1, settings, nullptr, nullptr, artwork);
}

// A structure profile with the same edge layout in every band.
QVector<quint8> flatStructure(int height, quint8 value)
{
    const int bands = (height + kQuietBandRows - 1) / kQuietBandRows;
    return QVector<quint8>(bands * kStructureBins, value);
}

// Marks rows `top`..`bottom` of a single-page fixture as a dialogue frame: a fill
// with a few glyphs has no texture at all on its rows and is made of paper and
// ink, while the drawings around it are textured. `dominantShare` is the share of
// the fill itself, high for a balloon and lower for a burst.
void paintDialogueFrame(QVector<quint8> *quiet, QVector<quint8> *dominant, QVector<quint8> *neutral,
                        quint8 dominantShare, int top, int bottom)
{
    for (int band = top / kQuietBandRows; band <= (bottom - 1) / kQuietBandRows; ++band) {
        (*quiet)[band] = 0;
        (*dominant)[band] = dominantShare;
        (*neutral)[band] = 95;
    }
}

// Marks a thin blank of `bands` bands of `kQuietBandRows` rows starting at
// `top` on a single-page fixture: paper too short for the empty band
// measurement, between two drawings.
void paintThinBlank(QVector<quint8> *quiet, QVector<quint8> *neutral, int top, int bands)
{
    for (int band = top / kQuietBandRows; band < top / kQuietBandRows + bands; ++band) {
        (*quiet)[band] = 2;
        (*neutral)[band] = 100;
    }
}

// A book of `count` pages, each holding two drawings of `height / 2` rows with
// a blank band between them. Every seam joins, so the whole book is one run.
struct PanelledBook {
    QVector<QSize> pages;
    QVector<QVector<Gap>> gaps;
    QVector<QVector<quint8>> quiet;
    QVector<int> seams;
};

PanelledBook panelledBook(int count, int width = 800, int height = 1200)
{
    PanelledBook book;
    const int gapTop = height / 2 - 100;
    const int gapBottom = height / 2 + 100;
    for (int page = 0; page < count; ++page) {
        book.pages.append(QSize(width, height));
        book.gaps.append({ Gap { gapTop, gapBottom, true, false } });
        QVector<quint8> profile = flatQuiet(height, 60);
        for (int band = gapTop / kQuietBandRows; band <= gapBottom / kQuietBandRows; ++band) {
            profile[band] = 0;
        }
        book.quiet.append(profile);
    }
    for (int pair = 0; pair + 1 < count; ++pair) {
        book.seams.append(1);
    }
    return book;
}

// The strip row a slice starts on, counted from the first page of the run.
int stripTopOf(const BandedSlice &slice, const QVector<QSize> &pages)
{
    int row = 0;
    for (int page = 0; page < slice.bands.first().sourcePage; ++page) {
        row += pages.at(page).height();
    }
    return row + slice.bands.first().top;
}

// The strip row after the last row a slice shows.
int stripBottomOf(const BandedSlice &slice, const QVector<QSize> &pages)
{
    int row = 0;
    for (int page = 0; page < slice.bands.last().sourcePage; ++page) {
        row += pages.at(page).height();
    }
    return row + slice.bands.last().bottom;
}

// The page a strip row falls in.
int pageOfStripRow(const QVector<QSize> &pages, int row)
{
    int top = 0;
    for (int page = 0; page < pages.size(); ++page) {
        if (top + pages.at(page).height() > row) {
            return page;
        }
        top += pages.at(page).height();
    }
    return pages.size() - 1;
}

// The top row of a page, counted from the first page of the run.
int stripTopOfPage(const QVector<QSize> &pages, int page)
{
    int top = 0;
    for (int at = 0; at < page; ++at) {
        top += pages.at(at).height();
    }
    return top;
}

// The bands of every slice, as text, for tests that compare two tables whole.
QString bandsOf(const QVector<BandedSlice> &slices);

// The run cut the way the reader does it: pages arrive one at a time and each
// page is cut with its two neighbours only. `steps` receives the table after each
// page that arrives, so a test can see that a published page never changes.
QVector<BandedSlice> incrementalRun(const PanelledBook &book, const SliceSettings &settings,
                                    QVector<QVector<BandedSlice>> *steps = nullptr)
{
    QVector<BandedSlice> table;
    int row = 0;
    for (int grown = 0; grown < book.pages.size(); ++grown) {
        int cutPage = pageOfStripRow(book.pages, row);
        // A page is cut once the page below it is measured too: the window is the
        // page above, the page, and the page below. The last page of the book has
        // no page below it, so it is cut as soon as it arrives.
        while (cutPage <= grown && (cutPage < grown || cutPage + 1 >= book.pages.size())) {
            const int first = qMax(0, cutPage - 1);
            const int last = qMin(grown, cutPage + 1);
            const QVector<BandedSlice> part =
                    sliceRun(book.pages, book.gaps, book.quiet, QVector<QVector<quint8>>(),
                             QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), book.seams, QVector<QPoint>(),
                             first, last, row - stripTopOfPage(book.pages, first), settings);
            if (part.isEmpty()) {
                break;
            }
            table.append(part.first());
            const int bottom = stripBottomOf(part.first(), book.pages);
            if (bottom <= row) {
                break;
            }
            row = bottom;
            cutPage = pageOfStripRow(book.pages, row);
        }
        if (steps != nullptr) {
            steps->append(table);
        }
    }
    return table;
}

// The same run cut in one pass with every page measured: the local window makes
// the two the same, which is what lets a stored measurement be cut from scratch.
QVector<BandedSlice> localRun(const PanelledBook &book, const SliceSettings &settings)
{
    QVector<BandedSlice> table;
    int row = 0;
    int cutPage = 0;
    const int lastPage = book.pages.size() - 1;
    while (cutPage <= lastPage) {
        const int first = qMax(0, cutPage - 1);
        const int last = qMin(lastPage, cutPage + 1);
        const QVector<BandedSlice> part =
                sliceRun(book.pages, book.gaps, book.quiet, QVector<QVector<quint8>>(),
                         QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), book.seams, QVector<QPoint>(), first,
                         last, row - stripTopOfPage(book.pages, first), settings);
        if (part.isEmpty()) {
            break;
        }
        table.append(part.first());
        const int bottom = stripBottomOf(part.first(), book.pages);
        if (bottom <= row) {
            break;
        }
        row = bottom;
        cutPage = pageOfStripRow(book.pages, row);
    }
    return table;
}

} // namespace

class WebtoonSlicerTest : public QObject
{
    Q_OBJECT

private slots:
    void sliceHeightFollowsTheAspect();
    void shortPageStaysWhole();
    void mediumPageSplitsInTwoWithOverlap();
    void longPageCoversTheWholePage();
    void slicePagesKeepsReadingOrder();
    void firstSliceOfPageFindsTheFirstBand();
    void sliceForRowKeepsTheNearestCut();
    void runSliceUsesTheGridBeforeMeasurement();
    void runSliceRejectsUnmeasuredPages();
    void theRunOnScreenIsCutFirst();
    void theRunsNearestItFollow();
    void startRowKeepsThePublishedCuts();
    void incrementalRunMatchesOneShot();
    void repeatedRunGivesTheSameTable();
    void aPublishedPageIsFrozen();
    void startRowNeverCutsAboveItself();
    void pageWindowWaitsForItsNeighbours();
    void contentShortDrawingStaysWhole();
    void drawingsBecomePages();
    void drawingThatCrossesTheSeamIsOnePage();
    void paddedSeamIsTrimmedWhenItJoins();
    void seamThatBreaksKeepsThePagesApart();
    void differentWidthsNeverJoin();
    void aJoinedDrawingWithoutABoundaryStaysOnePage();
    void flatDrawingIsFoldedIntoItsNeighbour();
    void smallDrawingFoldsIntoTheSmallerBackground();
    void smallDrawingFoldDropsTheLongBackground();
    void smallDrawingFoldPrefersTheSmallerPage();
    void smallDrawingFoldGoesForwardOnAFullTie();
    void smallDrawingIsMeasuredWithoutItsBand();
    void smallDrawingStillFoldsWithKeptBands();
    void smallDrawingFoldsToTheNearerBlankWithKeptBands();
    void smallDrawingAtTheThresholdStaysAlone();
    void smallDrawingJustBelowTheThresholdFolds();
    void twoSmallDrawingsDoNotMakeAPage();
    void smallPanelsAddUpToAPage();
    void drawingSmallerThanBothNeighboursFolds();
    void drawingAmongEqualNeighboursStays();
    void smallestDrawingOffKeepsSmallDrawings();
    void dialogueFrameAtTheSmallestFoldsIntoThePicture();
    void twoToneDialogueFrameFoldsIntoThePicture();
    void burstDialogueFrameIsReadByPaperAndInk();
    void largeDialogueFrameBetweenPicturesFolds();
    void aDialogueFrameJoinsItsPictureEvenPastThePageLimit();
    void aTexturedFrameIsADrawing();
    void aFlatColouredFillIsADrawing();
    void aRunOfFramesKeepsItsPages();
    void dialogueRegionSeparatesAVeryTallBlock();
    void dialogueRegionStaysWithTheSmallerPicture();
    void dialogueRegionTieKeepsItOnTheLowerPage();
    void shortDialogueRegionDoesNotSeparate();
    void dialogueRegionIsIgnoredInAnOrdinaryPage();
    void blankSeamKeepsThePagesApart();
    void backgroundOnlyRunKeepsEveryFilePage();
    void forcedSplitBecomesAPageBoundary();
    void longBlankStretchIsDropped();
    void compactGapsShortenThePage();
    void keptGapsStayOnThePageAbove();
    void uncompressibleGapStaysOnThePageAbove();
    void seamPaddingIsCompressedAcrossTheJoin();
    void fixedMarginKeepsTheRowsItSays();
    void percentMarginFollowsThePageWidth();
    void tallPageIsCutAtAnEmptyBand();
    void aJoinedSeamIsNotACut();
    void aGutterWithABalloonIsStillAPageBreak();
    void aPaperGutterNeedsAPictureOnBothSides();
    void aFlatDarkFillIsNotAGutter();
    void aStrongGutterIsANormalPageBreak();
    void aLightFillIsAPaperGutter();
    void aBlackGutterIsACutPoint();
    void aSolidBlackPageIsAPicture();
    void aTwoBandRunIsNotAGutter();
    void aGutterBladeSlidesOffAStroke();
    void aPageWithNoPictureFoldsIntoItsNeighbour();
    void aTitlePageWithoutAPictureKeepsItsPage();
    void aPageWithoutABandStaysWhole();
    void aPageUnderTwiceTheLimitStaysWhole();
    void aSoftBandIsNotABlankWhenNoColourSaysSo();
    void foldNeverLiftsAPageOverTheAspectLimit();
    void aStepBetweenTwoPicturesIsACut();
    void aStepInsideABalloonIsNotACut();
    void textAndSfxJoinTheNearestPicture();
    void tiesGoToTheSmallerPictureThenBelow();
    void aGapBetweenTwoGroupsIsAlwaysTheCutPoint();
    void aContinuousDrawingIsNeverCut();
    void aSameBackgroundDoesNotRemoveTheGapFromCompression();
    void aBlankInsideAGroupIsCompressed();
    void aLowCoverageLineInsideAPictureIsNotAStep();
    void theFirstAndLastPageOfAChapterMayStayTextOnly();
    void aBlankInsideABalloonIsNotAPageBreak();
    void aDrawingThatContinuesKeepsItsBlankInside();
    void aBlankInsideOneDrawingIsNotAPageEdge();
    void aPaperTextureBandIsBlankAndCompressed();
    void aPaperGutterKeepsItsRows();
    void aCleanBlankWinsOverANearerAuditBand();
    void aGapThatTouchesTextIsSplitAroundIt();
    void textDetectorReadsLightGlyphsOnABlackFill();
    void aJoinedRunWithAnUnmeasuredMiddlePageIsStillBounded();
    void aBalloonEdgeIsNotACut();
    void stateRoundTripsBalloonsStructureAndPaper();
    void measurePageReadsThePageTone();
    void textDetectorFindsABalloonAndNotAFigure();
    void measurePageReadsEachLineOfType();
    void measurePageStoresWhereTheInkIs();
    void measurePageReadsTheTailOfABalloon();
    void measurePageFindsThePanelBorders();
    void measurePageStoresTheBandsBesideABlank();
    void measurePageStoresTheInkInsideAFill();
    void textDetectorFindsAMergedLineOfLargeLetters();
    void textDetectorKeepsTheBalloonFrame();
    void aBalloonInABlankKeepsItsWholeFrame();
    void noCutLandsWithinTwoRowsOfLetters();
    void aSoftBandIsACutPointButNeverBlank();
    void aSoftBandNeverEndsADrawing();
    void theAuditCutsAtAThinBlank();
    void aLongCalmStretchIsNotAThinBlank();
    void aColouredBlankIsNotAThinBlank();
    void aCalmDrawingIsNotATexturedSide();
    void theAuditNeedsAPictureOnBothSides();
    void theAuditFindsADriftingPaperGutter();
    void theAuditRejectsAColouredGradient();
    void originsNameTheRuleThatMadeEachPage();
    void originsNameASeamAMarkAndThePageLimit();
    void originsMarkAFoldedDrawing();
    void rejectionsExplainAPageLeftTall();
    void dialogueBlockBetweenPicturesFoldsAway();
    void aCaptionPageAtThePageEdgeJoinsItsPicture();
    void tallPagesAreAWebtoon();
    void shortPagesAreAPageManga();
    void uncertainPagesNeedBothHalvesOfTheSeam();
    void aPartialSeamSampleDoesNotDecide();
    void blankBandsNeverCountAsASeam();
    void blankSeamIsNotABreak();
    void splitBandsContinue();
    void unrelatedBandsDoNotContinue();
    void aBrightnessShiftAcrossASeamStillContinues();
    void aScrambledSeamStaysApart();
    void aFlatSideIsNotAProfileMatch();
    void stateRoundTripsContentAndRotations();
    void aHandMadeCutDoesNotSurviveACuttingRuleChange();
    void transformButtonsCompose();
    void oldRotationBlobBecomesAQuarterTurn();
    void emptyBandsFindTheGapsOfAPage();
    void shortBandIsNotCompressed();
    void keptColourStaysOnThePage();
    void blackBandIsCompressedToo();
    void bandDriftDecidesWhetherABandIsAGap();
    void bandDriftKeepsColourException();
    void driftingBandThatIsAllPaperIsAGap();
    void gradientBandFlatHeadIsAGap();
    void gradientBandFlatTailIsAGap();
    void pureGradientHasNoFlatEnd();
    void shortFlatEndIsNotAGap();
    void gradientFlatEndKeepsColourException();
    void stateRoundTripsBandProfile();
    void stateRoundTripsTheNeutralProfile();
    void backgroundCandidatesSkipGradients();
    void backgroundCandidatesPickTheBandColours();
    void compressionFloorNeedsATallBand();
    void backgroundRoundTripsWithTheComic();
    void aBlankBetweenTwoBalloonsIsSplitInTheMiddle();
    void textDetectorKeepsATallBalloonFrame();
    void textDetectorKeepsAFrameOnABalloonThatBleedsOffThePage();
    void aFlatFillInTheArtworkIsNotABlank();
    void aBlankShorterThanTheBalloonPaddingIsNotUsed();
    void aNarrowPaperGutterIsAPageBreak();
    void aSmallPieceBelowTheCutDoesNotVetoIt();
    void theValleyBeforeASmallPieceIsUsed();
    void rankingDoesNotOutrankLegality();
    void twoBalloonsWithANarrowGapAreCutInTheMiddle();
    void aBlockEndKeepsThePaddingBelowABalloon();
    void aPageStartKeepsThePaddingBeforeABalloon();
    void aBigBlankBetweenTwoBalloonsIsCutInTheMiddle();
    void aGapBetweenTwoBalloonsWinsOverACutThroughThePicture();
    void aBlankBandBeatsABalloonInterior();
    void aCutInThePaddingKeepsItsDistanceFromTheBalloon();
    void aCutBeforeTheLimitBeatsOnePastIt();
    void aCutInsideACompressedBlankDropsTheRest();
    void aBalloonFrameDoesNotHideAMeasuredBlank();
    void aShortPaperRunInsideABalloonIsNotCompressed();
    void aTallFrameDoesNotStopTheCompression();
    void anInkRowIsNotAPageEdge();
    void textThatTheFileBoundaryCutInTwoJoinsTheSeam();
    void changedSeamsAreStructural();
    void aPageEdgeKeepsItsDistanceFromAnInkedRow();
    void rowInkFindsABlankTheBandProfileMissed();
    void aBlankWithAnInkedRowIsDroppedAroundIt();
    void aBlackPageCompressesItsOwnPaper();
    void overlongPageCutsAtANarrowInkBand();
    void aShadedBandIsNotAnInkCut();
    void aShortInkBandInAPageUnderTheLimitStaysWhole();
    void paddingIsNeverTakenFromTheDrawing();
    void aDriftingNeutralRampIsNotAGap();
    void theDialogueSeparatorEndsInTheWhiteAboveTheText();
    void theDialogueSeparatorNeverUsesAFrameEdgeInsideADrawing();
    void aFrameGrownOverTheDrawingIsNotAPageEdge();
    void theBalloonWhiteTakesTheBladeBetweenItsOutline();
    void aWideStrokeAcrossTheBalloonWhiteIsNotAPageEdge();
    void aBlockEndInsideAFrameStillCompressesTheGap();
    void anOverlongPageCutsAtADarkBandBetweenBalloons();
    void aBalloonGapOverADrawingIsNotACut();
    void aDarkBandBetweenTwoDrawingsIsACut();
    void blackClothingIsNotADarkBand();
    void anEntirelyBlankPageIsStillAPage();
    void anEntirelyCompressiblePageIsNeverEmpty();
    void aMarginOnlyTailIsNotAPage();
    void aFrameWiderThanTwoPagesIsNotAnOwner();
    void aBandOutsideItsPageIsNotAUsableTable();

    // Properties rather than examples: what has to hold for any page, not for the
    // one page a fixture draws. See docs/features/webtoon-slicing/testing.md.
    void propertyCutsNeverTouchInk();
    void propertySlicesTileThePage();
    void propertyTheSameMeasurementCutsTheSameWay();
    void propertyTheInvertedPaperKeepsTheCuts();
};

void WebtoonSlicerTest::sliceHeightFollowsTheAspect()
{
    QCOMPARE(sliceHeightForWidth(800, 1.4), 1120);
    QCOMPARE(sliceHeightForWidth(0, 1.4), 1);
}

void WebtoonSlicerTest::shortPageStaysWhole()
{
    // 1.5 slices is the cut-off of the uniform fallback.
    const auto slices = slicePage(QSize(800, 1680), 1.4);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(slices.first().top, 0);
    QCOMPARE(slices.first().bottom, 1680);
}

void WebtoonSlicerTest::mediumPageSplitsInTwoWithOverlap()
{
    // 1.6 slices tall: two slices share the strip that would be lost.
    const auto slices = slicePage(QSize(800, 1792), 1.4);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.at(0).top, 0);
    QCOMPARE(slices.at(0).bottom, 1120);
    QCOMPARE(slices.at(1).top, 1792 - 1120);
    QCOMPARE(slices.at(1).bottom, 1792);
    // The second slice is not empty and overlaps the first.
    QVERIFY(slices.at(1).top < slices.at(0).bottom);
}

void WebtoonSlicerTest::longPageCoversTheWholePage()
{
    const int width = 800;
    const int height = 7000; // about 6.25 slices
    const auto slices = slicePage(QSize(width, height), 1.4);

    QVERIFY(slices.size() >= 6);
    QCOMPARE(slices.first().top, 0);
    QCOMPARE(slices.last().bottom, height);

    // Every slice is a real band, and no two neighbours leave a gap.
    for (int index = 0; index < slices.size(); ++index) {
        QVERIFY(slices.at(index).bottom > slices.at(index).top);
        QVERIFY(slices.at(index).bottom <= height);
        if (index > 0) {
            QVERIFY(slices.at(index).top <= slices.at(index - 1).bottom);
        }
    }
}

void WebtoonSlicerTest::slicePagesKeepsReadingOrder()
{
    const QVector<QSize> pages { QSize(800, 1200), QSize(800, 4000), QSize(800, 1000) };
    const auto slices = slicePages(pages, 1.4);

    QCOMPARE(slices.first().sourcePage, 0);
    QCOMPARE(slices.last().sourcePage, 2);
    // Source page numbers never go backwards.
    for (int index = 1; index < slices.size(); ++index) {
        QVERIFY(slices.at(index).sourcePage >= slices.at(index - 1).sourcePage);
    }
}

void WebtoonSlicerTest::firstSliceOfPageFindsTheFirstBand()
{
    const QVector<QSize> pages { QSize(800, 1200), QSize(800, 4000) };
    const auto slices = slicePages(pages, 1.4);

    QCOMPARE(firstSliceOfPage(slices, 0), 0);
    QVERIFY(firstSliceOfPage(slices, 1) > 0);
    QCOMPARE(firstSliceOfPage(slices, 2), -1);
}

void WebtoonSlicerTest::sliceForRowKeepsTheNearestCut()
{
    // W82, 0038, 0044: one lookup anchors a jump and an edit. The band that
    // holds the row is what both of them show; when the row has no band, the
    // next band below it is the drawing that continues, and when the row is at
    // or past the page's end the last band above is the nearest surviving cut,
    // never the page's first one.
    const auto pageOf = [](int sourcePage, int top, int bottom) {
        BandedSlice slice;
        slice.bands.append(Slice { sourcePage, top, bottom });
        return slice;
    };
    const QVector<BandedSlice> slices { pageOf(0, 0, 900), pageOf(0, 1000, 1400), pageOf(0, 1400, 2000),
                                        pageOf(1, 0, 800) };

    QCOMPARE(sliceForRow(slices, 0, 10), 0);
    QCOMPARE(sliceForRow(slices, 0, 500), 0);
    QCOMPARE(sliceForRow(slices, 0, 950), 1); // a dropped range: the band below it
    QCOMPARE(sliceForRow(slices, 0, 1200), 1);
    QCOMPARE(sliceForRow(slices, 0, 1500), 2);
    // The row is at or below the page's end: the last band that shows the page.
    QCOMPARE(sliceForRow(slices, 0, 2000), 2);
    QCOMPARE(sliceForRow(slices, 0, 5000), 2);
    // The last band of another page is not a fallback for this one.
    QCOMPARE(sliceForRow(slices, 1, 0), 3);
    QCOMPARE(sliceForRow(slices, 2, 0), -1);

    // A top trim: the piece the anchor row belonged to was [1000, 1400] and its
    // top rows are gone. The anchors row is the old top of that piece, so the
    // piece that continues it is the band below, not the band the reader just
    // hid. This is the save-and-exit jump to the previous cut.
    const QVector<BandedSlice> trimmed { pageOf(0, 0, 900), pageOf(0, 1100, 1400), pageOf(0, 1400, 2000) };
    QCOMPARE(sliceForRow(trimmed, 0, 1000), 1);
    QCOMPARE(sliceForRow(trimmed, 0, 1100), 1);
    // A whole piece that is gone leaves the next one; past the page's end, the
    // last one above.
    const QVector<BandedSlice> droppedTop { pageOf(0, 0, 900), pageOf(0, 1400, 2000) };
    QCOMPARE(sliceForRow(droppedTop, 0, 1000), 1);
    const QVector<BandedSlice> droppedBottom { pageOf(0, 0, 900), pageOf(0, 1000, 1400) };
    QCOMPARE(sliceForRow(droppedBottom, 0, 1400), 1);
}

void WebtoonSlicerTest::runSliceUsesTheGridBeforeMeasurement()
{
    // Two 2000 pixel pages that continue each other, with no measurement yet: the
    // cutting rule runs over their added height, so the middle slices straddle
    // the seam instead of ending each page on its own grid.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000) };
    const auto slices = uniformRun(pages, 0, 1);
    QVERIFY(slices.size() >= 3);

    bool crossesSeam = false;
    for (int index = 0; index < slices.size(); ++index) {
        const BandedSlice &slice = slices.at(index);
        QVERIFY(!slice.bands.isEmpty());
        if (slice.bands.size() == 2) {
            crossesSeam = true;
            QCOMPARE(slice.bands.at(0).sourcePage, 0);
            QCOMPARE(slice.bands.at(1).sourcePage, 1);
            QCOMPARE(slice.bands.at(0).bottom, 2000);
            QCOMPARE(slice.bands.at(1).top, 0);
            // The two bands are stacked, not laid side by side: their heights add
            // up to one slice.
            QCOMPARE(slice.bands.at(0).height() + slice.bands.at(1).height(),
                     sliceHeightForWidth(800, 1.4));
        }
    }
    QVERIFY(crossesSeam);

    // Every row of both pages is shown by at least one slice.
    QVector<bool> covered0(2000, false);
    QVector<bool> covered1(2000, false);
    for (const BandedSlice &slice : slices) {
        for (const Slice &band : slice.bands) {
            for (int row = band.top; row < band.bottom; ++row) {
                (band.sourcePage == 0 ? covered0 : covered1)[row] = true;
            }
        }
    }
    QVERIFY(!covered0.contains(false));
    QVERIFY(!covered1.contains(false));
}

void WebtoonSlicerTest::runSliceRejectsUnmeasuredPages()
{
    const QVector<QSize> pages { QSize(800, 2000), QSize() };
    QVERIFY(uniformRun(pages, 0, 1).isEmpty());
    QVERIFY(uniformRun(pages, 0, 2).isEmpty());
    QVERIFY(uniformRun(pages, 1, 0).isEmpty());

    const QVector<QSize> shortPage { QSize(800, 1200) };
    QCOMPARE(uniformRun(shortPage, 0, 0).size(), 1);
}

void WebtoonSlicerTest::startRowKeepsThePublishedCuts()
{
    // The reader cuts a run a piece at a time: the row it has already published
    // is a boundary the rule must not reach above. Starting at the row of a cut
    // the rule itself made, the pages below it must come out exactly as the
    // whole-run cut makes them.
    const PanelledBook book = panelledBook(4, 800, 2000);
    SliceSettings settings;
    QVector<SliceOrigin> oneShotOrigins;
    const QVector<BandedSlice> oneShot = sliceRun(book.pages, book.gaps, book.quiet, QVector<QVector<quint8>>(),
                                                  QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), book.seams,
                                                  QVector<QPoint>(), 0, 3, settings, &oneShotOrigins);
    QVERIFY(oneShot.size() >= 4);

    const int index = 3;
    const int page = oneShot.at(index).bands.first().sourcePage;
    const int startRow = stripTopOf(oneShot.at(index), book.pages);
    int rowOfPage = 0;
    for (int before = 0; before < page; ++before) {
        rowOfPage += book.pages.at(before).height();
    }

    QVector<SliceOrigin> tailOrigins;
    const QVector<BandedSlice> tail = sliceRun(book.pages, book.gaps, book.quiet, QVector<QVector<quint8>>(),
                                               QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), book.seams,
                                               QVector<QPoint>(), page, 3, startRow - rowOfPage, settings,
                                               &tailOrigins);

    QCOMPARE(tail.size(), oneShot.size() - index);
    for (int at = 0; at < tail.size(); ++at) {
        QCOMPARE(tail.at(at).bands, oneShot.at(index + at).bands);
    }
    // The rule of the first page after the published row is the rule the whole
    // run gave it: a resumed cut must not lose the blank band it was cut at.
    QCOMPARE(tailOrigins.first().rule, oneShotOrigins.at(index).rule);
}

void WebtoonSlicerTest::incrementalRunMatchesOneShot()
{
    // The reader publishes pages while the book is measured, each one with its two
    // neighbours as the only context. The same run cut in one pass, with every page
    // known, has to give the same table: that is what lets a stored measurement be
    // cut from scratch without the pages moving.
    const PanelledBook book = panelledBook(20, 800, 2000);
    SliceSettings settings;
    const QVector<BandedSlice> onePass = localRun(book, settings);

    const QVector<BandedSlice> incremental = incrementalRun(book, settings);
    QCOMPARE(incremental.size(), onePass.size());
    for (int index = 0; index < incremental.size(); ++index) {
        QCOMPARE(incremental.at(index).bands, onePass.at(index).bands);
    }
}

void WebtoonSlicerTest::repeatedRunGivesTheSameTable()
{
    // H19: the same state cut twice has to give the same table, down to the rule
    // and the rows of every cut. A cut that depended on anything but the
    // measurement and the pages around it would make a stored table
    // unreproducible. `propertyTheSameMeasurementCutsTheSameWay` checks the same
    // thing for a single measured page; this run has more than one page, so the
    // seam padding and the three-page window are part of the state that must not
    // move.
    const PanelledBook book = panelledBook(6, 800, 2000);
    SliceSettings settings;
    const QVector<QVector<quint8>> none;

    QVector<SliceOrigin> firstOrigins;
    const QVector<BandedSlice> first =
            sliceRun(book.pages, book.gaps, book.quiet, none, none, none, book.seams, QVector<QPoint>(), 1, 4, 0,
                     settings, &firstOrigins);
    QVector<SliceOrigin> secondOrigins;
    const QVector<BandedSlice> second =
            sliceRun(book.pages, book.gaps, book.quiet, none, none, none, book.seams, QVector<QPoint>(), 1, 4, 0,
                     settings, &secondOrigins);

    QVERIFY(first.size() > 1);
    QCOMPARE(first.last().bands.last().sourcePage, 4);
    QCOMPARE(second.size(), first.size());
    QCOMPARE(bandsOf(second), bandsOf(first));
    QCOMPARE(secondOrigins.size(), firstOrigins.size());
    for (int at = 0; at < firstOrigins.size(); ++at) {
        QCOMPARE(int(secondOrigins.at(at).rule), int(firstOrigins.at(at).rule));
        QCOMPARE(secondOrigins.at(at).folded, firstOrigins.at(at).folded);
        QCOMPARE(secondOrigins.at(at).top, firstOrigins.at(at).top);
        QCOMPARE(secondOrigins.at(at).bottom, firstOrigins.at(at).bottom);
    }
}

void WebtoonSlicerTest::aPublishedPageIsFrozen()
{
    // The reader wants the page it is looking at to stop changing once its two
    // neighbours are measured: finishing the book must not re-cut it. Every page
    // is frozen here as soon as it is cut, and the table of each step has to begin
    // with the table of the step before it, row for row.
    const PanelledBook book = panelledBook(20, 800, 2000);
    SliceSettings settings;
    QVector<QVector<BandedSlice>> steps;
    const QVector<BandedSlice> table = incrementalRun(book, settings, &steps);
    QCOMPARE(steps.size(), book.pages.size());
    for (int step = 1; step < steps.size(); ++step) {
        const QVector<BandedSlice> &previous = steps.at(step - 1);
        const QVector<BandedSlice> &next = steps.at(step);
        QVERIFY(next.size() >= previous.size());
        for (int index = 0; index < previous.size(); ++index) {
            QCOMPARE(next.at(index).bands, previous.at(index).bands);
        }
    }
    QVERIFY(!table.isEmpty());
    QCOMPARE(table.last().bands.last().sourcePage, book.pages.size() - 1);
    QCOMPARE(table.last().bands.last().bottom, book.pages.last().height());
}

void WebtoonSlicerTest::startRowNeverCutsAboveItself()
{
    // A start row in the middle of a drawing: nothing above it may be returned,
    // and the first band starts there.
    const PanelledBook book = panelledBook(2, 800, 2000);
    SliceSettings settings;
    const QVector<BandedSlice> slices = sliceRun(book.pages, book.gaps, book.quiet, QVector<QVector<quint8>>(),
                                                 QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), book.seams,
                                                 QVector<QPoint>(), 0, 1, 1200, settings);
    QVERIFY(!slices.isEmpty());
    QCOMPARE(slices.first().bands.first().sourcePage, 0);
    QCOMPARE(slices.first().bands.first().top, 1200);
    for (const BandedSlice &slice : slices) {
        for (const Slice &band : slice.bands) {
            QVERIFY(band.height() > 0);
        }
    }
    // Every row below the start row is covered, in reading order.
    QCOMPARE(slices.last().bands.last().sourcePage, 1);
    QCOMPARE(slices.last().bands.last().bottom, 2000);
}

void WebtoonSlicerTest::pageWindowWaitsForItsNeighbours()
{
    // Four file pages read as one run, every page measured, every seam known.
    QVector<bool> content { true, true, true, true };
    QVector<int> seams { 1, 1, 1 };
    for (int page = 0; page < 4; ++page) {
        QVERIFY(pageWindowReady(seams, content, 0, 3, page));
    }

    // A page whose own content is missing is not ready, and neither is the page
    // above it: the window of a page is the page, the page below and the page
    // above, and a cut made without them is a guess.
    QVector<bool> missing { true, false, true, true };
    QVERIFY(!pageWindowReady(seams, missing, 0, 3, 1));
    QVERIFY(!pageWindowReady(seams, missing, 0, 3, 0));
    // Inside a run the page above is part of the window as well, so the page
    // below a missing page waits with it.
    QVERIFY(!pageWindowReady(seams, missing, 0, 3, 2));
    QVERIFY(pageWindowReady(seams, missing, 0, 3, 3));

    // An unknown seam reads as a break for the cut, so neither page beside it can
    // be published: the break may turn out to be a join.
    QVector<int> unknownSeam { 1, -1, 1 };
    QVERIFY(!pageWindowReady(unknownSeam, content, 0, 3, 1));
    QVERIFY(!pageWindowReady(unknownSeam, content, 0, 3, 2));
    QVERIFY(pageWindowReady(unknownSeam, content, 0, 3, 0));
    QVERIFY(pageWindowReady(unknownSeam, content, 0, 3, 3));

    // The tail of a run ends at a file boundary, and the seam below is what says
    // that boundary is real: a run that only ended because nothing was measured
    // yet is not a boundary, so its last page waits too.
    QVector<int> unknownTail { 1, 1, -1 };
    QVERIFY(!pageWindowReady(unknownTail, content, 0, 3, 3));
    // At the end of the file there is nothing below to wait for.
    QVector<bool> lastPageOnly { false, false, false, true };
    QVector<int> lastPageSeamKnown { 1, 1, 0 };
    QVERIFY(pageWindowReady(lastPageSeamKnown, lastPageOnly, 3, 3, 3));
    QVERIFY(!pageWindowReady(unknownTail, lastPageOnly, 3, 3, 3));

    // The top of a run inside the book: the page above belongs to the run that
    // was already cut, so its content is not part of this window, but the seam
    // above this run is.
    QVector<bool> aboveNotMeasured { true, false, true, true };
    QVector<int> knownSeamAbove { 0, 1, 1 };
    QVERIFY(pageWindowReady(knownSeamAbove, aboveNotMeasured, 2, 3, 2));
    QVector<int> unknownSeamAbove { 0, -1, 1 };
    QVERIFY(!pageWindowReady(unknownSeamAbove, aboveNotMeasured, 2, 3, 2));
    // A single page run is a run whose two seams both have to be known.
    QVERIFY(!pageWindowReady(QVector<int> { 0, -1, 1 }, content, 1, 1, 1));
    QVERIFY(pageWindowReady(QVector<int> { 0, 0, 1 }, content, 1, 1, 1));

    // A page outside the run is never ready: another run cuts it.
    QVERIFY(!pageWindowReady(seams, content, 0, 1, 2));
    QVERIFY(!pageWindowReady(seams, content, 2, 3, 1));
}

void WebtoonSlicerTest::contentShortDrawingStaysWhole()
{
    // The shape of a real page: a white top margin, one 1526 pixel drawing, then
    // blank bands. A fixed grid would cut the drawing in two; it has to stay one
    // page, whatever the height of the drawing.
    const QVector<QSize> pages { QSize(800, 8448) };
    const QVector<QVector<Gap>> gaps {
        { { 0, 181 }, { 1707, 2051 }, { 4077, 4864 }, { 6328, 7022 }, { 8229, 8448 } }
    };
    const QVector<QVector<quint8>> quiet { flatQuiet(8448, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 4);

    // The whole first drawing is on the first page: the cut landed in the blank
    // band below it, not through it.
    QVERIFY(slices.first().bands.first().top <= 181);
    QVERIFY(slices.first().bands.first().bottom >= 1707);
    QVERIFY(slices.at(1).bands.first().top >= 1707);
}

void WebtoonSlicerTest::drawingsBecomePages()
{
    // A page with three drawings separated by blank bands is three pages, whatever
    // the height of each drawing: that is the whole rule.
    const QVector<QSize> pages { QSize(800, 6000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 2100, 2500 }, { 4300, 4700 }, { 5900, 6000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(6000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 3);
    QVERIFY(slices.at(0).height() >= 2000);
    QVERIFY(slices.at(1).height() >= 1800);
    QVERIFY(slices.at(2).height() >= 1200);
}

void WebtoonSlicerTest::drawingThatCrossesTheSeamIsOnePage()
{
    // The artwork of the first page continues into the second one, with the same
    // blank band on both sides of each file: the join is one page made of the two
    // bands, in reading order.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 900, 1100 } }, { { 900, 1100 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120), flatQuiet(2000, 120) };
    SliceSettings settings;
    // The page aspect rule would cut this tall joined page at its file seam; this
    // test is about the join itself, so that rule is off here.
    settings.maxPageAspect = 0;

    const auto slices = measuredRun(pages, gaps, quiet, { 1 }, QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 3);

    const BandedSlice &joined = slices.at(1);
    QCOMPARE(joined.bands.size(), 2);
    QCOMPARE(joined.bands.at(0).sourcePage, 0);
    QCOMPARE(joined.bands.at(1).sourcePage, 1);
    QCOMPARE(joined.bands.at(0).bottom, 2000);
    QCOMPARE(joined.bands.at(1).top, 0);
    // The drawing is complete: bottom of the first page plus top of the second,
    // plus the two margins the compressed band keeps.
    QVERIFY(joined.height() >= 900 + 900);
    QVERIFY(joined.height() <= 900 + 900 + 160);
}

void WebtoonSlicerTest::paddedSeamIsTrimmedWhenItJoins()
{
    // The same drawing, but each file carries a white padding at the seam. The
    // padding is the export, not a drawing: it must not push the two halves apart.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 1800, 2000 } }, { { 0, 200 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120), flatQuiet(2000, 120) };
    SliceSettings settings;
    // The page-aspect rule would cut this tall joined page again; this test is
    // about the padding at the seam, so that rule is off here.
    settings.maxPageAspect = 0;

    const auto slices = measuredRun(pages, gaps, quiet, { 1 }, QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(slices.first().bands.size(), 2);
    // The default compresses the band: the first half ends at the drawing, not
    // at the end of the file, and the second one starts at its own drawing. The
    // default margin is 5 stored pixels on each side.
    QVERIFY(slices.first().bands.at(0).bottom >= 1800);
    QVERIFY(slices.first().bands.at(0).bottom <= 1800 + 5);
    QVERIFY(slices.first().bands.at(1).top <= 200);
    QVERIFY(slices.first().bands.at(1).top >= 200 - 5);
}

void WebtoonSlicerTest::seamThatBreaksKeepsThePagesApart()
{
    // The same shape as above, but the seam does not continue: two pages.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 1800, 2000 } }, { { 0, 200 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120), flatQuiet(2000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet, { 0 }, QVector<QPoint>(), SliceSettings());
    QCOMPARE(slices.size(), 2);
    for (const BandedSlice &slice : slices) {
        QCOMPARE(slice.bands.size(), 1);
    }
}

void WebtoonSlicerTest::differentWidthsNeverJoin()
{
    // A seam that continues is not enough: the two files have to be cut at the
    // same width, or the join shows a step.
    const QVector<QSize> pages { QSize(800, 2000), QSize(900, 2000) };
    const QVector<QVector<Gap>> gaps { { { 1800, 2000 } }, { { 0, 200 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120), flatQuiet(2000, 120) };
    SliceSettings settings;
    // The joined page is taller than the page aspect allows; that rule is off
    // here, the question is the width.
    settings.maxPageAspect = 0;

    const auto slices = measuredRun(pages, gaps, quiet, { 1 }, QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 2);

    // A wider tolerance accepts the same pair.
    SliceSettings loose = settings;
    loose.widthTolerance = 0.12;
    QCOMPARE(measuredRun(pages, gaps, quiet, { 1 }, QVector<QPoint>(), loose).size(), 1);
}

void WebtoonSlicerTest::aJoinedDrawingWithoutABoundaryStaysOnePage()
{
    // A drawing joined from two files with no empty band and no boundary inside it
    // is one page, however tall it is. There is no page height the reader chose and
    // no self-check that divides it: cutting the figure in half costs more than one
    // long page.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 0, 10 } }, { { 1990, 2000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120), flatQuiet(2000, 120) };
    SliceSettings settings;
    // The page aspect rule is off here: the question is the joined drawing alone.
    settings.maxPageAspect = 0;

    const auto slices = measuredRun(pages, gaps, quiet, { 1 }, QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 1);
    // Both files are on the one page, and the two padding bands are gone.
    QCOMPARE(slices.first().bands.size(), 2);
    QVERIFY(slices.first().height() >= 3980 - 2 * kQuietBandRows);
}

void WebtoonSlicerTest::aPageWithoutABandStaysWhole()
{
    // A drawing 4800 rows tall on an 800 pixel page is three times the aspect
    // limit and carries no empty band, no paper gutter and no full-width step: it
    // is one page, however many screens it takes. Nothing divides a drawing in
    // equal steps any more.
    const QVector<QSize> pages { QSize(800, 5000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 4900, 5000 } } };
    QVector<quint8> quiet = flatQuiet(5000, 200);
    quiet[100] = 0; // a calm band, but not an empty one: no band is measured there
    const QVector<QVector<quint8>> profiles { quiet };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices = measuredRun(pages, gaps, profiles, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 1);
    QVERIFY(slices.first().height() >= 4800);
}

void WebtoonSlicerTest::aPageUnderTwiceTheLimitStaysWhole()
{
    // 3000 rows of drawing on an 800 pixel page is 1.9 times the aspect limit. The
    // artwork may be one picture, and a page a little taller than the limit reads
    // better than a cut through a drawing, so the page is left whole.
    const QVector<QSize> pages { QSize(800, 3200) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 3100, 3200 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3200, 200) };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::aSoftBandIsNotABlankWhenNoColourSaysSo()
{
    // The band inside this page is soft: no edges, and nothing in the colour
    // profiles says it is one tone of the page. It is paper texture, a scan's
    // noise or a flat sky, and without the evidence of a blank it does not end a
    // page, however tall the page is: the picture wins when the evidence is
    // ambiguous.
    const QVector<QSize> pages { QSize(800, 6000) };
    Gap soft;
    soft.top = 4000;
    soft.bottom = 4100;
    soft.compressible = false;
    soft.soft = true;
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, soft, { 5900, 6000 } } };
    QVector<quint8> quiet = flatQuiet(6000, 200);
    quiet[1700 / kQuietBandRows] = 0;
    const QVector<QVector<quint8>> profiles { quiet };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices =
            measuredRun(pages, gaps, profiles, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::foldNeverLiftsAPageOverTheAspectLimit()
{
    // One drawing 5000 rows tall on an 800 pixel page, with a caption bar at 1900
    // that touches the artwork above and below it, so no empty band is measured
    // there. The page rule cuts at the bar and leaves a 516 row strip of artwork
    // under it; the strip is a drawing of its own, so the fold glues it back to
    // the page above: 1884 + 516 rows in one page, more than twice the 1600 the
    // aspect limit allows. The aspect rule cannot cut that page again - the join
    // is not an empty band - so the fold has to refuse it, and the strip keeps its
    // page.
    const QVector<QSize> pages { QSize(800, 5000) };
    const QVector<QVector<Gap>> gaps { { { 2400, 2450 } } };
    QVector<quint8> quiet = flatQuiet(5000, 120);
    QVector<quint8> dominant = flatDominant(5000, 30);
    QVector<quint8> pair = flatDominant(5000, 35);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(5000, 0);
    artwork[0].fill = flatDominant(5000, 120);
    for (int band = 1900 / kQuietBandRows; band < 2000 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        dominant[band] = 95;
        pair[band] = 85;
        artwork[0].fill[band] = 230;
    }
    TextRegion caption { 1930, 1970 };
    caption.frameTop = 1900;
    caption.frameBottom = 2000;
    artwork[0].balloons = { caption };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices =
            profileRun(pages, gaps, { quiet }, { dominant }, { pair }, { flatDominant(5000, 10) }, artwork, settings);
    QCOMPARE(slices.size(), 3);
    QVERIFY(qAbs(slices.at(1).bands.first().top - 1900) <= kQuietBandRows);

    // With the rule off the fold is allowed: the strip rides along with the page
    // above it, and the aspect rule has no empty band to cut that page at.
    SliceSettings off = settings;
    off.maxPageAspect = 0;
    QCOMPARE(profileRun(pages, gaps, { quiet }, { dominant }, { pair }, { flatDominant(5000, 10) }, artwork, off).size(), 2);
}

void WebtoonSlicerTest::aStepBetweenTwoPicturesIsACut()
{
    // A page with no blank band at all, one drawing after the other: the only
    // boundary is a full-width edge, which is a border line or the seam where one
    // panel ends. The aspect rule cuts there, and says so with the step rule.
    const QVector<QSize> pages { QSize(800, 5000) };
    QVector<PageArtwork> artwork(1);
    constexpr int stepBand = 3000 / kQuietBandRows;
    artwork[0].structure = flatStructure(5000, 10);
    for (int band = stepBand + 1; band * kQuietBandRows < 5000; ++band) {
        for (int bin = 0; bin < kStructureBins; ++bin) {
            artwork[0].structure[band * kStructureBins + bin] = 60;
        }
    }
    for (int bin = 0; bin < kStructureBins; ++bin) {
        artwork[0].structure[stepBand * kStructureBins + bin] = 120;
    }
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    QVector<SliceOrigin> origins;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { flatQuiet(5000, 200) }, artwork, settings,
                                   &origins);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.last().bottom, stepBand * kQuietBandRows);
    QCOMPARE(origins.at(1).rule, CutRule::Step);
}

void WebtoonSlicerTest::aStepInsideABalloonIsNotACut()
{
    // The same page, with a balloon drawn across the rows of the step. A cut there
    // would run through the frame of the dialogue; the page is left as tall as it is
    // and the export says why.
    const QVector<QSize> pages { QSize(800, 5000) };
    QVector<PageArtwork> artwork(1);
    constexpr int stepBand = 3000 / kQuietBandRows;
    artwork[0].structure = flatStructure(5000, 10);
    for (int band = stepBand + 1; band * kQuietBandRows < 5000; ++band) {
        for (int bin = 0; bin < kStructureBins; ++bin) {
            artwork[0].structure[band * kStructureBins + bin] = 60;
        }
    }
    for (int bin = 0; bin < kStructureBins; ++bin) {
        artwork[0].structure[stepBand * kStructureBins + bin] = 120;
    }
    artwork[0].balloons = { TextRegion { 2800, 3100 } };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    QVector<RejectedCut> rejections;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { flatQuiet(5000, 200) }, artwork, settings,
                                   nullptr, &rejections);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(rejections.size(), 1);
    QCOMPARE(rejections.first().reason, CutReject::NoGap);
}

void WebtoonSlicerTest::textAndSfxJoinTheNearestPicture()
{
    // A block of text (a line of narration, a sound effect, a caption) between two
    // pictures belongs to the one it is nearer to. The blanks are measured, so the
    // distance is the blank: a small crack below sends it down, a wide band above
    // is the page it left behind.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1200, 1900 }, { 2100, 2200 }, { 3900, 4000 } } };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    QVector<quint8> dominant = flatDominant(4000, 30);
    QVector<quint8> neutral = flatDominant(4000, 10);
    // The text block: one fill with glyphs, no texture, made of paper and ink.
    paintDialogueFrame(&quiet, &dominant, &neutral, 90, 1900, 2100);

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 2);
    // The text is on the page of the picture below it, not on a page of its own.
    QVERIFY(slices.first().bands.last().bottom <= 1200 + 5);
    QVERIFY(slices.last().bands.first().top <= 1900);
    QVERIFY(slices.last().bands.last().bottom >= 3900);
}

void WebtoonSlicerTest::tiesGoToTheSmallerPictureThenBelow()
{
    QVector<quint8> quiet = flatQuiet(4000, 120);
    QVector<quint8> dominant = flatDominant(4000, 30);
    QVector<quint8> neutral = flatDominant(4000, 10);
    SliceSettings settings;

    // Equal blanks on both sides of the text: it goes to the smaller drawing, which
    // is the one above here.
    const QVector<QSize> pages { QSize(800, 4000) };
    paintDialogueFrame(&quiet, &dominant, &neutral, 90, 700, 900);
    const QVector<QVector<Gap>> smallerAbove { { { 0, 100 }, { 600, 700 }, { 900, 1000 }, { 1800, 4000 } } };
    const auto up = measuredRun(pages, smallerAbove, { quiet }, QVector<int>(), QVector<QPoint>(), settings,
                                { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(up.size(), 2);
    // The first page carries the text: two bands, the drawing and the frame.
    QCOMPARE(up.first().bands.size(), 2);
    QVERIFY(up.first().bands.last().bottom >= 900 - 5);
    QVERIFY(up.last().bands.first().top >= 1000 - 5);

    // Equal blanks and equal drawings: the text goes to the page below.
    QVector<quint8> secondQuiet = flatQuiet(4000, 120);
    QVector<quint8> secondDominant = flatDominant(4000, 30);
    QVector<quint8> secondNeutral = flatDominant(4000, 10);
    paintDialogueFrame(&secondQuiet, &secondDominant, &secondNeutral, 90, 1200, 1400);
    const QVector<QVector<Gap>> equal { { { 0, 100 }, { 1100, 1200 }, { 1400, 1500 }, { 2500, 4000 } } };
    const auto down = measuredRun(pages, equal, { secondQuiet }, QVector<int>(), QVector<QPoint>(), settings,
                                  { secondDominant }, QVector<QVector<quint8>>(), { secondNeutral });
    QCOMPARE(down.size(), 2);
    QVERIFY(down.last().bands.first().top <= 1200);
}

void WebtoonSlicerTest::aGapBetweenTwoGroupsIsAlwaysTheCutPoint()
{
    // The shape the reader reported: picture, balloon, a wide blank, balloon, picture.
    // Each balloon belongs to the picture it sits next to, and the cut is the wide
    // blank between the two groups: both the up picture and the down picture are on
    // their own page, and no page is made of balloons alone.
    const QVector<QSize> pages { QSize(800, 5000) };
    const QVector<QVector<Gap>> gaps {
        { { 0, 100 }, { 900, 1000 }, { 1200, 2200 }, { 2400, 2500 }, { 4000, 5000 } }
    };
    QVector<quint8> quiet = flatQuiet(5000, 120);
    QVector<quint8> dominant = flatDominant(5000, 30);
    QVector<quint8> neutral = flatDominant(5000, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 90, 1000, 1200);
    paintDialogueFrame(&quiet, &dominant, &neutral, 90, 2200, 2400);

    QVector<SliceOrigin> origins;
    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 2);
    // The cut is inside the wide blank, and both balloons travel with a picture.
    const int cutRow = slices.first().bands.last().bottom;
    QVERIFY(cutRow >= 1200);
    QVERIFY(cutRow <= 2200);
    QVERIFY(slices.first().bands.first().top <= 100);
    QVERIFY(slices.last().bands.first().top <= 2200);
    QVERIFY(slices.last().bands.last().bottom >= 3900);
}

void WebtoonSlicerTest::aContinuousDrawingIsNeverCut()
{
    // One drawing across three files, joined at the seams, 5800 rows on an 800 pixel
    // page. It has no blank inside and no step: there is nothing to cut at, so it is
    // one page. The export says why it is long instead of cutting the figure in half.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000), QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 } }, QVector<Gap>(), { { 1900, 2000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120), flatQuiet(2000, 120), flatQuiet(2000, 120) };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    QVector<RejectedCut> rejections;
    const auto slices = sliceRun(pages, gaps, quiet, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), { 1, 1 }, QVector<QPoint>(), 0, 2, settings, nullptr,
                                 &rejections);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(slices.first().bands.size(), 3);
    QVERIFY(slices.first().height() >= 5800 - 2 * kQuietBandRows);
    QCOMPARE(rejections.size(), 1);
    QCOMPARE(rejections.first().reason, CutReject::NoGap);
}

void WebtoonSlicerTest::aSameBackgroundDoesNotRemoveTheGapFromCompression()
{
    // Two pictures drawn on the same background: the edge signature above and below
    // the blank agrees, so the blank is the inside of one page and no cut is made
    // there. It is still blank, so the page compresses it: the reader sees the two
    // drawings, not a block of white between them.
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 120);
    for (int band = 1200 / kQuietBandRows; band < 1800 / kQuietBandRows; ++band) {
        quiet[band] = 0;
    }
    const QVector<QVector<Gap>> gaps { { { 1200, 1800 } } };
    QVector<PageArtwork> artwork(1);
    artwork[0].structure = flatStructure(3000, 60);
    SliceSettings settings;
    // The aspect rule would cut this 3000-row page at the blank; this test is about
    // the compression of a blank the drawing continues across.
    settings.maxPageAspect = 0;

    const auto slices = artworkRun(pages, gaps, { quiet }, artwork, settings);
    QCOMPARE(slices.size(), 1);
    for (const Slice &band : slices.first().bands) {
        QVERIFY(band.bottom <= 1200 + 5 || band.top >= 1800 - 5);
    }
}

void WebtoonSlicerTest::aBlankInsideAGroupIsCompressed()
{
    // A picture and the caption that belongs to it are one page, with the blank
    // between them inside it. The blank is compressed to the margin, so the page is
    // the two drawings and a hairline of paper, not the blank the export left.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 700, 1000 }, { 1300, 3000 } } };
    QVector<quint8> quiet = flatQuiet(3000, 120);
    QVector<quint8> dominant = flatDominant(3000, 30);
    QVector<quint8> neutral = flatDominant(3000, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 90, 1000, 1300);

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 1);
    QCOMPARE(slices.first().bands.size(), 2);
    // 600 rows of picture, 300 of caption, and the margin on each side of the blank.
    const int height = slices.first().height();
    QVERIFY(height >= 900);
    QVERIFY(height <= 900 + 2 * 5 + 2 * 5);
    for (const Slice &band : slices.first().bands) {
        QVERIFY(band.bottom <= 700 + 5 || band.top >= 1000 - 5);
    }
}

void WebtoonSlicerTest::aLowCoverageLineInsideAPictureIsNotAStep()
{
    // A horizontal line that only covers part of the width is an object inside a
    // drawing (a table, a window, the edge of a panel), not the seam between two
    // pictures. Only a full-width step ends a page, so this page stays whole.
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<PageArtwork> artwork(1);
    constexpr int lineBand = 3000 / kQuietBandRows;
    artwork[0].structure = flatStructure(4000, 10);
    for (int bin = 0; bin < kStructureBins / 2; ++bin) {
        artwork[0].structure[lineBand * kStructureBins + bin] = 120;
    }
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { flatQuiet(4000, 200) }, artwork, settings);
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::theFirstAndLastPageOfAChapterMayStayTextOnly()
{
    // The one exception to "no page of text alone": a chapter may open or close with
    // one. The block here is a page of paper with a few lines on it - too tall to be
    // a strip, so the fold that puts a caption back on its picture leaves it alone -
    // and at the edge of the run it keeps its page.
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(3000, 0);
    for (int band = 0; band < 400 / kQuietBandRows; ++band) {
        artwork[0].paper[band] = 100;
    }
    artwork[0].balloons = { TextRegion { 0, 400 } };
    SliceSettings settings;

    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 400, 600 }, { 2200, 3000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120) };

    const auto opening = artworkRun(pages, gaps, quiet, artwork, settings);
    QCOMPARE(opening.size(), 2);
    // The page ends just past its text and the guard around it, never inside the
    // lines.
    QVERIFY(opening.first().bands.last().bottom > 400);
    QVERIFY(opening.first().bands.last().bottom <= 600);
    QVERIFY(opening.last().bands.last().bottom >= 2200);

    // The same block at the end of the run.
    artwork[0].paper = flatPaper(3000, 0);
    for (int band = 2200 / kQuietBandRows; band < 2600 / kQuietBandRows; ++band) {
        artwork[0].paper[band] = 100;
    }
    artwork[0].balloons = { TextRegion { 2200, 2600 } };
    const QVector<QVector<Gap>> closing { { { 0, 100 }, { 2000, 2200 }, { 2600, 3000 } } };
    const auto ending = artworkRun(pages, closing, quiet, artwork, settings);
    QCOMPARE(ending.size(), 2);
    // The page above never reaches the words, and the page below starts inside
    // the blank rather than at the drawing above it. The exact row is the
    // compression guard's business (the padding a balloon owns is kept), so the
    // assertion is the invariant and not a row.
    QVERIFY(ending.first().bands.last().bottom >= 2000);
    QVERIFY(ending.first().bands.last().bottom <= 2200);
    QVERIFY(ending.last().bands.first().top >= 2000);
    QVERIFY(ending.last().bands.first().top >= 2000);
    QVERIFY(ending.last().bands.first().top <= 2200);
}

void WebtoonSlicerTest::aBlankInsideABalloonIsNotAPageBreak()
{
    // A 40-row blank between two lines of text is measured as an empty band. The
    // page rule would end a page there and leave half a balloon above and half
    // below; with the balloon measured, the band is not a break at all.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { Gap { 1980, 2020, true, false } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 200) };
    QVector<PageArtwork> artwork(1);
    artwork[0].balloons = { TextRegion { 1500, 2500 } };
    SliceSettings settings;
    settings.maxPageAspect = 0;

    QCOMPARE(artworkRun(pages, gaps, quiet, artwork, settings).size(), 1);

    // The same blank outside every balloon ends the page there.
    artwork[0].balloons.clear();
    QCOMPARE(artworkRun(pages, gaps, quiet, artwork, settings).size(), 2);
}

void WebtoonSlicerTest::aDrawingThatContinuesKeepsItsBlankInside()
{
    // A measured empty band inside one drawing, on a page that fits the limit: the
    // column signature above and below the band is the same (the same figure on the
    // same floor), so the band is the white of the picture and not the gutter
    // between two. The page stays whole: when the evidence is ambiguous the picture
    // wins, and the rows are still compressed away.
    const QVector<QSize> pages { QSize(800, 1200) };
    QVector<quint8> quiet = flatQuiet(1200, 200);
    for (int band = 700 / kQuietBandRows; band <= 800 / kQuietBandRows; ++band) {
        quiet[band] = 0;
    }
    const QVector<QVector<Gap>> gaps { { Gap { 700, 800, true, false } } };
    QVector<PageArtwork> artwork(1);
    artwork[0].structure = flatStructure(1200, 60);
    SliceSettings settings;

    QCOMPARE(artworkRun(pages, gaps, { quiet }, artwork, settings).size(), 1);
    // The blank is inside the page, and it is still blank: the page compresses it
    // away instead of showing the reader a block of white in the middle.
    QVERIFY(artworkRun(pages, gaps, { quiet }, artwork, settings).first().height() <= 1200 - 100 + 2 * 5);

    // A signature step at the band says two pictures meet there: the same blank is
    // a page boundary and the page is cut in it.
    for (int band = 800 / kQuietBandRows; band * kQuietBandRows < 1200; ++band) {
        for (int bin = 0; bin < kStructureBins; ++bin) {
            artwork[0].structure[band * kStructureBins + bin] = 200;
        }
    }
    const auto cut = artworkRun(pages, gaps, { quiet }, artwork, settings);
    QCOMPARE(cut.size(), 2);
    const int cutRow = cut.first().bands.last().bottom;
    QVERIFY(cutRow >= 700);
    QVERIFY(cutRow <= 800);
}

void WebtoonSlicerTest::aBlankInsideOneDrawingIsNotAPageEdge()
{
    // A continuous drawing 4000 rows on an 800 pixel page, with a blank band at
    // 1900 that the edge signature says is inside the same figure (a white card,
    // a lit floor). It is not a boundary between two pictures, so a page taller
    // than the limit is left whole rather than guillotined through the artwork:
    // the bands above and below it carry the same drawing, and a page turn in its
    // white would read as a seam that is not there.
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 200);
    for (int band = 1900 / kQuietBandRows; band <= 2000 / kQuietBandRows; ++band) {
        quiet[band] = 0;
    }
    const QVector<QVector<Gap>> gaps { { Gap { 1900, 2000, true, false } } };
    QVector<PageArtwork> artwork(1);
    artwork[0].structure = flatStructure(4000, 60);

    const auto slices = artworkRun(pages, gaps, { quiet }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 1);
    // Its rows are still blank, so the one page compresses them away instead of
    // showing a block of white in the middle; nothing is cut.
    QVERIFY(slices.first().height() < 4000);
}

void WebtoonSlicerTest::aJoinedRunWithAnUnmeasuredMiddlePageIsStillBounded()
{
    // A run of joined pages whose middle page has not been measured yet. The
    // measurement is per page: the unmeasured page is read on the uniform grid and
    // no rule reaches across it, while the measured pages are one page of their own
    // (there is no band in them, and nothing divides a drawing).
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000), QSize(800, 9000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 150), QVector<quint8>(), flatQuiet(9000, 150) };
    SliceSettings settings;

    QVector<SliceOrigin> origins;
    const auto slices = sliceRun(pages, QVector<QVector<Gap>>(), quiet, QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), { 1, 1 },
                                 QVector<QPoint>(), 0, 2, settings, &origins);

    QVERIFY(!slices.isEmpty());
    QCOMPARE(origins.size(), slices.size());
    // The measured pages are one page each: there is no band in them, and nothing
    // divides a drawing.
    QCOMPARE(slices.first().bands.size(), 1);
    QCOMPARE(slices.first().bands.first().sourcePage, 0);
    QCOMPARE(slices.first().bands.first().top, 0);
    QCOMPARE(slices.first().bands.first().bottom, 2000);
    // The page the measurement has not seen is read on the uniform grid: several
    // pages, none of them taller than the grid slice.
    int tallPages = 0;
    for (const BandedSlice &slice : std::as_const(slices)) {
        tallPages += slice.bands.first().sourcePage == 1 ? 1 : 0;
    }
    QVERIFY(tallPages >= 2);
    // The strip starts at the top of the first page and ends at the bottom of the
    // last one.
    QCOMPARE(slices.last().bands.last().sourcePage, 2);
    QCOMPARE(slices.last().bands.last().bottom, 9000);
}

void WebtoonSlicerTest::aBalloonEdgeIsNotACut()
{
    // The only full-width edge inside this page is the outline of a balloon. The
    // rows above and below it are the same drawing, so it is not a step between two
    // pictures, and a cut there would take half a line of dialogue: the page stays
    // whole.
    const QVector<QSize> pages { QSize(800, 4600) };
    QVector<PageArtwork> artwork(1);
    artwork[0].balloons = { TextRegion { 700, 900 } };
    constexpr int firstBand = 700 / kQuietBandRows;
    constexpr int lastBand = 900 / kQuietBandRows;
    artwork[0].structure = flatStructure(4600, 10);
    for (int band = firstBand; band < lastBand; ++band) {
        for (int bin = 0; bin < kStructureBins; ++bin) {
            artwork[0].structure[band * kStructureBins + bin] = 120;
        }
    }
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { flatQuiet(4600, 200) }, artwork, settings);
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::stateRoundTripsBalloonsStructureAndPaper()
{
    State state;
    state.sizes = { QSize(800, 4000) };
    state.contentMeasured = { true };
    EmptyBand band;
    band.top = 400;
    band.bottom = 500;
    band.profile = { 250, 251 };
    band.aboveStructure = QVector<quint8>(16, 7);
    band.belowStructure = QVector<quint8>(16, 9);
    state.bands = { { band } };
    state.balloons = { { TextRegion { 100, 300, 40, 700, qRgb(255, 252, 240), 20, 760, 380, 900,
                                      TailDirection::Down },
                         TextRegion { 900, 1200 } } };
    state.textLines = { { TextRegion { 100, 200, 0, 0, qRgb(255, 252, 240) },
                          TextRegion { 220, 300, 0, 0, qRgb(255, 252, 240) } } };
    state.structure = { QVector<quint8> { 1, 2, 3, 4, 5, 6, 7, 8 } };
    state.paper = { QVector<quint8> { 0, 0, 99, 99, 0 } };
    state.fill = { QVector<quint8> { 0, 240, 250, 246, 0 } };
    state.ink = { QVector<quint8> { 0, 0, 40, 3, 0 } };
    state.inkBins = { QVector<quint16> { 0x0004, 0x8001 } };
    state.frameInk = { QVector<quint8> { 0, 0, 6, 0, 0 } };
    state.borderRows = { { 600, 1200 } };
    state.inkScale = { 4.0 };
    state.tone = { qRgb(24, 24, 24) };
    state.toneShare = { QVector<quint8> { 100, 0, 98, 97, 0 } };

    const QByteArray blob = encodeContent(state);
    State decoded;
    decodeContent(blob, &decoded);
    QCOMPARE(decoded.balloons.size(), 1);
    QCOMPARE(decoded.balloons.first().size(), 2);
    QCOMPARE(decoded.balloons.first().first().top, 100);
    QCOMPARE(decoded.balloons.first().at(1).bottom, 1200);
    QCOMPARE(decoded.balloons.first().first().fill, quint32(qRgb(255, 252, 240)));
    // A frame keeps its columns beside its rows; a region without one keeps 0.
    QCOMPARE(decoded.balloons.first().first().frameLeft, 20);
    QCOMPARE(decoded.balloons.first().first().frameRight, 760);
    QCOMPARE(decoded.balloons.first().at(1).frameLeft, 0);
    QCOMPARE(decoded.balloons.first().at(1).frameRight, 0);
    // A balloon with no measured fill keeps 0, which is not a colour.
    QCOMPARE(decoded.balloons.first().at(1).fill, quint32(0));
    // The tail: its direction and its stored tip; a region without one keeps 0.
    QCOMPARE(decoded.balloons.first().first().tailDirection, TailDirection::Down);
    QCOMPARE(decoded.balloons.first().first().tailX, 380);
    QCOMPARE(decoded.balloons.first().first().tailY, 900);
    QCOMPARE(decoded.balloons.first().at(1).tailDirection, TailDirection::Unknown);
    QCOMPARE(decoded.bands.size(), 1);
    QCOMPARE(decoded.bands.first().size(), 1);
    QCOMPARE(decoded.bands.first().first().top, 400);
    QCOMPARE(decoded.bands.first().first().aboveStructure, band.aboveStructure);
    QCOMPARE(decoded.bands.first().first().belowStructure, band.belowStructure);
    QCOMPARE(decoded.textLines.size(), 1);
    QCOMPARE(decoded.textLines.first().size(), 2);
    QCOMPARE(decoded.textLines.first().first().top, 100);
    QCOMPARE(decoded.textLines.first().at(1).bottom, 300);
    QCOMPARE(decoded.textLines.first().at(1).fill, quint32(qRgb(255, 252, 240)));
    QVERIFY(!decoded.textLines.first().first().hasFrame());
    QCOMPARE(decoded.structure.size(), 1);
    QCOMPARE(decoded.structure.first(), state.structure.first());
    QCOMPARE(decoded.paper.size(), 1);
    QCOMPARE(decoded.paper.first(), state.paper.first());
    QCOMPARE(decoded.fill.size(), 1);
    QCOMPARE(decoded.fill.first(), state.fill.first());
    QCOMPARE(decoded.tone.size(), 1);
    QCOMPARE(decoded.tone.first(), qRgb(24, 24, 24));
    QCOMPARE(decoded.toneShare.size(), 1);
    QCOMPARE(decoded.toneShare.first(), state.toneShare.first());
    QCOMPARE(decoded.ink.size(), 1);
    QCOMPARE(decoded.ink.first(), state.ink.first());
    QCOMPARE(decoded.inkBins.size(), 1);
    QCOMPARE(decoded.inkBins.first(), state.inkBins.first());
    QCOMPARE(decoded.frameInk.size(), 1);
    QCOMPARE(decoded.frameInk.first(), state.frameInk.first());
    QCOMPARE(decoded.borderRows.size(), 1);
    QCOMPARE(decoded.borderRows.first(), state.borderRows.first());
    QCOMPARE(decoded.inkScale.size(), 1);
    QCOMPARE(decoded.inkScale.first(), 4.0);
}

void WebtoonSlicerTest::measurePageReadsThePageTone()
{
    // The page's own tone is the colour most of it is made of, not its brightest
    // paper and not a fixed idea of white. The band above and below a drawing is
    // that tone from edge to edge; the rows of the drawing are mostly not.
    const auto toneOf = [](const QColor &paper, const QColor &drawing) {
        QImage page(800, 1200, QImage::Format_RGB32);
        page.fill(paper);
        {
            QPainter painter(&page);
            painter.fillRect(QRect(0, 400, 800, 400), drawing);
        }
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        page.save(&buffer, "PNG");
        return measurePage(data);
    };
    const auto near = [](quint32 tone, const QColor &expected) {
        return qAbs(qRed(tone) - expected.red()) <= 6 && qAbs(qGreen(tone) - expected.green()) <= 6 &&
                qAbs(qBlue(tone) - expected.blue()) <= 6;
    };

    // An ordinary page: white paper, a dark drawing in the middle.
    const PageMeasurement white = toneOf(Qt::white, Qt::black);
    QCOMPARE(white.storedSize, QSize(800, 1200));
    QVERIFY(near(white.tone, Qt::white));
    QCOMPARE(white.toneShare.size(), white.quiet.size());
    QVERIFY(white.toneShare.at(5) >= 90); // rows 80..95, above the drawing
    QVERIFY(white.toneShare.at(37) <= 10); // rows 592..607, inside it

    // Black paper is not "no paper": its tone is black, and the drawing is the
    // light area.
    const PageMeasurement black = toneOf(Qt::black, Qt::white);
    QVERIFY(near(black.tone, Qt::black));
    QVERIFY(black.toneShare.at(5) >= 90);
    QVERIFY(black.toneShare.at(37) <= 10);

    // A coloured page: the tone is that colour too, which the paper profile (a
    // grey near white) cannot see.
    const QColor sepia(180, 120, 90);
    const PageMeasurement coloured = toneOf(sepia, QColor(20, 30, 40));
    QVERIFY(near(coloured.tone, sepia));
    QVERIFY(coloured.toneShare.at(5) >= 90);
    QVERIFY(coloured.toneShare.at(37) <= 10);
}

void WebtoonSlicerTest::textDetectorFindsABalloonAndNotAFigure()
{
    // A white balloon with three lines of glyphs over a page whose lower half is a
    // skin coloured figure. The detector has to return the balloon's rows (a cut
    // there would leave half a line above and half below) and must not return the
    // smooth middle of the figure as a balloon.
    QImage page(800, 1600, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        painter.fillRect(QRect(220, 500, 360, 900), QColor(226, 180, 156));
        painter.setPen(QPen(Qt::black, 6));
        painter.setBrush(Qt::white);
        painter.drawEllipse(QRect(120, 80, 560, 300));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (int line = 0; line < 3; ++line) {
            for (int glyph = 0; glyph < 4; ++glyph) {
                const int x = 280 + glyph * 40;
                const int y = 150 + line * 55;
                painter.drawRect(QRect(x, y, 8, 28));
                painter.drawRect(QRect(x + 18, y, 8, 28));
                painter.drawRect(QRect(x, y + 20, 26, 8));
            }
        }
    }

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    const QSize &storedSize = measured.storedSize;
    const QVector<quint8> &quiet = measured.quiet;
    const QVector<quint8> &structure = measured.structure;
    const QVector<quint8> &paper = measured.paper;
    const QVector<TextRegion> &balloons = measured.balloons;

    QCOMPARE(storedSize, QSize(800, 1600));
    QVERIFY(!balloons.isEmpty());
    // What is protected is the text, not the balloon: the region covers the rows
    // the three lines of glyphs sit on (150..288), and the frame and the fill of
    // the balloon may be cut.
    bool coversText = false;
    for (const TextRegion &region : std::as_const(balloons)) {
        if (region.top <= 150 && region.bottom >= 288) {
            coversText = true;
        }
    }
    QVERIFY(coversText);
    // The figure has no text: none of its smooth rows is protected.
    for (const TextRegion &region : std::as_const(balloons)) {
        QVERIFY(!(region.top < 1000 && region.bottom > 1000));
    }
    QVERIFY(!structure.isEmpty());
    QCOMPARE(structure.size() % kStructureBins, 0);
    // The page is mostly white paper: the paper profile sees it, and the rows of
    // the balloon's frame are paper too. The glyphs are not, which is what keeps a
    // cut off the letters.
    QVERIFY(!paper.isEmpty());
    QCOMPARE(paper.size(), quiet.size());
    QVERIFY(paper.first() >= 90);
}

void WebtoonSlicerTest::measurePageReadsEachLineOfType()
{
    // The lines of one balloon are merged into one region, which is what a cut
    // needs; they are also kept apart, one box per line, so a rule can count the
    // blocks of type inside one frame. Each line is stored with the colour of the
    // fill it sits on: that is what tells a balloon's white from the page's paper.
    const auto measure = [](const QImage &page) {
        QByteArray data;
        QBuffer buffer(&data);
        if (!buffer.open(QIODevice::WriteOnly) || !page.save(&buffer, "PNG")) {
            return PageMeasurement();
        }
        return measurePage(data);
    };
    const auto balloonAt = [](const QVector<TextRegion> &balloons, const TextRegion &line) -> const TextRegion * {
        for (const TextRegion &region : balloons) {
            if (region.top <= line.top && region.bottom >= line.bottom) {
                return &region;
            }
        }
        return nullptr;
    };
    // Three lines of glyphs on a balloon of the given fill, at the same size as
    // the page the detector regression test uses.
    const auto pageOn = [](const QColor &fill) {
        QImage page(800, 1600, QImage::Format_RGB32);
        page.fill(Qt::white);
        {
            QPainter painter(&page);
            painter.setPen(QPen(Qt::black, 6));
            painter.setBrush(fill);
            painter.drawEllipse(QRect(120, 80, 560, 500));
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            for (int line = 0; line < 3; ++line) {
                for (int glyph = 0; glyph < 4; ++glyph) {
                    const int x = 280 + glyph * 40;
                    const int y = 150 + line * 55;
                    painter.drawRect(QRect(x, y, 8, 28));
                    painter.drawRect(QRect(x + 18, y, 8, 28));
                    painter.drawRect(QRect(x, y + 20, 26, 8));
                }
            }
        }
        return page;
    };

    // A white balloon: three lines, one region, and the fill is the balloon's
    // white rather than a grey derived from the letters.
    const PageMeasurement white = measure(pageOn(Qt::white));
    QVERIFY(white.storedSize.isValid());
    QVERIFY(white.textLines.size() >= 3);
    for (int index = 0; index < white.textLines.size(); ++index) {
        const TextRegion &line = white.textLines.at(index);
        QVERIFY2(!line.hasFrame(), "a line is the letters only, not a balloon");
        QVERIFY2(balloonAt(white.balloons, line) != nullptr, "a line belongs to a balloon");
        if (index > 0) {
            QVERIFY(line.top >= white.textLines.at(index - 1).bottom);
        }
    }
    const TextRegion *whiteBalloon = balloonAt(white.balloons, white.textLines.first());
    QVERIFY(whiteBalloon != nullptr);
    QVERIFY(qRed(whiteBalloon->fill) >= 240);
    QVERIFY(qGreen(whiteBalloon->fill) >= 240);
    QVERIFY(qBlue(whiteBalloon->fill) >= 240);

    // A pale tint: the stored fill is a colour, not its grey. Every channel comes
    // back in the order of the tint, which a grey could not have.
    const PageMeasurement tinted = measure(pageOn(QColor(255, 248, 236)));
    QVERIFY(!tinted.textLines.isEmpty());
    const TextRegion *tintedBalloon = balloonAt(tinted.balloons, tinted.textLines.first());
    QVERIFY(tintedBalloon != nullptr);
    QVERIFY(qRed(tintedBalloon->fill) >= qGreen(tintedBalloon->fill));
    QVERIFY(qGreen(tintedBalloon->fill) >= qBlue(tintedBalloon->fill));
    QVERIFY(qRed(tintedBalloon->fill) - qBlue(tintedBalloon->fill) >= 10);
    QVERIFY(qBlue(tintedBalloon->fill) <= 245);

    // White lettering on a black frame: the inverted pass reads the lines, and the
    // fill stored with them is the black they sit on.
    QImage dark(800, 1600, QImage::Format_RGB32);
    dark.fill(Qt::white);
    {
        QPainter painter(&dark);
        painter.fillRect(QRect(100, 500, 600, 500), Qt::black);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::white);
        for (int line = 0; line < 3; ++line) {
            for (int glyph = 0; glyph < 5; ++glyph) {
                const int x = 160 + glyph * 90;
                const int y = 580 + line * 100;
                painter.drawRect(QRect(x, y, 12, 56));
                painter.drawRect(QRect(x + 30, y, 12, 56));
                painter.drawRect(QRect(x, y + 44, 42, 12));
            }
        }
    }
    const PageMeasurement inverted = measure(dark);
    QVERIFY(inverted.textLines.size() >= 3);
    for (const TextRegion &line : std::as_const(inverted.textLines)) {
        QVERIFY(qRed(line.fill) <= 20);
        QVERIFY(qGreen(line.fill) <= 20);
        QVERIFY(qBlue(line.fill) <= 20);
    }
}

void WebtoonSlicerTest::measurePageStoresWhereTheInkIs()
{
    // The row ink says how much ink a row carries; it cannot say whether that ink
    // is the balloon's own outline or a stroke across its white. The mask per row
    // keeps the sixteenth of the width each strong step falls in, and a frame
    // keeps its columns, so a rule can ask the question.
    QImage page(800, 1200, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        // One bar on each side, stored columns 100..140 and 700..740, below the
        // balloon: the ink of a row that crosses them is at the sides, with a white
        // middle between.
        painter.fillRect(QRect(100, 600, 40, 500), Qt::black);
        painter.fillRect(QRect(700, 600, 40, 500), Qt::black);
        // A balloon across the top, wide enough that its frame has columns and deep
        // enough that its outline is not read as a line of its own.
        painter.setPen(QPen(Qt::black, 6));
        painter.setBrush(Qt::white);
        painter.drawEllipse(QRect(60, 100, 680, 300));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (int line = 0; line < 3; ++line) {
            for (int glyph = 0; glyph < 4; ++glyph) {
                const int x = 260 + glyph * 40;
                const int y = 160 + line * 60;
                painter.drawRect(QRect(x, y, 8, 28));
                painter.drawRect(QRect(x + 18, y, 8, 28));
                painter.drawRect(QRect(x, y + 20, 26, 8));
            }
        }
    }

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    QVERIFY(measured.storedSize.isValid());
    // One mask per analysis row, on the same grid as the ink profile.
    QCOMPARE(measured.inkBins.size(), measured.ink.size());
    QVERIFY(!measured.inkBins.isEmpty());

    // Stored row 700 is in both bars, below the balloon: the mask has ink at the
    // left and at the right, and none in the white between them.
    const int scale = qMax(1, qRound(measured.inkScale));
    const int barRow = measured.inkBins.at(qBound(0, 700 / scale, measured.inkBins.size() - 1));
    QVERIFY((barRow & 0x00FF) != 0);
    QVERIFY((barRow & 0xFF00) != 0);
    QCOMPARE(barRow & 0x0FF0, quint16(0));

    // A row below everything carries no ink at all.
    const int emptyRow = measured.inkBins.at(qBound(0, 1180 / scale, measured.inkBins.size() - 1));
    QCOMPARE(emptyRow, quint16(0));

    // The frame has columns as well as rows, and they bracket the balloon.
    QVERIFY(!measured.balloons.isEmpty());
    bool framed = false;
    for (const TextRegion &region : std::as_const(measured.balloons)) {
        if (!region.hasFrame()) {
            continue;
        }
        QVERIFY(region.frameLeft < region.frameRight);
        QVERIFY(region.frameLeft <= 70);
        QVERIFY(region.frameRight >= 730);
        framed = true;
    }
    QVERIFY(framed);
}

void WebtoonSlicerTest::measurePageReadsTheTailOfABalloon()
{
    // A tail is drawn with the balloon's own fill, so the flood reaches through it
    // and the frame is the box of body and tail together: there is nothing
    // sticking out of that box to find. What can be read is the shape, the side
    // where the fill comes to a point. A round balloon tapers at both ends alike
    // and must not be read as a balloon with tails everywhere.
    const auto measure = [](bool withTail) {
        QImage page(800, 1600, QImage::Format_RGB32);
        page.fill(Qt::white);
        {
            QPainter painter(&page);
            painter.setRenderHint(QPainter::Antialiasing, false);
            // One closed outline: the ellipse drawn up to the two points where the
            // tail leaves it, the tail, and back. Drawing the ellipse first and the
            // tail over it would leave the ellipse's bottom arc across the tail's
            // mouth, which is a black line the fill cannot cross.
            QPainterPath body;
            const QRectF oval(150, 200, 500, 500);
            body.arcMoveTo(oval, 290);
            body.arcTo(oval, 290, 320);
            if (withTail) {
                body.lineTo(360, 660);
                body.lineTo(380, 790);
                body.lineTo(440, 660);
            }
            body.closeSubpath();
            painter.setPen(QPen(Qt::black, 6));
            painter.setBrush(Qt::white);
            painter.drawPath(body);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            for (int line = 0; line < 2; ++line) {
                for (int glyph = 0; glyph < 4; ++glyph) {
                    const int x = 300 + glyph * 40;
                    const int y = 380 + line * 70;
                    painter.drawRect(QRect(x, y, 8, 28));
                    painter.drawRect(QRect(x + 18, y, 8, 28));
                    painter.drawRect(QRect(x, y + 20, 26, 8));
                }
            }
        }
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        page.save(&buffer, "PNG");
        return measurePage(data);
    };

    const PageMeasurement tailed = measure(true);
    QVERIFY(!tailed.balloons.isEmpty());
    bool foundTail = false;
    for (const TextRegion &region : std::as_const(tailed.balloons)) {
        if (!region.hasTail()) {
            continue;
        }
        foundTail = true;
        QCOMPARE(region.tailDirection, TailDirection::Down);
        QVERIFY(region.tailY >= 700);
        QVERIFY(qAbs(region.tailX - 380) <= 80);
        // The tip is below the letters it belongs to.
        QVERIFY(region.tailY > region.bottom);
    }
    QVERIFY(foundTail);

    // The same balloon without a tail: a round end narrows at the top and at the
    // bottom alike, so the measurement says "unknown" rather than pick a side.
    const PageMeasurement round = measure(false);
    QVERIFY(!round.balloons.isEmpty());
    for (const TextRegion &region : std::as_const(round.balloons)) {
        QCOMPARE(region.tailDirection, TailDirection::Unknown);
        QCOMPARE(region.tailX, 0);
        QCOMPARE(region.tailY, 0);
    }
}

void WebtoonSlicerTest::measurePageFindsThePanelBorders()
{
    // A panel border is a row that runs across the page: a step up or down in
    // nearly every slice of the width. A stroke that stops halfway is a drawing's
    // line, not a border, and must not be stored as one.
    QImage page(800, 1200, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        painter.fillRect(QRect(0, 600, 800, 5), Qt::black);
        painter.fillRect(QRect(300, 900, 200, 5), Qt::black);
    }
    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    QVERIFY(!measured.borderRows.isEmpty());
    bool foundBorder = false;
    for (const int row : std::as_const(measured.borderRows)) {
        QVERIFY(row >= 0);
        QVERIFY(row < measured.storedSize.height());
        // The half-width stroke is not a border at any row.
        QVERIFY(qAbs(row - 900) > 10);
        if (qAbs(row - 600) <= 10) {
            foundBorder = true;
        }
    }
    QVERIFY(foundBorder);
}

void WebtoonSlicerTest::measurePageStoresTheBandsBesideABlank()
{
    // The signature of a blank itself says nothing: its rows carry no edges. What
    // a rule asks is whether the drawings on its two sides continue each other,
    // and that is the band touching the blank above and the band below it.
    QImage page(800, 1600, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        painter.fillRect(QRect(0, 200, 800, 400), QColor(30, 30, 80));
        painter.fillRect(QRect(0, 1000, 800, 400), QColor(80, 40, 30));
        // Detail on both sides of the blank, right up to its edges: the band that
        // touches the blank is what the rule compares, and a flat fill has no edges
        // to compare. Vertical strokes, because the signature is the horizontal
        // edge energy of each slice: the bottom of a flat fill has none.
        painter.setPen(QPen(QColor(10, 10, 10), 8));
        for (int x = 100; x < 700; x += 40) {
            painter.drawLine(x, 500, x, 598);
            painter.drawLine(x, 1002, x, 1100);
        }
    }
    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    QVERIFY(!measured.bands.isEmpty());
    bool middle = false;
    for (const EmptyBand &band : std::as_const(measured.bands)) {
        // The blank between the two drawings. A flat fill is a band of its own (no
        // edges), so the test has to name the one it means.
        if (band.top >= 600 && band.bottom <= 1000) {
            middle = true;
            QCOMPARE(band.aboveStructure.size(), kStructureBins);
            QCOMPARE(band.belowStructure.size(), kStructureBins);
            int above = 0;
            int below = 0;
            for (const quint8 value : std::as_const(band.aboveStructure)) {
                above += value;
            }
            for (const quint8 value : std::as_const(band.belowStructure)) {
                below += value;
            }
            // Both sides carry a drawing with edges of its own; a blank's own
            // signature would be all zeroes.
            QVERIFY(above > 0);
            QVERIFY(below > 0);
        }
        if (band.top == 0) {
            // Nothing above the top of the page.
            QVERIFY(band.aboveStructure.isEmpty());
        }
    }
    QVERIFY(middle);
}

void WebtoonSlicerTest::measurePageStoresTheInkInsideAFill()
{
    // The row ink counts a balloon's own outline exactly like a stroke across its
    // white, so it cannot say whether the white between two blocks of one frame is
    // the padding they share. The frame interior count can: it is 0 between the
    // blocks, and not 0 on a row that crosses one of them.
    QImage page(800, 2600, QImage::Format_RGB32);
    // A drawing, not paper: the page around the panel is full of edges.
    page.fill(QColor(120, 120, 140));
    {
        QPainter painter(&page);
        painter.setPen(Qt::NoPen);
        for (int y = 0; y < 2600; y += 30) {
            for (int x = (y / 30) % 2 ? 15 : 0; x < 800; x += 30) {
                painter.setBrush(QColor(60, 60, 70));
                painter.drawRect(QRect(x, y, 18, 18));
                painter.setBrush(QColor(170, 170, 190));
                painter.drawRect(QRect(x + 6, y + 6, 12, 12));
            }
        }
        // One white panel with three blocks of type inside it: B7's shape.
        painter.setPen(QPen(Qt::black, 6));
        painter.setBrush(Qt::white);
        painter.drawRect(QRect(80, 100, 640, 1400));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (const int block : { 350, 750, 1150 }) {
            for (int line = 0; line < 2; ++line) {
                for (int glyph = 0; glyph < 4; ++glyph) {
                    const int x = 300 + glyph * 40;
                    const int y = block + line * 70;
                    painter.drawRect(QRect(x, y, 8, 28));
                    painter.drawRect(QRect(x + 18, y, 8, 28));
                    painter.drawRect(QRect(x, y + 20, 26, 8));
                }
            }
        }
    }
    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    QVERIFY(measured.storedSize.isValid());
    QCOMPARE(measured.frameInk.size(), measured.ink.size());
    QVERIFY(!measured.frameInk.isEmpty());

    const qreal scale = measured.inkScale;
    QVERIFY(scale > 0.0);
    const auto frameInkAt = [&measured, scale](int storedRow) {
        const int row = qBound(0, int(qreal(storedRow) / scale), measured.frameInk.size() - 1);
        return int(measured.frameInk.at(row));
    };
    // Between the second and the third block, inside the panel: the panel's own
    // vertical outline does not count, so the row is clean.
    QCOMPARE(frameInkAt(1000), 0);
    // A row through a block of type.
    QVERIFY(frameInkAt(380) > 0);
    // A row below the panel, on the drawing: no frame there.
    QCOMPARE(frameInkAt(2000), 0);
}

void WebtoonSlicerTest::textDetectorFindsAMergedLineOfLargeLetters()
{
    // The shape of the reported page: four large letters drawn edge to edge, so at
    // the analysis width the flood comes out as one wide component instead of a
    // row of glyphs. The old caps threw exactly that away (a sixth of the width
    // wide, a twelfth of the width tall, 400 pixels), which is why whole pages of
    // large dialogue had no text at all.
    QImage page(800, 1200, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        painter.setPen(QPen(Qt::black, 10));
        painter.setBrush(Qt::white);
        painter.drawEllipse(QRect(60, 280, 680, 540));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (int glyph = 0; glyph < 4; ++glyph) {
            const int x = 200 + glyph * 90;
            painter.drawRect(QRect(x, 450, 14, 90));
            painter.drawRect(QRect(x + 32, 450, 14, 90));
            painter.drawRect(QRect(x, 490, 46, 14));
            // The right stroke of one letter is two stored pixels from the left
            // stroke of the next one: one component once the page is scaled down.
            painter.drawRect(QRect(x + 60, 450, 28, 90));
        }
    }

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    const QSize &storedSize = measured.storedSize;
    const QVector<TextRegion> &balloons = measured.balloons;

    QCOMPARE(storedSize, QSize(800, 1200));
    QVERIFY(!balloons.isEmpty());
    bool found = false;
    for (const TextRegion &region : std::as_const(balloons)) {
        if (region.top <= 450 && region.bottom >= 540) {
            found = true;
        }
    }
    QVERIFY(found);
}

void WebtoonSlicerTest::textDetectorKeepsTheBalloonFrame()
{
    // The fill the letters sit on is grown out to the outline that closes it, and
    // kept beside the letters: that is what lets a page end just outside a balloon
    // instead of through its outline. The region is the letters; the frame is the
    // balloon around them.
    QImage page(800, 1200, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        painter.setPen(QPen(Qt::black, 10));
        painter.setBrush(Qt::white);
        painter.drawEllipse(QRect(60, 280, 680, 540));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (int line = 0; line < 2; ++line) {
            for (int glyph = 0; glyph < 4; ++glyph) {
                const int x = 240 + glyph * 70;
                const int y = 420 + line * 100;
                painter.drawRect(QRect(x, y, 50, 10));
                painter.drawRect(QRect(x, y, 10, 50));
                painter.drawRect(QRect(x, y + 40, 50, 10));
            }
        }
    }

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    const QSize &storedSize = measured.storedSize;
    const QVector<TextRegion> &balloons = measured.balloons;

    QCOMPARE(storedSize, QSize(800, 1200));
    QVERIFY(!balloons.isEmpty());
    bool found = false;
    for (const TextRegion &region : std::as_const(balloons)) {
        if (region.top > 600 || region.bottom < 420) {
            continue;
        }
        QVERIFY(region.hasFrame());
        // The frame is the balloon, not the page: it starts above the first line
        // and ends below the last one, inside the ellipse drawn around them.
        QVERIFY(region.frameTop < region.top);
        QVERIFY(region.frameBottom > region.bottom);
        QVERIFY(region.frameTop > 200);
        QVERIFY(region.frameBottom < 900);
        found = true;
    }
    QVERIFY(found);
}

void WebtoonSlicerTest::aBalloonInABlankKeepsItsWholeFrame()
{
    // A balloon that sits in the blank after a drawing, with the text close enough
    // to the drawing that the blank above it is too short to be a gap of its own.
    // The page has to end outside the balloon's frame: the page before it ends at
    // the frame, not at the top of the letters, so the outline is not shaved.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { Gap { 1000, 3000, true, false } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 200) };
    QVector<PageArtwork> artwork(1);
    TextRegion balloon { 1900, 2100 };
    balloon.frameTop = 1800;
    balloon.frameBottom = 2200;
    artwork[0].balloons = { balloon };
    SliceSettings settings;
    settings.minPanelAspect = 0;
    settings.maxPageAspect = 0;

    const auto slices = artworkRun(pages, gaps, quiet, artwork, settings);
    QCOMPARE(slices.size(), 3);
    // The page that shows the balloon starts at the frame and carries all of it.
    QVERIFY(slices.at(1).bands.first().top <= balloon.frameTop + 5);
    QVERIFY(slices.at(1).bands.last().bottom >= balloon.frameBottom);
}

void WebtoonSlicerTest::noCutLandsWithinTwoRowsOfLetters()
{
    // The aspect limit wants a cut at 1600, inside a line of text. No rule may take
    // that cut: the page is cut at the blank it found instead, and every boundary
    // of the result keeps two rows clear of the letters.
    const QVector<QSize> pages { QSize(800, 3600) };
    const QVector<QVector<Gap>> gaps { { Gap { 2400, 2500, true, false } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3600, 200) };
    QVector<PageArtwork> artwork(1);
    artwork[0].balloons = { TextRegion { 1500, 1650 } };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices = artworkRun(pages, gaps, quiet, artwork, settings);
    QVERIFY(slices.size() > 1);
    for (int index = 1; index < slices.size(); ++index) {
        const int row = slices.at(index).bands.first().top;
        QVERIFY(row <= 1500 - 2 || row >= 1650 + 2);
    }
}

void WebtoonSlicerTest::aSoftBandIsACutPointButNeverBlank()
{
    // A band with no edges that is not one colour is paper texture or a slow
    // gradient: a page may end in it, but its rows are never dropped.
    QVector<EmptyBand> bands(1);
    bands[0].top = 100;
    bands[0].bottom = 900;
    bands[0].uniform = 40;

    const auto soft = gapsOf(bands, 1000, QVector<BackgroundColor>(), 24);
    QCOMPARE(soft.size(), 1);
    QVERIFY(soft.first().soft);
    QVERIFY(!soft.first().compressible);

    // The same band measured as one colour is the blank an export leaves: a page
    // may end in it and its rows may be dropped.
    bands[0].uniform = 98;
    const auto blank = gapsOf(bands, 1000, QVector<BackgroundColor>(), 24);
    QCOMPARE(blank.size(), 1);
    QVERIFY(!blank.first().soft);
    QVERIFY(blank.first().compressible);
}

void WebtoonSlicerTest::aSoftBandNeverEndsADrawing()
{
    // A soft gap is a flat sky inside one drawing. The drawing stays one page and
    // only the aspect limit may cut in it, so a page under the limit is one page.
    const QVector<QSize> pages { QSize(800, 1400) };
    Gap soft;
    soft.top = 600;
    soft.bottom = 700;
    soft.compressible = false;
    soft.soft = true;
    const QVector<QVector<Gap>> gaps { { soft } };
    const QVector<QVector<quint8>> quiet { flatQuiet(1400, 200) };

    QCOMPARE(measuredRun(pages, gaps, quiet).size(), 1);

    // The same band measured as blank is a page boundary.
    Gap blank = soft;
    blank.soft = false;
    blank.compressible = true;
    QCOMPARE(measuredRun(pages, QVector<QVector<Gap>> { { blank } }, quiet).size(), 2);
}

void WebtoonSlicerTest::flatDrawingIsFoldedIntoItsNeighbour()
{
    // A 200 pixel strip of a 800 pixel wide page is not a drawing: it is the edge
    // of a panel, and a page of its own would be a page turn for nothing.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 200, 240 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 120) };
    // The aspect rule would cut this page too; the fold is what is under test.
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto folded = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(folded.size(), 1);
    // The strip is stacked with its neighbour as a second band, not stretched
    // over the page: the page keeps both drawings and no page turn of its own.
    // The 40-row band between them is compressed to the two 5-pixel margins.
    QCOMPARE(folded.first().bands.size(), 2);
    QCOMPARE(folded.first().height(), 3970);

    // With the rule off the strip is a page again.
    SliceSettings off;
    off.minPanelAspect = 0;
    off.maxPageAspect = 0;
    QCOMPARE(measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), off).size(), 2);
}

void WebtoonSlicerTest::smallDrawingFoldsIntoTheSmallerBackground()
{
    // A line of dialogue between two drawings belongs with the one whose
    // background is smaller: that is the side it is closer to in reading order.
    const QVector<QSize> pages { QSize(800, 6000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1800, 2000 }, { 2200, 5000 }, { 5900, 6000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(6000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 2);
    // The first page carries the drawing and the dialogue as two bands.
    QCOMPARE(slices.first().bands.size(), 2);
    QCOMPARE(slices.at(1).bands.size(), 1);
}

void WebtoonSlicerTest::smallDrawingFoldDropsTheLongBackground()
{
    // The fold must not put the background it was told to compress back on the
    // page: the two bands are stacked back to back, only the margins stay.
    const QVector<QSize> pages { QSize(800, 6000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1800, 2000 }, { 2200, 5000 }, { 5900, 6000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(6000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 2);
    // 1744 + 244 pixels: the 2000 pixel blank is gone, not re-glued.
    QVERIFY(slices.first().height() < 2100);
    QVERIFY(slices.first().bands.at(0).bottom <= 1822);
    QVERIFY(slices.first().bands.at(1).top >= 1978);
}

void WebtoonSlicerTest::smallDrawingFoldPrefersTheSmallerPage()
{
    // The two backgrounds are the same size: the smaller page takes the strip,
    // because folding into it wastes less of the reader's screen.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1200, 1400 }, { 1600, 1800 }, { 3500, 4000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 2);
    // The page above is smaller, so it takes the strip.
    QCOMPARE(slices.first().bands.size(), 2);
    QCOMPARE(slices.at(1).bands.size(), 1);
}

void WebtoonSlicerTest::smallDrawingFoldGoesForwardOnAFullTie()
{
    // Same background and same page: the next page takes the strip.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1800, 2000 }, { 2200, 2400 }, { 3900, 4000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.size(), 1);
    QCOMPARE(slices.at(1).bands.size(), 2);
}

void WebtoonSlicerTest::smallDrawingIsMeasuredWithoutItsBand()
{
    // A page of pure dialogue: the balloon is 370 rows of an 800 pixel wide page
    // (0.4625, below the 0.5 threshold), but the margin the compression keeps
    // around it makes the page band 414 rows (0.5175). The drawing decides: the
    // balloon belongs with the drawing above it.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1500, 1600 }, { 1970, 2270 }, { 2900, 3000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120) };
    // The share-of-the-page margin is the unit this test was written with: it
    // keeps 22 rows around the balloon, so the page band around it is 414 rows
    // while the drawing is 370.
    SliceSettings settings;
    settings.gapMarginMode = GapMarginMode::Percent;

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 2);
    // The first page carries the big drawing and the balloon as two bands, with
    // the blank between them compressed to the margins.
    QCOMPARE(slices.first().bands.size(), 2);
    QVERIFY(slices.first().bands.at(0).bottom >= 1500);
    QVERIFY(slices.first().bands.at(1).top <= 1600);
    // The balloon page is over the threshold once its margins are counted, yet it
    // is folded: what is measured is the drawing, and that is 370 rows.
    QVERIFY(slices.first().bands.at(1).height() > 400);
    QVERIFY(slices.first().bands.at(1).height() <= 420);
}

void WebtoonSlicerTest::smallDrawingStillFoldsWithKeptBands()
{
    // The reader kept the black bands: the page is tall because of them, but the
    // drawing is still small and is folded. The kept blank stays on the page as
    // each band's share, not re-glued into one band.
    const QVector<QSize> pages { QSize(800, 2600) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 900, 1000 }, { 1316, 1616 }, { 2400, 2600 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2600, 120) };
    SliceSettings settings;
    settings.gapMode = GapMode::Keep;

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.size(), 2);
    // The blank around the balloon stays on the page above as a whole, so the band
    // above ends where the balloon band starts, and nothing is merged into one
    // drawing.
    QCOMPARE(slices.first().bands.at(0).bottom, slices.first().bands.at(1).top);
    QCOMPARE(slices.first().bands.at(0).bottom, 1000);
}

void WebtoonSlicerTest::smallDrawingFoldsToTheNearerBlankWithKeptBands()
{
    // With the bands kept, the cuts touch and a cut-to-cut distance is always
    // zero. The drawing still goes to the nearer blank above (100 rows) instead
    // of the next page, even though the next page is the smaller one (654 rows
    // against 1050).
    const QVector<QSize> pages { QSize(800, 2200) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1000, 1100 }, { 1416, 1676 }, { 2100, 2200 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2200, 120) };
    SliceSettings settings;
    settings.gapMode = GapMode::Keep;

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.size(), 2);
    QCOMPARE(slices.at(1).bands.size(), 1);
}

void WebtoonSlicerTest::smallDrawingAtTheThresholdStaysAlone()
{
    // Exactly 400 rows of artwork on an 800 pixel wide page is 0.5: the setting
    // names the smallest drawing that is worth a page, so a drawing at the
    // threshold is not flatter than it and keeps its page.
    const QVector<QSize> pages { QSize(800, 2400) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1000, 1100 }, { 1500, 1800 }, { 2300, 2400 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2400, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 3);
    for (const BandedSlice &slice : slices) {
        QCOMPARE(slice.bands.size(), 1);
    }
}

void WebtoonSlicerTest::smallDrawingJustBelowTheThresholdFolds()
{
    // One row flatter and the rule applies: 399 rows of artwork is folded into
    // the nearer drawing, which is the same geometry one row apart.
    const QVector<QSize> pages { QSize(800, 2400) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1000, 1100 }, { 1499, 1800 }, { 2300, 2400 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2400, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.size(), 2);
    QCOMPARE(slices.at(1).bands.size(), 1);
}

void WebtoonSlicerTest::twoSmallDrawingsDoNotMakeAPage()
{
    // A 96-row music note and a 388-row speech balloon on an 800 pixel wide page:
    // neither is worth a page, and adding them up must not make one. This is the
    // shape of a real page, where the note kept the balloon on a page of its own.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 196, 228 }, { 616, 1000 }, { 2500, 3000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120) };
    // The page is 3.75 times its width, so the page-aspect rule would cut it
    // between the balloon and the drawing below. The question here is the fold:
    // turn that rule off so the two rules are not confused.
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 1);
    // All three drawings on one page: the note, the balloon and the big drawing.
    QCOMPARE(slices.first().bands.size(), 3);
}

void WebtoonSlicerTest::smallPanelsAddUpToAPage()
{
    // Two 300-row panels are small on their own, but together they are a page:
    // a speck is only what sits below half of the threshold, and these are not.
    const QVector<QSize> pages { QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 400, 500 }, { 800, 900 }, { 1900, 2000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.size(), 2);
    QCOMPARE(slices.at(1).bands.size(), 1);
}

void WebtoonSlicerTest::drawingSmallerThanBothNeighboursFolds()
{
    // A 520-row text box between a 1473-row drawing and a 1964-row one: it is
    // taller than the smallest drawing (400 rows), but both neighbours are more
    // than two and a half times its height, so it is a beat inside them and not a
    // page turn. This is the shape of a real page, where a sparkle text effect
    // stood alone between the face above it and the drawing below it.
    const QVector<QSize> pages { QSize(800, 4600) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1573, 1646 }, { 2166, 2382 }, { 4346, 4600 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4600, 120) };
    // The folded page is taller than the page aspect allows; that rule is off
    // here, so the test pins the fold.
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 2);
    // The text box joins the nearer blank, which is the drawing above it.
    QCOMPARE(slices.first().bands.size(), 2);
    QCOMPARE(slices.at(1).bands.size(), 1);
}

void WebtoonSlicerTest::drawingAmongEqualNeighboursStays()
{
    // 600 rows between 520 and 700: the neighbours are not much taller, so the
    // page holds a real panel and keeps its page even though it is small. A book
    // whose pages are all small panels is left exactly as it is.
    const QVector<QSize> pages { QSize(800, 2200) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 620, 700 }, { 1300, 1380 }, { 2080, 2200 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2200, 120) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 3);
    for (const BandedSlice &slice : slices) {
        QCOMPARE(slice.bands.size(), 1);
    }
}

void WebtoonSlicerTest::smallestDrawingOffKeepsSmallDrawings()
{
    // The neighbour rule belongs to "smallest drawing": 0 turns it off as well,
    // which is how the reader asks for every drawing to keep its page.
    const QVector<QSize> pages { QSize(800, 4600) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1573, 1646 }, { 2166, 2382 }, { 4346, 4600 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4600, 120) };
    SliceSettings settings;
    settings.minPanelAspect = 0.0;

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 3);
}

void WebtoonSlicerTest::dialogueFrameAtTheSmallestFoldsIntoThePicture()
{
    // 400 rows is exactly the smallest drawing on an 800 pixel page, so the size
    // rule alone keeps it. A speech balloon is a flat fill of paper and ink (the
    // quiet profile is 0 on its rows, the neutral share 95) while a drawing is
    // textured (120), so it is a dialogue frame: it folds into a picture even at
    // the threshold. Both blanks are 40 rows, so the smaller picture (620 rows
    // against 800) takes it, which is the one below.
    const QVector<QSize> pages { QSize(800, 2700) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 900, 940 }, { 1340, 1380 }, { 2000, 2700 } } };
    QVector<quint8> quiet = flatQuiet(2700, 120);
    QVector<quint8> dominant = flatDominant(2700, 30);
    QVector<quint8> neutral = flatDominant(2700, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 80, 940, 1340);

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.size(), 1);
    QCOMPARE(slices.at(1).bands.size(), 2);
}

void WebtoonSlicerTest::twoToneDialogueFrameFoldsIntoThePicture()
{
    // The burst of a webtoon: a white balloon inside black speed lines. No single
    // colour covers it (50 percent), so the fill test alone does not see it, but
    // the two largest colours together cover 90 percent, which is what a burst
    // is. It sits exactly at the smallest drawing, so the size rule keeps it and
    // the frame rule folds it into the smaller picture below.
    const QVector<QSize> pages { QSize(800, 2700) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 900, 940 }, { 1340, 1380 }, { 2000, 2700 } } };
    QVector<quint8> quiet = flatQuiet(2700, 120);
    QVector<quint8> dominant = flatDominant(2700, 30);
    QVector<quint8> pair = flatDominant(2700, 40);
    QVector<quint8> neutral = flatDominant(2700, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 50, 940, 1340);
    for (int band = 940 / kQuietBandRows; band <= (1340 - 1) / kQuietBandRows; ++band) {
        pair[band] = 90;
    }

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, { pair }, { neutral });
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.at(1).bands.size(), 2);
}

void WebtoonSlicerTest::burstDialogueFrameIsReadByPaperAndInk()
{
    // The burst of a webtoon drawn over a white balloon: the black speed lines
    // and the paper are the whole frame, but no single colour covers it (30) and
    // the two largest colours do not reach the pair threshold either (55). Paper
    // and ink together cover 95, which is the third profile. It sits exactly at
    // the smallest drawing, so only that profile can fold it into the picture.
    const QVector<QSize> pages { QSize(800, 2700) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 900, 940 }, { 1340, 1380 }, { 2000, 2700 } } };
    QVector<quint8> quiet = flatQuiet(2700, 120);
    QVector<quint8> dominant = flatDominant(2700, 30);
    QVector<quint8> pair = flatDominant(2700, 45);
    QVector<quint8> neutral = flatDominant(2700, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 30, 940, 1340);
    for (int band = 940 / kQuietBandRows; band <= (1340 - 1) / kQuietBandRows; ++band) {
        pair[band] = 55;
    }

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, { pair }, { neutral });
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.at(1).bands.size(), 2);
}

void WebtoonSlicerTest::largeDialogueFrameBetweenPicturesFolds()
{
    // 600 rows of speech between a 900 and an 880 row picture: above the smallest
    // drawing, so only "a dialogue frame folds into the picture beside it" takes
    // it.
    const QVector<QSize> pages { QSize(800, 4200) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1000, 1040 }, { 1640, 1680 }, { 2560, 2600 }, { 3520, 4200 } } };
    QVector<quint8> quiet = flatQuiet(4200, 120);
    QVector<quint8> dominant = flatDominant(4200, 30);
    QVector<quint8> neutral = flatDominant(4200, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 80, 1040, 1640);

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 3);
}

void WebtoonSlicerTest::aDialogueFrameJoinsItsPictureEvenPastThePageLimit()
{
    // The same frame, on a book whose aspect limit is 1600 rows: the frame is still
    // text, and a page of text alone is what the reader complained about, so it
    // joins the picture beside it. The page that now carries both is not divided
    // again: the frame is the picture's, and the join is not a boundary.
    const QVector<QSize> pages { QSize(800, 4200) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1000, 1040 }, { 1640, 1680 }, { 2560, 2600 }, { 3520, 4200 } } };
    QVector<quint8> quiet = flatQuiet(4200, 120);
    QVector<quint8> dominant = flatDominant(4200, 30);
    QVector<quint8> neutral = flatDominant(4200, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 80, 1040, 1640);
    SliceSettings settings;

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), settings,
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QVERIFY(slices.size() >= 2);
    for (const BandedSlice &slice : std::as_const(slices)) {
        int frameRows = 0;
        int otherRows = 0;
        for (const Slice &band : slice.bands) {
            const int from = qMax(band.top, 1040);
            const int to = qMin(band.bottom, 1640);
            const int overlap = qMax(0, to - from);
            frameRows += overlap;
            otherRows += band.height() - overlap;
        }
        // A page with the frame on it carries a drawing as well.
        if (frameRows > 0) {
            QVERIFY(otherRows > 0);
        }
    }
}

void WebtoonSlicerTest::aTexturedFrameIsADrawing()
{
    // The same 600 rows, mostly paper and ink, but with texture in them: that is
    // a drawing of a flat, bright scene, not speech. It keeps its page.
    const QVector<QSize> pages { QSize(800, 4200) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1000, 1040 }, { 1640, 1680 }, { 2560, 2600 }, { 3520, 4200 } } };
    QVector<quint8> quiet = flatQuiet(4200, 120);
    QVector<quint8> dominant = flatDominant(4200, 30);
    QVector<quint8> neutral = flatDominant(4200, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 80, 1040, 1640);
    for (int band = 1040 / kQuietBandRows; band <= (1640 - 1) / kQuietBandRows; ++band) {
        quiet[band] = 60;
    }

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 4);
}

void WebtoonSlicerTest::aFlatColouredFillIsADrawing()
{
    // Flat, but not paper and ink: a coloured fill of the artwork. Speech is paper
    // and ink, so this keeps its page.
    const QVector<QSize> pages { QSize(800, 4200) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1000, 1040 }, { 1640, 1680 }, { 2560, 2600 }, { 3520, 4200 } } };
    QVector<quint8> quiet = flatQuiet(4200, 120);
    QVector<quint8> dominant = flatDominant(4200, 30);
    QVector<quint8> neutral = flatDominant(4200, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 80, 1040, 1640);
    for (int band = 1040 / kQuietBandRows; band <= (1640 - 1) / kQuietBandRows; ++band) {
        neutral[band] = 20;
    }

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 4);
}

void WebtoonSlicerTest::aRunOfFramesKeepsItsPages()
{
    // A title page: three blocks of speech and nothing else. Gluing them together
    // would give the reader one long page of text, so each keeps its page.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 900, 1000 }, { 1900, 2000 }, { 2900, 3000 } } };
    QVector<quint8> quiet = flatQuiet(3000, 120);
    QVector<quint8> dominant = flatDominant(3000, 30);
    QVector<quint8> neutral = flatDominant(3000, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 90, 100, 900);
    paintDialogueFrame(&quiet, &dominant, &neutral, 90, 1000, 1900);
    paintDialogueFrame(&quiet, &dominant, &neutral, 90, 2000, 2900);

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 3);
}

void WebtoonSlicerTest::dialogueRegionSeparatesAVeryTallBlock()
{
    // One drawing 4800 rows tall, three times the width of the page, with a
    // caption bar of 160 rows at 2400: the bar touches the drawing above and
    // below it, so no empty band is measured, but a page that long is cut at the
    // bar. Below the bar (2240 rows) is the smaller picture, so the bar stays on
    // the lower page. The margin the frame wants is a drawing above the bar, so
    // the cut falls on the bar's own outline: the balloon is whole on the page
    // below and no row of the artwork is cut.
    const QVector<QSize> pages { QSize(800, 4800) };
    const QVector<QVector<Gap>> gaps { QVector<Gap>() };
    QVector<quint8> quiet = flatQuiet(4800, 120);
    QVector<quint8> dominant = flatDominant(4800, 30);
    QVector<quint8> pair = flatDominant(4800, 35);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(4800, 0);
    artwork[0].fill = flatDominant(4800, 120);
    for (int band = 2400 / kQuietBandRows; band < 2560 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        dominant[band] = 95;
        pair[band] = 85;
        artwork[0].fill[band] = 230;
    }
    TextRegion caption { 2450, 2510 };
    caption.frameTop = 2400;
    caption.frameBottom = 2560;
    artwork[0].balloons = { caption };

    const auto slices = profileRun(pages, gaps, { quiet }, { dominant }, { pair }, { flatDominant(4800, 10) }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.first().bottom, 2400);
    QCOMPARE(slices.at(1).bands.first().top, 2400);
}

void WebtoonSlicerTest::dialogueRegionStaysWithTheSmallerPicture()
{
    // The same bar near the top: 1200 rows above it and 3480 below, so the bar
    // stays on the upper page and the cut is right below it. The distance is not
    // consulted; only the height of the two pictures decides.
    const QVector<QSize> pages { QSize(800, 5000) };
    const QVector<QVector<Gap>> gaps { QVector<Gap>() };
    QVector<quint8> quiet = flatQuiet(5000, 120);
    QVector<quint8> dominant = flatDominant(5000, 30);
    QVector<quint8> pair = flatDominant(5000, 35);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(5000, 0);
    artwork[0].fill = flatDominant(5000, 120);
    for (int band = 1200 / kQuietBandRows; band < 1360 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        dominant[band] = 95;
        pair[band] = 85;
        artwork[0].fill[band] = 230;
    }
    TextRegion caption { 1250, 1310 };
    caption.frameTop = 1200;
    caption.frameBottom = 1360;
    artwork[0].balloons = { caption };
    // The aspect rule would cut this page too; the dialogue region is what is
    // under test.
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices = profileRun(pages, gaps, { quiet }, { dominant }, { pair }, { flatDominant(5000, 10) },
                                   artwork, settings);
    QCOMPARE(slices.size(), 2);
    // The bar stays above the cut, on the page with the smaller picture. The
    // row below the words is the balloon's own white: a frame edge is not a page
    // edge (G17, decisions/0027), so the blade sits inside the fill instead.
    QVERIFY(slices.first().bands.first().bottom > 1310);
    QVERIFY(slices.first().bands.first().bottom < 1360);
    QCOMPARE(slices.at(1).bands.first().top, slices.first().bands.first().bottom);
}

void WebtoonSlicerTest::dialogueRegionTieKeepsItOnTheLowerPage()
{
    // 2320 rows above the bar and 2320 below: the tie keeps the bar on the lower
    // page, so the cut is above it, on its outline.
    const QVector<QSize> pages { QSize(800, 4800) };
    const QVector<QVector<Gap>> gaps { QVector<Gap>() };
    QVector<quint8> quiet = flatQuiet(4800, 120);
    QVector<quint8> dominant = flatDominant(4800, 30);
    QVector<quint8> pair = flatDominant(4800, 35);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(4800, 0);
    artwork[0].fill = flatDominant(4800, 120);
    for (int band = 2320 / kQuietBandRows; band < 2480 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        dominant[band] = 95;
        pair[band] = 85;
        artwork[0].fill[band] = 230;
    }
    TextRegion caption { 2370, 2430 };
    caption.frameTop = 2320;
    caption.frameBottom = 2480;
    artwork[0].balloons = { caption };

    const auto slices = profileRun(pages, gaps, { quiet }, { dominant }, { pair }, { flatDominant(4800, 10) }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.first().bottom, 2320);
    QCOMPARE(slices.at(1).bands.first().top, 2320);
}

void WebtoonSlicerTest::shortDialogueRegionDoesNotSeparate()
{
    // 32 rows is a line of dialogue, not a frame that separates two pictures.
    const QVector<QSize> pages { QSize(800, 4800) };
    const QVector<QVector<Gap>> gaps { QVector<Gap>() };
    const QVector<QVector<quint8>> quiet { flatQuiet(4800, 120) };
    QVector<quint8> dominant = flatDominant(4800, 30);
    QVector<quint8> pair = flatDominant(4800, 35);
    for (int band = 2400 / kQuietBandRows; band < 2432 / kQuietBandRows; ++band) {
        dominant[band] = 80;
        pair[band] = 85;
    }
    const QVector<QVector<quint8>> shares { dominant };
    const QVector<QVector<quint8>> pairs { pair };
    // The aspect rule would cut this page too; the short dialogue region is what
    // is under test.
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices =
            measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings, shares, pairs);
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::dialogueRegionIsIgnoredInAnOrdinaryPage()
{
    // A page less than twice as tall as it is wide is left alone, however flat
    // its middle is: only a page several screens long gets a separator.
    const QVector<QSize> pages { QSize(800, 1200) };
    const QVector<QVector<Gap>> gaps { QVector<Gap>() };
    const QVector<QVector<quint8>> quiet { flatQuiet(1200, 120) };
    QVector<quint8> dominant = flatDominant(1200, 30);
    QVector<quint8> pair = flatDominant(1200, 35);
    for (int band = 400 / kQuietBandRows; band < 560 / kQuietBandRows; ++band) {
        dominant[band] = 80;
        pair[band] = 85;
    }
    const QVector<QVector<quint8>> shares { dominant };
    const QVector<QVector<quint8>> pairs { pair };

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), SliceSettings(), shares,
                                    pairs);
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::blankSeamKeepsThePagesApart()
{
    // The drawing ends before the seam and the next file starts a new one: the
    // padding is not a join. The two pages stay apart and each padding is
    // compressed on its own page.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 1800, 2000 } }, { { 0, 200 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120), flatQuiet(2000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet, { 2 }, QVector<QPoint>(), SliceSettings());
    QCOMPARE(slices.size(), 2);
    for (const BandedSlice &slice : slices) {
        QCOMPARE(slice.bands.size(), 1);
    }
}

void WebtoonSlicerTest::backgroundOnlyRunKeepsEveryFilePage()
{
    // A run of rows that carries nothing but background must not collapse into
    // one page: each file page stays a page of its own.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 1500) };
    const QVector<QVector<Gap>> gaps { { { 0, 2000 } }, { { 0, 1500 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 0), flatQuiet(1500, 0) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.at(0).bands.size(), 1);
    QCOMPARE(slices.at(1).bands.size(), 1);
    QCOMPARE(slices.at(0).bands.first().height(), 2000);
    QCOMPARE(slices.at(1).bands.first().height(), 1500);
}

void WebtoonSlicerTest::forcedSplitBecomesAPageBoundary()
{
    // The reader marked the middle of a very tall drawing: it is cut there, and
    // only there.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { QVector<Gap>() };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), { QPoint(0, 1500) });
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.first().bottom, 1500);
    QCOMPARE(slices.at(1).bands.first().top, 1500);
    // The whole page is still covered.
    QCOMPARE(slices.first().height() + slices.at(1).height(), 3000);
}

void WebtoonSlicerTest::longBlankStretchIsDropped()
{
    // A 2000 pixel blank or black stretch between two drawings is not shown as a
    // page of its own: only a small margin around each drawing is kept.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 1000, 3000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 150) };

    const auto slices = measuredRun(pages, gaps, quiet);
    QCOMPARE(slices.size(), 2);
    // The drawing is not cut: the page ends a margin (5 stored pixels by
    // default) after it, and the next one starts a margin before the following
    // drawing.
    QVERIFY(slices.at(0).bands.first().bottom >= 1000);
    QVERIFY(slices.at(0).bands.first().bottom <= 1000 + 5);
    QVERIFY(slices.at(1).bands.first().top <= 3000);
    QVERIFY(slices.at(1).bands.first().top >= 3000 - 5);
}

void WebtoonSlicerTest::compactGapsShortenThePage()
{
    // With the blank bands compressed, the rows of the band are dropped from the
    // page instead of being shown as paper: only a margin of it stays.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 120) };

    SliceSettings compact;
    compact.gapMode = GapMode::Compress;
    compact.maxPageAspect = 0;
    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), compact);
    QCOMPARE(slices.size(), 1);
    QVERIFY(slices.first().bands.first().top >= 100 - 5);
    QVERIFY(slices.first().bands.first().top <= 100);
}

void WebtoonSlicerTest::keptGapsStayOnThePageAbove()
{
    // The other mode: the band stays on the page. It stays on the page above as a
    // whole, and the page below starts at the next drawing: a page that ends on
    // half a white band and a page that starts with the other half is not a turn a
    // reader can follow.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 1000, 3000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 150) };

    SliceSettings keep;
    keep.gapMode = GapMode::Keep;
    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), keep);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.first().bottom, 3000);
    QCOMPARE(slices.at(1).bands.first().top, 3000);
    QCOMPARE(slices.first().height() + slices.at(1).height(), 4000);
}

void WebtoonSlicerTest::uncompressibleGapStaysOnThePageAbove()
{
    // An exception colour: the band is not dropped even with compression on, but
    // it still ends the drawing. It stays on the page above as a whole, so nothing
    // is lost and no page starts with half a blank. A band that is merely too short
    // on its own page is compressed when it becomes long enough across a seam; the
    // colour the reader excluded is kept.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 1000, 3000, false, true } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 150) };

    SliceSettings compact;
    compact.gapMode = GapMode::Compress;
    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), compact);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.first().bottom, 3000);
    QCOMPARE(slices.at(1).bands.first().top, 3000);
    QCOMPARE(slices.first().height() + slices.at(1).height(), 4000);
}

void WebtoonSlicerTest::seamPaddingIsCompressedAcrossTheJoin()
{
    // Two joined file pages, each ending or starting with 300 rows of black
    // padding. On its own page a band of 300 rows is below the floor of an 8000
    // row page (400), so neither half would be compressed; the seam is blank on
    // both sides, so the two halves are one 600 row break, and the compressed
    // view drops it instead of showing half of it on the page.
    const QVector<QSize> pages { QSize(800, 8000), QSize(800, 8000) };
    const QVector<QVector<Gap>> gaps { { { 7700, 8000, false } }, { { 0, 300, false } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(8000, 120), flatQuiet(8000, 120) };
    // The joined page is far taller than the page aspect allows; that rule is
    // off here, the question is the break at the seam.
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices = measuredRun(pages, gaps, quiet, { 1 }, QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(slices.first().bands.size(), 2);
    // A margin of blank stays around each drawing, the rest of the break is gone.
    QCOMPARE(slices.first().bands.first().bottom, 7700 + 5);
    QCOMPARE(slices.first().bands.at(1).top, 300 - 5);
}

void WebtoonSlicerTest::fixedMarginKeepsTheRowsItSays()
{
    // The default margin is a fixed number of stored pixels, not a share of the
    // page: a webtoon is drawn edge to edge, so a hairline of paper is what the
    // reader wants around a drawing.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 1000, 3000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 150) };

    SliceSettings settings;
    settings.gapMarginPixels = 9;
    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.at(0).bands.first().bottom, 1000 + 9);
    QCOMPARE(slices.at(1).bands.first().top, 3000 - 9);
}

void WebtoonSlicerTest::percentMarginFollowsThePageWidth()
{
    // The other unit: a share of the page width, the rule the margin had before
    // it became a setting. A 800 pixel page aims at 1.4 times its width, so 2
    // percent is 22 rows, and a page of twice the width keeps twice as much.
    const QVector<QSize> pages { QSize(800, 4000) };
    const QVector<QVector<Gap>> gaps { { { 1000, 3000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(4000, 150) };

    SliceSettings settings;
    settings.gapMarginMode = GapMarginMode::Percent;
    settings.gapMarginPercent = 2.0;
    const auto slices = measuredRun(pages, gaps, quiet, QVector<int>(), QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.at(0).bands.first().bottom, 1000 + 22);
    QCOMPARE(slices.at(1).bands.first().top, 3000 - 22);
}

void WebtoonSlicerTest::tallPageIsCutAtAnEmptyBand()
{
    // Two joined file pages, each a 2900-row drawing with padding at the seam.
    // The joined page is 7.5 times its width, so the page aspect cuts it at the
    // padding: both sides carry a picture, which is what allows the cut.
    const QVector<QSize> pages { QSize(800, 3000), QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 2900, 3000 } }, { { 0, 100 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120), flatQuiet(3000, 120) };

    const auto slices = measuredRun(pages, gaps, quiet, { 1 });
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.at(0).bands.size(), 1);
    QCOMPARE(slices.at(1).bands.size(), 1);
    // The cut keeps the margin on both sides of the band it lands in.
    QCOMPARE(slices.at(0).bands.first().bottom, 2900 + 5);
    QCOMPARE(slices.at(1).bands.first().top, 100 - 5);

    // With the rule off the same page is one page.
    SliceSettings whole;
    whole.maxPageAspect = 0;
    QCOMPARE(measuredRun(pages, gaps, quiet, { 1 }, QVector<QPoint>(), whole).size(), 1);

    // A side that was measured as dialogue and carries no picture is not a page of
    // its own: the aspect rule cuts only between two pictures, so the page stays
    // whole rather than leaving a page of balloons below it.
    const QVector<quint8> picture = flatDominant(3000, 30);
    const QVector<quint8> dialogue = flatDominant(3000, 80);
    const QVector<QVector<quint8>> shares { picture, dialogue };
    const auto withDialogueEdge = measuredRun(pages, gaps, quiet, { 1 }, QVector<QPoint>(), SliceSettings(), shares);
    QCOMPARE(withDialogueEdge.size(), 1);
}

void WebtoonSlicerTest::aJoinedSeamIsNotACut()
{
    // Two file pages the seam said continue, so the page rule made one page of
    // 2240 rows with no blank anywhere: 2.8 times its width and nothing to cut
    // at. The seam is a joined drawing now, and restoring it would cut through
    // that drawing, so the page stays as tall as it is (it is under the self-check
    // the reader uses when it gives no page limit).
    const QVector<QSize> pages { QSize(800, 1120), QSize(800, 1120) };
    const QVector<QVector<quint8>> quiet { flatQuiet(1120, 150), flatQuiet(1120, 150) };

    SliceSettings settings;
    const auto slices = measuredRun(pages, QVector<QVector<Gap>>(), quiet, { 1 }, QVector<QPoint>(), settings);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(slices.first().bands.size(), 2);
    QCOMPARE(slices.first().height(), 2240);

    // The rule that made the page is still the start of the run: nothing inside
    // the joined drawing ends it.
    QVector<SliceOrigin> named;
    const auto withOrigins = sliceRun(pages, QVector<QVector<Gap>>(), quiet, QVector<QVector<quint8>>(),
                                      QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), { 1 },
                                      QVector<QPoint>(), 0, 1, settings, &named);
    QCOMPARE(withOrigins.size(), 1);
    QCOMPARE(named.size(), 1);
    QCOMPARE(named.first().rule, CutRule::Start);
}

void WebtoonSlicerTest::aGutterWithABalloonIsStillAPageBreak()
{
    // One page 5000 rows tall with no empty band and no thin blank: the three
    // gutters the eye sees each contain a balloon. The paper profile still finds
    // them, because paper alone is measured, and the text of the balloon is the
    // one part of the gutter that is not paper. The cut lands on the paper beside
    // the text, never on it.
    const QVector<QSize> pages { QSize(800, 5000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(5000, 150) };

    PageArtwork artwork;
    artwork.paper = flatPaper(5000, 0);
    // Bands 118..137 are the gutter; bands 125..128 hold the text of the balloon.
    for (int band = 118; band <= 137; ++band) {
        artwork.paper[band] = 99;
    }
    const int textTop = 125 * kQuietBandRows;
    const int textBottom = 129 * kQuietBandRows;
    for (int band = 125; band <= 128; ++band) {
        artwork.paper[band] = 0;
    }
    artwork.balloons = { TextRegion { textTop, textBottom } };

    SliceSettings settings;
    QVector<SliceOrigin> origins;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings, &origins);

    QCOMPARE(slices.size(), 2);
    QCOMPARE(origins.size(), 2);
    QCOMPARE(origins.at(1).rule, CutRule::Gutter);
    const int cutRow = slices.first().bands.first().bottom;
    // The cut is in the gutter and not on the text.
    QVERIFY(cutRow >= 118 * kQuietBandRows);
    QVERIFY(cutRow <= 137 * kQuietBandRows + kQuietBandRows);
    QVERIFY(cutRow <= textTop || cutRow >= textBottom);
}

void WebtoonSlicerTest::aPaperGutterNeedsAPictureOnBothSides()
{
    // The same paper gutter, but everything below it is bare paper: cutting there
    // would give the blank a page of its own, so the page stays whole.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 150) };

    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 0);
    for (int band = 162; band <= 181; ++band) {
        artwork.paper[band] = 99;
    }

    SliceSettings settings;
    QVector<SliceOrigin> origins;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings, &origins);
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::aFlatDarkFillIsNotAGutter()
{
    // A page dark enough that almost none of it is paper (a black dress, a night
    // scene): the paper profile is low everywhere, so no band qualifies and there
    // is no gutter to cut at. The page is left long instead of being cut through
    // the drawing, and the export says there was no boundary.
    const QVector<QSize> pages { QSize(800, 5000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(5000, 150) };

    PageArtwork artwork;
    artwork.paper = flatPaper(5000, 2);

    SliceSettings settings;
    QVector<SliceOrigin> origins;
    QVector<RejectedCut> rejections;
    const auto slices =
            artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings, &origins, &rejections);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(rejections.size(), 1);
    QCOMPARE(rejections.first().reason, CutReject::NoGap);
}

void WebtoonSlicerTest::aStrongGutterIsANormalPageBreak()
{
    // A page 2000 rows tall, well under the 2.0x limit, holding two pictures with
    // three bands of paper between them (48 rows). The reader sees two panels and
    // wants them apart, so the gutter ends the page even though the page fits: a
    // short page is allowed, the cut never crosses the drawings.
    const QVector<QSize> pages { QSize(800, 2000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120) };

    PageArtwork artwork;
    artwork.paper = flatPaper(2000, 0);
    artwork.dominant = flatDominant(2000, 30);
    for (int band = 50; band <= 52; ++band) {
        artwork.paper[band] = 99;
    }

    SliceSettings settings;
    QVector<SliceOrigin> origins;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings, &origins);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(origins.size(), 2);
    QCOMPARE(origins.at(1).rule, CutRule::Gutter);
    const int cutRow = slices.first().bands.first().bottom;
    QVERIFY(cutRow >= 50 * kQuietBandRows);
    QVERIFY(cutRow <= 53 * kQuietBandRows);
}

void WebtoonSlicerTest::aLightFillIsAPaperGutter()
{
    // The same three bands, but they are not the paper of the page: they are one
    // light neutral fill of their own, the off-white an export leaves between two
    // panels. A band that is 95 percent one light tone is as blank as the margin.
    const QVector<QSize> pages { QSize(800, 2000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120) };

    PageArtwork artwork;
    artwork.paper = flatPaper(2000, 0);
    artwork.dominant = flatDominant(2000, 30);
    artwork.fill = flatPaper(2000, 0);
    for (int band = 50; band <= 52; ++band) {
        artwork.dominant[band] = 95;
        artwork.fill[band] = 240;
    }

    SliceSettings settings;
    QVector<SliceOrigin> origins;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings, &origins);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(origins.at(1).rule, CutRule::Gutter);
}

void WebtoonSlicerTest::aBlackGutterIsACutPoint()
{
    // The same three bands on a page drawn on black paper: one dark neutral tone,
    // no paper at all. The gutter of a black background is as much a boundary as
    // the white one, so the page is cut there.
    const QVector<QSize> pages { QSize(800, 2000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120) };

    PageArtwork artwork;
    artwork.paper = flatPaper(2000, 2);
    artwork.dominant = flatDominant(2000, 30);
    artwork.fill = flatPaper(2000, 6);
    artwork.neutral = flatDominant(2000, 100);
    for (int band = 50; band <= 52; ++band) {
        artwork.dominant[band] = 96;
        artwork.fill[band] = 12;
    }

    SliceSettings settings;
    QVector<SliceOrigin> origins;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings, &origins);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(origins.at(1).rule, CutRule::Gutter);

    // A dark *coloured* band is not a gutter: the fill profile only stores a
    // neutral tone, and the neutral share is what says black paper from a dark
    // scene. The page stays whole.
    for (int band = 50; band <= 52; ++band) {
        artwork.fill[band] = 0;
        artwork.neutral[band] = 20;
    }
    const auto tinted = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings);
    QCOMPARE(tinted.size(), 1);
}

void WebtoonSlicerTest::aSolidBlackPageIsAPicture()
{
    // A page drawn on black paper: almost no paper profile and one dark neutral
    // tone everywhere. It is a scene, not the blank between two pictures, so it
    // keeps its own page instead of folding into a neighbour.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 900, 1000 }, { 1900, 2000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120) };

    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 2);
    artwork.dominant = flatDominant(3000, 99);
    artwork.fill = flatPaper(3000, 8);
    artwork.neutral = flatDominant(3000, 100);

    SliceSettings settings;
    const auto slices = artworkRun(pages, gaps, quiet, { artwork }, settings);
    QCOMPARE(slices.size(), 3);
    // The dark page is the middle one, whole.
    QVERIFY(slices.at(1).bands.first().top >= 950);
    QVERIFY(slices.at(1).bands.last().bottom <= 1950);
}

void WebtoonSlicerTest::aTwoBandRunIsNotAGutter()
{
    // Two bands (32 rows) of paper: too short to be the gutter between two
    // pictures. The margin of a balloon reads like this, and every cut costs a
    // page turn.
    const QVector<QSize> pages { QSize(800, 2000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120) };

    PageArtwork artwork;
    artwork.paper = flatPaper(2000, 0);
    artwork.dominant = flatDominant(2000, 30);
    for (int band = 50; band <= 51; ++band) {
        artwork.paper[band] = 99;
    }

    SliceSettings settings;
    QVector<SliceOrigin> origins;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings, &origins);
    QCOMPARE(slices.size(), 1);
}

// G16. The paper run the gutter rule picks can still carry a stroke the band
// profile smoothed away: the blade slides to the nearest ink-clear row instead
// of splitting it, and a run with no clear row is not a gutter at all.
void WebtoonSlicerTest::aGutterBladeSlidesOffAStroke()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    // Four bands of paper (64 rows, over the 48 a gutter needs), rows
    // 2000..2064: the block around it is one drawing, so the gutter rule runs.
    for (int band = 2000 / kQuietBandRows; band <= 2064 / kQuietBandRows - 1; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    const qreal scale = 4.0;
    QVector<quint8> ink = flatInk(4000, scale, 0);
    // A stroke across the middle of the run, rows 2028..2043: the old blade at
    // the middle of the run (2032) fell inside it.
    for (int row = 2028; row <= 2043; ++row) {
        ink[int(row / scale)] = 5;
    }

    const auto slices = inkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, { ink }, { scale },
                               SliceSettings());
    QCOMPARE(slices.size(), 2);
    // One analysis row of margin on each side of the stroke: the blade is off it.
    const int cut = slices.first().bands.last().bottom;
    QVERIFY(cut >= 2048 || cut <= 2023);

    // The whole run carries ink: no gutter to cut at, the page stays whole.
    const QVector<quint8> allInk = flatInk(4000, scale, 5);
    const auto whole = inkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, { allInk }, { scale },
                              SliceSettings());
    QCOMPARE(whole.size(), 1);
}

void WebtoonSlicerTest::aPageWithNoPictureFoldsIntoItsNeighbour()
{
    // A white page with two balloons between two drawings: its rows are paper
    // apart from the lines of its balloons, so it is not a picture. It joins the
    // nearer drawing instead of taking a page turn of its own.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 1200, 1300 }, { 1700, 1800 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120) };

    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 0);
    artwork.dominant = flatDominant(3000, 30);
    for (int band = 1300 / kQuietBandRows; band < 1700 / kQuietBandRows; ++band) {
        artwork.paper[band] = 100;
        artwork.dominant[band] = 100;
    }
    artwork.balloons = { TextRegion { 1350, 1650 } };

    SliceSettings settings;
    const auto slices = artworkRun(pages, gaps, quiet, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    // The page that took the blank one carries both of its neighbours' drawings;
    // which neighbour takes it depends on the blank between them.
    QVERIFY(slices.at(0).bands.size() == 2 || slices.at(1).bands.size() == 2);
}

void WebtoonSlicerTest::aTitlePageWithoutAPictureKeepsItsPage()
{
    // The first page of a run is the chapter's own: a title page carries its
    // caption and no drawing, and it stays.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { { 800, 900 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120) };

    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 0);
    artwork.dominant = flatDominant(3000, 30);
    for (int band = 0; band < 800 / kQuietBandRows; ++band) {
        artwork.paper[band] = 100;
        artwork.dominant[band] = 100;
    }
    artwork.balloons = { TextRegion { 200, 700 } };

    SliceSettings settings;
    const auto slices = artworkRun(pages, gaps, quiet, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    // The title page is the first page of the run and keeps its own page.
    QCOMPARE(slices.first().bands.first().top, 0);
    QVERIFY(slices.first().bands.last().bottom <= 900);
}

void WebtoonSlicerTest::theAuditCutsAtAThinBlank()
{
    // One page, no empty band and no file seam, but a run of rows that carries
    // almost no ink between two drawings: the white an export leaves when it is
    // too thin to have been measured as an empty band. Four bands (64 rows) of
    // paper, artwork on both sides. This is the old hard cut: the same evidence,
    // but it is now a hint the long-page audit verifies, not a rule that cuts.
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 150);
    QVector<quint8> neutral = flatDominant(3000, 10);
    paintThinBlank(&quiet, &neutral, 1500, 4);

    // With the aspect rule off there is no long page to audit, and nothing cuts.
    SliceSettings off;
    off.maxPageAspect = 0;
    const auto unwrapped = measuredRun(pages, QVector<QVector<Gap>>(), { quiet }, QVector<int>(), QVector<QPoint>(),
                                       off, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(unwrapped.size(), 1);

    const auto slices = measuredRun(pages, QVector<QVector<Gap>>(), { quiet }, QVector<int>(), QVector<QPoint>(),
                                    SliceSettings(), QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                                    { neutral });
    QCOMPARE(slices.size(), 2);
    const int cutRow = slices.at(0).bands.first().bottom;
    QVERIFY(cutRow >= 1500);
    QVERIFY(cutRow <= 1568 + kQuietBandRows);
}

void WebtoonSlicerTest::aLongCalmStretchIsNotAThinBlank()
{
    // The same blank, but long: 200 rows of calm is a stretch of flat artwork (a
    // white wall, a clear sky), not the seam between two pictures.
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 150);
    QVector<quint8> neutral = flatDominant(3000, 10);
    paintThinBlank(&quiet, &neutral, 1500, 12);
    SliceSettings cut;

    const auto slices = measuredRun(pages, QVector<QVector<Gap>>(), { quiet }, QVector<int>(), QVector<QPoint>(), cut,
                                    QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::aColouredBlankIsNotAThinBlank()
{
    // Short and calm, but coloured: a band of sky, not the paper of an export.
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 150);
    QVector<quint8> neutral = flatDominant(3000, 10);
    paintThinBlank(&quiet, &neutral, 1500, 4);
    for (int band = 1500 / kQuietBandRows; band < 1568 / kQuietBandRows; ++band) {
        neutral[band] = 20;
    }
    SliceSettings cut;

    const auto slices = measuredRun(pages, QVector<QVector<Gap>>(), { quiet }, QVector<int>(), QVector<QPoint>(), cut,
                                    QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::aCalmDrawingIsNotATexturedSide()
{
    // Short and calm, paper, but the rows on both sides are calm too: the calmest
    // part of one drawing, not the seam between two.
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 10);
    QVector<quint8> neutral = flatDominant(3000, 10);
    paintThinBlank(&quiet, &neutral, 1500, 4);
    SliceSettings cut;

    const auto slices = measuredRun(pages, QVector<QVector<Gap>>(), { quiet }, QVector<int>(), QVector<QPoint>(), cut,
                                    QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::theAuditNeedsAPictureOnBothSides()
{
    // The same thin blank, but everything below it is one flat fill: cutting
    // there would give that fill a page of its own, so the page stays whole.
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 150);
    QVector<quint8> neutral = flatDominant(3000, 10);
    paintThinBlank(&quiet, &neutral, 1500, 4);
    QVector<quint8> dominant = flatDominant(3000, 30);
    for (int band = 1568 / kQuietBandRows; band < dominant.size(); ++band) {
        dominant[band] = 90;
    }

    const auto slices = measuredRun(pages, QVector<QVector<Gap>>(), { quiet }, QVector<int>(), QVector<QPoint>(),
                                    SliceSettings(), { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 1);
}

void WebtoonSlicerTest::theAuditFindsADriftingPaperGutter()
{
    // A page taller than the limit with no measured gap at all: the only band is
    // one the reader's drift setting (2) calls a gradient, so it arrives as an
    // audit gap. The audit ends the page there instead of leaving three screens.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120) };
    const QVector<QVector<Gap>> audit { { Gap { 1200, 1300, false, false, false } } };
    SliceSettings settings;
    settings.maxPageAspect = 1.0;

    QVector<SliceOrigin> origins;
    const auto slices = sliceRun(pages, QVector<QVector<Gap>>(), quiet, QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), QVector<int>(),
                                 QVector<QPoint>(), 0, 0, settings, &origins, nullptr, QVector<PageArtwork>(), audit);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(origins.at(1).rule, CutRule::GapAudit);
    const int cutRow = slices.first().bands.first().bottom;
    QVERIFY(cutRow > 1100);
    QVERIFY(cutRow <= 1300);
}

void WebtoonSlicerTest::theAuditRejectsAColouredGradient()
{
    // The same drifting band, read by the audit itself: paper is accepted, a
    // coloured sky is not, however calm it is.
    const auto band = [](int red, int green, int blue, int neutral) {
        EmptyBand measured;
        measured.top = 1200;
        measured.bottom = 1300;
        measured.red = quint8(red);
        measured.green = quint8(green);
        measured.blue = quint8(blue);
        measured.drift = 9;
        measured.uniform = 100;
        measured.neutral = quint8(neutral);
        return measured;
    };
    QVERIFY(longPageGapsOf({ band(200, 215, 240, 10) }, 3000, QVector<BackgroundColor>()).isEmpty());

    const QVector<Gap> gaps = longPageGapsOf({ band(238, 238, 238, 90) }, 3000, QVector<BackgroundColor>());
    QCOMPARE(gaps.size(), 1);
    QCOMPARE(gaps.first().top, 1200);
    QCOMPARE(gaps.first().bottom, 1300);
    // The audit may end a page in these rows, never drop them.
    QVERIFY(!gaps.first().compressible);
}

void WebtoonSlicerTest::originsNameTheRuleThatMadeEachPage()
{
    // Three drawings of one file page, so two boundaries: the first page of the
    // run has nothing above it, the other two start at an empty band. The export
    // reads this to say which rule cut a page the reader did not expect.
    const QVector<QSize> pages { QSize(800, 6000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 2100, 2500 }, { 4300, 4700 }, { 5900, 6000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(6000, 120) };

    QVector<SliceOrigin> origins;
    QVector<RejectedCut> rejections;
    const auto slices = sliceRun(pages, gaps, quiet, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), QVector<int>(), QVector<QPoint>(), 0, 0,
                                 SliceSettings(), &origins, &rejections);
    QCOMPARE(slices.size(), 3);
    QCOMPARE(origins.size(), slices.size());
    QCOMPARE(origins.at(0).rule, CutRule::Start);
    QCOMPARE(origins.at(1).rule, CutRule::Gap);
    QCOMPARE(origins.at(2).rule, CutRule::Gap);
    for (const SliceOrigin &origin : std::as_const(origins)) {
        QVERIFY(!origin.folded);
    }
}

void WebtoonSlicerTest::originsNameASeamAMarkAndThePageLimit()
{
    // A seam the drawings do not continue across, and a manual mark inside a
    // drawing: the pages after them are named by the rule that put them there.
    const QVector<QSize> pages { QSize(800, 2000), QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 900, 1100 } }, { { 900, 1100 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120), flatQuiet(2000, 120) };
    const QVector<QPoint> marks { { 0, 400 } };

    QVector<SliceOrigin> origins;
    const auto slices = sliceRun(pages, gaps, quiet, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), QVector<int> { 0 }, marks, 0, 1, SliceSettings(),
                                 &origins);
    QCOMPARE(origins.size(), slices.size());
    // The mark opens the second page; the seam the page after the drawing of the
    // first file, one boundary later (the blank between the drawings is a
    // boundary of its own).
    QCOMPARE(origins.at(0).rule, CutRule::Start);
    QCOMPARE(origins.at(1).rule, CutRule::Manual);
    QCOMPARE(origins.at(2).rule, CutRule::Gap);
    QCOMPARE(origins.at(3).rule, CutRule::Seam);
}

void WebtoonSlicerTest::originsMarkAFoldedDrawing()
{
    // A small drawing folds into the picture above it, so the page carries two
    // drawings. The export says so: without it a page that is taller than the
    // drawing it shows looks like a bug.
    const QVector<QSize> pages { QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 0, 100 }, { 1500, 1700 }, { 1860, 2000 } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120) };

    QVector<SliceOrigin> origins;
    const auto slices = sliceRun(pages, gaps, quiet, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), QVector<int>(), QVector<QPoint>(), 0, 0,
                                 SliceSettings(), &origins);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(origins.size(), 1);
    QCOMPARE(origins.first().rule, CutRule::Start);
    QVERIFY(origins.first().folded);
}

void WebtoonSlicerTest::rejectionsExplainAPageLeftTall()
{
    // One page with no empty band at all and no full-width step: nothing to cut at,
    // so the export has to say why the page is several screens long.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 150) };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    QVector<SliceOrigin> origins;
    QVector<RejectedCut> rejections;
    const auto slices = sliceRun(pages, QVector<QVector<Gap>>(), quiet, QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), QVector<int>(),
                                 QVector<QPoint>(), 0, 0, settings, &origins, &rejections);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(rejections.size(), 1);
    QCOMPARE(rejections.first().reason, CutReject::NoGap);
    QCOMPARE(rejections.first().wanted, 1600);

    // The same page with a thin blank near the top: the audit takes it, and the
    // piece that still has no boundary to cut at is the only thing left to
    // explain.
    const QVector<QSize> tall { QSize(800, 4000) };
    QVector<quint8> profile = flatQuiet(4000, 150);
    QVector<quint8> paper = flatDominant(4000, 10);
    paintThinBlank(&profile, &paper, 800, 4);
    QVector<RejectedCut> cutRejections;
    const auto cut = sliceRun(tall, QVector<QVector<Gap>>(), { profile }, QVector<QVector<quint8>>(),
                              QVector<QVector<quint8>>(), { paper }, QVector<int>(), QVector<QPoint>(), 0, 0, settings,
                              nullptr, &cutRejections);
    QCOMPARE(cut.size(), 2);
    QCOMPARE(cutRejections.size(), 1);
    QCOMPARE(cutRejections.first().reason, CutReject::NoGap);
}

void WebtoonSlicerTest::dialogueBlockBetweenPicturesFoldsAway()
{
    // The shape of the second screenshot: a picture, a column of balloons, then a
    // second picture, all far taller than a page. The page is cut at the two
    // blanks around the balloons, and the balloons then fold into the picture
    // beside them instead of taking a page turn, so the result is two pages of
    // picture and nothing else.
    const QVector<QSize> pages { QSize(800, 3900) };
    const QVector<QVector<Gap>> gaps { { { 1200, 1300 }, { 1900, 2000 }, { 3600, 3900 } } };
    QVector<quint8> quiet = flatQuiet(3900, 150);
    QVector<quint8> dominant = flatDominant(3900, 30);
    QVector<quint8> neutral = flatDominant(3900, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 85, 1300, 1900);

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 2);
    for (const BandedSlice &slice : slices) {
        for (const Slice &band : slice.bands) {
            QVERIFY(band.top < 1300 || band.top >= 1900);
        }
    }
}

void WebtoonSlicerTest::aCaptionPageAtThePageEdgeJoinsItsPicture()
{
    // The shape of the third screenshot: a picture, then a page of black and text
    // that ends the drawing. This used to be read on its own once the block was a
    // page's worth of text, which is exactly the page of one balloon the reader
    // complained about. A page with no picture in it does not exist: the text
    // joins the picture above it.
    const QVector<QSize> pages { QSize(800, 2000) };
    const QVector<QVector<Gap>> gaps { { { 900, 1000 } } };
    QVector<quint8> quiet = flatQuiet(2000, 150);
    QVector<quint8> dominant = flatDominant(2000, 30);
    QVector<quint8> neutral = flatDominant(2000, 10);
    paintDialogueFrame(&quiet, &dominant, &neutral, 100, 1000, 2000);

    const auto slices = measuredRun(pages, gaps, { quiet }, QVector<int>(), QVector<QPoint>(), SliceSettings(),
                                    { dominant }, QVector<QVector<quint8>>(), { neutral });
    QCOMPARE(slices.size(), 1);
    // The picture is still on the page: the text did not take it over.
    QVERIFY(slices.at(0).bands.first().top <= 5);
    QVERIFY(slices.at(0).bands.last().bottom >= 1995);
}

void WebtoonSlicerTest::tallPagesAreAWebtoon()
{
    QVector<PageShape> pages;
    for (int index = 0; index < 10; ++index) {
        pages.append(page(800, 3200));
    }
    QVERIFY(detect(pages).webtoon);
}

void WebtoonSlicerTest::shortPagesAreAPageManga()
{
    QVector<PageShape> pages;
    for (int index = 0; index < 10; ++index) {
        pages.append(page(1200, 1800));
    }
    QVERIFY(!detect(pages).webtoon);
}

void WebtoonSlicerTest::uncertainPagesNeedBothHalvesOfTheSeam()
{
    QVector<PageShape> pages;
    // Between the two thresholds: the aspect alone cannot decide.
    for (int index = 0; index < 10; ++index) {
        pages.append(page(800, 1600));
    }

    // No measured pair: the safe answer is a page manga.
    QVERIFY(!detect(pages).webtoon);

    // Two of three pairs continue: a webtoon.
    QVERIFY(detect(pages, { 1, 0, 1 }).webtoon);

    // Most pairs do not continue: a page manga.
    QVERIFY(!detect(pages, { 0, 1, 0 }).webtoon);
}

void WebtoonSlicerTest::aPartialSeamSampleDoesNotDecide()
{
    QVector<PageShape> pages;
    // Between the two thresholds: only the seam sample can decide.
    for (int index = 0; index < 10; ++index) {
        pages.append(page(800, 1600));
    }

    // Four pairs were asked for; two of them could not be read, so the sample is
    // two continuous seams beside two `Unknown`. That is not the evidence the
    // seam rule asks for, and the safe answer stands (H20).
    const Detection partial = detect(pages, { 1, 1, -1, -1 }, 4);
    QCOMPARE(partial.measuredPairs, 2);
    QCOMPARE(partial.pairsAsked, 4);
    QVERIFY(!partial.seamSampleConfirmed());
    QVERIFY(!partial.webtoon);

    // The same sample with all four pairs measured is a webtoon.
    const Detection confirmed = detect(pages, { 1, 1, 1, 0 }, 4);
    QVERIFY(confirmed.seamSampleConfirmed());
    QVERIFY(confirmed.webtoon);

    // A caller that does not say how many pairs it asked for keeps the old
    // reading of the list it passed.
    QVERIFY(detect(pages, { 1, 1, -1, -1 }).webtoon);
}

void WebtoonSlicerTest::blankBandsNeverCountAsASeam()
{
    QImage blank(200, 300, QImage::Format_RGB32);
    blank.fill(Qt::white);

    QVERIFY(!seamContinues(blank, blank));

    // Two blank pages in a book full of tall pages do not make it a webtoon.
    QVector<PageShape> pages;
    for (int index = 0; index < 10; ++index) {
        pages.append(page(800, 1600));
    }
    QVERIFY(!detect(pages, { 0, 0, 0 }).webtoon);
}

void WebtoonSlicerTest::blankSeamIsNotABreak()
{
    QImage blank(200, 300, QImage::Format_RGB32);
    blank.fill(Qt::white);
    const QImage art = pattern(200, 300, 0.3);

    // A blank side cannot be misaligned: for a reader that stitches pages it is
    // as good as a continuation, and the blank is where the cut will land.
    QCOMPARE(seamState(blank, art), Seam::Blank);
    QCOMPARE(seamState(art, blank), Seam::Blank);

    // It is not evidence of one picture split in two, though: a page manga has
    // blank margins on every page and must stay a page manga.
    QVector<PageShape> pages;
    for (int index = 0; index < 10; ++index) {
        pages.append(page(1000, 1800)); // 1.8: between the two thresholds
    }
    QVERIFY(!detect(pages, { 2, 2, 2 }).webtoon);
}

void WebtoonSlicerTest::splitBandsContinue()
{
    // One picture cut into two files: the bottom of the first continues into the
    // top of the second.
    const QImage wide = pattern(300, 600, 0.4);
    const QImage first = wide.copy(0, 0, 300, 300);
    const QImage second = wide.copy(0, 300, 300, 300);

    qreal difference = -1;
    QVERIFY(seamContinues(first, second, &difference));
    QVERIFY(difference >= 0);
}

void WebtoonSlicerTest::unrelatedBandsDoNotContinue()
{
    const QImage first = pattern(300, 300, 0.0);
    const QImage second = pattern(300, 300, 1.9);
    QVERIFY(!seamContinues(first, second));
}

// C11. One picture cut into two files, exported with a brightness shift: the rows
// differ by more than the strict threshold, but their shapes still line up like
// one drawing, so the seam continues.
void WebtoonSlicerTest::aBrightnessShiftAcrossASeamStillContinues()
{
    const QImage wide = pattern(300, 600, 0.4);
    const QImage first = wide.copy(0, 0, 300, 300);
    QImage second = wide.copy(0, 300, 300, 300);
    for (int y = 0; y < second.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(second.scanLine(y));
        for (int x = 0; x < second.width(); ++x) {
            const int level = qMax(0, qGray(line[x]) - 16);
            line[x] = qRgb(level, level, level);
        }
    }

    qreal difference = -1;
    QVERIFY(seamContinues(first, second, &difference));
    // The strict threshold alone would not join this pair: the rule is the one
    // that reads the shape when the brightness is off.
    QVERIFY(difference > 30.0);
}

// The other half of C11: a pair whose brightness matches but whose shape does
// not is not a continuation, however close the mean grey is.
void WebtoonSlicerTest::aScrambledSeamStaysApart()
{
    const QImage wide = pattern(300, 600, 0.4);
    const QImage first = wide.copy(0, 0, 300, 300);
    const QImage second = wide.copy(0, 300, 300, 300);
    // Mirror the columns inside 16-pixel blocks: every value stays near where it
    // was, so the rows still match in brightness, but the shape of the row is
    // scrambled.
    QImage scrambled(second.width(), second.height(), second.format());
    for (int y = 0; y < second.height(); ++y) {
        const QRgb *source = reinterpret_cast<const QRgb *>(second.constScanLine(y));
        QRgb *line = reinterpret_cast<QRgb *>(scrambled.scanLine(y));
        for (int x = 0; x < second.width(); ++x) {
            const int start = (x / 16) * 16;
            const int end = qMin(start + 16, second.width());
            line[x] = source[start + (end - 1 - x)];
        }
    }

    QVERIFY(!seamContinues(first, scrambled));
}

// The guard of C11: the brightness is within the correlated band and the row
// gradients agree, but one side of the band has almost no shape and its column
// profile is the inverse of the other. A correlation between them is noise, so
// the seam stays apart.
void WebtoonSlicerTest::aFlatSideIsNotAProfileMatch()
{
    const int width = 300;
    const int height = 300;
    QImage first(width, height, QImage::Format_RGB32);
    QImage second(width, height, QImage::Format_RGB32);
    const auto wave = [](int x, qreal sign) { return 128.0 + sign * 20.0 * std::sin(x * 0.09); };
    for (int y = 0; y < height; ++y) {
        QRgb *lineFirst = reinterpret_cast<QRgb *>(first.scanLine(y));
        QRgb *lineSecond = reinterpret_cast<QRgb *>(second.scanLine(y));
        for (int x = 0; x < width; ++x) {
            // The first page is flat paper with one structured row at the seam.
            int firstLevel = 128;
            if (y == height - 1) {
                firstLevel = int(wave(x, 1));
            }
            // The second is 32 levels brighter; its first row carries the same
            // shape as the row above the seam, the rest of its band the inverse.
            int secondLevel = 160;
            if (y == 0) {
                secondLevel = int(wave(x, 1)) + 32;
            } else if (y < 4) {
                secondLevel = int(wave(x, -1)) + 32;
            }
            lineFirst[x] = qRgb(firstLevel, firstLevel, firstLevel);
            lineSecond[x] = qRgb(secondLevel, secondLevel, secondLevel);
        }
    }

    qreal difference = -1;
    QVERIFY(!seamContinues(first, second, &difference));
    // Not the strict threshold that keeps it apart: the brightness is inside the
    // correlated band and only the inverted profile rejects it.
    QVERIFY(difference > 30.0);
    QVERIFY(difference <= 35.0);
}

void WebtoonSlicerTest::stateRoundTripsContentAndRotations()
{
    // The measurement and the rotation marks travel through the library
    // database and the file cache as blobs; both sides must agree on the bytes.
    State state;
    state.sizes = { QSize(800, 2000), QSize(800, 1500) };
    state.bands = { { { 10, 20, 250, 250, 249, 3 }, { 1900, 2000, 8, 8, 10, 21 } }, { } };
    state.quiet = { QVector<quint8> { 0, 4, 9 }, QVector<quint8> { 2, 7 } };
    state.dominant = { QVector<quint8> { 10, 80, 95 }, QVector<quint8> { 20, 30 } };
    state.dominantPair = { QVector<quint8> { 20, 90, 100 }, QVector<quint8> { 40, 55 } };
    state.contentMeasured = { true, false };
    state.rotations = { Webtoon::TransformMark { 0, 500, 1 }, Webtoon::TransformMark { 1, 1200, 7 } };
    state.forcedSplits = { QPoint(0, 900) };
    state.manualJoins = { QPoint(0, 300), QPoint(1, 700) };
    state.seamOverrides = { 1, -1, 0 };
    state.cutAnchors = { 2, 7 };

    State content;
    decodeContent(encodeContent(state), &content);
    QCOMPARE(content.bands.size(), 2);
    QCOMPARE(content.bands.at(0).size(), 2);
    QCOMPARE(content.bands.at(0).at(1).top, 1900);
    QCOMPARE(content.bands.at(0).at(1).red, quint8(8));
    QCOMPARE(content.bands.at(0).at(1).drift, 21);
    QCOMPARE(content.bands.at(0).at(0).drift, 3);
    QCOMPARE(content.quiet.at(0), state.quiet.at(0));
    QCOMPARE(content.dominant.at(0), state.dominant.at(0));
    QCOMPARE(content.dominantPair.at(0), state.dominantPair.at(0));
    QCOMPARE(content.dominantPair.at(1), state.dominantPair.at(1));
    QCOMPARE(content.contentMeasured, state.contentMeasured);
    QCOMPARE(content.manualJoins, state.manualJoins);
    QCOMPARE(content.seamOverrides, state.seamOverrides);
    QCOMPARE(content.cutAnchors, state.cutAnchors);

    // A blob written before the hand-made joins existed ends after the last page;
    // the measurement still reads, and the joins simply come out empty.
    QByteArray old = encodeContent(state);
    old.chop(int(4 + 4 + 8 * state.manualJoins.size() + 4 + state.seamOverrides.size() + 4 + 4 +
                 4 * state.cutAnchors.size()));
    State before;
    decodeContent(old, &before);
    QCOMPARE(before.bands.size(), 2);
    QCOMPARE(before.quiet.at(0), state.quiet.at(0));
    QVERIFY(before.manualJoins.isEmpty());
    QVERIFY(before.seamOverrides.isEmpty());
    QVERIFY(before.cutAnchors.isEmpty());

    const QVector<Webtoon::TransformMark> transforms = decodeTransforms(encodeTransforms(state.rotations));
    QCOMPARE(transforms.size(), 2);
    QCOMPARE(transforms.at(0).page, 0);
    QCOMPARE(transforms.at(0).row, 500);
    QCOMPARE(transforms.at(0).transform, quint8(1));
    QCOMPARE(transforms.at(1).transform, quint8(7));
    QCOMPARE(decodeForcedSplits(encodeForcedSplits(state.forcedSplits)), state.forcedSplits);
}

void WebtoonSlicerTest::aHandMadeCutDoesNotSurviveACuttingRuleChange()
{
    // A hand-made cut is a row of a file page. When the rules move, that row is
    // another drawing, so the mark is dropped rather than applied: a cut the
    // reader never made under the new rules is worse than no cut, because it
    // silently swallows a whole balloon stack.
    State state;
    state.forcedSplits = { QPoint(2, 900) };
    const QByteArray current = encodeForcedSplits(state.forcedSplits);
    QCOMPARE(decodeForcedSplits(current), state.forcedSplits);

    // The version follows the magic in the blob; a different one is another rule.
    QByteArray other = current;
    other[7] = char(quint8(other.at(7)) + 1);
    QVERIFY(decodeForcedSplits(other).isEmpty());

    // Before the version was stored, the blob was a bare count and its points.
    QVERIFY(decodeForcedSplits(encodeRotations(state.forcedSplits)).isEmpty());
}

namespace {

EmptyBand emptyBand(int top, int bottom, int red, int green, int blue, int drift = 0)
{
    EmptyBand result;
    result.top = top;
    result.bottom = bottom;
    result.red = quint8(red);
    result.green = quint8(green);
    result.blue = quint8(blue);
    result.drift = drift;
    return result;
}

BackgroundColor keepColour(int red, int green, int blue, int tolerance = 12)
{
    BackgroundColor result;
    result.red = red;
    result.green = green;
    result.blue = blue;
    result.tolerance = tolerance;
    return result;
}

// A band with the coarse brightness profile the measurement stores.
EmptyBand profiledBand(int top, int bottom, int drift, const QVector<int> &profile,
                       int red = 250, int green = 250, int blue = 250)
{
    EmptyBand result = emptyBand(top, bottom, red, green, blue, drift);
    result.profile.reserve(profile.size());
    for (const int value : profile) {
        result.profile.append(quint8(qBound(0, value, 255)));
    }
    return result;
}

} // namespace

void WebtoonSlicerTest::transformButtonsCompose()
{
    using Webtoon::PageTransform;
    // Upright, two horizontal flips cancel, and the clockwise and
    // counter-clockwise turns are inverses.
    QCOMPARE(Webtoon::composeTransform(0, PageTransform::FlipHorizontal), quint8(4));
    QCOMPARE(Webtoon::composeTransform(4, PageTransform::FlipHorizontal), quint8(0));
    QCOMPARE(Webtoon::composeTransform(0, PageTransform::RotateClockwise), quint8(1));
    QCOMPARE(Webtoon::composeTransform(1, PageTransform::RotateCounterClockwise), quint8(0));
    QCOMPARE(Webtoon::composeTransform(0, PageTransform::Rotate180), quint8(2));
    QCOMPARE(Webtoon::composeTransform(2, PageTransform::Rotate180), quint8(0));
    // A mirror reverses an existing turn: 90 clockwise then flipped horizontally
    // is the quarter turn the other way, mirrored.
    QCOMPARE(Webtoon::composeTransform(1, PageTransform::FlipHorizontal), quint8(7));
    // Vertical flip is a horizontal flip plus 180 degrees.
    QCOMPARE(Webtoon::composeTransform(4, PageTransform::FlipVertical), quint8(2));
    QCOMPARE(Webtoon::composeTransform(7, PageTransform::Reset), quint8(0));
}

void WebtoonSlicerTest::oldRotationBlobBecomesAQuarterTurn()
{
    // A blob written before the eight orientations only knew "turned 90 degrees
    // clockwise"; the column keeps its bytes, so those marks are read as state 1.
    const QVector<QPoint> old { QPoint(2, 345), QPoint(4, 10) };
    const QVector<Webtoon::TransformMark> transforms = decodeTransforms(encodeRotations(old));
    QCOMPARE(transforms.size(), 2);
    QCOMPARE(transforms.at(0).page, 2);
    QCOMPARE(transforms.at(0).row, 345);
    QCOMPARE(transforms.at(0).transform, quint8(1));
    QCOMPARE(transforms.at(1).page, 4);
    QCOMPARE(transforms.at(1).transform, quint8(1));
}

void WebtoonSlicerTest::emptyBandsFindTheGapsOfAPage()
{
    // Two tall empty bands: each one is a place where the page may end and whose
    // rows may be dropped. Nothing about the colour decides either.
    const QVector<EmptyBand> bands { emptyBand(0, 300, 250, 250, 249),
                                     emptyBand(500, 700, 250, 250, 249) };
    const QVector<Gap> gaps = gapsOf(bands, 700, { }, 24);
    QCOMPARE(gaps.size(), 2);
    QCOMPARE(gaps.at(0).top, 0);
    QCOMPARE(gaps.at(0).bottom, 300);
    QVERIFY(gaps.at(0).compressible);
    QCOMPARE(gaps.at(1).top, 500);
    QCOMPARE(gaps.at(1).bottom, 700);
    QVERIFY(gaps.at(1).compressible);
}

void WebtoonSlicerTest::shortBandIsNotCompressed()
{
    // A flat fill of a panel: short. It is still a cut point, but its rows stay.
    const QVector<EmptyBand> bands { emptyBand(100, 160, 70, 120, 210) };
    const QVector<Gap> gaps = gapsOf(bands, 2000, { }, 24);
    QCOMPARE(gaps.size(), 1);
    QCOMPARE(gaps.first().top, 100);
    QVERIFY(!gaps.first().compressible);
}

void WebtoonSlicerTest::keptColourStaysOnThePage()
{
    // The reader excluded black. The black band stays, the white one is dropped;
    // both still end the drawing.
    const QVector<EmptyBand> bands { emptyBand(0, 500, 8, 8, 10),
                                     emptyBand(600, 1200, 250, 250, 250) };
    const QVector<BackgroundColor> keep { keepColour(8, 8, 10) };
    const QVector<Gap> gaps = gapsOf(bands, 2000, keep, 24);
    QCOMPARE(gaps.size(), 2);
    QVERIFY(!gaps.at(0).compressible);
    QVERIFY(gaps.at(1).compressible);
}

void WebtoonSlicerTest::blackBandIsCompressedToo()
{
    // A black scene break is empty whatever its colour: the old palette had to be
    // told about it, the edge measurement does not.
    const QVector<EmptyBand> bands { emptyBand(0, 900, 8, 8, 10),
                                     emptyBand(950, 1900, 8, 9, 9) };
    const QVector<Gap> gaps = gapsOf(bands, 2000, { }, 24);
    QCOMPARE(gaps.size(), 2);
    QVERIFY(gaps.at(0).compressible);
    QVERIFY(gaps.at(1).compressible);
}

void WebtoonSlicerTest::bandDriftDecidesWhetherABandIsAGap()
{
    // The measurement keeps every band and records how much its brightness
    // drifts; the setting decides what counts as blank. 23 levels is the black
    // break of a real page (rows 1 to 24), which used to be dropped and left the page
    // uncut; 123 is a real gradient, which must stay a drawing.
    const QVector<EmptyBand> bands { emptyBand(0, 712, 12, 12, 14, 23),
                                     emptyBand(1000, 1256, 31, 31, 31, 123) };

    // The default accepts the break and rejects the gradient.
    const QVector<Gap> accepted = gapsOf(bands, 2000, { }, 24);
    QCOMPARE(accepted.size(), 1);
    QCOMPARE(accepted.first().top, 0);
    QVERIFY(accepted.first().compressible);

    // The comparison is "drift > maxDrift", so exactly 24 is still blank.
    const QVector<EmptyBand> edge { emptyBand(0, 500, 240, 240, 240, 24) };
    QCOMPARE(gapsOf(edge, 2000, { }, 24).size(), 1);

    // A stricter reader gets no gap at all from the same measurement.
    QCOMPARE(gapsOf(bands, 2000, { }, 12).size(), 0);

    // And a looser one accepts the gradient too, which is the reader's call.
    QCOMPARE(gapsOf(bands, 2000, { }, 128).size(), 2);
}

void WebtoonSlicerTest::bandDriftKeepsColourException()
{
    // Drift decides whether a band is a gap; the colour exception still decides
    // whether its rows are dropped. A band the reader excluded stays a cut point
    // and keeps its rows.
    const QVector<EmptyBand> bands { emptyBand(0, 900, 8, 8, 10, 20) };
    const QVector<BackgroundColor> keep { keepColour(8, 8, 10) };
    const QVector<Gap> gaps = gapsOf(bands, 2000, keep, 24);
    QCOMPARE(gaps.size(), 1);
    QVERIFY(!gaps.first().compressible);
}

void WebtoonSlicerTest::driftingBandThatIsAllPaperIsAGap()
{
    // The white fog of a scan and a soft black edge drift far more than any paper
    // tolerance allows, yet there is nothing drawn in them. The share of one
    // neutral tone says so: a band that is 95 percent paper is blank whatever its
    // brightness did. A band split between black and white is not, because only
    // the larger tone counts.
    QVector<EmptyBand> bands { emptyBand(0, 900, 240, 241, 239, 60),
                               emptyBand(1000, 1900, 250, 250, 250, 60) };
    bands[0].neutral = 95;
    bands[1].neutral = 50;

    QVector<Gap> gaps = gapsOf(bands, 2000, { }, 24);
    QCOMPARE(gaps.size(), 1);
    QCOMPARE(gaps.first().top, 0);
    QCOMPARE(gaps.first().bottom, 900);
    QVERIFY(gaps.first().compressible);

    // The comparison is "at least", so 85 counts and 84 does not.
    bands[0].neutral = 85;
    QCOMPARE(gapsOf(bands, 2000, { }, 24).size(), 1);
    bands[0].neutral = 84;
    QCOMPARE(gapsOf(bands, 2000, { }, 24).size(), 0);
}

void WebtoonSlicerTest::gradientBandFlatHeadIsAGap()
{
    // A black break that fades into the drawing below it: the band drifts 160
    // levels as a whole, but its first 256 rows are one colour. The break is a
    // cut; the gradient stays a drawing. This is the shape of that same page.
    QVector<int> profile(18, 5);
    profile[16] = 60;
    profile[17] = 140;
    const QVector<EmptyBand> bands {
        profiledBand(1000, 1000 + 18 * kQuietBandRows, 160, profile, 10, 10, 12)
    };
    const QVector<Gap> gaps = gapsOf(bands, 4000, { }, 24);
    QCOMPARE(gaps.size(), 1);
    QCOMPARE(gaps.first().top, 1000);
    QCOMPARE(gaps.first().bottom, 1000 + 16 * kQuietBandRows);
    QVERIFY(gaps.first().compressible);
}

void WebtoonSlicerTest::gradientBandFlatTailIsAGap()
{
    // The mirror case: the band starts with the gradient and ends on the break.
    QVector<int> profile(18, 5);
    profile[0] = 40;
    profile[1] = 120;
    const QVector<EmptyBand> bands {
        profiledBand(1000, 1000 + 18 * kQuietBandRows, 160, profile, 10, 10, 12)
    };
    const QVector<Gap> gaps = gapsOf(bands, 4000, { }, 24);
    QCOMPARE(gaps.size(), 1);
    QCOMPARE(gaps.first().top, 1000 + 2 * kQuietBandRows);
    QCOMPARE(gaps.first().bottom, 1000 + 18 * kQuietBandRows);
    QVERIFY(gaps.first().compressible);
}

void WebtoonSlicerTest::pureGradientHasNoFlatEnd()
{
    // A gradient that starts climbing straight away has no flat end: it is a
    // drawing everywhere and must not be cut through.
    const QVector<EmptyBand> bands { profiledBand(0, 3 * kQuietBandRows, 200, { 0, 100, 200 }) };
    QCOMPARE(gapsOf(bands, 4000, { }, 24).size(), 0);
}

void WebtoonSlicerTest::shortFlatEndIsNotAGap()
{
    // A few rows barely flatter than the gradient are the start of the gradient,
    // not a break between two drawings: cutting there would only shave a sliver
    // off the drawing above.
    const QVector<EmptyBand> bands { profiledBand(0, 6 * kQuietBandRows, 160, { 0, 20, 40, 60, 80, 120 }) };
    QCOMPARE(gapsOf(bands, 4000, { }, 24).size(), 0);
}

void WebtoonSlicerTest::gradientFlatEndKeepsColourException()
{
    // The flat end of a drifting band is a cut like any other, so a colour the
    // reader excluded still keeps its rows on the page.
    QVector<int> profile(18, 5);
    profile[16] = 60;
    profile[17] = 140;
    const QVector<EmptyBand> bands {
        profiledBand(0, 18 * kQuietBandRows, 160, profile, 8, 8, 10)
    };
    const QVector<BackgroundColor> keep { keepColour(8, 8, 10) };
    const QVector<Gap> gaps = gapsOf(bands, 4000, keep, 24);
    QCOMPARE(gaps.size(), 1);
    QVERIFY(!gaps.first().compressible);
}

void WebtoonSlicerTest::stateRoundTripsBandProfile()
{
    // The profile is what lets a flat end of a gradient be found without reading
    // the book again, so it travels with the band through the blobs.
    State state;
    state.sizes = { QSize(800, 2000) };
    state.contentMeasured = { true };
    state.bands = { { profiledBand(10, 300, 160, { 5, 6, 7, 140 }) } };
    state.quiet = { QVector<quint8> { 1, 2 } };

    State content;
    decodeContent(encodeContent(state), &content);
    QCOMPARE(content.bands.size(), 1);
    QCOMPARE(content.bands.at(0).size(), 1);
    QCOMPARE(content.bands.at(0).at(0).drift, 160);
    QVERIFY(content.bands.at(0).at(0).profile == state.bands.at(0).at(0).profile);
}

void WebtoonSlicerTest::stateRoundTripsTheNeutralProfile()
{
    // The third profile travels with the page, and an empty band carries the tone
    // it is made of, so a drifting white band still reads as blank after the
    // library is closed and opened again.
    State state;
    state.sizes = { QSize(800, 2000) };
    state.contentMeasured = { true };
    EmptyBand band = emptyBand(0, 300, 250, 250, 250, 40);
    band.neutral = 96;
    state.bands = { { band } };
    state.quiet = { QVector<quint8> { 1, 2 } };
    state.neutral = { QVector<quint8> { 10, 90, 100 } };

    State content;
    decodeContent(encodeContent(state), &content);
    QCOMPARE(content.bands.at(0).at(0).neutral, quint8(96));
    QCOMPARE(content.neutral.size(), 1);
    QCOMPARE(content.neutral.at(0), state.neutral.at(0));
}

void WebtoonSlicerTest::backgroundCandidatesSkipGradients()
{
    // The colour window lists the colours of the bands the reader may keep. A
    // gradient is not an empty band, so its colour is not offered.
    QVector<QVector<EmptyBand>> pages;
    pages.append({ emptyBand(0, 400, 252, 252, 252, 4) });
    pages.append({ emptyBand(0, 400, 31, 31, 31, 123) });

    const QVector<BackgroundCandidate> candidates = collectBackgroundCandidates(pages, 24);
    QCOMPARE(candidates.size(), 1);
    QVERIFY(candidates.first().color.red > 240);
}

void WebtoonSlicerTest::backgroundCandidatesPickTheBandColours()
{
    // Most pages carry white empty bands, a couple carry dark ones: both are
    // listed, the strongest first, with their page numbers.
    QVector<QVector<EmptyBand>> pages;
    for (int index = 0; index < 10; ++index) {
        pages.append({ emptyBand(0, 400, 252, 252, 251), emptyBand(1000, 1300, 252, 252, 251) });
    }
    pages.append({ emptyBand(0, 400, 12, 12, 14) });
    pages.append({ emptyBand(0, 400, 12, 12, 14) });

    const QVector<BackgroundCandidate> candidates = collectBackgroundCandidates(pages, 24);
    QVERIFY(candidates.size() >= 2);
    QVERIFY(candidates.first().color.red > 240);
    QCOMPARE(candidates.first().pages, 10);
    QVERIFY(candidates.at(1).color.red < 40);
    QCOMPARE(candidates.at(1).pages, 2);
    QVERIFY(candidates.at(1).examples.contains(11));
    QVERIFY(candidates.at(1).examples.contains(12));
}

void WebtoonSlicerTest::compressionFloorNeedsATallBand()
{
    // Short pages keep the 200-row floor; long ones scale it to 5% of the page.
    QCOMPARE(compressionFloor(0), 200);
    QCOMPARE(compressionFloor(1000), 200);
    QCOMPARE(compressionFloor(10080), 504);
}

void WebtoonSlicerTest::backgroundRoundTripsWithTheComic()
{
    State state;
    state.sizes = { QSize(800, 2000), QSize(800, 1500) };
    state.background = { keepColour(250, 250, 250) };
    BackgroundCandidate candidate;
    candidate.color = keepColour(250, 250, 250);
    candidate.pages = 2;
    candidate.bands = 2;
    candidate.examples = { 1, 2 };
    state.backgroundCandidates = { candidate };
    state.backgroundAsked = true;

    State decoded;
    decodeBackground(encodeBackground(state), &decoded);
    QCOMPARE(decoded.background.size(), 1);
    QCOMPARE(decoded.background.first().red, 250);
    QCOMPARE(decoded.backgroundCandidates.size(), 1);
    QCOMPARE(decoded.backgroundCandidates.first().examples, QVector<int>({ 1, 2 }));
    QVERIFY(decoded.backgroundAsked);
}

void WebtoonSlicerTest::aPaperTextureBandIsBlankAndCompressed()
{
    // A white band a scan smeared: no edges, but not one value either, so the
    // empty-band measurement called it textured and never put it in the gaps. Its
    // bands are 98 percent the paper of the page, which is what makes it blank now:
    // a page may end in it, and its rows are dropped to a hairline on each side.
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 150);
    for (int band = 1200 / kQuietBandRows; band <= 1800 / kQuietBandRows; ++band) {
        quiet[band] = 8;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 10);
    for (int band = 1200 / kQuietBandRows; band <= 1800 / kQuietBandRows; ++band) {
        artwork.paper[band] = 98;
    }
    const int blankTop = 1200 / kQuietBandRows * kQuietBandRows;
    const int blankBottom = (1800 / kQuietBandRows + 1) * kQuietBandRows;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(slices.size(), 2);
    QVERIFY(slices.first().bands.last().bottom >= blankTop);
    QVERIFY(slices.first().bands.last().bottom <= blankTop + 5);
    QVERIFY(slices.last().bands.first().top >= blankBottom - 5);
    QVERIFY(slices.last().bands.first().top <= blankBottom);
}

void WebtoonSlicerTest::aPaperGutterKeepsItsRows()
{
    // A gutter the page rule uses as a boundary: the cut lands in it, and the rows
    // of the gutter stay on the pages. A gutter is paper, but a balloon outline may
    // be drawn on it, so it is not compressed the way an empty band is.
    const QVector<QSize> pages { QSize(800, 2000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(2000, 120) };

    PageArtwork artwork;
    artwork.paper = flatPaper(2000, 0);
    artwork.dominant = flatDominant(2000, 30);
    for (int band = 50; band <= 52; ++band) {
        artwork.paper[band] = 99;
    }

    SliceSettings settings;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    QVERIFY(slices.first().bands.last().bottom > 50 * kQuietBandRows);
    QVERIFY(slices.first().bands.last().bottom <= 53 * kQuietBandRows);
    QVERIFY(slices.last().bands.first().top >= 50 * kQuietBandRows);
    QVERIFY(slices.last().bands.first().top < 53 * kQuietBandRows);
}

void WebtoonSlicerTest::aCleanBlankWinsOverANearerAuditBand()
{
    // The tier order is what the reader sees: a clean blank of the page's paper wins
    // over a drifting band the audit found, even when the audit band is nearer the
    // height the limit asked for. A lower tier is never consulted while a higher one
    // has a candidate.
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 150);
    for (int band = 2000 / kQuietBandRows; band <= 2100 / kQuietBandRows; ++band) {
        quiet[band] = 0;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 10);
    for (int band = 2000 / kQuietBandRows; band <= 2100 / kQuietBandRows; ++band) {
        artwork.paper[band] = 99;
    }
    const int blankTop = 2000 / kQuietBandRows * kQuietBandRows;
    const int blankBottom = (2100 / kQuietBandRows + 1) * kQuietBandRows;
    const QVector<QVector<Gap>> audit { { Gap { 1500, 1600, false, false, false } } };

    QVector<SliceOrigin> origins;
    const auto slices = sliceRun(pages, QVector<QVector<Gap>>(), { quiet }, QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), QVector<int>(),
                                 QVector<QPoint>(), 0, 0, SliceSettings(), &origins, nullptr, { artwork }, audit);
    QCOMPARE(slices.size(), 2);
    const int cutRow = slices.first().bands.last().bottom;
    QVERIFY(cutRow >= blankTop);
    QVERIFY(cutRow <= blankBottom);
    QCOMPARE(origins.at(1).rule, CutRule::Aspect);
}

void WebtoonSlicerTest::aGapThatTouchesTextIsSplitAroundIt()
{
    // The measured gap reaches into a line of dialogue: only the rows outside the
    // text are a boundary, so the page ends above the line and the whole line stays
    // on the page below it.
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<Gap>> gaps { { Gap { 900, 1300, true, false } } };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 150) };
    PageArtwork artwork;
    artwork.balloons = { TextRegion { 1200, 1400 } };
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices = artworkRun(pages, gaps, quiet, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    QVERIFY(slices.first().bands.last().bottom < 1200);
    bool coversText = false;
    for (const Slice &band : std::as_const(slices.last().bands)) {
        if (band.top <= 1200 && band.bottom >= 1400) {
            coversText = true;
        }
    }
    QVERIFY(coversText);
}

void WebtoonSlicerTest::textDetectorReadsLightGlyphsOnABlackFill()
{
    // A sound effect drawn as white lettering on a black frame: the normal detector
    // sees nothing (its ink is dark), the inverted pass has to protect the letters,
    // or a cut would pass through them.
    QImage page(800, 1600, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        painter.fillRect(QRect(100, 500, 600, 500), Qt::black);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::white);
        for (int line = 0; line < 3; ++line) {
            for (int glyph = 0; glyph < 5; ++glyph) {
                const int x = 160 + glyph * 90;
                const int y = 580 + line * 100;
                painter.drawRect(QRect(x, y, 12, 56));
                painter.drawRect(QRect(x + 30, y, 12, 56));
                painter.drawRect(QRect(x, y + 44, 42, 12));
            }
        }
    }

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    const QVector<TextRegion> &balloons = measured.balloons;

    // Every line of the frame is protected: a region covers the rows of its glyphs.
    for (int line = 0; line < 3; ++line) {
        const int top = 580 + line * 100;
        bool covered = false;
        for (const TextRegion &region : std::as_const(balloons)) {
            if (region.top <= top && region.bottom >= top + 56) {
                covered = true;
            }
        }
        QVERIFY(covered);
    }
}

// A blank between two balloons is the page, not the inside of one: the page turn
// goes in the middle of the blank, so both balloons keep their white and the page
// above is not cut at the outline of the lower one.
void WebtoonSlicerTest::aBlankBetweenTwoBalloonsIsSplitInTheMiddle()
{
    // Two lines of dialogue on the page's paper, wide apart, with no measured gap
    // and no frame around either: the band between them is the only place a page
    // taller than the limit can end.
    const QVector<QSize> pages { QSize(800, 5000) };
    QVector<quint8> quiet = flatQuiet(5000, 120);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(5000, 10);
    // The white the balloons sit on: the page's own paper from the first balloon to
    // the second one, so the band between the two outlines carries no drawing.
    for (int band = 1300 / kQuietBandRows; band < 2600 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork[0].paper[band] = 99;
    }
    artwork[0].balloons = { TextRegion { 1000, 1250 }, TextRegion { 2600, 2850 } };

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 2);
    // Compress: the blank between the two balloons is dropped on both pages, so
    // each page keeps the reader's margin next to its own balloon. What the
    // placement rule decides is where the page turn is, and that is what Keep
    // shows: the rest of this test asks it in that mode, where a cut is visible.
    QVERIFY(slices.first().bands.last().bottom >= 1250);
    QVERIFY(slices.first().bands.last().bottom < 1800);
    QVERIFY(slices.at(1).bands.first().top <= 2600);
    QVERIFY(slices.at(1).bands.first().top > slices.first().bands.last().bottom);

    SliceSettings keep;
    keep.gapMode = GapMode::Keep;
    const auto kept = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, artwork, keep);
    QCOMPARE(kept.size(), 2);
    const int cut = kept.first().bands.last().bottom;
    QCOMPARE(kept.at(1).bands.first().top, cut);
    QVERIFY(cut > 1250);
    QVERIFY(cut < 2600);
    QVERIFY(cut >= 1300);
    QVERIFY(cut <= 2500);
    QVERIFY(cut >= 1800);
    QVERIFY(cut <= 2050);
}

// A balloon taller than ten line heights still gets its frame: the whole fill is
// the frame, not just its top.
void WebtoonSlicerTest::textDetectorKeepsATallBalloonFrame()
{
    QImage page(800, 2400, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        painter.setPen(QPen(Qt::black, 8));
        painter.setBrush(Qt::white);
        painter.drawEllipse(QRect(40, 200, 720, 500));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (int glyph = 0; glyph < 4; ++glyph) {
            const int x = 260 + glyph * 70;
            const int y = 400;
            painter.drawRect(QRect(x, y, 50, 10));
            painter.drawRect(QRect(x, y, 10, 50));
            painter.drawRect(QRect(x, y + 40, 50, 10));
        }
    }

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    const QVector<TextRegion> &balloons = measured.balloons;

    bool found = false;
    for (const TextRegion &region : std::as_const(balloons)) {
        if (region.top > 600 || region.bottom < 400) {
            continue;
        }
        QVERIFY(region.hasFrame());
        // The frame reaches the outline below the letters, not a cap of ten line
        // heights around the glyphs.
        QVERIFY(region.frameTop < 300);
        QVERIFY(region.frameBottom > 600);
        found = true;
    }
    QVERIFY(found);
}

// A balloon whose fill runs off the page edge can never close, so the flood that
// looks for its frame escapes into the page. The outline that is left still says
// where the balloon is; a page that ends in its white shaves it just the same.
void WebtoonSlicerTest::textDetectorKeepsAFrameOnABalloonThatBleedsOffThePage()
{
    QImage page(800, 1200, QImage::Format_RGB32);
    page.fill(Qt::white);
    {
        QPainter painter(&page);
        painter.setPen(QPen(Qt::black, 8));
        painter.setBrush(Qt::white);
        // The right half of the balloon is outside the page.
        painter.drawEllipse(QRect(300, 200, 900, 600));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (int glyph = 0; glyph < 4; ++glyph) {
            const int x = 430 + glyph * 60;
            const int y = 420;
            painter.drawRect(QRect(x, y, 46, 10));
            painter.drawRect(QRect(x, y, 10, 46));
            painter.drawRect(QRect(x, y + 36, 46, 10));
        }
    }

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(page.save(&buffer, "PNG"));

    const PageMeasurement measured = measurePage(data);
    const QVector<TextRegion> &balloons = measured.balloons;

    bool found = false;
    for (const TextRegion &region : std::as_const(balloons)) {
        if (region.top > 600 || region.bottom < 420) {
            continue;
        }
        QVERIFY(region.hasFrame());
        // The frame keeps the padding a balloon has around its words: a few text
        // heights, not the whole page.
        QVERIFY(region.frameTop < 380);
        QVERIFY(region.frameBottom > 580);
        found = true;
    }
    QVERIFY(found);
}

// A flat area of the artwork carries no edge and one colour, which is exactly what
// a blank band looks like. Only the page's own paper is blank: a coat, a night sky
// or a shirt is a wall, and a page is never cut through it.
void WebtoonSlicerTest::aFlatFillInTheArtworkIsNotABlank()
{
    const QVector<QSize> pages { QSize(800, 5000) };
    QVector<quint8> quiet = flatQuiet(5000, 0);
    const int artTop = 800 / kQuietBandRows;
    const int artBottom = 4000 / kQuietBandRows;
    for (int band = 0; band < artTop; ++band) {
        quiet[band] = 120;
    }
    for (int band = artBottom; band < quiet.size(); ++band) {
        quiet[band] = 120;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(5000, 100);
    for (int band = 0; band < artTop; ++band) {
        artwork.paper[band] = 0;
    }
    for (int band = artBottom; band < artwork.paper.size(); ++band) {
        artwork.paper[band] = 0;
    }
    artwork.dominant = flatDominant(5000, 100);
    artwork.neutral = flatDominant(5000, 100);
    artwork.fill = flatDominant(5000, 20);

    // The paper between the two drawings is a blank: the page is cut there.
    QCOMPARE(artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings()).size(), 2);

    // The same flat bands, but not the page's paper: a coat or a night sky. It is
    // drawn, however few edges it has, and the page is not cut through it.
    for (quint8 &band : artwork.paper) {
        band = 0;
    }
    QCOMPARE(artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings()).size(), 1);
}

// A line of text, a short blank under it, then a drawing. The blank is the only
// place the page could end, but it is shorter than the padding a balloon keeps
// around its words: ending there turns the page inside the balloon, so the page is
// left long instead.
void WebtoonSlicerTest::aBlankShorterThanTheBalloonPaddingIsNotUsed()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    for (int band = 1104 / kQuietBandRows; band <= 1152 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 100;
    }

    // Without the line above it the same blank is used: two pages.
    QCOMPARE(artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings()).size(), 2);

    // With the line the blank is the balloon's padding: it is still a place the
    // page may end, but the cut goes to the far edge of that padding, so the words
    // keep most of it and are not left against the page turn.
    artwork.balloons = { TextRegion { 1000, 1100 } };
    const auto padded = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(padded.size(), 2);
    QVERIFY(padded.first().bands.last().bottom >= 1100 + 800 / 20);
    QVERIFY(padded.last().bands.first().top <= 1168);
}

// A one- or two-band paper gutter between two drawings is a page break, even
// though the band map's smoothing would erase it. The run is the page's own paper
// with no edges, and the picture is on both sides.
void WebtoonSlicerTest::aNarrowPaperGutterIsAPageBreak()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    for (int band = 2000 / kQuietBandRows; band <= 2032 / kQuietBandRows - 1; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY(cut >= 2000);
    QVERIFY(cut <= 2032);
    QVERIFY(slices.at(1).bands.first().top >= 2000);
    QVERIFY(slices.at(1).bands.first().top <= 2032);
}

// A page over the limit whose only blank sits 88 rows before the seam. The piece
// below the blade is 95 rows: not a page of its own, so the blank pass folds it
// back with the page after the seam. The aspect step used to refuse that cut
// because it asked the piece below to be a page, and the page stayed 1700 rows
// tall for a piece nobody would ever see alone.
void WebtoonSlicerTest::aSmallPieceBelowTheCutDoesNotVetoIt()
{
    const QVector<QSize> pages { QSize(800, 1700), QSize(800, 1300) };
    QVector<quint8> quiet = flatQuiet(1700, 150);
    for (int band = 1600 / kQuietBandRows; band <= 1612 / kQuietBandRows; ++band) {
        quiet[band] = 0;
    }
    const QVector<quint8> second = flatQuiet(1300, 150);
    const QVector<QVector<Gap>> gaps { { Gap { 1600, 1612, false, false } }, { } };
    QVector<SliceOrigin> origins;
    QVector<RejectedCut> rejections;

    const auto slices = sliceRun(pages, gaps, { quiet, second }, QVector<QVector<quint8>>(),
                                 QVector<QVector<quint8>>(), QVector<QVector<quint8>>(), { 1 },
                                 QVector<QPoint>(), 0, 1, SliceSettings(), &origins, &rejections);

    QCOMPARE(slices.size(), 2);
    // Nothing was left long for want of a page below the blade.
    QVERIFY(rejections.isEmpty());
    // And the blade is inside the measured blank: the page keeps the blank's
    // margin instead of ending on its far edge.
    const int cut = slices.first().bands.first().bottom;
    QVERIFY(cut >= 1600);
    QVERIFY(cut < 1612);
}

// The shape the first report had (G14), at its own scale: a page 1938 rows tall,
// a narrow measured blank 223 rows before its end, a 32-row drawn element after
// the blank, then a column of balloons down to the file seam. The piece below the
// blade is shorter than the smallest drawing, so the blank is a legal page turn
// and the 32-row element is shown whole on the next page. Asking for a page on
// both sides of the blade (v30) refused the blank and left the page 61 rows
// longer, at the far edge of the white.
void WebtoonSlicerTest::theValleyBeforeASmallPieceIsUsed()
{
    const QVector<QSize> pages { QSize(800, 1938), QSize(800, 1300) };
    QVector<quint8> quiet = flatQuiet(1938, 150);
    QVector<quint8> dominant = flatDominant(1938, 0);
    QVector<quint8> neutral = flatQuiet(1938, 0);
    PageArtwork artwork;
    artwork.paper = flatPaper(1938, 0);
    artwork.dominant = dominant;
    artwork.neutral = neutral;

    // The measured blank: 12 rows at 1700, 223 rows before the page seam.
    for (int band = 1700 / kQuietBandRows; band < 1712 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 100;
    }
    // Under it, a 32-row drawn element, then the fill of a balloon column: rows
    // that carry no picture, so the piece is not a page of its own.
    for (int band = 1744 / kQuietBandRows; band < quiet.size(); ++band) {
        neutral[band] = 100;
    }
    const QVector<quint8> secondQuiet = flatQuiet(1300, 150);
    const QVector<QVector<Gap>> gaps { { Gap { 1700, 1712, false, false } }, { } };
    QVector<RejectedCut> rejections;

    const auto slices = sliceRun(pages, gaps, { quiet, secondQuiet }, { dominant, QVector<quint8>() },
                                 { dominant, QVector<quint8>() }, { neutral, QVector<quint8>() }, { 1 },
                                 QVector<QPoint>(), 0, 1, SliceSettings(), nullptr, &rejections,
                                 { artwork, PageArtwork() });

    QCOMPARE(slices.size(), 2);
    // The page above ends in the blank, not on its far edge.
    const int cut = slices.first().bands.first().bottom;
    QVERIFY(cut >= 1700);
    QVERIFY(cut < 1712);
    // Nothing was left long for want of a page below the blade.
    QVERIFY(rejections.isEmpty());
    // The 32-row element is not cut off: it starts the next page.
    QVERIFY(slices.at(1).bands.first().top >= 1712);
}

// The wider blank is illegal: it sits 205 rows below the page's start, so a page
// ending there would be shorter than the smallest drawing. Legality is the gate,
// not a rank: the narrower blank further down takes the cut.
void WebtoonSlicerTest::rankingDoesNotOutrankLegality()
{
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 150);
    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 0);
    const QVector<QVector<Gap>> gaps { { Gap { 200, 600, false, false }, Gap { 1500, 1532, false, false } } };

    const auto slices = sliceRun(pages, gaps, { quiet }, { }, { }, { }, { }, QVector<QPoint>(), 0, 0, SliceSettings(),
                                 nullptr, nullptr, { artwork });

    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY2(cut >= 1500, qPrintable(QStringLiteral("cut %1").arg(cut)));
    QVERIFY2(cut <= 1532, qPrintable(QStringLiteral("cut %1").arg(cut)));
}

// Two balloons with one band of white between them: the page turn belongs in the
// middle of that white. Neither balloon may be shaved, and both pages keep their
// half of the gap.
void WebtoonSlicerTest::twoBalloonsWithANarrowGapAreCutInTheMiddle()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    for (int band = 1792 / kQuietBandRows; band < 1824 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    TextRegion upper { 1700, 1750 };
    upper.frameTop = 1600;
    upper.frameBottom = 1792;
    TextRegion lower { 1900, 1950 };
    lower.frameTop = 1824;
    lower.frameBottom = 2100;
    artwork.balloons = { upper, lower };

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    // Between the two frames, or at the far edge of the padding one of them owns:
    // never inside a frame and never against one.
    const bool between = cut >= 1792 && cut <= 1824;
    const bool beyondThePadding = cut <= upper.frameTop - 800 / 10;
    QVERIFY(between || beyondThePadding);
    QVERIFY(cut > 0);
}

// The page rule ends a block at the first blank row after the drawing. A balloon
// whose outline is ten rows above that row used to sit at the page edge; the cut
// keeps the balloon's padding inside the blank. What the reader sees is the
// configured margin, not that padding: the rest of the blank is compressed away
// (the reader chose five pixels), so the page above ends five rows into it.
void WebtoonSlicerTest::aBlockEndKeepsThePaddingBelowABalloon()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    for (int band = 3010 / kQuietBandRows; band <= 3400 / kQuietBandRows; ++band) {
        quiet[band] = 0;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    TextRegion balloon { 2850, 2950 };
    balloon.frameTop = 2800;
    balloon.frameBottom = 3000;
    artwork.balloons = { balloon };
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const QVector<QVector<Gap>> gaps { { Gap { 3010, 3400, true, false } } };
    const auto slices = artworkRun(pages, gaps, { quiet }, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    // The visible edge keeps the reader's margin and the padding the balloon owns:
    // the compression stops at the padding, so the page never reaches the words.
    QVERIFY(slices.first().bands.last().bottom >= 3010 + settings.gapMarginPixels);
    QVERIFY(slices.first().bands.last().bottom <= 3010 + 800 / 10);
    // The page below starts at the cut, which is the balloon's padding plus the
    // block end; its first visible row is the same cut (no drawing above it).
    QVERIFY(slices.at(1).bands.first().top >= balloon.frameBottom + 800 / 10);
}

// The same rule on the other side: a page that starts after a blank keeps the
// padding above the balloon instead of starting on its outline. The visible top
// is the reader's margin from the end of the blank.
void WebtoonSlicerTest::aPageStartKeepsThePaddingBeforeABalloon()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    for (int band = 1000 / kQuietBandRows; band <= 1400 / kQuietBandRows; ++band) {
        quiet[band] = 0;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    TextRegion balloon { 1450, 1750 };
    balloon.frameTop = 1405;
    balloon.frameBottom = 1800;
    artwork.balloons = { balloon };
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const QVector<QVector<Gap>> gaps { { Gap { 1000, 1400, true, false } } };
    const auto slices = artworkRun(pages, gaps, { quiet }, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.first().bands.last().bottom, 1000 + settings.gapMarginPixels);
    // The compression stops at the balloon's padding, so the page below starts a
    // margin before that padding rather than a margin before the outline.
    QVERIFY(slices.at(1).bands.first().top >= 1400 - 800 / 10);
    QVERIFY(slices.at(1).bands.first().top <= 1400);
}

// A large white gap between two balloons is split in the middle: dropping it whole
// would leave each balloon pressed against a page edge, which is what the reader
// sees as a shaved frame even when no row of text was crossed.
void WebtoonSlicerTest::aBigBlankBetweenTwoBalloonsIsCutInTheMiddle()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    for (int band = 2000 / kQuietBandRows; band < 2300 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    TextRegion upper { 1920, 1970 };
    upper.frameTop = 1900;
    upper.frameBottom = 1990;
    TextRegion lower { 2330, 2380 };
    lower.frameTop = 2310;
    lower.frameBottom = 2400;
    artwork.balloons = { upper, lower };

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(slices.size(), 2);
    // Compress drops the blank: each page keeps its margin and no row of the
    // blank's middle is shown. The placement (the middle of the blank) is what a
    // reader in Keep mode sees, so it is asked in that mode below.
    QVERIFY(slices.first().bands.last().bottom >= upper.frameBottom);
    QVERIFY(slices.first().bands.last().bottom < 2100);
    QVERIFY(slices.at(1).bands.first().top <= lower.frameTop);
    QVERIFY(slices.at(1).bands.first().top > slices.first().bands.last().bottom);

    SliceSettings keep;
    keep.gapMode = GapMode::Keep;
    const auto kept = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, keep);
    QCOMPARE(kept.size(), 2);
    const int cut = kept.first().bands.last().bottom;
    QCOMPARE(kept.at(1).bands.first().top, cut);
    QVERIFY(cut > upper.frameBottom);
    QVERIFY(cut < lower.frameTop);
    QVERIFY(cut >= 2100);
    QVERIFY(cut <= 2200);
}

// The page the reader reported with a screenshot: a drawing above, two balloons
// whose outlines almost touch, a drawing below, and a page too tall to fit. The
// page turn belongs in the blank between the two balloons - the only cheap row of
// the page - and not inside either drawing, even though the balloon's own fill is
// nearer the height the limit asks for.
void WebtoonSlicerTest::aGapBetweenTwoBalloonsWinsOverACutThroughThePicture()
{
    const QVector<QSize> pages { QSize(800, 2600) };
    QVector<quint8> quiet = flatQuiet(2600, 150);
    PageArtwork artwork;
    artwork.paper = flatPaper(2600, 0);
    // The white the balloons are drawn on: from the first outline to the drawing
    // below it. The drawing above runs straight into the first outline, so the gap
    // between the two balloons is the only blank of the page.
    for (int band = 1240 / kQuietBandRows; band < 1600 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    TextRegion upper { 1250, 1290 };
    upper.frameTop = 1240;
    upper.frameBottom = 1400;
    TextRegion lower { 1470, 1520 };
    lower.frameTop = 1440;
    lower.frameBottom = 1600;
    artwork.balloons = { upper, lower };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    // Inside the white between the two outlines, and away from both.
    QVERIFY(cut > upper.frameBottom);
    QVERIFY(cut < lower.frameTop);
    QVERIFY(cut >= 1400 + 800 / 40);
    QVERIFY(cut <= 1440 - 800 / 40);
    QVERIFY(slices.at(1).bands.first().top >= 1400);
    QVERIFY(slices.at(1).bands.first().top <= 1440);
}

// Paper beats a balloon's fill even when the fill is nearer the height the limit
// asks for: the layers are priced, and a blank is the cheapest row there is. A
// page that ends inside a balloon's white reads as a cut; one that ends in the
// blank reads as a page.
void WebtoonSlicerTest::aBlankBandBeatsABalloonInterior()
{
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 150);
    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 0);
    for (int band = 600 / kQuietBandRows; band < 700 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    TextRegion balloon { 1100, 1150 };
    balloon.frameTop = 900;
    balloon.frameBottom = 1700;
    artwork.balloons = { balloon };

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY(cut >= 592);
    QVERIFY(cut <= 704);
}

// When the only free rows of a page are the padding a balloon owns, the cut goes
// to the far edge of that padding: the outline is not left against the page edge,
// which is what a cut ten rows under a balloon looks like.
void WebtoonSlicerTest::aCutInThePaddingKeepsItsDistanceFromTheBalloon()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 150);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    // The white is exactly the padding the balloon owns, so the ring is the only
    // place the page may end.
    for (int band = 1088 / kQuietBandRows; band < 1520 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    TextRegion balloon { 1200, 1400 };
    balloon.frameTop = 1150;
    balloon.frameBottom = 1450;
    artwork.balloons = { balloon };

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY(cut >= 1100);
    QVERIFY(cut <= 1520);
    QVERIFY(cut >= 1450 + 800 / 20);
}

// Two rows the layers allow, one just before the height the limit asks for and a
// nearer one just past it. The page fills up to the limit first: a page that ends
// inside it is the page the reader asked for, and one past it makes the reader
// scroll and leaves a shorter page beside it.
void WebtoonSlicerTest::aCutBeforeTheLimitBeatsOnePastIt()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 150);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    // Two balloons on a drawing, each forty rows tall: the page rule leaves them
    // inside the page, and the page is more than twice the limit, so the inside of
    // a balloon is a row a page may end at. The first is before the limit, the
    // second past it and nearer.
    for (const QPair<int, int> &balloon : { QPair<int, int> { 1200, 1240 }, QPair<int, int> { 1700, 1740 } }) {
        for (int band = balloon.first / kQuietBandRows; band < balloon.second / kQuietBandRows; ++band) {
            artwork.paper[band] = 99;
        }
    }
    TextRegion before { 1205, 1235 };
    before.frameTop = 1200;
    before.frameBottom = 1240;
    TextRegion after { 1705, 1735 };
    after.frameTop = 1700;
    after.frameBottom = 1740;
    artwork.balloons = { before, after };

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    // The first cut fills the page up to the limit: the first balloon's inside,
    // not the nearer second one. The rest of the page is still over the limit and
    // carries another balloon, so it takes a page turn there as well: with no blank
    // anywhere, a balloon's white is the only row a page may end at, and the height
    // gate that used to ask for twice the limit is gone.
    QCOMPARE(slices.size(), 3);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY(cut >= 1200);
    QVERIFY(cut <= 1240);
    const int secondCut = slices.at(1).bands.last().bottom;
    QVERIFY(secondCut >= 1700);
    QVERIFY(secondCut <= 1740);
}

// A page whose two balloons are separated by a wide measured blank. The page turn
// goes in the middle of the white (each balloon keeps its padding in the cut), but
// the reader asked for the blank to be compressed: the half each page would keep
// is dropped as well, so the page above ends five rows into the blank and the page
// below starts five rows before its end. The middle of the white is shown by
// neither page.
void WebtoonSlicerTest::aCutInsideACompressedBlankDropsTheRest()
{
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 120);
    QVector<quint8> paper = flatPaper(3000, 0);
    for (int band = 1220 / kQuietBandRows; band < 1780 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        paper[band] = 99;
    }
    PageArtwork artwork;
    artwork.paper = paper;
    TextRegion upper { 1120, 1180 };
    upper.frameTop = 1100;
    upper.frameBottom = 1200;
    TextRegion lower { 1820, 1900 };
    lower.frameTop = 1800;
    lower.frameBottom = 1920;
    artwork.balloons = { upper, lower };
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const QVector<QVector<Gap>> gaps { { Gap { 1220, 1780, true, false } } };
    const auto slices = artworkRun(pages, gaps, { quiet }, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    // The margin is measured from the detected run, which snaps to the 16-row
    // band grid, so it may sit a band inside the measured gap. The compression
    // stops at the padding the balloons own, so the page keeps that padding and
    // the reader's margin, and both pages stay off the words.
    QVERIFY(slices.first().bands.last().bottom >= 1220 + settings.gapMarginPixels);
    QVERIFY(slices.first().bands.last().bottom <= 1220 + 800 / 10);
    QVERIFY(slices.at(1).bands.first().top >= 1780 - 800 / 10);
    QVERIFY(slices.at(1).bands.first().top <= 1780);
    QVERIFY(slices.at(1).bands.first().top - slices.first().bands.last().bottom > 2 * settings.gapMarginPixels);
}

// The reader's page 14: a caption whose frame the detector grew over the whole
// white band above it (text 934..1024, frame 0..1032, measured blank 368..932).
// The frame is a guess and the band is evidence, so the band stays a page
// boundary: the page above ends in it, and the caption starts the page below with
// the picture under it. The letters keep their own guard.
void WebtoonSlicerTest::aBalloonFrameDoesNotHideAMeasuredBlank()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    QVector<quint8> paper = flatPaper(4000, 0);
    for (int band = 600 / kQuietBandRows; band < 1120 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        paper[band] = 99;
    }
    PageArtwork artwork;
    artwork.paper = paper;
    TextRegion caption { 1122, 1212 };
    caption.frameTop = 0;
    caption.frameBottom = 1220;
    artwork.balloons = { caption };
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const QVector<QVector<Gap>> gaps { { Gap { 600, 1120, true, false } } };
    const auto slices = artworkRun(pages, gaps, { quiet }, { artwork }, settings);
    QCOMPARE(slices.size(), 2);
    QVERIFY(slices.first().bands.last().bottom < caption.top);
    QVERIFY(slices.at(1).bands.first().top <= caption.top);
    QVERIFY(slices.at(1).bands.first().top >= 600);
}

// A balloon whose white the text detector did not mark (only its upper arc was
// found, so the frame stopped above the words). The white inside the balloon is
// the page's paper, and the empty-band measurement found nothing there: the
// compression must not take it for a blank and delete it, or the balloon is left
// as a strip of its own outline with a line of letters at the page edge. Two
// short paper runs (32 and 80 rows) around the undetected line, shorter than twice
// the padding a balloon owns (160 rows), are therefore shown whole.
void WebtoonSlicerTest::aShortPaperRunInsideABalloonIsNotCompressed()
{
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 120);
    QVector<quint8> paper = flatPaper(3000, 0);
    // 1296..1328: the white between the upper arc and the words.
    for (int band = 81; band <= 82; ++band) {
        quiet[band] = 0;
        paper[band] = 99;
    }
    // 1328..1360 is the undetected line itself: a drawing row, not blank.
    // 1360..1440: the white between the words and the lower arc.
    for (int band = 85; band <= 89; ++band) {
        quiet[band] = 0;
        paper[band] = 99;
    }
    PageArtwork artwork;
    artwork.paper = paper;
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, settings);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(slices.first().bands.size(), 1);
    QCOMPARE(slices.first().height(), 3000);
    QCOMPARE(slices.first().bands.first().top, 0);
    QCOMPARE(slices.first().bands.first().bottom, 3000);
}

// A page nearly three times the page limit with a narrow band of one flat ink
// tone inside it (48..192 rows), the black seam an export leaves between two
// pictures of a dark page. The band is not paper and the empty-band measurement
// did not see it, so nothing else can end the page there. The page limit asks
// again, and that last pass cuts in the middle of the band.
void WebtoonSlicerTest::overlongPageCutsAtANarrowInkBand()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    QVector<quint8> dominant = flatDominant(4000, 30);
    QVector<quint8> neutral = flatDominant(4000, 10);
    // Bands 118..124: 1888..2000, seven bands of flat black.
    for (int band = 118; band <= 124; ++band) {
        quiet[band] = 2;
        dominant[band] = 100;
        neutral[band] = 100;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    artwork.dominant = dominant;
    artwork.neutral = neutral;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY(cut > 1888);
    QVERIFY(cut < 2000);
    QCOMPARE(slices.at(1).bands.first().top, cut);
    // The band is a cut point, not a blank: no row is dropped.
    QCOMPARE(slices.first().height() + slices.at(1).height(), 4000);
}

// The same narrow band, but shaded rather than one flat ink tone: the dominant
// colour covers only 60 percent of it, so it is a dark part of the drawing, not
// the seam between two pictures. The fallback does not touch it and the page
// keeps its height.
void WebtoonSlicerTest::aShadedBandIsNotAnInkCut()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    QVector<quint8> dominant = flatDominant(4000, 30);
    QVector<quint8> neutral = flatDominant(4000, 10);
    for (int band = 118; band <= 124; ++band) {
        quiet[band] = 2;
        dominant[band] = 60;
        neutral[band] = 100;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    artwork.dominant = dominant;
    artwork.neutral = neutral;

    QCOMPARE(artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings()).size(), 1);
}

// The same narrow ink band in a page that already fits the limit: the fallback
// belongs to the page limit alone, so an ordinary page is never cut at it.
void WebtoonSlicerTest::aShortInkBandInAPageUnderTheLimitStaysWhole()
{
    const QVector<QSize> pages { QSize(800, 1500) };
    QVector<quint8> quiet = flatQuiet(1500, 120);
    QVector<quint8> dominant = flatDominant(1500, 30);
    QVector<quint8> neutral = flatDominant(1500, 10);
    for (int band = 43; band <= 49; ++band) {
        quiet[band] = 2;
        dominant[band] = 100;
        neutral[band] = 100;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(1500, 0);
    artwork.dominant = dominant;
    artwork.neutral = neutral;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, SliceSettings());
    QCOMPARE(slices.size(), 1);
}

// A caption in the middle of a panel: the dialogue separator wants eighty blank
// rows above its outline, but the rows there are the drawing itself (the reader's
// page 243). The margin may only come from blank rows, so the cut falls back to
// the balloon's own outline: the frame is whole on the lower page and no row of
// the picture is cut.
void WebtoonSlicerTest::paddingIsNeverTakenFromTheDrawing()
{
    const QVector<QSize> pages { QSize(800, 3000) };
    QVector<quint8> quiet = flatQuiet(3000, 120);
    QVector<quint8> dominant = flatDominant(3000, 30);
    QVector<quint8> pair = flatDominant(3000, 35);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(3000, 0);
    artwork[0].fill = flatDominant(3000, 120);
    for (int band = 1000 / kQuietBandRows; band < 1200 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        dominant[band] = 95;
        pair[band] = 85;
        artwork[0].fill[band] = 230;
    }
    for (int band = 2200 / kQuietBandRows; band < 2300 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork[0].paper[band] = 99;
    }
    TextRegion caption { 1050, 1150 };
    caption.frameTop = 1000;
    caption.frameBottom = 1200;
    artwork[0].balloons = { caption };

    const QVector<QVector<Gap>> gaps { { Gap { 2200, 2300, true, false } } };
    const auto slices = profileRun(pages, gaps, { quiet }, { dominant }, { pair }, { flatDominant(3000, 10) }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 3);
    // The balloon may be shaved on a row of its own fill - a frame edge carries
    // no edge evidence (G17, decisions/0027) - but no row of the drawing under
    // it is taken: the page ends inside the balloon, never past it.
    QVERIFY(slices.first().bands.last().bottom >= 1150);
    QVERIFY(slices.first().bands.last().bottom <= 1200);
    QVERIFY(qAbs(slices.at(1).bands.last().bottom - (2200 + SliceSettings().gapMarginPixels)) <= kQuietBandRows);
    QVERIFY(qAbs(slices.at(2).bands.first().top - (2300 - SliceSettings().gapMarginPixels)) <= kQuietBandRows);
}

// The 84-row dark ramp of a real page: one neutral tone, but its brightness climbs
// through the whole band ([17,21,28,34,42,48] over six bands), so it is the shadow
// on a sofa, not a break between two pictures. A drifting neutral band is a blank
// only when one end is flat long enough to hold a page edge, or when it is long
// enough that a page could not skip it.
void WebtoonSlicerTest::aDriftingNeutralRampIsNotAGap()
{
    EmptyBand ramp = profiledBand(1752, 1752 + 6 * kQuietBandRows, 34, { 17, 21, 28, 34, 42, 48 }, 22, 31, 37);
    ramp.neutral = 92;
    QCOMPARE(gapsOf({ ramp }, 11333, { }, 3).size(), 0);

    // The same tone with a long flat head is the black break of the next page: its
    // first 700 rows are one colour, so the page may end in it.
    QVector<int> profile(46, 0);
    profile[43] = 2;
    profile[44] = 11;
    profile[45] = 22;
    EmptyBand dark = profiledBand(6060, 6060 + 46 * kQuietBandRows, 28, profile, 0, 0, 0);
    dark.neutral = 99;
    const QVector<Gap> gaps = gapsOf({ dark }, 11333, { }, 3);
    QCOMPARE(gaps.size(), 1);
    QCOMPARE(gaps.first().top, 6060);
}

// A frame the detector grew over the drawing above a balloon: its top edge is
// 42 rows inside the picture, while the balloon's own white starts at 992 and the
// words at 1050. The turn may not use the frame edge there; it goes to the top of
// the white nearest the words, so the picture above stays whole and the words
// stay whole on the page below.
void WebtoonSlicerTest::theDialogueSeparatorEndsInTheWhiteAboveTheText()
{
    const QVector<QSize> pages { QSize(800, 1700) };
    QVector<quint8> quiet = flatQuiet(1700, 120);
    QVector<quint8> dominant = flatDominant(1700, 30);
    QVector<quint8> pair = flatDominant(1700, 35);
    QVector<quint8> neutral = flatDominant(1700, 10);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(1700, 0);
    artwork[0].fill = flatDominant(1700, 255);
    for (int band = 992 / kQuietBandRows; band <= 1247 / kQuietBandRows; ++band) {
        quiet[band] = 2;
        dominant[band] = 95;
        pair[band] = 85;
        neutral[band] = 95;
        artwork[0].paper[band] = 99;
        artwork[0].fill[band] = 255;
    }
    TextRegion caption { 1050, 1150 };
    caption.frameTop = 950;
    caption.frameBottom = 1250;
    artwork[0].balloons = { caption };

    const auto slices = profileRun(pages, QVector<QVector<Gap>>(), { quiet }, { dominant }, { pair }, { neutral },
                                   artwork, SliceSettings());
    QVERIFY(slices.size() >= 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY2(cut >= 992, qPrintable(QStringLiteral("cut at %1").arg(cut)));
    QVERIFY2(cut < 1050, qPrintable(QStringLiteral("cut at %1").arg(cut)));
    QCOMPARE(slices.at(1).bands.first().top, cut);
}

// The same shape, seen from the other side: no boundary may sit on the frame edge
// (950) or on its bottom (1250), because both are rows of the drawing.
void WebtoonSlicerTest::theDialogueSeparatorNeverUsesAFrameEdgeInsideADrawing()
{
    const QVector<QSize> pages { QSize(800, 1700) };
    QVector<quint8> quiet = flatQuiet(1700, 120);
    QVector<quint8> dominant = flatDominant(1700, 30);
    QVector<quint8> pair = flatDominant(1700, 35);
    QVector<quint8> neutral = flatDominant(1700, 10);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(1700, 0);
    artwork[0].fill = flatDominant(1700, 255);
    for (int band = 992 / kQuietBandRows; band <= 1247 / kQuietBandRows; ++band) {
        quiet[band] = 2;
        dominant[band] = 95;
        pair[band] = 85;
        neutral[band] = 95;
        artwork[0].paper[band] = 99;
        artwork[0].fill[band] = 255;
    }
    TextRegion caption { 1050, 1150 };
    caption.frameTop = 950;
    caption.frameBottom = 1250;
    artwork[0].balloons = { caption };

    const auto slices = profileRun(pages, QVector<QVector<Gap>>(), { quiet }, { dominant }, { pair }, { neutral },
                                   artwork, SliceSettings());
    QSet<int> boundaries;
    for (const BandedSlice &slice : slices) {
        boundaries.insert(slice.bands.first().top);
        boundaries.insert(slice.bands.last().bottom);
    }
    QVERIFY(!boundaries.contains(950));
    QVERIFY(!boundaries.contains(1250));
}

// G17. A frame the detector grew over the drawing above its balloon: the frame
// top sits well inside the picture while the balloon's own white starts below
// it. The blade may not follow the frame into the drawing; the only rows it may
// use are the balloon's white, or none.
void WebtoonSlicerTest::aFrameGrownOverTheDrawingIsNotAPageEdge()
{
    const OneBalloonPage book;
    const auto slices = book.run();
    QVERIFY(!slices.isEmpty());
    QVERIFY2(slices.first().bands.last().bottom >= 1248,
             qPrintable(QStringLiteral("cut at %1").arg(slices.first().bands.last().bottom)));
}

// B15. The same balloon, now with the position of its ink: the white rows carry
// exactly the two narrow sides of the outline. The row ink still counts them,
// but they are the balloon's own frame, not a stroke across it, so the blade may
// end in the middle of the white - the words stay whole below it and the drawing
// above is not cut.
void WebtoonSlicerTest::theBalloonWhiteTakesTheBladeBetweenItsOutline()
{
    OneBalloonPage book;
    book.withOutlineBins();
    const auto slices = book.run();
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY2(cut >= 1248, qPrintable(QStringLiteral("cut at %1").arg(cut)));
    QVERIFY2(cut < 1296, qPrintable(QStringLiteral("cut at %1").arg(cut)));
    QCOMPARE(slices.at(1).bands.first().top, cut);
}

// B15, the other half: every row of the white carries a wide group - a stroke
// drawn across the balloon. The outline is not the only ink there, so the page
// stays whole.
void WebtoonSlicerTest::aWideStrokeAcrossTheBalloonWhiteIsNotAPageEdge()
{
    OneBalloonPage book;
    book.withOutlineBins();
    for (int row = 1248; row < 1456; ++row) {
        book.artwork[0].inkBins[int(row / 4.0)] = 0x3FF0;
    }
    const auto slices = book.run();
    QCOMPARE(slices.size(), 1);
}

// A page that ends in the white above a balloon's words, inside a frame the
// detector grew: the page after the turn still opens at the measured blank, so
// the empty band is compressed exactly as before.
void WebtoonSlicerTest::aBlockEndInsideAFrameStillCompressesTheGap()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    QVector<quint8> dominant = flatDominant(4000, 30);
    QVector<quint8> pair = flatDominant(4000, 35);
    QVector<quint8> neutral = flatDominant(4000, 10);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(4000, 0);
    artwork[0].fill = flatDominant(4000, 255);
    // 1900..1949 is the drawing under the leaked frame edge; the white the balloon
    // starts in begins at 1950 and ends at 2300 (the frame is taller than its fill,
    // which is what a detector does), the words are at 2100..2200.
    for (int band = 2600 / kQuietBandRows; band <= 2949 / kQuietBandRows; ++band) {
        quiet[band] = 2;
        dominant[band] = 95;
        pair[band] = 85;
        neutral[band] = 95;
        artwork[0].paper[band] = 99;
        artwork[0].fill[band] = 255;
    }
    TextRegion caption { 2750, 2850 };
    caption.frameTop = 2550;
    caption.frameBottom = 3000;
    artwork[0].balloons = { caption };

    const QVector<QVector<Gap>> gaps { { Gap { 1000, 1100, true, false } } };
    const auto slices = profileRun(pages, gaps, { quiet }, { dominant }, { pair }, { neutral }, artwork,
                                   SliceSettings());
    QVERIFY(slices.size() >= 3);
    QVERIFY(qAbs(slices.first().bands.last().bottom - (1000 + SliceSettings().gapMarginPixels)) <= kQuietBandRows);
    QVERIFY(qAbs(slices.at(1).bands.first().top - (1100 - SliceSettings().gapMarginPixels)) <= kQuietBandRows);
    QCOMPARE(slices.at(1).bands.last().bottom, 2592);
    QCOMPARE(slices.at(2).bands.first().top, 2592);
}

// A real page: two framed balloons with a flat black seam between them, inside a
// page four times the limit. The seam is 54 rows of one ink tone (the white of the
// balloons takes the dominant share away), and it is the only place the page can
// turn. The frames may be cut; the words stay whole.
void WebtoonSlicerTest::anOverlongPageCutsAtADarkBandBetweenBalloons()
{
    const QVector<QSize> pages { QSize(800, 13000) };
    QVector<quint8> quiet = flatQuiet(13000, 120);
    QVector<quint8> dominant = flatDominant(13000, 30);
    QVector<quint8> neutral = flatDominant(13000, 10);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(13000, 0);
    artwork[0].fill = flatDominant(13000, 255);
    for (int band = 12304 / kQuietBandRows; band <= 12351 / kQuietBandRows; ++band) {
        quiet[band] = 5;
        dominant[band] = 30;
        neutral[band] = 98;
        artwork[0].fill[band] = 10;
    }
    artwork[0].dominant = dominant;
    artwork[0].neutral = neutral;
    TextRegion first { 12167, 12212 };
    first.frameTop = 12073;
    first.frameBottom = 12302;
    TextRegion second { 12459, 12553 };
    second.frameTop = 12356;
    second.frameBottom = 12657;
    artwork[0].balloons = { first, second };

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY2(cut > 12302, qPrintable(QStringLiteral("cut at %1").arg(cut)));
    QVERIFY2(cut < 12356, qPrintable(QStringLiteral("cut at %1").arg(cut)));
    QCOMPARE(slices.at(1).bands.first().top, cut);
}

// The same gap between two balloons, but the rows in it are the drawing (skin,
// a thigh, a shaded coat): the dominant tone is light, so it is not a seam and the
// page is left long instead of being cut in the middle of the picture.
void WebtoonSlicerTest::aBalloonGapOverADrawingIsNotACut()
{
    const QVector<QSize> pages { QSize(800, 13000) };
    QVector<quint8> quiet = flatQuiet(13000, 120);
    QVector<quint8> dominant = flatDominant(13000, 30);
    QVector<quint8> neutral = flatDominant(13000, 10);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(13000, 0);
    artwork[0].fill = flatDominant(13000, 255);
    for (int band = 12304 / kQuietBandRows; band <= 12351 / kQuietBandRows; ++band) {
        quiet[band] = 5;
        dominant[band] = 30;
        neutral[band] = 98;
        artwork[0].fill[band] = 180;
    }
    artwork[0].dominant = dominant;
    artwork[0].neutral = neutral;
    TextRegion first { 12167, 12212 };
    first.frameTop = 12073;
    first.frameBottom = 12302;
    TextRegion second { 12459, 12553 };
    second.frameTop = 12356;
    second.frameBottom = 12657;
    artwork[0].balloons = { first, second };

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 1);
}

// 101413: a page that is too long and carries a narrow black seam between two
// pictures. The seam is two bands tall (32 rows) and the white around it takes the
// dominant share away, so only the flat ink shape sees it. The edge layout says the
// picture above is not the picture below, so the page turns there.
void WebtoonSlicerTest::aDarkBandBetweenTwoDrawingsIsACut()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    QVector<quint8> dominant = flatDominant(4000, 30);
    QVector<quint8> neutral = flatDominant(4000, 10);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(4000, 0);
    artwork[0].fill = flatDominant(4000, 255);
    for (int band = 1888 / kQuietBandRows; band <= 1919 / kQuietBandRows; ++band) {
        quiet[band] = 5;
        dominant[band] = 30;
        neutral[band] = 98;
        artwork[0].fill[band] = 10;
    }
    artwork[0].dominant = dominant;
    artwork[0].neutral = neutral;
    const int bands = (4000 + kQuietBandRows - 1) / kQuietBandRows;
    artwork[0].structure = flatStructure(4000, 0);
    // Two pictures with different outlines, but neither band carries a border line
    // across half the width (43 percent of the slices): the step rule does not see
    // the seam, so the flat ink shape is the only pass that can cut it.
    for (int band = 0; band < bands; ++band) {
        for (int bin = 0; bin < kStructureBins; ++bin) {
            const bool above = band < 1888 / kQuietBandRows;
            const int first = above ? 0 : 6;
            const int last = above ? 6 : 12;
            artwork[0].structure[band * kStructureBins + bin] = (bin >= first && bin <= last) ? 120 : 0;
        }
    }

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 2);
    const int cut = slices.first().bands.last().bottom;
    QVERIFY2(cut >= 1888, qPrintable(QStringLiteral("cut at %1").arg(cut)));
    QVERIFY2(cut < 1920, qPrintable(QStringLiteral("cut at %1").arg(cut)));
}

// The same flat ink tone, but the edges above and below it belong to one drawing:
// a black coat, a shadow, a dark floor. The page is left long.
void WebtoonSlicerTest::blackClothingIsNotADarkBand()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    QVector<quint8> dominant = flatDominant(4000, 30);
    QVector<quint8> neutral = flatDominant(4000, 10);
    QVector<PageArtwork> artwork(1);
    artwork[0].paper = flatPaper(4000, 0);
    artwork[0].fill = flatDominant(4000, 255);
    for (int band = 1888 / kQuietBandRows; band <= 1919 / kQuietBandRows; ++band) {
        quiet[band] = 5;
        dominant[band] = 30;
        neutral[band] = 98;
        artwork[0].fill[band] = 10;
    }
    artwork[0].dominant = dominant;
    artwork[0].neutral = neutral;
    artwork[0].structure = flatStructure(4000, 0);
    const int bands = (4000 + kQuietBandRows - 1) / kQuietBandRows;
    for (int band = 0; band < bands; ++band) {
        for (int bin = 0; bin < kStructureBins; ++bin) {
            artwork[0].structure[band * kStructureBins + bin] = (bin <= 6) ? 120 : 0;
        }
    }

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, artwork, SliceSettings());
    QCOMPARE(slices.size(), 1);
}

// A12. A file page that carries nothing at all: every band is the page's own
// paper and no gap was measured, which is how a blank page of a black-paper book
// arrives. It may be shown with its margin or folded into a neighbour, but it
// must never come out as a page of no rows - and the rows of that file page must
// not vanish from the strip.
void WebtoonSlicerTest::anEntirelyBlankPageIsStillAPage()
{
    const QVector<QSize> pages { QSize(800, 3000), QSize(800, 3000), QSize(800, 3000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 120), flatQuiet(3000, 0), flatQuiet(3000, 120) };
    QVector<PageArtwork> artwork(3);
    for (int page = 0; page < int(pages.size()); ++page) {
        const bool blank = page == 1;
        artwork[page].paper = flatPaper(3000, blank ? 99 : 0);
        artwork[page].structure = flatStructure(3000, blank ? 0 : 120);
    }
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, artwork, settings);
    QVERIFY(!slices.isEmpty());
    bool blankPageShown = false;
    for (const BandedSlice &slice : slices) {
        QVERIFY2(slice.height() > 0, "a page of no rows was emitted");
        for (const Slice &band : slice.bands) {
            QVERIFY2(band.top < band.bottom, "a band of no rows was emitted");
            blankPageShown = blankPageShown || band.sourcePage == 1;
        }
    }
    QVERIFY2(blankPageShown, "the entirely blank file page was dropped from the strip");
}

// D10. The same page with compression on and no picture anywhere: every row is
// droppable blank. It must not compress to nothing - the reader needs a page of
// its own, a margin of its blank, or a fold into a neighbour.
void WebtoonSlicerTest::anEntirelyCompressiblePageIsNeverEmpty()
{
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 0) };
    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 99);
    SliceSettings settings;
    settings.maxPageAspect = 0;
    settings.gapMode = GapMode::Compress;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), quiet, { artwork }, settings);
    QVERIFY(!slices.isEmpty());
    int rows = 0;
    for (const BandedSlice &slice : slices) {
        QVERIFY2(slice.height() > 0, "the blank page compressed to a page of no rows");
        rows += slice.height();
    }
    QVERIFY2(rows > 0, "the blank page compressed to no rows at all");
}

// D14. A page of nothing at the end of a run is not a page.
//
// A window can start on the last drawing row before a blank the reader may drop
// (the page above already ended there). The margin of that blank is then the
// first piece of the window, and when every row below it is a blank the reader
// drops as well, the piece would only show the margin between two pages that
// are already gone. It is left out, and the caller ends the run there. A window
// that starts at its own first row keeps its page: a blank cover is still a
// page.
void WebtoonSlicerTest::aMarginOnlyTailIsNotAPage()
{
    const QVector<QSize> pages { QSize(800, 3000) };
    const QVector<QVector<quint8>> quiet { flatQuiet(3000, 0) };
    const QVector<QVector<Gap>> gaps { { Gap { 1000, 3000, true, false } } };
    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 99);

    const auto tail = sliceRun(pages, gaps, quiet, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                               QVector<QVector<quint8>>(), QVector<int>(), QVector<QPoint>(), 0, 0, 999,
                               SliceSettings(), nullptr, nullptr, { artwork });
    QVERIFY2(tail.isEmpty(), "the margin of a blank became a page of its own");

    const auto cover = sliceRun(pages, gaps, quiet, QVector<QVector<quint8>>(), QVector<QVector<quint8>>(),
                                QVector<QVector<quint8>>(), QVector<int>(), QVector<QPoint>(), 0, 0,
                                SliceSettings(), nullptr, nullptr, { artwork });
    QVERIFY2(!cover.isEmpty(), "a blank page at the start of the run lost its page");
}

// B3. A frame taller than two pages is the white panel a column of balloons sits
// on, not the outline of one balloon. Treating it as an owner prices the blank
// inside it as balloon fill, and the page then ends at the far edge of that fill
// instead of at the blank just below the drawing.
//
// The page has two clean blanks: one inside the frame (1200) and one outside it
// (3000). Only the inner one is within reach of the height the limit wants. The
// wide frame must leave it a blank; the compact frame may own it.
void WebtoonSlicerTest::aFrameWiderThanTwoPagesIsNotAnOwner()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    const int bands = (4000 + kQuietBandRows - 1) / kQuietBandRows;
    const int innerBand = 1200 / kQuietBandRows;
    const int innerEndBand = 1300 / kQuietBandRows;
    const int outerBand = 3000 / kQuietBandRows;
    const int outerEndBand = 3072 / kQuietBandRows;
    QVector<quint8> quiet = flatQuiet(4000, 120);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    for (int band = innerBand; band < innerEndBand; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    for (int band = outerBand; band < outerEndBand; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    // Three different drawings: each keeps its edges in its own third of the
    // slices, so a row in either blank is a boundary the slicer can use.
    artwork.structure = flatStructure(4000, 0);
    for (int band = 0; band < bands; ++band) {
        const int region = band >= outerBand ? 2 : (band >= innerBand ? 1 : 0);
        for (int bin = 0; bin < kStructureBins; ++bin) {
            const int own = bin / 6;
            artwork.structure[band * kStructureBins + bin] = own == region ? 120 : 0;
        }
    }
    TextRegion line { 900, 960 };
    SliceSettings settings;
    settings.maxPageAspect = 2.0;
    // Keep the blanks: this fixture is about which row may end the page, not
    // about what compression drops.
    settings.gapMode = GapMode::Keep;

    const auto boundaryIn = [](const QVector<BandedSlice> &slices, int low, int high) {
        for (const BandedSlice &slice : slices) {
            for (const Slice &band : slice.bands) {
                if (band.sourcePage != 0) {
                    continue;
                }
                if (band.top > low && band.top < high) {
                    return true;
                }
                if (band.bottom > low && band.bottom < high) {
                    return true;
                }
            }
        }
        return false;
    };

    // Wider than two pages (800 px wide): the frame is panel background. The blank
    // inside it stays a blank, so the page ends just after the drawing above it,
    // as it would at any other clean blank.
    PageArtwork wide = artwork;
    TextRegion wideLine = line;
    wideLine.frameTop = 600;
    wideLine.frameBottom = 2400;
    wide.balloons = { wideLine };
    const auto wideSlices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { wide }, settings);
    QVERIFY2(boundaryIn(wideSlices, 1200, 1240), "a frame wider than two pages was priced as balloon fill");

    // The same frame under two pages wide is an owner: its blank is balloon fill,
    // so the page goes to the far edge of the fill instead of ending at the blank
    // just below the drawing.
    PageArtwork compact = artwork;
    TextRegion compactLine = line;
    compactLine.frameTop = 800;
    compactLine.frameBottom = 1400;
    compact.balloons = { compactLine };
    const auto compactSlices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { compact }, settings);
    QVERIFY2(!boundaryIn(compactSlices, 1200, 1240), "a compact frame stopped owning the blank inside it");
    QVERIFY2(boundaryIn(compactSlices, 1280, 1296), "the page did not end at the far edge of the balloon fill");
}

// A frame the detector grew far beyond its words is a guess, not the balloon.
// Guarding it used to keep whole bands of a page from ever being compressed: on
// one book 77% of the frames are more than four lines taller than their words.
// The compression now guards the words plus the padding a balloon owns, so the
// band around the text is dropped and the text itself stays.
void WebtoonSlicerTest::aTallFrameDoesNotStopTheCompression()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    QVector<quint8> quiet = flatQuiet(4000, 120);
    for (int band = 1000 / kQuietBandRows; band < 2000 / kQuietBandRows; ++band) {
        quiet[band] = 0;
    }
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    for (int band = 1000 / kQuietBandRows; band < 2000 / kQuietBandRows; ++band) {
        artwork.paper[band] = 99;
    }
    TextRegion caption { 1200, 1300 };
    caption.frameTop = 600;
    caption.frameBottom = 2100;
    artwork.balloons = { caption };
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, settings);
    QCOMPARE(slices.size(), 1);
    const auto covered = [&slices](int row) {
        for (const Slice &band : slices.first().bands) {
            if (band.top <= row && band.bottom > row) {
                return true;
            }
        }
        return false;
    };
    // The words stay whole, and the blank on both sides of them is dropped.
    QVERIFY(covered(caption.top));
    QVERIFY(covered(caption.bottom - 1));
    QVERIFY(!covered(1600));
    QVERIFY(!covered(1900));
}

// A row the text detector missed still carries ink. The page's paper map calls it
// blank - it is paper to the colour measurement - and only the quiet profile sees
// the glyphs. A page edge there is the cut that shaved a line of display type, so
// the edge needs the quiet evidence and not just the colour.
void WebtoonSlicerTest::anInkRowIsNotAPageEdge()
{
    const QVector<QSize> pages { QSize(800, 3500) };
    QVector<quint8> quiet = flatQuiet(3500, 120);
    PageArtwork artwork;
    artwork.paper = flatPaper(3500, 0);
    // A white band between two drawings, and inside it a line of display type the
    // text detector missed: the band is the page's paper, so the colour map sees a
    // blank, and only the quiet profile sees the glyphs.
    for (int band = 1400 / kQuietBandRows; band < 1600 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    for (int band = 1480 / kQuietBandRows; band < 1520 / kQuietBandRows; ++band) {
        quiet[band] = 60;
    }
    SliceSettings settings;
    settings.maxPageAspect = 1.9;

    QVector<SliceOrigin> origins;
    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, settings, &origins);
    QVERIFY(slices.size() >= 2);
    for (int index = 1; index < origins.size(); ++index) {
        QVERIFY(origins.at(index).top < 1480 || origins.at(index).top >= 1520);
    }
}

// A page whose paper is black has a paper share of 0 on every band, so the paper
// test alone never calls its blanks blank: a band of black paper between two
// drawings used to be shown at full height. The page's own background tone is
// measurable from the quiet bands that agree on a dark neutral fill, and a band
// of it is blank like any other.
void WebtoonSlicerTest::aBlackPageCompressesItsOwnPaper()
{
    const QVector<QSize> pages { QSize(800, 2000) };
    QVector<quint8> quiet = flatQuiet(2000, 120);
    PageArtwork artwork;
    artwork.paper = flatPaper(2000, 0);
    artwork.dominant = flatDominant(2000, 60);
    artwork.fill = flatDominant(2000, 60);
    artwork.neutral = flatDominant(2000, 10);
    for (int band = 800 / kQuietBandRows; band < 1200 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.fill[band] = 10;
        artwork.dominant[band] = 95;
        artwork.neutral[band] = 90;
    }
    SliceSettings settings;
    settings.maxPageAspect = 0;

    const auto slices = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, settings);
    QCOMPARE(slices.size(), 1);
    QCOMPARE(slices.first().bands.size(), 2);
    QVERIFY(slices.first().bands.first().bottom <= 800 + 16);
    QVERIFY(slices.first().bands.last().top >= 1200 - 16);
}

// The row ink is the measurement's answer to "where is the stroke"; a page edge
// keeps one analysis row of clearance from it. Here the band profile is quiet
// everywhere (so the old rule would cut anywhere), but one stretch of rows
// carries a line. The blade has to miss that stretch by the pad.
void WebtoonSlicerTest::aPageEdgeKeepsItsDistanceFromAnInkedRow()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    const qreal scale = 4.0;
    QVector<quint8> quiet = flatQuiet(4000, 60);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    // One narrow band of paper (140 rows, too short to be dropped) in the middle
    // of a drawing: the only place a page this tall may end.
    for (int band = 1568 / kQuietBandRows; band < 1696 / kQuietBandRows; ++band) {
        quiet[band] = 0;
        artwork.paper[band] = 99;
    }
    QVector<quint8> ink = flatInk(4000, scale, 0);
    // Four analysis rows carry a stroke (stored rows 1600..1615), right where the
    // limit aims: 1600 on a 800 pixel page with an aspect of 2.
    for (int row = 1600; row < 1616; ++row) {
        ink[row / int(scale)] = 40;
    }
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    QVector<SliceOrigin> origins;
    inkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, { ink }, { scale }, settings, &origins);
    QVERIFY(!origins.isEmpty());
    bool cut = false;
    for (const SliceOrigin &origin : origins) {
        for (const int row : { origin.top, origin.bottom }) {
            if (row <= 0 || row >= 4000) {
                continue;
            }
            cut = true;
            // Four rows of pad around the inked analysis rows: the last clear
            // stored row is 1595 and the first one after the ink is 1616.
            QVERIFY2(row <= 1595 || row >= 1616,
                     qPrintable(QStringLiteral("a page edge at %1 (rule %2), inside the ink or its pad")
                                        .arg(row)
                                        .arg(int(origin.rule))));
        }
    }
    QVERIFY2(cut, "the page was not cut at all");
}

// The band profile keeps the smallest change of a 16-row slice, so a quiet band
// that holds one half of a busy 16 rows reads as busy, and a short one-tone run
// inside it was not a clean blank. The row ink says the run has no stroke on it,
// and that is enough to end the page there.
void WebtoonSlicerTest::rowInkFindsABlankTheBandProfileMissed()
{
    const QVector<QSize> pages { QSize(800, 4000) };
    const qreal scale = 4.0;
    const QVector<quint8> quiet = flatQuiet(4000, 60);
    PageArtwork artwork;
    artwork.paper = flatPaper(4000, 0);
    // A 32-row gap of one-tone paper inside a drawing: too short to be a gutter
    // of the page rule (three bands), long enough to be dropped once it is known
    // that no row carries a stroke.
    for (int band = 1600 / kQuietBandRows; band < 1632 / kQuietBandRows; ++band) {
        artwork.paper[band] = 99;
    }
    const QVector<quint8> ink = flatInk(4000, scale, 0);
    SliceSettings settings;
    settings.maxPageAspect = 2.0;

    const auto withoutInk = artworkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, settings);
    QCOMPARE(withoutInk.size(), 1);

    const auto withInk = inkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, { ink }, { scale }, settings);
    QVERIFY2(withInk.size() >= 2, "a page the row ink proves blank was left whole");
}

// A blank whose rows are one tone of the page is dropped, but only the rows with
// no stroke on them: the line the band profile could not see stays on the page,
// and the blank is dropped on both sides of it.
void WebtoonSlicerTest::aBlankWithAnInkedRowIsDroppedAroundIt()
{
    const QVector<QSize> pages { QSize(800, 3000) };
    const qreal scale = 4.0;
    const QVector<quint8> quiet = flatQuiet(3000, 0);
    PageArtwork artwork;
    artwork.paper = flatPaper(3000, 99);
    QVector<quint8> ink = flatInk(3000, scale, 0);
    for (int row = 1500; row < 1504; ++row) {
        ink[row / int(scale)] = 80;
    }
    SliceSettings settings;
    settings.maxPageAspect = 0;

    QVector<QPair<int, int>> compressed;
    const auto slices =
            inkRun(pages, QVector<QVector<Gap>>(), { quiet }, { artwork }, { ink }, { scale }, settings, nullptr,
                   &compressed);
    QCOMPARE(slices.size(), 1);
    QVERIFY(!compressed.isEmpty());
    bool before = false;
    bool after = false;
    for (const QPair<int, int> &run : compressed) {
        QVERIFY2(run.second <= 1500 || run.first >= 1504,
                 qPrintable(QStringLiteral("a dropped run %1..%2 covers the inked row").arg(run.first).arg(run.second)));
        before = before || run.second <= 1500;
        after = after || run.first >= 1504;
    }
    QVERIFY2(before && after, "the blank was not dropped on both sides of the row");
}

// A line of letters cut in two by the file boundary: the page above ends on the
// letters and the page below begins on the next line. The edge measurement sees
// two drawings meet at the seam and calls it a break; the text says otherwise,
// and a page edge there shaves the line.
void WebtoonSlicerTest::textThatTheFileBoundaryCutInTwoJoinsTheSeam()
{
    const QVector<TextRegion> above { TextRegion { 7527, 7564 } };
    const QVector<TextRegion> below { TextRegion { 9, 53 } };
    QVERIFY(textStraddlesSeam(above, 7564, below, 8719, kSeamTextRows));

    // The line ends well above the seam: the page is not shaving it.
    const QVector<TextRegion> aboveFar { TextRegion { 7400, 7440 } };
    QVERIFY(!textStraddlesSeam(aboveFar, 7564, below, 8719, kSeamTextRows));

    // The next page's text starts well below its top: two separate lines.
    const QVector<TextRegion> belowFar { TextRegion { 40, 90 } };
    QVERIFY(!textStraddlesSeam(above, 7564, belowFar, 8719, kSeamTextRows));

    // Only one side carries text: nothing proves the line continues.
    QVERIFY(!textStraddlesSeam(above, 7564, QVector<TextRegion>(), 8719, kSeamTextRows));
    QVERIFY(!textStraddlesSeam(QVector<TextRegion>(), 7564, below, 8719, kSeamTextRows));
}

// What the seam rule is allowed to re-cut: a seam that turns from one known
// answer into the other after the pages above it were published. A seam that was
// merely not measured is not a change -- nothing above it has been published,
// because a page waits for its window.
void WebtoonSlicerTest::changedSeamsAreStructural()
{
    // Two files that turn out to be one drawing: the page above was cut at the
    // file boundary it no longer ends at.
    QCOMPARE(changedSeams({ 0 }, { 1 }), QVector<int>({ 0 }));
    // One side was blank, and now the drawing continues.
    QCOMPARE(changedSeams({ 2 }, { 1 }), QVector<int>({ 0 }));
    // And the other way: one drawing turns out to be two files.
    QCOMPARE(changedSeams({ 1 }, { 0 }), QVector<int>({ 0 }));
    QCOMPARE(changedSeams({ 1 }, { 2 }), QVector<int>({ 0 }));

    // The same answer again is not a change, and so is a seam that was never
    // measured.
    QVERIFY(changedSeams({ 1 }, { 1 }).isEmpty());
    QVERIFY(changedSeams({ 0 }, { 0 }).isEmpty());
    QVERIFY(changedSeams({ -1 }, { 1 }).isEmpty());
    QVERIFY(changedSeams({ 1 }, { -1 }).isEmpty());
    // A seam that only lost its answer is not a structural change either.
    QVERIFY(changedSeams({ -1 }, { -1 }).isEmpty());

    // One entry per seam, and a pair the two vectors disagree about the length of
    // is compared up to the shorter one.
    QCOMPARE(changedSeams({ 0, 1, 2, -1 }, { 1, 1, 1, 0 }), QVector<int>({ 0, 2 }));
    QCOMPARE(changedSeams({ 0, 1, 1 }, { 1 }), QVector<int>({ 0 }));
    QCOMPARE(changedSeams(QVector<int>(), { 1, 0 }), QVector<int>());
}

namespace {

// A deterministic generator: a property failure has to be reproducible, so the
// seed is a constant here and nothing reads a global random source.
struct PropertyRandom {
    quint32 state = 0x5eed1234u;

    quint32 next()
    {
        state = state * 1664525u + 1013904223u;
        return state;
    }

    // Inclusive on both ends.
    int range(int low, int high) { return low + int(next() % quint32(high - low + 1)); }
};

bool insideAGap(const QVector<Gap> &gaps, int row)
{
    for (const Gap &gap : gaps) {
        if (row >= gap.top && row < gap.bottom)
            return true;
    }
    return false;
}

struct RandomPage {
    QSize size;
    QVector<QVector<Gap>> gaps;
    QVector<QVector<quint8>> quiet;
    QVector<PageArtwork> artwork;
    QVector<QVector<quint8>> ink;
    QVector<qreal> scale;
    QVector<Gap> blank;
};

// One page of a strip: a drawing with two to five clean blanks and ink everywhere
// else. The blanks are declared as measured gaps and as the page's own paper, so
// the page is internally consistent: an invariant can then be asserted without
// also asserting the fixture's arithmetic.
RandomPage aRandomPage(PropertyRandom &random)
{
    const qreal scale = 4.0;
    const int width = 800;
    const int height = 2000 + random.range(0, 3000);

    RandomPage page;
    page.size = QSize(width, height);
    page.scale = { scale };
    page.quiet = { flatQuiet(height, 120) };
    page.ink = { flatInk(height, scale, 0) };

    PageArtwork artwork;
    artwork.paper = flatPaper(height, 0);

    const int wanted = 2 + random.range(0, 3);
    int cursor = 160;
    for (int index = 0; index < wanted; ++index) {
        const int room = height - 320 - cursor;
        if (room < 200)
            break;
        const int start = cursor + random.range(0, room / 2);
        const int length = 48 + random.range(0, 320);
        if (start + length >= height - 160)
            break;

        const int first = start / kQuietBandRows;
        const int last = (start + length) / kQuietBandRows;
        for (int band = first; band <= last && band < page.quiet.first().size(); ++band) {
            page.quiet[0][band] = 0;
            artwork.paper[band] = 99;
        }
        // The declared blank is the rows the profile actually marks, not the rows
        // the generator asked for: a gap that stops in the middle of a band would
        // make the fixture disagree with itself.
        const int alignedTop = first * kQuietBandRows;
        const int alignedBottom = qMin(height, (last + 1) * kQuietBandRows);
        page.blank.append(Gap { alignedTop, alignedBottom, true, false });
        cursor = alignedBottom + 160;
    }

    // Ink on the drawing, never inside a declared blank: a blank with a stroke in
    // it is not a blank, and the fixture would then be asserting nothing.
    for (int row = 0; row + int(scale) <= height; row += int(scale)) {
        if (insideAGap(page.blank, row) || insideAGap(page.blank, row + int(scale) - 1))
            continue;
        if (random.range(0, 7) == 0)
            page.ink[0][row / int(scale)] = 40;
    }

    page.gaps = { page.blank };
    page.artwork = { artwork };
    return page;
}

QString bandsOf(const QVector<BandedSlice> &slices)
{
    QStringList result;
    for (const BandedSlice &slice : slices) {
        QStringList bands;
        for (const Slice &band : slice.bands)
            bands << QStringLiteral("%1:%2-%3").arg(band.sourcePage).arg(band.top).arg(band.bottom);
        result << bands.join(QLatin1Char(','));
    }
    return result.join(QLatin1Char(';'));
}

}

// A blade may land anywhere except on a row the measurement saw ink on. This is
// the invariant every other rule is allowed to narrow and none is allowed to
// widen, so it is asserted over random pages rather than over one fixture.
void WebtoonSlicerTest::aBandOutsideItsPageIsNotAUsableTable()
{
    // Given a table in the stored rows of one file page,
    const QVector<QSize> pages { QSize(800, 4000) };

    BandedSlice whole;
    whole.bands = { Slice { 0, 0, 2000 }, Slice { 0, 2000, 4000 } };
    QVERIFY(cutTableFitsPages({ whole }, pages));

    // When a band reaches past the page, or is empty, or names a page the file
    // does not have,
    BandedSlice past;
    past.bands = { Slice { 0, 3000, 4600 } };
    QVERIFY(!cutTableFitsPages({ past }, pages));

    BandedSlice emptyBand;
    emptyBand.bands = { Slice { 0, 1200, 1200 } };
    QVERIFY(!cutTableFitsPages({ emptyBand }, pages));

    BandedSlice noPage;
    noPage.bands = { Slice { 3, 0, 100 } };
    QVERIFY(!cutTableFitsPages({ noPage }, pages));

    BandedSlice noBands;
    QVERIFY(!cutTableFitsPages({ noBands }, pages));

    // Then it is refused instead of being clamped where the picture is built.
    // A table that goes back to a page the book has left is refused as well.
    const QVector<QSize> twoPages { QSize(800, 1000), QSize(800, 1000) };
    BandedSlice second;
    second.bands = { Slice { 1, 0, 100 } };
    BandedSlice first;
    first.bands = { Slice { 0, 0, 100 } };
    QVERIFY(cutTableFitsPages({ first, second }, twoPages));
    QVERIFY(!cutTableFitsPages({ second, first }, twoPages));
    // Two pages of one file page that claim the same rows overlap: a bad layer
    // answer is refused instead of becoming a table whose next join is blocked.
    BandedSlice overlappingFirst;
    overlappingFirst.bands = { Slice { 0, 0, 700 } };
    BandedSlice overlappingSecond;
    overlappingSecond.bands = { Slice { 0, 500, 900 } };
    QVERIFY(!cutTableFitsPages({ overlappingFirst, overlappingSecond }, twoPages));

    // A page whose size was never measured cannot prove a band is inside it.
    const QVector<QSize> unmeasured { QSize() };
    QVERIFY(!cutTableFitsPages({ whole }, unmeasured));
}

void WebtoonSlicerTest::propertyCutsNeverTouchInk()
{
    PropertyRandom random;
    for (int round = 0; round < 120; ++round) {
        const RandomPage page = aRandomPage(random);
        const int height = page.size.height();
        const qreal scale = page.scale.first();
        SliceSettings settings;
        settings.maxPageAspect = 1.9;
        settings.minPanelAspect = 0.45;

        QVector<SliceOrigin> origins;
        inkRun({ page.size }, page.gaps, page.quiet, page.artwork, page.ink, page.scale, settings, &origins);
        QVERIFY(!origins.isEmpty());

        for (const SliceOrigin &origin : origins) {
            for (const int row : { origin.top, origin.bottom }) {
                if (row <= 0 || row >= height)
                    continue;
                const int cell = int(row / scale);
                QVERIFY(cell >= 0 && cell < page.ink.first().size());
                QVERIFY2(page.ink.first().at(cell) == 0,
                         qPrintable(QStringLiteral("round %1: a page edge at %2 (rule %3) sits on an inked row")
                                            .arg(round)
                                            .arg(row)
                                            .arg(int(origin.rule))));
            }
        }
    }
}

// I4 over random pages: every row is either shown by exactly one band or dropped
// inside a blank. A row that disappears outside a blank is the geometry layer
// hiding a wrong cut, which is what the restore path used to do.
void WebtoonSlicerTest::propertySlicesTileThePage()
{
    PropertyRandom random;
    for (int round = 0; round < 120; ++round) {
        const RandomPage page = aRandomPage(random);
        const int height = page.size.height();
        SliceSettings settings;
        settings.maxPageAspect = 1.9;

        QVector<QPair<int, int>> dropped;
        const auto slices = inkRun({ page.size }, page.gaps, page.quiet, page.artwork, page.ink, page.scale,
                                   settings, nullptr, &dropped);

        QVector<bool> shown(height, false);
        for (const BandedSlice &slice : slices) {
            QVERIFY(!slice.bands.isEmpty());
            for (const Slice &band : slice.bands) {
                QVERIFY2(band.bottom > band.top, "an empty band");
                QVERIFY(band.top >= 0 && band.bottom <= height);
                for (int row = band.top; row < band.bottom; ++row) {
                    QVERIFY2(!shown.at(row), qPrintable(QStringLiteral("round %1: row %2 is shown twice").arg(round).arg(row)));
                    shown[row] = true;
                }
            }
        }
        // Whatever is not shown was compressed, and only a blank may be
        // compressed: a row that vanishes outside a declared blank is the geometry
        // layer hiding a wrong cut, which is what the restore path used to do.
        for (int row = 0; row < height; ++row) {
            if (shown.at(row))
                continue;
            QVERIFY2(insideAGap(page.blank, row),
                     qPrintable(QStringLiteral("round %1: row %2 vanished outside any blank").arg(round).arg(row)));
        }
        // The runs the slicer says it compressed are blanks too.
        for (const QPair<int, int> &run : dropped) {
            QVERIFY(run.second > run.first);
            for (int row = run.first; row < run.second; ++row) {
                QVERIFY2(insideAGap(page.blank, row),
                         qPrintable(QStringLiteral("round %1: the slicer compressed row %2, outside any blank").arg(round).arg(row)));
            }
        }
    }
}

// I7: the same measurement cut twice is the same cut. Nothing here is allowed to
// depend on a previous run, on a thread or on the order pages arrived in.
void WebtoonSlicerTest::propertyTheSameMeasurementCutsTheSameWay()
{
    PropertyRandom random;
    for (int round = 0; round < 60; ++round) {
        const RandomPage page = aRandomPage(random);
        SliceSettings settings;
        settings.maxPageAspect = 1.9;

        const auto first = inkRun({ page.size }, page.gaps, page.quiet, page.artwork, page.ink, page.scale, settings);
        const auto second = inkRun({ page.size }, page.gaps, page.quiet, page.artwork, page.ink, page.scale, settings);
        QCOMPARE(bandsOf(second), bandsOf(first));
    }
}

// The rule set is supposed to be blind to paper colour: the same page printed on
// black paper has to be cut at the same rows. Tuning that works on one book and
// breaks on the other is the single most expensive class of change in this
// feature, so it is asserted rather than remembered.
void WebtoonSlicerTest::propertyTheInvertedPaperKeepsTheCuts()
{
    const int width = 800;
    const int height = 4000;
    // Two gutters, in the band range the measurement would report them.
    const QVector<QPair<int, int>> gutters { { 75, 78 }, { 170, 173 } };

    // The same page as the measurement reports it on white paper and on black
    // paper. A black page has no paper share at all, so its own tone arrives
    // through `neutral`; that is a difference of the measurement, not of the cut.
    QVector<quint8> quiet = flatQuiet(height, 120);

    PageArtwork white;
    white.paper = flatPaper(height, 0);
    white.dominant = flatDominant(height, 30);
    white.fill = flatPaper(height, 0);

    PageArtwork black;
    black.paper = flatPaper(height, 2);
    black.dominant = flatDominant(height, 30);
    black.fill = flatPaper(height, 6);
    black.neutral = flatDominant(height, 100);

    for (const QPair<int, int> &gutter : gutters) {
        for (int band = gutter.first; band <= gutter.second; ++band) {
            white.dominant[band] = 95;
            white.fill[band] = 240;
            black.dominant[band] = 96;
            black.fill[band] = 12;
        }
    }

    SliceSettings settings;
    settings.maxPageAspect = 1.9;

    const auto cutRows = [height](const QVector<SliceOrigin> &origins) {
        QVector<int> rows;
        for (const SliceOrigin &origin : origins) {
            if (origin.top > 0 && origin.top < height)
                rows.append(origin.top);
        }
        return rows;
    };

    QVector<SliceOrigin> whiteOrigins;
    artworkRun({ QSize(width, height) }, QVector<QVector<Gap>>(), { quiet }, { white }, settings, &whiteOrigins);
    QVector<SliceOrigin> blackOrigins;
    artworkRun({ QSize(width, height) }, QVector<QVector<Gap>>(), { quiet }, { black }, settings, &blackOrigins);

    QVERIFY2(whiteOrigins.size() >= 2, "the white page was not cut at all");
    QCOMPARE(cutRows(blackOrigins), cutRows(whiteOrigins));
}

// A book is opened on one page: its run is the only table the first paint needs.
// The rest is cut afterwards, so the page on screen never waits for the book.
void WebtoonSlicerTest::theRunOnScreenIsCutFirst()
{
    // Given four runs starting at pages 0, 3, 9 and 14, all waiting to be cut,
    // When the page on screen is 9,
    // Then the run that holds it is the first one handed out.
    const QVector<int> starts { 0, 3, 9, 14 };
    const QVector<bool> pending(4, true);

    const QVector<int> order = cutOrder(starts, pending, 9);

    QCOMPARE(order.size(), 4);
    QCOMPARE(order.first(), 9);
}

void WebtoonSlicerTest::theRunsNearestItFollow()
{
    // Given the run on screen has already been cut,
    // When the remaining runs are ordered,
    // Then the nearest one comes first, a run that is not waiting is skipped,
    // and a tie goes to the lower page.
    const QVector<int> starts { 0, 3, 9, 14 };
    QVector<bool> pending(4, true);
    pending[0] = false;
    pending[2] = false;

    const QVector<int> order = cutOrder(starts, pending, 9);

    QCOMPARE(order, (QVector<int> { 14, 3 }));

    QVector<bool> all(4, true);
    QCOMPARE(cutOrder(starts, all, 9), (QVector<int> { 9, 14, 3, 0 }));
    // The runs at 0 and 14 are equally far from 7: the lower one goes first.
    QCOMPARE(cutOrder(starts, all, 7), (QVector<int> { 9, 3, 0, 14 }));
}

QTEST_APPLESS_MAIN(WebtoonSlicerTest)

#include "main.moc"

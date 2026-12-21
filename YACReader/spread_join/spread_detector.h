#ifndef SPREAD_DETECTOR_H
#define SPREAD_DETECTOR_H

#include <QImage>
#include <QSize>
#include <QVector>

// spread-join: detection half of "join page manga spreads".
//
// Everything here is a pure function of the pages, so it can be tested without a
// comic, a window or the settings. The pages are analysed in the orientation they
// are stored in: the viewer rotation is applied later, by the renderer, and never
// enters the detection.

namespace SpreadJoin {

// How eager the paper-margin model is to join. The overlap model is unaffected:
// a shared strip is exact pixels, so there is nothing to be eager about.
//
//   Strict   - only sure joins: a missed spread over a false join.
//   Balanced - the reader default: the paper slots that pass here are real.
//   Loose    - the old thresholds, kept for books that are known to be missed.
//   Custom   - balanced thresholds; the label only says the reader changed
//              something that is not a preset.
//
// The stored integer is the QSettings value; the DetectorParams defaults stay
// Loose so the detector tests keep testing the most eager behaviour without
// naming a level.
enum class Sensitivity : quint8 {
    Strict = 0,
    Balanced = 1,
    Loose = 2,
    Custom = 3
};

// What is known about the pair formed by page i and page i+1.
//
// Unknown and NotSpread are different on purpose: an unscanned pair must not be
// read as "these two pages are not a spread", or the grouping would change for
// pages the background scan has not reached yet.
enum class PairState : quint8 {
    Unknown,
    NotSpread,
    Spread
};

// The stored size of a page. Double page mode pairs two pages that are taller
// than wide in storage: rotating the viewer does not change that, it only swaps
// width and height in the decoded buffer.
struct PageShape {
    int width = 0;
    int height = 0;
    bool known = false;

    bool portrait() const
    {
        return known && width > 0 && height > width;
    }
};

// Which page holds the left half of the picture once the two are joined.
//
// The detector reads this from the pixels, so it is not the reading direction:
// the same comic can pair one spread left to right and the next one right to
// left, because the pages were exported in the order they were drawn rather
// than the order they are bound. Joining is about showing the artwork whole, so
// this wins over the manga setting whenever a spread is found.
enum class SeamSide : quint8 {
    None = 0,
    AOnLeft, // page A's right edge meets page B's left edge
    BOnLeft // page B's right edge meets page A's left edge
};

struct SpreadAnalysis {
    bool continuous = false;
    float score = 0.0f;
    // Pixels to take off the inner edge of each page, in stored page pixels.
    // trimA is the inner edge of page A - its right edge when A is on the left,
    // its left edge when B is on the left; trimB is the inner edge of page B.
    int trimA = 0;
    int trimB = 0;
    // Pixels the two files share when the export duplicated the seam: the inner
    // edges carry the same `overlap` pixels, so the joined picture is
    // `widthA + widthB - overlap` wide. Stored page pixels (both pages are
    // required to have the same width within 2%). Zero means no overlap was
    // measured.
    int overlap = 0;
    SeamSide seamSide = SeamSide::None;
    bool aHasContent = false;
    bool bHasContent = false;
    // Diagnostics, kept so the constants can be tuned against real samples.
    float seamDifference = 0.0f;
    float localDifference = 0.0f;
    float correlation = 0.0f;
    // Correlation of the vertical gradient of the two edge columns: it looks at
    // the shapes crossing the seam instead of the overall brightness trend.
    float gradientCorrelation = 0.0f;
    float ratio = 0.0f;
    // How much the content column of each page differs from the closest column
    // inside that same page. A periodic background (squared paper, screentone)
    // repeats itself, and then a matching edge means nothing.
    float repeatA = 255.0f;
    float repeatB = 255.0f;
};

// One reading order of a pair, with the geometry measured for that order.
//
// The automatic verdict only needs the winning order, but a manual join lets the
// reader pick either one. Flipping the side must not reuse trims measured on the
// opposite edges, so both orders are measured and kept.
struct SeamCandidate {
    SpreadAnalysis analysis;
    // True when at least one inner edge carried enough artwork to measure a
    // paper margin. A candidate with no content still has valid (possibly zero)
    // trims: the paper columns are found before the content test.
    bool measured = false;
};

struct SeamCandidates {
    SeamCandidate aOnLeft;
    SeamCandidate bOnLeft;
    // The side the automatic verdict takes, or None when neither order passes.
    SeamSide preferred = SeamSide::None;
};

struct DetectorParams { // The pages are downscaled to this height before the overlap search runs.
    // It has to stay high: a real spread shares about 4.5% of its width, which
    // is 33 columns at 1024 but only 17 at 512. The rounding error of 512 is
    // enough to take a true spread from a mean difference of 2.8 to 9.3.
    int analysisHeight = 1024;
    // The older seam and paper-margin measurement keeps its own scale: its
    // thresholds were calibrated at 256 and raising the resolution would retune
    // every one of them.
    int legacyAnalysisHeight = 256;
    // Width of the strip read just inside the paper margin, relative to page width.
    qreal bandFraction = 0.03;
    int minBandWidth = 2;
    // Never take more than this much off a page: anything beyond is artwork. It
    // also bounds how far the paper margin search goes, so a page with a very
    // wide inner margin is left alone instead of being cut into.
    qreal maxTrimFraction = 0.10;
    // Overlap search: a digitised spread can share a few percent of its width
    // between the two files. The shared strip has to be at least
    // `minOverlapBandFraction` wide to be measurable; below that a handful of
    // columns would match by accident. `maxOverlapFraction` is the only bound
    // the reader can change (Settings ▸ Image options), 0 turns the overlap
    // model off.
    qreal maxOverlapFraction = 0.12;
    qreal minOverlapBandFraction = 0.015;
    // A real overlap carries the same pixels twice, so the mean difference stays
    // under a couple of levels. Paper hitting paper scores even lower, which is
    // why the band also has to hold artwork: a grayscale range of 100 separates
    // true spreads (196 and up) from paper collisions (47 and below).
    double maxOverlapMae = 5.0;
    int minOverlapBandRange = 100;
    // A column/strip whose grayscale range stays below this is paper.
    int uniformRange = 24;
    int paperMinLevel = 235;
    int paperMaxRange = 12;
    // Two pages that look the same overall are a duplicated page, not two halves.
    int duplicateDifference = 8;
    // Gates and score of the seam comparison. The gradient correlation is the
    // structural one: neighbouring columns of one picture share their shape,
    // while unrelated pages do not even when their brightness happens to match.
    // The defaults are the Loose preset; the reader picks with
    // detectorParamsForSensitivity().
    qreal minGradientCorrelation = 0.18;
    qreal maxRatio = 1.90;
    int maxSeamDifference = 72;
    qreal minScore = 0.55;
    // An edge that repeats inside its own page is a texture, not a picture cut
    // in two: squared paper and screentone both match the other page by accident.
    qreal minRepeatDistance = 2.0;
    int repeatSearchDistance = 24;
    // Share of the page height the edge column must carry artwork on to count as
    // content. A single dark speck is not a seam crossing.
    int minContentRowsPercent = 10;
    // A page this much taller than wide cannot be one half of a spread: the two
    // halves of a spread are portrait, roughly 2:3. A webtoon strip is 1:12, and
    // decoding it for the seam search is what kept the background scan on one
    // core for minutes. The header is enough to reject it.
    qreal maxSpreadHalfAspect = 2.5;
};

// Whether a page of this stored size is worth decoding for the seam search.
//
// False means "this page can never be paired": it is a vertical strip (aspect
// above `maxSpreadHalfAspect`) or wider than tall, which `buildUnits` never
// pairs either. The scan still reports the shape of such a page, so the
// grouping knows it exists; it just skips the decode.
bool couldBeSpreadHalf(const QSize &storedSize, const DetectorParams &params = DetectorParams());

// Measures whether page B continues page A, that is, whether the inner edges of
// the two pages come from one picture.
//
// Two models are tried, in this order:
//
// 1. The pages were split with paper between them. The paper margin is measured
//    on both orientations - A's right against B's left, and B's right against
//    A's left - and the columns just inside it are compared. Both are needed:
//    a right-to-left scan stores its halves in reading order, so the left half
//    is the second file. The direction that passes with the higher score wins.
// 2. The pages share a strip: both files carry the same pixels near the seam,
//    so the right edge of one page matches the left edge of the other after
//    shifting one by the overlap. Both directions are tried, so the order of
//    the two files does not have to match the order they should be shown in.
//
// `seamSide` reports which page holds the left half. `overlap` is zero for the
// first model and the shared width in stored pixels for the second.
//
// `sourceSizeA`/`sourceSizeB` are the stored sizes. They matter when the images
// passed in are already downscaled: the trims and the overlap are reported in
// stored pixels. Pass invalid sizes to use the image sizes as they are.
SpreadAnalysis analyzeHorizontalSeam(const QImage &pageA, const QImage &pageB,
                                     const QSize &sourceSizeA = QSize(),
                                     const QSize &sourceSizeB = QSize(),
                                     const DetectorParams &params = DetectorParams());

// Measures both reading orders of the pair. `analyzeHorizontalSeam()` is the
// automatic verdict; a manual join uses these candidates so the reader's chosen
// side gets the trims measured on its own edges.
SeamCandidates analyzeSeamCandidates(const QImage &pageA, const QImage &pageB,
                                     const QSize &sourceSizeA = QSize(),
                                     const QSize &sourceSizeB = QSize(),
                                     const DetectorParams &params = DetectorParams());

// The detector parameters for one sensitivity level. `maxOverlapFraction` is
// the reader's own setting (0 turns the overlap model off) and is copied in
// untouched; the level only moves the paper-margin gates. Custom currently
// returns the balanced thresholds.
DetectorParams detectorParamsForSensitivity(Sensitivity level, qreal maxOverlapFraction = 0.12);

// The reader's sensitivity from its stored integer, with unknown values read as
// Balanced.
Sensitivity sensitivityFromInt(int value);

// Turns "which adjacent pages form a spread" into the page grouping of double
// page mode. `pairs` has one entry per adjacent pair, so its size is
// `pages.size() - 1` (or less, when only a prefix has been scanned).
//
// A page steps aside on its own when the pair after it is a spread, which is how
// (1,2)(3)(4,5)(6,7) comes out of pages 1..7 with 4 and 5 being a spread.
// Without any spread the result is exactly the grouping the reader had before:
// covers alone (when `coverAlone`), then pairs of portrait pages.
//
// `forcedPairs` holds the first page of every pair the reader joined by hand.
// Those pairs are made whatever the page shapes are: the reader asked for them,
// and a forced join has to work on landscape pages and on pages the scan has not
// reached yet.
QVector<QVector<int>> buildUnits(const QVector<PageShape> &pages,
                                 const QVector<PairState> &pairs,
                                 bool coverAlone,
                                 const QVector<int> &forcedPairs = QVector<int>());

} // namespace SpreadJoin

#endif // SPREAD_DETECTOR_H

#ifndef WEBTOON_DETECTOR_H
#define WEBTOON_DETECTOR_H

#include <QImage>
#include <QSize>
#include <QVector>

namespace Webtoon {

// Version of the seam rule. A seam sampled by an older rule is measured again
// instead of trusted: the answer changes the page grouping, so it must not be
// carried across a rule change. 1 was the single-row comparison; 3 made a blank
// side a page boundary; 4 decided a seam by the distance from it to the nearest
// content row on each side, and measured the empty bands from edges instead of
// from a palette; 5 fixed the colour stored for an empty band; 6 stores how much
// a band drifts in brightness instead of rejecting it, so the tolerance is a
// setting applied when the pages are cut; 7 also stores a coarse profile of the
// band, so a flat end of a drifting band can still be a cut; 8 stores the
// dominant-colour profile of the page, so a dialogue frame can be told from a
// small drawing; 9 also stores the share of the two largest colours, so a burst
// drawn as speed lines around a balloon is recognised as dialogue too; 10 also
// stores the share of paper and ink together, so a burst that is neither one fill
// nor two coarse colours is dialogue, and an empty band that drifts in brightness
// while staying one neutral tone is still blank. 11 keeps a band that has no
// edges though it is not one colour, and stores how much of it is one colour, so
// a textured or slightly graded white area is a place a page may end even though
// its rows are never dropped. 12 also stores the balloons the text detector
// found (a cut never crosses one) and a coarse edge layout per band, which says
// whether the same drawing continues across a row. 13 protects the text of a
// balloon instead of its frame (a cut may cross the fill, never a letter),
// tightens the detector so a smooth figure is not read as dialogue, and stores
// the signature that tells a drawing that continues from the boundary between two
// pictures. 14 also stores the share of each band that is the paper of the page:
// the gutter between two pictures even when a balloon sits in it. 16 replaces the
// mean grey of eight slices with the horizontal edge energy of sixteen: a drawing
// that shades keeps its edges, and two pictures of one scene stop looking alike.
// 17 reads white lettering on a black frame as dialogue too: the text detector
// runs on the inverted page as well. 21 keeps the ink of each analysis row beside
// the band profiles: the smallest change in a 16-row band cannot say which row
// the stroke is on, and the page rules need that row to keep a page edge off it.
// 22 counts the strong pixel steps of a row instead of taking a share of its
// columns: a hairline is under one percent of a 192 pixel row, so a share
// threshold low enough to see it also sees the ringing of a JPEG. 23 joins a
// seam whose bands correlate like one drawing even when a brightness shift
// pushes the mean difference just over the strict threshold. 24 also requires
// the two column profiles to correlate on that path: a flat side has no shape
// to match.
constexpr int kAnalysisVersion = 24;

// What matters about one source page: it is enough to decide the comic kind and
// to build the slice table, and it can be read from the page header without
// decoding it.
struct PageShape {
    int width = 0;
    int height = 0;

    bool isValid() const { return width > 0 && height > 0; }
    QSize size() const { return QSize(width, height); }
    qreal aspect() const { return height > 0 ? qreal(height) / width : 0; }
};

struct Detection {
    bool webtoon = false;
    qreal tallFraction = 0;
    qreal shortFraction = 0;
    qreal sameWidthFraction = 0;
    // Fraction of the measured page pairs whose bottom and top bands continue
    // each other. 0 when no pair could be measured.
    qreal seamContinuity = 0;
    int measuredPairs = 0;
    // How many pairs the caller asked to be measured for this decision. The seam
    // only decides when every one of them answered: a pair that could not be
    // read (a corrupt page) is `Unknown`, and a couple of continuous pairs beside
    // it is not the same evidence as a full sample. 0 means the caller did not
    // say how many it sampled: `detect` then reads the list it passed as the
    // whole sample (the pre-H20 call), while `Render` treats it as no sample at
    // all.
    int pairsAsked = 0;

    bool seamSampleConfirmed() const { return pairsAsked > 0 && measuredPairs >= pairsAsked; }
};

// What the seam between two consecutive pages is.
//
// `Continue` is the case the detector was written for: the bottom row of the
// first page and the top row of the second are two halves of one picture.
// `Blank` is the case a webtoon makes all the time: one side (or both) is a flat
// margin, so nothing can be misaligned and the pages may still be read as one
// strip. `Break` is two drawings that do not meet. `Unknown` was never sampled.
enum class Seam : qint8 {
    Unknown = -1,
    Break = 0,
    Continue = 1,
    Blank = 2,
};

// Measures the seam. Two blank bands are `Blank`, not `Continue`: they say
// nothing about the artwork, which is what `detect` cares about.
Seam seamState(const QImage &previous, const QImage &next, qreal *difference = nullptr);

// Whether the bottom band of `previous` continues into the top band of `next`.
// Both are small downscaled copies of consecutive source pages, so the bands
// carry the colour layout rather than exact pixels.
bool seamContinues(const QImage &previous, const QImage &next, qreal *difference = nullptr);

// Decides whether the pages are one long webtoon split into files or ordinary
// page-manga pages. `pairsKnown[i]` describes the pair (i, i + 1): 1 when the
// bands continue, 0 when they do not, 2 when one side is blank, -1 when that
// pair was not measured. Only `Continue` counts as evidence: a margin says
// nothing either way. Anything that is not clearly a webtoon stays a page
// manga: reading a page manga as slices is worse than reading a webtoon one page
// at a time. `pairsAsked` is how many pairs the caller sampled for this
// decision; when a sampled pair is still `Unknown`, the seam evidence is not
// confirmed and cannot make the book a webtoon.
Detection detect(const QVector<PageShape> &pages, const QVector<int> &pairsKnown = QVector<int>(),
                 int pairsAsked = 0);

} // namespace Webtoon

#endif // WEBTOON_DETECTOR_H

#ifndef WEBTOON_STATE_H
#define WEBTOON_STATE_H

#include "webtoon_background.h"
#include "webtoon_slicer.h"
#include "webtoon_user_layer.h"

#include <QByteArray>
#include <QPoint>
#include <QSize>
#include <QVector>

namespace Webtoon {

// The version of the rule that turns a measured page into pages. Bump it
// whenever a change moves the cut rows: a cache written by another version is
// ignored (see `webtoon_cache.cpp`), and the hand-made cuts of the old version
// are dropped, because a mark names a row of a file page and that row means
// another drawing under another rule. A cut the reader did not make is worse
// than no cut at all: it is hidden state that silently changes every page.
constexpr int kSlicingVersion = 36;

// The version of the content blob (`encodeContent`/`decodeContent`), the
// measurement of every page. Bump it when the encoding or the meaning of a field
// changes, not when the cutting rule does: a reader that cannot decode a blob
// measures the book again instead of guessing.
constexpr quint32 kContentVersion = 22;

// A page the reader turned or mirrored: (page of the file, row that was at the
// top of the slice, orientation). Storing the row rather than the slice number
// keeps the transform on the same drawing after the book is cut again. The
// orientation is the value `webtoon_transform.h` composes from the panel buttons:
// 0 is upright, 1 is 90 degrees clockwise, and bit 2 mirrors the page.
struct TransformMark {
    qint32 page = 0;
    qint32 row = 0;
    quint8 transform = 0;

    bool operator==(const TransformMark &other) const
    {
        return page == other.page && row == other.row && transform == other.transform;
    }
    bool operator!=(const TransformMark &other) const { return !(*this == other); }
};

// What the reader learned about one comic, so it does not have to be measured
// again: whether it is a webtoon, how its pages are shaped, whether every page
// has been measured, which adjacent pages continue each other, and where the
// drawings inside a page begin and end.
// `sizes` has one entry per page of the file; an invalid size means that page
// has not been measured yet (the reader can still be reading a book whose last
// pages it never reached). `joins` has one entry per adjacent pair: 1 when the
// bottom of a page continues into the top of the next one, 0 when it does not,
// 2 when one side is blank (nothing to align, so the pages still read as one
// strip), -1 when that seam was never sampled.
//
// `bands` and `quiet` are the content measurement of each page, in the stored
// coordinates of that page. The empty bands are what lets the slicer cut
// between drawings instead of on a fixed grid, and their colour is what the
// background window lists. `contentMeasured` says which pages have them; a page
// that could not be decoded is still marked measured (with empty data) so the
// background sweep does not try it forever.
struct State {
    bool decided = false;
    bool webtoon = false;
    bool complete = false;
    qreal aspect = 1.4;
    QVector<QSize> sizes;
    QVector<qint8> joins;
    QVector<QVector<EmptyBand>> bands;
    QVector<QVector<quint8>> quiet;
    // The share of each `kQuietBandRows` slice that is one coarse colour, in
    // percent: 100 is a flat fill, a shaded drawing is much lower. It is what
    // tells a dialogue frame from a small drawing without reading the page again.
    QVector<QVector<quint8>> dominant;
    // The share of the two largest coarse colours together, in percent. A burst
    // drawn as black speed lines around a white balloon is not one fill, so the
    // profile above does not see it; the pair does. Stored beside it so the same
    // measurement answers both questions.
    QVector<QVector<quint8>> dominantPair;
    // The share of paper and ink together, in percent: pixels whose three
    // channels agree and sit near white or near black. It catches a burst that
    // is neither one fill nor exactly two coarse colours, and it is the tone an
    // empty band is made of when its brightness drifts.
    QVector<QVector<quint8>> neutral;
    // The balloons, bursts and caption bars the built-in text detector found, in
    // stored rows: the regions a cut must not cross. A page the measurement could
    // not decode has an empty entry, as it does for the profiles above. `fill` is
    // the colour of the fill the letters sit on, so a rule can tell a balloon's
    // white from the page's paper.
    QVector<QVector<TextRegion>> balloons;
    // Each line of type on its own, in stored rows and with no frame: the boxes
    // `balloons` was merged from. A balloon of three lines is one entry there and
    // three here, which is what lets a rule count the blocks inside one frame.
    QVector<QVector<TextRegion>> textLines;
    // The column signature of each `kQuietBandRows` slice, `kStructureBins`
    // bytes per band: the mean horizontal edge energy of each vertical slice of
    // the page, 0..255. Comparing the bands above and below a row says whether the
    // same drawing continues across it; an edge across the whole width that the
    // drawing does not continue across says two pictures meet there.
    QVector<QVector<quint8>> structure;
    // The share of each `kQuietBandRows` slice that is the paper of its page, in
    // percent. This is what finds the gutter between two pictures of a page too
    // tall for one: only paper is counted, so a balloon sitting in the gutter does
    // not hide it, and the letters of that balloon keep the cut away.
    QVector<QVector<quint8>> paper;
    // The grey of each `kQuietBandRows` slice's dominant colour when that colour
    // is one neutral tone, in stored grey levels; 0 when the band's dominant
    // colour is tinted or the band has none. A gutter between two pictures may be
    // made of a light tone that is not the brightest paper of the page (the
    // off-white of an export, the fill of a large balloon), and a band made of
    // one light neutral fill is blank even though the paper profile does not see
    // it.
    QVector<QVector<quint8>> fill;
    // The page's own tone, `qRgb` of the colour most of the page is made of: the
    // white of an ordinary page, the black of a night scene or a letterbox, the
    // blue of a coloured page. 0 for a page that has not been measured; a black
    // page is `qRgb(0, 0, 0)`, which is not 0.
    QVector<quint32> tone;
    // The share of each `kQuietBandRows` slice within `kToneTolerance` of the
    // page's tone, in percent. The paper profile above says how much of a band is
    // the page's *brightest* paper, which is a different question: a night scene
    // has a white page tone somewhere and almost no paper profile, while a band of
    // its black floor is the page's own tone from edge to edge.
    QVector<QVector<quint8>> toneShare;
    // How much ink each *analysis row* carries: the number of its columns where
    // one pixel step of at least thirty grey levels runs across or down the row.
    // 0 or 1 is a row with no stroke on it, a hairline gives 2 (its two sides),
    // a line of letters or a drawing is far higher. One entry per row of the
    // image the measurement decoded, which is shorter than the stored page;
    // `inkScale` is the number of stored rows one analysis row covers (4 on a 800
    // pixel page, more on a long export). It is the row-level answer the band
    // profiles cannot give: `quiet` is the smallest mean change in a 16-row band,
    // so one blank row makes a band of a drawing read as quiet. A page measured
    // with an empty entry falls back to `quiet`.
    QVector<QVector<quint8>> ink;
    // Where that ink is, one 16-bit mask per analysis row: bit b is set when a
    // strong step sits in the b-th sixteenth of the row. The count above cannot
    // tell a balloon's own outline (ink at two columns) from a stroke across its
    // white; this can. Same row grid as `ink`, same `inkScale`.
    QVector<QVector<quint16>> inkBins;
    // How much ink lies inside a balloon's fill on each analysis row: the strong
    // steps strictly within a frame's interior columns, counted, 0 on rows that
    // cross no frame. Stored beside the row ink for the rule that has to tell the
    // shared padding between two blocks of one frame from a drawing running
    // through it. Same row grid as `ink`, same `inkScale`.
    QVector<QVector<quint8>> frameInk;
    // The stored rows of each page that carry a thin, full-width border: a panel
    // outline rather than a drawing. Not read yet.
    QVector<QVector<int>> borderRows;
    QVector<qreal> inkScale;
    QVector<bool> contentMeasured;
    // A page the reader turned sideways or mirrored: (page of the file, row that
    // was at the top of the slice, orientation). The same rule as the manual
    // marks, so a re-cut of the book keeps it on the drawing.
    QVector<TransformMark> rotations;
    // Page boundaries the reader marked by hand, as (page, row): the same rule as
    // the rotations, so a re-cut of the book keeps the mark on the drawing. The
    // slicer never joins across one.
    QVector<QPoint> forcedSplits;
    // The reader's own cut layer: the lines it drew and the ranges it asked to
    // drop, applied after the automatic table (see `webtoon_user_layer.h`). The
    // rows name the drawing, so a change of the slicing rules keeps them.
    UserMarks userMarks;
    // Boundaries the reader joined by hand, as (page, row) of the top of the page
    // that now continues the one above it. The slicer's cut is still made, and the
    // two pages are put back together after it: a re-cut of the book keeps the
    // join on the drawing, and lets it go when the drawing is no longer cut there.
    QVector<QPoint> manualJoins;
    // Seams the reader joined (1) or broke (0) by hand, one entry per adjacent
    // pair; -1 means "no answer, use what the seam measurement found". A join here
    // merges two runs, so the bottom of one file reads into the top of the next.
    QVector<qint8> seamOverrides;
    // Retired: the pages where the reader jumped to a part of the book the sweep
    // had not cut yet. They started a run of their own, which cut the page above
    // at a file boundary before its seam was known. The field is still decoded, so
    // a measurement written by an older build reads, and it is ignored: the runs
    // are built from the seams alone.
    QVector<int> cutAnchors;
    // Which seam rule sampled `joins`; 0 for a state written before the column
    // existed. A different value means the seams are measured again.
    int analysisVersion = 0;
    // The colours whose empty bands the reader asked to keep. Empty by default:
    // every band the edge measurement finds is compressed. The list is an
    // exception list, not a palette: it never decides where a page ends.
    QVector<BackgroundColor> background;
    // The colours the empty bands of this book use, as of the last measurement,
    // so the window opens with a list ready.
    QVector<BackgroundCandidate> backgroundCandidates;
    // Whether the reader has already been shown the colours of this book. The
    // window is never opened automatically: this only keeps the note in the
    // floating panel honest.
    bool backgroundAsked = false;

    // The cut table the document carried (I27), one entry per virtual page in
    // reading order, with the rule that opened each page. It is filled only by a
    // sidecar whose slicing version is this build's; the settings it was cut
    // under travel beside it, because a table of another page height or another
    // margin is a table of another book. A measurement, the database and the
    // per-user cache never carry it: the table moves with the file, not with the
    // machine (design.md §9).
    QVector<BandedSlice> table;
    QVector<SliceOrigin> tableOrigins;
    SliceSettings tableSettings;

    bool hasTable() const { return !table.isEmpty(); }

    bool isValidFor(int pageCount) const
    {
        return pageCount > 0 && sizes.size() == pageCount;
    }

    int measuredCount() const
    {
        int measured = 0;
        for (const QSize &size : sizes) {
            if (size.isValid() && !size.isEmpty()) {
                ++measured;
            }
        }
        return measured;
    }

    // Every seam sampled: the virtual page numbering is exact only then.
    bool joinsComplete() const
    {
        if (sizes.size() < 2) {
            return sizes.size() == 1;
        }
        if (joins.size() < sizes.size() - 1) {
            return false;
        }
        for (int pair = 0; pair + 1 < sizes.size(); ++pair) {
            if (joins.at(pair) < 0) {
                return false;
            }
        }
        return true;
    }

    // Every page measured for content: the cut points are exact only then.
    bool contentComplete() const
    {
        if (sizes.isEmpty() || contentMeasured.size() != sizes.size()) {
            return false;
        }
        for (const bool measured : contentMeasured) {
            if (!measured) {
                return false;
            }
        }
        return true;
    }
};

// The state a re-measure starts from: everything the reader placed, none of the
// measurement. `analysisVersion` 0 is what makes the next open drop the stored
// content tables; `complete` false keeps a sidecar readable without a cut table.
// The measurement arrays stay in the copy because the database's content blob is
// also where it keeps the reader's manual joins and seam answers; the sweep
// overwrites them.
State stateForRescan(const State &state);

// Whether a table a document carried can be shown for the file it names (I27).
// The table is a list of virtual pages in reading order, in the stored
// coordinates of the file pages; a table is usable when every page has a band,
// the file pages only move forward, and every band lies inside its own source
// page. Nothing here asks whether the *measurement* is current: a table is the
// product of the cutting rule, and the rule is checked against
// `kSlicingVersion` and the settings where the reader knows them.
//
// A band that leaves its page is refused rather than clamped. The render path
// clamps to keep a picture on screen, so the clamping would turn a table of
// another file into a page that silently repeats rows instead of a refusal.
bool cutTableFitsPages(const QVector<BandedSlice> &table, const QVector<QSize> &pageSizes);

// Storage of the content measurement and of the rotation marks, shared by the
// library database and the per-user cache so both read the same bytes.
QByteArray encodeContent(const State &state);
void decodeContent(const QByteArray &data, State *state);
QByteArray encodeRotations(const QVector<QPoint> &rotations);
QVector<QPoint> decodeRotations(const QByteArray &data);
// The hand-made cuts: (page of the file, row). The rows depend on the cutting
// rule, so the blob carries `kSlicingVersion` and a blob of another version
// decodes to nothing: a cut the reader made before the rules moved is not a
// preference to keep, it is a page turn no rule would make now. (An unversioned
// blob is such an old mark: it is dropped as well.)
QByteArray encodeForcedSplits(const QVector<QPoint> &splits);
QVector<QPoint> decodeForcedSplits(const QByteArray &data);
// The orientation marks of a book, with the same page/row rule as the splits.
// A blob written before the eight orientations keeps its 90-degree turns: an
// old mark is read as one clockwise quarter turn.
QByteArray encodeTransforms(const QVector<TransformMark> &transforms);
QVector<TransformMark> decodeTransforms(const QByteArray &data);
// The colour profile of the book and the background the reader adopted. Kept
// apart from `encodeContent` so a re-measure does not throw the reader's choice
// away, and kept in its own column so an older library can be upgraded in place.
QByteArray encodeBackground(const State &state);
void decodeBackground(const QByteArray &data, State *state);

} // namespace Webtoon

#endif // WEBTOON_STATE_H

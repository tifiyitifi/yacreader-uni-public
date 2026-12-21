#ifndef WEBTOON_USER_LAYER_H
#define WEBTOON_USER_LAYER_H

#include "webtoon_slicer.h"

#include <QByteArray>
#include <QPair>
#include <QVector>

namespace Webtoon {

// The version of the reader's own cut layer, independent of `kSlicingVersion`.
// The rows name a drawing, not a rule: a change of the automatic cutting rules
// does not make them mean another page, so they are kept. Only a change of this
// layer's own encoding or meaning drops them.
constexpr quint32 kUserCutVersion = 3;

// A line the reader drew on a file page, in the stored pixels of that page (the
// coordinates `Slice` uses, before any rotation). It is a page boundary for the
// reader's layer and never moves a row of the automatic table.
struct UserCut {
    qint32 page = 0;
    qint32 row = 0;

    bool operator==(const UserCut &other) const { return page == other.page && row == other.row; }
};

// A cut of the automatic table the reader turned off. `page` and `row` name the
// first band of the page below the cut, which is also the key `applyUserLayer`
// uses to put the two pages above and below it back together. The automatic
// table is never rewritten: the mark only says "do not cut here this time".
struct DisabledCut {
    qint32 page = 0;
    qint32 row = 0;

    bool operator==(const DisabledCut &other) const { return page == other.page && row == other.row; }
};

// A range of one file page the reader asked to show again: the automatic
// cutting dropped the blank rows between two drawings of the same page, and the
// reader wants them back. `bottom` is exclusive, like every range here.
struct UserKeep {
    qint32 page = 0;
    qint32 top = 0;
    qint32 bottom = 0;

    bool operator==(const UserKeep &other) const
    {
        return page == other.page && top == other.top && bottom == other.bottom;
    }
};

// A compression the reader disagreed with. The page rule folded two drawings of
// one file page into one page and dropped the blank between them; `row` is the
// first row of that dropped blank (the upper band's bottom). The unfold is not a
// hand-drawn line: it names the machine's own boundary, so it can be put back
// without measuring anything. The automatic table keeps its folded slice.
struct UserUnfold {
    qint32 page = 0;
    qint32 row = 0;

    bool operator==(const UserUnfold &other) const { return page == other.page && row == other.row; }
};

// A range of one file page the reader asked to drop, `bottom` exclusive. It
// never crosses a page: a joined page is cut by the ranges of each of its bands.
struct UserDiscard {
    qint32 page = 0;
    qint32 top = 0;
    qint32 bottom = 0;

    bool operator==(const UserDiscard &other) const
    {
        return page == other.page && top == other.top && bottom == other.bottom;
    }
};

// The reader's own cutting layer for one book. `applyUserLayer` puts it on top
// of the automatic table; nothing here is read by the slicer, so the automatic
// pages of a book without marks are byte-identical to what it showed before.
struct UserMarks {
    QVector<UserCut> cuts;
    QVector<UserDiscard> discards;
    QVector<DisabledCut> disabledCuts;
    QVector<UserKeep> keeps;
    QVector<UserUnfold> unfolds;

    bool isEmpty() const
    {
        return cuts.isEmpty() && discards.isEmpty() && disabledCuts.isEmpty() && keeps.isEmpty() && unfolds.isEmpty();
    }
};

inline bool operator==(const UserMarks &left, const UserMarks &right)
{
    return left.cuts == right.cuts && left.discards == right.discards &&
            left.disabledCuts == right.disabledCuts && left.keeps == right.keeps && left.unfolds == right.unfolds;
}

inline bool operator!=(const UserMarks &left, const UserMarks &right)
{
    return !(left == right);
}

// The canonical form: invalid entries dropped, cuts sorted and deduplicated,
// ranges sorted and the ones that touch merged. Encoding, storing and applying
// all use it, so the layer on disk and the one on screen cannot disagree about
// order. Two lines of one page that differ by no more than `kQuietBandRows` are
// one line (the lower row): the editor reports the edge of the band on screen,
// and a margin, a discarded range or a frozen band can leave that edge a few
// rows away from the row the line was stored at. A group is anchored on the
// line the reader drew first, so a line beyond the band from that one stays a
// line of its own even when it is near the line before it.
UserMarks normalizeUserMarks(UserMarks marks);

// The row of the reader's line on `page` nearest `row`, when it is no further
// than `tolerance` rows away, or -1. A move finds the line it started from this
// way instead of writing a second line a few rows below the first.
int nearestUserCut(const UserMarks &marks, int page, int row, int tolerance = kQuietBandRows);

QByteArray encodeUserMarks(const UserMarks &marks);

struct UserMarksDecode {
    UserMarks marks;
    // Entries that named a page or a row the blob cannot use, skipped one by one
    // so one bad mark does not lose the rest.
    int droppedEntries = 0;
    // The blob carries another version of this layer: nothing is read, and the
    // caller can say that the stored cuts are not the ones this build knows.
    bool versionMismatch = false;
    // The blob is not a user layer at all.
    bool corrupt = false;
};

UserMarksDecode decodeUserMarks(const QByteArray &data);

// The automatic pages with the reader's lines and dropped ranges applied. An
// empty layer returns `automatic` unchanged. A line splits the page it crosses;
// a range removes its rows and separates the pieces around it; a piece left
// with no row is not a page. An unfold splits the folded slice at the machine's
// compressed gap, between the two drawings it names. A keep fills a gap between
// two bands of one automatic slice, and grows a band only at a real file-page
// edge: `pageSizes` lets it tell the bottom edge from an interior gap; a keep
// between two automatic slices is left to the table, which joins them there.
QVector<BandedSlice> applyUserLayer(const QVector<BandedSlice> &automatic, const UserMarks &marks,
                                    const QVector<QSize> &pageSizes = QVector<QSize>());

// Whether `row` is a boundary the reader turned off: the row the mark names, or
// that row within `kQuietBandRows` on the same file page. The distance is the
// one the joins and the click hit test use, so a re-cut that moves the machine's
// row by a few pixels keeps the merge (see `decisions/0037`).
bool isDisabledBoundary(const UserMarks &marks, qint32 page, qint32 row);

// Clears the reader's own mark that holds one boundary apart. `aboveBottom` and
// `belowTop` are the stored rows of the two pieces on either side of it: an
// `unfold` in the blank between two drawings of one file page, or a line at the
// row that splits a band. A line on another page, or one far from this boundary,
// is left alone. Returns true when a mark was removed. The caller decides
// whether the machine's own table now joins the two pieces or needs a join mark.
bool clearBoundaryMarks(UserMarks *marks, qint32 page, qint32 aboveBottom, qint32 belowTop);

// The automatic compressed ranges of `page` that the reader has not decided
// about yet. A keep or a discard that overlaps a range takes it out of this
// list, so the surface paints the reader's mark and not the machine's grey
// reminder as well. The automatic table is not changed.
QVector<QPair<int, int>> remainingCompressedRanges(const QVector<QPair<int, int>> &ranges, qint32 page,
                                                   const UserMarks &marks);

// The rows of `page` (stored rows, `bottom` exclusive) that `slices` does not
// show: the blank above its first piece, the blanks between two pieces and the
// one below its last piece. They are the rows the automatic cut compressed,
// page edges included, and a page no slice shows is entirely compressed.
QVector<QPair<int, int>> compressedRangesOfPage(const QVector<BandedSlice> &slices, qint32 page, int pageHeight);

// The marks that make `row` the boundary between the slice above and the slice
// of `page` that starts there. A top edge is one boundary, not a new line: the
// reader's line at `oldRow`, the machine cuts in `machineCutsToDisable` and the
// dropped range an earlier trim left are all dropped, and one line at `row`
// replaces them (`row` 0 is the page start and needs no line). Moving the edge
// down removes the rows between the two rows (a dropped range; the slice above
// does not grow); moving it up gives them back to the slice below. The caller
// normalizes the result.
void moveTopSliceBoundary(UserMarks *marks, int page, int oldRow, int row,
                          const QVector<QPair<int, int>> &machineCutsToDisable);

} // namespace Webtoon

#endif // WEBTOON_USER_LAYER_H

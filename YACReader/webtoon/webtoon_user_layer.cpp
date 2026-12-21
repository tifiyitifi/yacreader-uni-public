#include "webtoon_user_layer.h"

#include <QDataStream>
#include <QHash>
#include <QIODevice>
#include <QPair>

#include <algorithm>
#include <utility>

namespace Webtoon {
namespace {

constexpr quint32 kUserMagic = 0x57554c31; // "WUL1"
// A guard against a corrupt blob, not a real limit: a book has far fewer marks.
constexpr quint32 kMaxUserMarks = 200000;

bool validCut(const UserCut &cut)
{
    return cut.page >= 0 && cut.row > 0;
}

bool validDiscard(const UserDiscard &discard)
{
    return discard.page >= 0 && discard.top >= 0 && discard.bottom > discard.top;
}

bool validDisabled(const DisabledCut &cut)
{
    return cut.page >= 0 && cut.row >= 0;
}

bool validKeep(const UserKeep &keep)
{
    return keep.page >= 0 && keep.top >= 0 && keep.bottom > keep.top;
}

bool validUnfold(const UserUnfold &unfold)
{
    return unfold.page >= 0 && unfold.row > 0;
}

template<typename Entry>
void sortAndRemoveDuplicates(QVector<Entry> *entries)
{
    std::sort(entries->begin(), entries->end(), [](const Entry &left, const Entry &right) {
        if (left.page != right.page) {
            return left.page < right.page;
        }
        return left.row < right.row;
    });
    entries->erase(std::unique(entries->begin(), entries->end()), entries->end());
}

} // namespace

UserMarks normalizeUserMarks(UserMarks marks)
{
    QVector<UserCut> cuts;
    cuts.reserve(marks.cuts.size());
    for (const UserCut &cut : std::as_const(marks.cuts)) {
        if (validCut(cut)) {
            cuts.append(cut);
        }
    }
    std::sort(cuts.begin(), cuts.end(), [](const UserCut &left, const UserCut &right) {
        if (left.page != right.page) {
            return left.page < right.page;
        }
        return left.row < right.row;
    });
    cuts.erase(std::unique(cuts.begin(), cuts.end(), [](const UserCut &left, const UserCut &right) {
                   return left.page == right.page && left.row == right.row;
               }),
               cuts.end());

    // The editor names the edge of the band on screen, which a margin, a dropped
    // range or a frozen band can put a few rows away from the row the line was
    // stored at. A line dragged without the two matching exactly used to leave
    // one cut per drag; lines within a quiet band of each other are one line, and
    // the lowest row is the one the reader drew first.
    QVector<UserCut> mergedCuts;
    mergedCuts.reserve(cuts.size());
    for (const UserCut &cut : std::as_const(cuts)) {
        if (!mergedCuts.isEmpty() && mergedCuts.last().page == cut.page &&
            cut.row - mergedCuts.last().row <= kQuietBandRows) {
            continue;
        }
        mergedCuts.append(cut);
    }
    cuts = mergedCuts;

    QVector<UserDiscard> discards;
    discards.reserve(marks.discards.size());
    for (const UserDiscard &discard : std::as_const(marks.discards)) {
        if (validDiscard(discard)) {
            discards.append(discard);
        }
    }
    std::sort(discards.begin(), discards.end(), [](const UserDiscard &left, const UserDiscard &right) {
        if (left.page != right.page) {
            return left.page < right.page;
        }
        if (left.top != right.top) {
            return left.top < right.top;
        }
        return left.bottom < right.bottom;
    });
    QVector<UserDiscard> merged;
    merged.reserve(discards.size());
    for (const UserDiscard &discard : std::as_const(discards)) {
        if (!merged.isEmpty() && merged.last().page == discard.page && discard.top <= merged.last().bottom) {
            merged.last().bottom = qMax(merged.last().bottom, discard.bottom);
        } else {
            merged.append(discard);
        }
    }

    marks.cuts = cuts;

    QVector<DisabledCut> disabled;
    disabled.reserve(marks.disabledCuts.size());
    for (const DisabledCut &cut : std::as_const(marks.disabledCuts)) {
        if (validDisabled(cut)) {
            disabled.append(cut);
        }
    }
    sortAndRemoveDuplicates(&disabled);
    marks.disabledCuts = disabled;

    QVector<UserKeep> keeps;
    keeps.reserve(marks.keeps.size());
    for (const UserKeep &keep : std::as_const(marks.keeps)) {
        if (validKeep(keep)) {
            keeps.append(keep);
        }
    }
    std::sort(keeps.begin(), keeps.end(), [](const UserKeep &left, const UserKeep &right) {
        if (left.page != right.page) {
            return left.page < right.page;
        }
        if (left.top != right.top) {
            return left.top < right.top;
        }
        return left.bottom < right.bottom;
    });
    QVector<UserKeep> mergedKeeps;
    mergedKeeps.reserve(keeps.size());
    for (const UserKeep &keep : std::as_const(keeps)) {
        if (!mergedKeeps.isEmpty() && mergedKeeps.last().page == keep.page &&
            keep.top <= mergedKeeps.last().bottom) {
            mergedKeeps.last().bottom = qMax(mergedKeeps.last().bottom, keep.bottom);
        } else {
            mergedKeeps.append(keep);
        }
    }
    marks.keeps = mergedKeeps;

    QVector<UserUnfold> unfolds;
    unfolds.reserve(marks.unfolds.size());
    for (const UserUnfold &unfold : std::as_const(marks.unfolds)) {
        if (validUnfold(unfold)) {
            unfolds.append(unfold);
        }
    }
    sortAndRemoveDuplicates(&unfolds);
    marks.unfolds = unfolds;

    marks.discards = merged;
    return marks;
}

int nearestUserCut(const UserMarks &marks, int page, int row, int tolerance)
{
    int nearest = -1;
    int found = tolerance + 1;
    for (const UserCut &cut : marks.cuts) {
        if (cut.page != page) {
            continue;
        }
        const int distance = qAbs(int(cut.row) - row);
        if (distance < found) {
            found = distance;
            nearest = cut.row;
        }
    }
    return nearest;
}

QByteArray encodeUserMarks(const UserMarks &marks)
{
    const UserMarks canonical = normalizeUserMarks(marks);
    // A layer without unfolds stays in version 2, which a build that knows only
    // the cuts, ranges, disabled cuts and keeps can still read. Version 3 adds
    // the reader's disagreement with a machine fold at the end of the blob.
    const quint32 version = canonical.unfolds.isEmpty() ? 2 : kUserCutVersion;

    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << kUserMagic << version << quint32(canonical.cuts.size());
    for (const UserCut &cut : canonical.cuts) {
        stream << cut.page << cut.row;
    }
    stream << quint32(canonical.discards.size());
    for (const UserDiscard &discard : canonical.discards) {
        stream << discard.page << discard.top << discard.bottom;
    }
    stream << quint32(canonical.disabledCuts.size());
    for (const DisabledCut &cut : canonical.disabledCuts) {
        stream << cut.page << cut.row;
    }
    stream << quint32(canonical.keeps.size());
    for (const UserKeep &keep : canonical.keeps) {
        stream << keep.page << keep.top << keep.bottom;
    }
    if (version >= 3) {
        stream << quint32(canonical.unfolds.size());
        for (const UserUnfold &unfold : canonical.unfolds) {
            stream << unfold.page << unfold.row;
        }
    }
    return data;
}

UserMarksDecode decodeUserMarks(const QByteArray &data)
{
    UserMarksDecode result;
    if (data.isEmpty()) {
        return result;
    }

    QDataStream stream(data);
    stream.setVersion(QDataStream::Qt_6_0);

    quint32 magic = 0;
    quint32 version = 0;
    quint32 cutCount = 0;
    stream >> magic >> version >> cutCount;
    if (stream.status() != QDataStream::Ok) {
        result.corrupt = true;
        return result;
    }
    if (magic != kUserMagic) {
        result.corrupt = true;
        return result;
    }
    if (version < 1 || version > kUserCutVersion) {
        result.versionMismatch = true;
        return result;
    }
    if (cutCount > kMaxUserMarks) {
        result.corrupt = true;
        return result;
    }

    UserMarks marks;
    marks.cuts.reserve(int(cutCount));
    for (quint32 index = 0; index < cutCount; ++index) {
        qint32 page = 0;
        qint32 row = 0;
        stream >> page >> row;
        if (stream.status() != QDataStream::Ok) {
            result.corrupt = true;
            return result;
        }
        UserCut cut;
        cut.page = page;
        cut.row = row;
        if (!validCut(cut)) {
            ++result.droppedEntries;
            continue;
        }
        marks.cuts.append(cut);
    }

    quint32 discardCount = 0;
    stream >> discardCount;
    if (stream.status() != QDataStream::Ok || discardCount > kMaxUserMarks) {
        result.corrupt = true;
        return result;
    }
    marks.discards.reserve(int(discardCount));
    for (quint32 index = 0; index < discardCount; ++index) {
        qint32 page = 0;
        qint32 top = 0;
        qint32 bottom = 0;
        stream >> page >> top >> bottom;
        if (stream.status() != QDataStream::Ok) {
            result.corrupt = true;
            return result;
        }
        UserDiscard discard;
        discard.page = page;
        discard.top = top;
        discard.bottom = bottom;
        if (!validDiscard(discard)) {
            ++result.droppedEntries;
            continue;
        }
        marks.discards.append(discard);
    }

    if (version >= 2) {
        quint32 disabledCount = 0;
        stream >> disabledCount;
        if (stream.status() != QDataStream::Ok || disabledCount > kMaxUserMarks) {
            result.corrupt = true;
            return result;
        }
        marks.disabledCuts.reserve(int(disabledCount));
        for (quint32 index = 0; index < disabledCount; ++index) {
            qint32 page = 0;
            qint32 row = 0;
            stream >> page >> row;
            if (stream.status() != QDataStream::Ok) {
                result.corrupt = true;
                return result;
            }
            DisabledCut cut;
            cut.page = page;
            cut.row = row;
            if (!validDisabled(cut)) {
                ++result.droppedEntries;
                continue;
            }
            marks.disabledCuts.append(cut);
        }

        quint32 keepCount = 0;
        stream >> keepCount;
        if (stream.status() != QDataStream::Ok || keepCount > kMaxUserMarks) {
            result.corrupt = true;
            return result;
        }
        marks.keeps.reserve(int(keepCount));
        for (quint32 index = 0; index < keepCount; ++index) {
            qint32 page = 0;
            qint32 top = 0;
            qint32 bottom = 0;
            stream >> page >> top >> bottom;
            if (stream.status() != QDataStream::Ok) {
                result.corrupt = true;
                return result;
            }
            UserKeep keep;
            keep.page = page;
            keep.top = top;
            keep.bottom = bottom;
            if (!validKeep(keep)) {
                ++result.droppedEntries;
                continue;
            }
            marks.keeps.append(keep);
        }
    }

    if (version >= 3) {
        quint32 unfoldCount = 0;
        stream >> unfoldCount;
        if (stream.status() != QDataStream::Ok || unfoldCount > kMaxUserMarks) {
            result.corrupt = true;
            return result;
        }
        marks.unfolds.reserve(int(unfoldCount));
        for (quint32 index = 0; index < unfoldCount; ++index) {
            qint32 page = 0;
            qint32 row = 0;
            stream >> page >> row;
            if (stream.status() != QDataStream::Ok) {
                result.corrupt = true;
                return result;
            }
            UserUnfold unfold;
            unfold.page = page;
            unfold.row = row;
            if (!validUnfold(unfold)) {
                ++result.droppedEntries;
                continue;
            }
            marks.unfolds.append(unfold);
        }
    }

    result.marks = normalizeUserMarks(marks);
    return result;
}

bool isDisabledBoundary(const UserMarks &marks, qint32 page, qint32 row)
{
    for (const DisabledCut &cut : marks.disabledCuts) {
        if (cut.page == page && qAbs(cut.row - row) <= kQuietBandRows) {
            return true;
        }
    }
    return false;
}

bool clearBoundaryMarks(UserMarks *marks, qint32 page, qint32 aboveBottom, qint32 belowTop)
{
    if (marks == nullptr || page < 0) {
        return false;
    }
    const qint32 low = qMin(aboveBottom, belowTop);
    const qint32 high = qMax(aboveBottom, belowTop);
    bool changed = false;
    QVector<UserUnfold> unfolds;
    unfolds.reserve(marks->unfolds.size());
    for (const UserUnfold &unfold : std::as_const(marks->unfolds)) {
        // An unfold names the blank the page rule dropped, so it sits between
        // the two drawings, never on the lower one's first row.
        if (unfold.page == page && unfold.row >= aboveBottom && unfold.row < belowTop) {
            changed = true;
        } else {
            unfolds.append(unfold);
        }
    }
    QVector<UserCut> cuts;
    cuts.reserve(marks->cuts.size());
    for (const UserCut &cut : std::as_const(marks->cuts)) {
        // A line at the boundary ends the piece above and starts the one below,
        // so its row is both `aboveBottom` and `belowTop`.
        if (cut.page == page && cut.row >= low && cut.row <= high) {
            changed = true;
        } else {
            cuts.append(cut);
        }
    }
    if (changed) {
        marks->unfolds = unfolds;
        marks->cuts = cuts;
    }
    return changed;
}

QVector<BandedSlice> applyUserLayer(const QVector<BandedSlice> &automatic, const UserMarks &marks,
                                    const QVector<QSize> &pageSizes)
{
    if (marks.isEmpty()) {
        return automatic;
    }

    const UserMarks layer = normalizeUserMarks(marks);
    if (layer.isEmpty()) {
        return automatic;
    }

    QHash<qint32, QVector<qint32>> cutsByPage;
    for (const UserCut &cut : layer.cuts) {
        cutsByPage[cut.page].append(cut.row);
    }
    QHash<qint32, QVector<QPair<qint32, qint32>>> discardsByPage;
    for (const UserDiscard &discard : layer.discards) {
        discardsByPage[discard.page].append(qMakePair(discard.top, discard.bottom));
    }

    // A disabled cut puts the two pages above and below it back together. The
    // mark names the first band of the page below; the end of the page above is
    // accepted as well, so a mark stays meaningful when a caller wrote the same
    // boundary from the other side. The row is matched within the edge distance,
    // like a join, because a re-cut may move the machine's boundary by a few
    // pixels without moving the drawing.
    QVector<BandedSlice> merged;
    merged.reserve(automatic.size());
    for (const BandedSlice &slice : automatic) {
        if (!slice.bands.isEmpty() && !merged.isEmpty() && !merged.last().bands.isEmpty()) {
            const Slice &lower = slice.bands.first();
            const Slice &upper = merged.last().bands.last();
            if (isDisabledBoundary(layer, lower.sourcePage, lower.top) ||
                isDisabledBoundary(layer, upper.sourcePage, upper.bottom)) {
                if (upper.sourcePage == lower.sourcePage && upper.bottom == lower.top) {
                    merged.last().bands.last().bottom = lower.bottom;
                    for (int index = 1; index < slice.bands.size(); ++index) {
                        merged.last().bands.append(slice.bands.at(index));
                    }
                } else {
                    merged.last().bands += slice.bands;
                }
                continue;
            }
        }
        merged.append(slice);
    }

    // A keep can also name the rows above the first piece of a page or below
    // its last one: the machine compressed the blank at a page edge, and the
    // reader asked for it back. Only a real page edge grows: a keep in the
    // blank between two automatic slices would otherwise stretch both slices
    // into the same rows and make them overlap. The table joins those slices
    // when it absorbs the keep across its automatic pages.
    for (BandedSlice &slice : merged) {
        for (int index = 0; index < slice.bands.size(); ++index) {
            Slice &band = slice.bands[index];
            const bool firstOfPage = index == 0 || slice.bands.at(index - 1).sourcePage != band.sourcePage;
            const bool lastOfPage = index + 1 >= slice.bands.size() ||
                    slice.bands.at(index + 1).sourcePage != band.sourcePage;
            const int pageHeight = band.sourcePage >= 0 && band.sourcePage < pageSizes.size()
                    ? qMax(0, pageSizes.at(band.sourcePage).height())
                    : 0;
            for (const UserKeep &keep : std::as_const(layer.keeps)) {
                if (keep.page != band.sourcePage) {
                    continue;
                }
                if (firstOfPage && keep.top == 0 && keep.top < band.top && keep.bottom >= band.top) {
                    band.top = 0;
                }
                if (lastOfPage && pageHeight > 0 && keep.bottom == pageHeight && keep.bottom > band.bottom &&
                    keep.top <= band.bottom) {
                    band.bottom = pageHeight;
                }
            }
        }
    }

    // A keep puts back the blank rows the automatic cut left between two
    // drawings of the same page. Only a gap inside one page is filled: a gap
    // between two pages is a cut, and disabling that cut is what joins them.
    for (BandedSlice &slice : merged) {
        for (int index = 0; index + 1 < slice.bands.size();) {
            Slice &top = slice.bands[index];
            const Slice &bottom = slice.bands.at(index + 1);
            bool kept = false;
            if (top.sourcePage == bottom.sourcePage && top.bottom < bottom.top) {
                for (const UserKeep &keep : std::as_const(layer.keeps)) {
                    if (keep.page == top.sourcePage && keep.top <= top.bottom && keep.bottom >= bottom.top) {
                        kept = true;
                        break;
                    }
                }
            }
            if (kept) {
                top.bottom = bottom.bottom;
                slice.bands.removeAt(index + 1);
                continue;
            }
            ++index;
        }
    }

    QVector<BandedSlice> result;
    result.reserve(merged.size());

    for (const BandedSlice &automaticPage : merged) {
        QVector<BandedSlice> pieces;
        BandedSlice current;
        // Whether the next interval starts a page of its own, whatever the rows
        // before it were: a line, or the edge of a dropped range.
        bool breakBefore = false;

        for (int bandIndex = 0; bandIndex < automaticPage.bands.size(); ++bandIndex) {
            const Slice &band = automaticPage.bands.at(bandIndex);
            const QVector<qint32> cuts = cutsByPage.value(band.sourcePage);
            const QVector<QPair<qint32, qint32>> ranges = discardsByPage.value(band.sourcePage);
            // An unfold names the blank the page rule dropped between two bands
            // of one file page. The machine's slice keeps both bands; the reader
            // asked for the page boundary that blank already is.
            if (bandIndex > 0) {
                const Slice &above = automaticPage.bands.at(bandIndex - 1);
                if (above.sourcePage == band.sourcePage && above.bottom < band.top) {
                    for (const UserUnfold &unfold : std::as_const(layer.unfolds)) {
                        if (unfold.page == band.sourcePage && unfold.row >= above.bottom &&
                            unfold.row < band.top) {
                            if (!current.bands.isEmpty()) {
                                pieces.append(current);
                                current = BandedSlice();
                            }
                            break;
                        }
                    }
                }
            }
            // A line drawn in the blank between two drawings of the same file
            // page, or on the first row of the drawing below it, names a boundary
            // there. The rows of the blank are not shown, so there is nothing
            // inside a band for the line to split: it starts the page at this
            // band instead. The loop below consumes every cut at or above the
            // band's first row, so without this a line at the band's own top was
            // stored, drawn and saved and the table did not change (W114).
            if (bandIndex > 0) {
                const Slice &above = automaticPage.bands.at(bandIndex - 1);
                if (above.sourcePage == band.sourcePage && above.bottom <= band.top) {
                    for (const qint32 row : cuts) {
                        if (row >= above.bottom && row <= band.top) {
                            if (!current.bands.isEmpty()) {
                                pieces.append(current);
                                current = BandedSlice();
                            }
                            break;
                        }
                    }
                }
            }

            int cutIndex = 0;
            while (cutIndex < cuts.size() && cuts.at(cutIndex) <= band.top) {
                ++cutIndex;
            }
            int rangeIndex = 0;
            while (rangeIndex < ranges.size() && ranges.at(rangeIndex).second <= band.top) {
                ++rangeIndex;
            }

            int cursor = band.top;
            while (cursor < band.bottom) {
                // A range that starts at or before the cursor is dropped as a
                // whole: the rows leave the page and split the pieces around it.
                if (rangeIndex < ranges.size() && ranges.at(rangeIndex).first <= cursor) {
                    cursor = qMin(int(ranges.at(rangeIndex).second), band.bottom);
                    breakBefore = true;
                    ++rangeIndex;
                    continue;
                }
                // A line exactly at the cursor ends the page above it and starts
                // the one below; nothing is emitted for the line itself.
                if (cutIndex < cuts.size() && cuts.at(cutIndex) <= cursor) {
                    breakBefore = true;
                    ++cutIndex;
                    continue;
                }

                int limit = band.bottom;
                bool cutAtLimit = false;
                if (cutIndex < cuts.size() && cuts.at(cutIndex) < limit) {
                    limit = cuts.at(cutIndex);
                    cutAtLimit = true;
                }
                if (rangeIndex < ranges.size() && ranges.at(rangeIndex).first < limit) {
                    limit = ranges.at(rangeIndex).first;
                    cutAtLimit = false;
                }
                if (limit <= cursor) {
                    break;
                }

                if (breakBefore && !current.bands.isEmpty()) {
                    pieces.append(current);
                    current = BandedSlice();
                }
                Slice piece;
                piece.sourcePage = band.sourcePage;
                piece.top = cursor;
                piece.bottom = limit;
                current.bands.append(piece);

                cursor = limit;
                // The next interval starts a new page only when this one ends on
                // a line; a range start is handled by the branch above.
                breakBefore = cutAtLimit;
            }
        }

        if (!current.bands.isEmpty()) {
            pieces.append(current);
        }
        result += pieces;
    }

    return result;
}

void moveTopSliceBoundary(UserMarks *marks, int page, int oldRow, int row,
                          const QVector<QPair<int, int>> &machineCutsToDisable)
{
    // Row 0 is the start of the file page: it is a boundary with no line of its
    // own, so a box dragged back to the top of the page removes the line instead
    // of writing one the layer would refuse as invalid.
    if (marks == nullptr || page < 0 || row < 0 || oldRow == row) {
        return;
    }

    QVector<UserCut> cuts;
    cuts.reserve(marks->cuts.size() + 1);
    for (const UserCut &cut : std::as_const(marks->cuts)) {
        // The edge on screen can be a quiet band away from the stored line (a
        // margin, a dropped range); both name the same boundary.
        if (cut.page != page || qAbs(int(cut.row) - oldRow) > kQuietBandRows) {
            cuts.append(cut);
        }
    }
    if (row > 0) {
        cuts.append(UserCut { page, row });
    }
    marks->cuts = cuts;

    for (const QPair<int, int> &key : machineCutsToDisable) {
        const DisabledCut disabled { key.first, key.second };
        if (!marks->disabledCuts.contains(disabled)) {
            marks->disabledCuts.append(disabled);
        }
    }

    if (row > oldRow) {
        // The rows between the old edge and the new one leave the page. They are
        // the same mark as "Mark as compressed", so they stay visible in the
        // strip and can be brought back by hand.
        marks->discards.append(UserDiscard { page, oldRow, row });
        return;
    }

    // The edge went up: the rows between the two rows come back to the slice
    // below, so a dropped range they cross is cut down to what stays above the
    // new line. A range that starts above the old edge is not a trim of this
    // boundary and is left alone.
    QVector<UserDiscard> discards;
    discards.reserve(marks->discards.size() + 1);
    for (const UserDiscard &discard : std::as_const(marks->discards)) {
        if (discard.page != page || discard.bottom <= row || discard.top >= oldRow) {
            discards.append(discard);
            continue;
        }
        if (discard.top < row) {
            discards.append(UserDiscard { page, discard.top, row });
        }
        if (discard.bottom > oldRow) {
            discards.append(UserDiscard { page, oldRow, discard.bottom });
        }
    }
    marks->discards = discards;
}

QVector<QPair<int, int>> compressedRangesOfPage(const QVector<BandedSlice> &slices, qint32 page, int pageHeight)
{
    QVector<QPair<int, int>> ranges;
    if (page < 0 || pageHeight <= 0) {
        return ranges;
    }
    // The rows the table shows, in page coordinates.
    QVector<QPair<int, int>> shown;
    for (const BandedSlice &slice : slices) {
        for (const Slice &band : slice.bands) {
            if (band.sourcePage == page && band.bottom > band.top) {
                shown.append(qMakePair(int(band.top), int(band.bottom)));
            }
        }
    }
    std::sort(shown.begin(), shown.end());
    int cursor = 0;
    for (const QPair<int, int> &band : std::as_const(shown)) {
        if (band.first > cursor) {
            ranges.append(qMakePair(cursor, band.first));
        }
        cursor = qMax(cursor, band.second);
    }
    if (cursor < pageHeight) {
        ranges.append(qMakePair(cursor, pageHeight));
    }
    return ranges;
}

QVector<QPair<int, int>> remainingCompressedRanges(const QVector<QPair<int, int>> &ranges, qint32 page,
                                                   const UserMarks &marks)
{
    if (ranges.isEmpty()) {
        return ranges;
    }
    const UserMarks layer = normalizeUserMarks(marks);
    if (layer.keeps.isEmpty() && layer.discards.isEmpty()) {
        return ranges;
    }
    // A keep shows the band again and a discard hides it; either one is the
    // reader's decision, so the machine's grey reminder of that band is done.
    // The automatic table itself is never touched: this only chooses what the
    // surfaces still paint as "the machine compressed this".
    const auto claimed = [&layer, page](int top, int bottom) {
        for (const UserKeep &keep : layer.keeps) {
            if (keep.page == page && keep.top < bottom && keep.bottom > top) {
                return true;
            }
        }
        for (const UserDiscard &discard : layer.discards) {
            if (discard.page == page && discard.top < bottom && discard.bottom > top) {
                return true;
            }
        }
        return false;
    };
    QVector<QPair<int, int>> remaining;
    remaining.reserve(ranges.size());
    for (const QPair<int, int> &range : ranges) {
        if (!claimed(range.first, range.second)) {
            remaining.append(range);
        }
    }
    return remaining;
}

} // namespace Webtoon

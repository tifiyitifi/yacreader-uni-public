#include "webtoon_slicer.h"

#include "webtoon_background.h"

#include <QHash>
#include <QPair>
#include <QtGlobal>

#include <algorithm>
#include <cmath>

namespace Webtoon {
namespace {

// A drawing also keeps no page of its own when both drawings next to it are more
// than this many times taller: one line of dialogue, a shout cloud or a small
// beat between two big panels is read as part of them, and a page turn for it
// shows nothing else. Measured against both neighbours, so a book whose pages
// are all small panels keeps every one of them. The rule follows "smallest
// drawing": setting that to 0 turns it off as well.
constexpr qreal kNeighbourPanelShare = 0.4;

// A row carries almost no ink when the average change from one pixel to the next
// across it is at most this many grey levels: 0 is a flat fill, a drawing is far
// above. It is the hint the long-page audit starts from when the empty-band
// measurement found nothing: a row like this may be a gutter the edge test
// missed, but it may just as well be the calmest part of a drawing (a white
// shirt, a sky, a sheet), which is why the audit asks for more before it cuts.
constexpr int kThinBlankQuiet = 6;

// How much a band of artwork may differ from itself before the two bands beside a
// thin blank still count as drawings: below this, the "blank" is just the calmest
// part of a drawing.
constexpr int kThinBlankTexture = 15;

// The number of strong pixel steps a row may carry and still count as blank. It
// is the measurement's own per-row count (`State::ink`), not the mean change the
// band profile keeps: a flat fill with the ringing of a JPEG is 0 to 1, a
// hairline is 2 (its two sides), a line of letters or a drawing far more. Two is
// where the two populations part on real pages. Text is not the only edge a row
// can carry, so the colour and continuity tests beside this one still decide
// whether the blank is a page's paper or the inside of a drawing.
constexpr int kInkRowCount = 2;

// The longest run of calm bands a thin blank may be, in bands of
// `kQuietBandRows` rows: 4 is 64 rows, the thin white an export leaves. A longer
// run is a stretch of flat artwork, and the empty band measurement would have
// seen it anyway.
constexpr int kThinBlankBands = 4;

// The share of paper and ink a thin blank needs, in percent: a coloured band is
// a sky or a gradient, not the seam between two pictures.
constexpr int kThinBlankNeutral = 80;

// How alike the edge signature of two neighbouring bands has to be for the same
// drawing to continue across them: the sum of the differences of the sixteen
// slices, out of 4080. Two bands of one figure differ by a little; the boundary
// between two pictures moves the edges of the whole width at once. The pairs one
// and two bands apart are consulted as well and the median decides, so one noisy
// band cannot break a drawing or join two.
constexpr int kStructureSame = 512;

// The least edge energy a band needs before its signature says anything about
// continuity: the sum of the sixteen slices, out of 4080. A band of flat colour (a
// black fill, a white card) carries no edges, and two of them agree about nothing.
constexpr int kStructureTexture = 64;

// A step between two pictures is an edge across the width: a border line or the
// seam where one panel ends and the next one starts. This is the share of the
// slices that has to carry one, in percent, and the energy a slice needs for it.
// A line that covers half a page is an object inside a drawing, not a step.
constexpr int kStepCoverage = 50;
constexpr int kStepBin = 24;

// A page of the strip in strip coordinates, before it is split into the bands of
// the file pages it covers.
struct StripSlice {
    int top = 0;
    int bottom = 0;

    int height() const { return bottom - top; }
};

// The content blocks of a strip: the row ranges that are not gaps. A gap the
// drawing continues across is not a boundary between two pictures, so it stays
// inside the block (compression still drops its rows); a block is therefore one
// group of pictures the reader reads as one.
QVector<QPair<int, int>> contentBlocks(const QVector<Gap> &gaps, int total)
{
    QVector<QPair<int, int>> blocks;
    int cursor = 0;
    for (const Gap &gap : gaps) {
        if (gap.insideDrawing) {
            continue;
        }
        if (gap.top > cursor) {
            blocks.append({ cursor, gap.top });
        }
        cursor = qMax(cursor, gap.bottom);
    }
    if (cursor < total) {
        blocks.append({ cursor, total });
    }
    return blocks;
}

// Splits a block at the rows a page boundary or a manual mark falls on. Both
// halves are content: a boundary inside a drawing is a page break, not a blank.
void splitAtBoundaries(QVector<QPair<int, int>> *blocks, const QVector<int> &rows)
{
    if (blocks->isEmpty() || rows.isEmpty()) {
        return;
    }

    QVector<QPair<int, int>> result;
    for (const QPair<int, int> &block : std::as_const(*blocks)) {
        int top = block.first;
        for (const int row : rows) {
            if (row <= top || row >= block.second) {
                continue;
            }
            result.append({ top, row });
            top = row;
        }
        if (block.second > top) {
            result.append({ top, block.second });
        }
    }
    *blocks = result;
}

// The gap a cut falls in, when the two blocks around it are separated by one.
// Retired with the unified blank map: a cut is placed from a blank run now.

bool widthsCompatible(int firstWidth, int secondWidth, qreal tolerance)
{
    if (firstWidth <= 0 || secondWidth <= 0) {
        return false;
    }
    const qreal allowed = qBound(0.0, tolerance, 0.5);
    return qAbs(firstWidth - secondWidth) <= qRound(qMax(firstWidth, secondWidth) * allowed);
}

} // namespace

namespace {

// One range of consecutive measured file pages, cut as one strip. Every rule of
// `sliceRun` looks at what a run of pages shares (the seams, the balloons, the
// paper and the column signature), so it can only be applied to pages the
// measurement has already seen; `sliceRun` splits a run that is still being
// measured into these ranges. See `sliceRun` below for the rules themselves.
QVector<BandedSlice> sliceRunSegment(const QVector<QSize> &pageSizes, const QVector<QVector<Gap>> &pageGaps,
                                     const QVector<QVector<quint8>> &pageQuiet,
                                     const QVector<QVector<quint8>> &pageDominant,
                                     const QVector<QVector<quint8>> &pageDominantPair,
                                     const QVector<QVector<quint8>> &pageNeutral, const QVector<int> &seams,
                                     const QVector<QPoint> &forcedSplits, int first, int last, int startRow,
                                     const SliceSettings &settings, QVector<SliceOrigin> *origins,
                                     QVector<RejectedCut> *rejections, const QVector<PageArtwork> &artwork,
                                     const QVector<QVector<Gap>> &auditGaps,
                                     QVector<QPair<int, int>> *compressed,
                                     const QVector<QVector<quint8>> &pageInk = QVector<QVector<quint8>>(),
                                     const QVector<qreal> &pageInkScale = QVector<qreal>());

} // namespace

QVector<BandedSlice> sliceRun(const QVector<QSize> &pageSizes,
                              const QVector<QVector<Gap>> &pageGaps,
                              const QVector<QVector<quint8>> &pageQuiet,
                              const QVector<QVector<quint8>> &pageDominant,
                              const QVector<QVector<quint8>> &pageDominantPair,
                              const QVector<QVector<quint8>> &pageNeutral,
                              const QVector<int> &seams,
                              const QVector<QPoint> &forcedSplits,
                              int first, int last,
                              const SliceSettings &settings,
                              QVector<SliceOrigin> *origins,
                              QVector<RejectedCut> *rejections,
                              const QVector<PageArtwork> &artwork,
                              const QVector<QVector<Gap>> &auditGaps,
                              const QVector<QVector<quint8>> &pageInk,
                              const QVector<qreal> &pageInkScale)
{
    return sliceRun(pageSizes, pageGaps, pageQuiet, pageDominant, pageDominantPair, pageNeutral, seams, forcedSplits,
                    first, last, 0, settings, origins, rejections, artwork, auditGaps, nullptr, pageInk, pageInkScale);
}

QVector<BandedSlice> sliceRun(const QVector<QSize> &pageSizes,
                              const QVector<QVector<Gap>> &pageGaps,
                              const QVector<QVector<quint8>> &pageQuiet,
                              const QVector<QVector<quint8>> &pageDominant,
                              const QVector<QVector<quint8>> &pageDominantPair,
                              const QVector<QVector<quint8>> &pageNeutral,
                              const QVector<int> &seams,
                              const QVector<QPoint> &forcedSplits,
                              int first, int last, int startRow,
                              const SliceSettings &settings,
                              QVector<SliceOrigin> *origins,
                              QVector<RejectedCut> *rejections,
                              const QVector<PageArtwork> &artwork,
                              const QVector<QVector<Gap>> &auditGaps,
                              QVector<QPair<int, int>> *compressed,
                              const QVector<QVector<quint8>> &pageInk,
                              const QVector<qreal> &pageInkScale)
{
    QVector<BandedSlice> result;
    if (compressed != nullptr) {
        compressed->clear();
    }
    if (origins != nullptr) {
        origins->clear();
    }
    if (rejections != nullptr) {
        rejections->clear();
    }
    if (first < 0 || last < first || last >= pageSizes.size()) {
        return result;
    }
    startRow = qMax(0, startRow);

    // The strip row where each page of the range starts, counted from the top of
    // `first`, plus the row where the range ends.
    QVector<int> rows;
    rows.reserve(last - first + 2);
    int row = 0;
    for (int page = first; page <= last; ++page) {
        const QSize size = pageSizes.at(page);
        if (!size.isValid() || size.isEmpty()) {
            return result;
        }
        rows.append(row);
        row += size.height();
    }
    rows.append(row);

    // The measurement is per page, never per run: a page whose quietness profile
    // is missing has not been read yet, and nothing about its drawings is known.
    // Reading "the run has a profile" as "every page of the run has one" is what
    // let a joined run be cut as if its unmeasured middle pages were measured: the
    // fallback was skipped, and a page that could not be cut anywhere became one
    // page of the whole remainder, a page several times taller than the tallest
    // page of the file.
    const auto measured = [&pageQuiet](int page) {
        return pageQuiet.size() > page && !pageQuiet.at(page).isEmpty();
    };

    for (int page = first; page <= last;) {
        int end = page;
        while (end + 1 <= last && measured(end + 1) == measured(page)) {
            ++end;
        }
        const int groupTop = rows.at(page - first);
        const int groupBottom = rows.at(end - first + 1);
        if (groupBottom > startRow) {
            if (!measured(page)) {
                // The uniform grid over the pages that are not measured, read as
                // the strip they will be: it is what the reader sees while the book
                // is being measured, and every page it makes is bounded by
                // construction, so an unmeasured page can never become a giant one.
                const int clip = qMax(0, startRow - groupTop);
                for (const Slice &slice : slicePage(QSize(pageSizes.at(page).width(), groupBottom - groupTop),
                                                    kFallbackAspect)) {
                    if (slice.bottom <= clip) {
                        continue;
                    }
                    const int clipTop = qMax(slice.top, clip);
                    BandedSlice banded;
                    int base = 0;
                    for (int at = page; at <= end; ++at) {
                        const int height = pageSizes.at(at).height();
                        const int top = qMax(clipTop, base);
                        const int bottom = qMin(slice.bottom, base + height);
                        if (bottom > top) {
                            banded.bands.append({ at, top - base, bottom - base });
                        }
                        base += height;
                    }
                    if (!banded.bands.isEmpty()) {
                        result.append(banded);
                        if (origins != nullptr) {
                            origins->append({ result.size() == 1 ? CutRule::Start : CutRule::Grid, false,
                                              clipTop, slice.bottom });
                        }
                    }
                }
            } else {
                QVector<SliceOrigin> segmentOrigins;
                QVector<RejectedCut> segmentRejections;
                QVector<QPair<int, int>> segmentCompressed;
                result += sliceRunSegment(pageSizes, pageGaps, pageQuiet, pageDominant, pageDominantPair, pageNeutral,
                                          seams, forcedSplits, page, end, qMax(0, startRow - groupTop), settings,
                                          origins != nullptr ? &segmentOrigins : nullptr,
                                          rejections != nullptr ? &segmentRejections : nullptr, artwork, auditGaps,
                                          compressed != nullptr ? &segmentCompressed : nullptr, pageInk, pageInkScale);
                if (origins != nullptr) {
                    *origins += segmentOrigins;
                }
                if (rejections != nullptr) {
                    *rejections += segmentRejections;
                }
                if (compressed != nullptr) {
                    for (const QPair<int, int> &run : std::as_const(segmentCompressed)) {
                        compressed->append({ run.first + groupTop, run.second + groupTop });
                    }
                }
            }
        }
        page = end + 1;
    }
    return result;
}

namespace {

QVector<BandedSlice> sliceRunSegment(const QVector<QSize> &pageSizes,
                                     const QVector<QVector<Gap>> &pageGaps,
                                     const QVector<QVector<quint8>> &pageQuiet,
                                     const QVector<QVector<quint8>> &pageDominant,
                                     const QVector<QVector<quint8>> &pageDominantPair,
                                     const QVector<QVector<quint8>> &pageNeutral,
                                     const QVector<int> &seams,
                                     const QVector<QPoint> &forcedSplits,
                                     int first, int last, int startRow,
                                     const SliceSettings &settings,
                                     QVector<SliceOrigin> *origins,
                                     QVector<RejectedCut> *rejections,
                                     const QVector<PageArtwork> &artwork,
                                     const QVector<QVector<Gap>> &auditGaps,
                                     QVector<QPair<int, int>> *compressed,
                                     const QVector<QVector<quint8>> &pageInk,
                                     const QVector<qreal> &pageInkScale)
{
    QVector<BandedSlice> result;
    if (compressed != nullptr) {
        compressed->clear();
    }
    if (origins != nullptr) {
        origins->clear();
    }
    if (rejections != nullptr) {
        rejections->clear();
    }
    if (first < 0 || last < first || last >= pageSizes.size()) {
        return result;
    }
    startRow = qMax(0, startRow);

    int total = 0;
    const int width = pageSizes.at(first).width();
    QVector<int> offsets;
    offsets.reserve(last - first + 2);
    for (int page = first; page <= last; ++page) {
        const QSize size = pageSizes.at(page);
        if (!size.isValid() || size.isEmpty()) {
            return QVector<BandedSlice>();
        }
        offsets.append(total);
        total += size.height();
    }
    offsets.append(total);

    // A range handed here is one of measured pages (see `sliceRun`), so the
    // uniform grid below only stands in for a measurement that is missing
    // altogether: a caller that passes `pageQuiet` empty. It never covers a page
    // that merely has no profile, because such a page is never part of a range.
    const bool measured = pageQuiet.size() > last && !pageQuiet.at(first).isEmpty() &&
            !pageQuiet.at(last).isEmpty();
    if (!measured) {
        const QVector<Slice> slices = slicePage(QSize(width, total), kFallbackAspect);
        for (const Slice &slice : slices) {
            if (slice.bottom <= startRow) {
                continue;
            }
            const int clipTop = qMax(slice.top, startRow);
            BandedSlice banded;
            int base = 0;
            for (int page = first; page <= last; ++page) {
                const int height = pageSizes.at(page).height();
                const int top = qMax(clipTop, base);
                const int bottom = qMin(slice.bottom, base + height);
                if (bottom > top) {
                    banded.bands.append({ page, top - base, bottom - base });
                }
                base += height;
            }
            if (!banded.bands.isEmpty()) {
                result.append(banded);
                if (origins != nullptr) {
                    // The grid decides where these end, not a drawing; the first
                    // one has nothing above it to name.
                    origins->append({ result.size() == 1 ? CutRule::Start : CutRule::Grid, false, clipTop,
                                      slice.bottom });
                }
            }
        }
        return result;
    }

    const int target = sliceHeightForWidth(width, kFallbackAspect);
    // The margin kept around a cut inside a gap, so a drawing is not pressed
    // against the edge of the page. It is also the amount of blank a compressed
    // band keeps on each side of the drawings. The reader chooses the unit: a
    // fixed number of stored pixels (the default, a hairline) or a share of the
    // page width. Either way the value is in stored pixels from here on.
    const int gapMargin = settings.gapMarginMode == GapMarginMode::Percent
            ? qMax(16, qRound(target * qBound(0.0, settings.gapMarginPercent, 10.0) / 100.0))
            : qMax(0, settings.gapMarginPixels);
    // With the blank bands compressed, a cut ends `gapMargin` rows into the band
    // and the next page starts `gapMargin` rows before its drawing, so the rest
    // of the band is not shown. With them kept, the cut falls in the middle and
    // each page keeps one half.
    const bool compressGaps = settings.gapMode == GapMode::Compress;

    // Two file pages join when the seam says the artwork continues and both are
    // cut at the same width. This is what turns the bottom of one file page and
    // the top of the next into one page. A blank side is not enough: a drawing
    // that ends before the seam is finished, and the next file starts a new one.
    // Joining across the padding would stitch a drawing to an unrelated one and
    // put the blank between them on one page.
    const auto joinable = [&](int page) {
        if (page < first || page + 1 > last || seams.value(page, -1) != 1) {
            return false;
        }
        return widthsCompatible(pageSizes.at(page).width(), pageSizes.at(page + 1).width(),
                                settings.widthTolerance);
    };

    // The gaps of every page, in strip coordinates. A gap that ends where the
    // next page starts is one gap: the seam is blank on both sides. Its two
    // halves were measured against the height of their own file page, and each
    // may be too short to be compressed on its own; together they are one blank
    // break, so the floor is applied to the merged run. That is what drops the
    // black padding around a seam instead of leaving half of it on the page.
    QVector<Gap> gaps;
    for (int page = first; page <= last; ++page) {
        const int offset = offsets.at(page - first);
        const int height = pageSizes.at(page).height();
        for (const Gap &pageGap : pageGaps.value(page)) {
            Gap gap { qBound(0, pageGap.top, height), qBound(0, pageGap.bottom, height), pageGap.compressible,
                      pageGap.kept, pageGap.soft };
            if (gap.bottom <= gap.top) {
                continue;
            }
            gap.top += offset;
            gap.bottom += offset;
            if (!gaps.isEmpty() && gap.top <= gaps.last().bottom) {
                gaps.last().bottom = qMax(gaps.last().bottom, gap.bottom);
                gaps.last().compressible = gaps.last().compressible || gap.compressible;
                gaps.last().kept = gaps.last().kept || gap.kept;
                gaps.last().soft = gaps.last().soft && gap.soft;
            } else {
                gaps.append(gap);
            }
        }
    }

    // The quietness of the whole strip, so a cut can be chosen across the seam.
    QVector<quint8> quiet((total + kQuietBandRows - 1) / kQuietBandRows, 255);
    for (int page = first; page <= last; ++page) {
        const QVector<quint8> &profile = pageQuiet.value(page);
        if (profile.isEmpty()) {
            continue;
        }
        const int offset = offsets.at(page - first);
        const int height = pageSizes.at(page).height();
        for (int band = 0; band < profile.size(); ++band) {
            const int top = qMin(height, band * kQuietBandRows);
            const int bottom = qMin(height, top + kQuietBandRows);
            for (int row = top; row < bottom; ++row) {
                quint8 &cell = quiet[(offset + row) / kQuietBandRows];
                cell = qMin(cell, profile.at(band));
            }
        }
    }

    // The ink of each row of the strip (see `State::ink`). `inkedBefore` counts
    // the rows that carry a stroke, so "no ink within n rows" is one subtraction;
    // a page the measurement has no ink for falls back to the band's quiet test,
    // which is what every caller without the profile (and every book stored by an
    // older build) reads. A cut asks for a margin as wide as one analysis row:
    // the measurement's row is several stored rows, and a page edge on its border
    // is still next to the ink it holds.
    QVector<int> inkedBefore(total + 1, 0);
    int inkPad = 0;
    bool inkMeasured = false;
    for (int page = first; page <= last; ++page) {
        const int base = offsets.at(page - first);
        const int height = pageSizes.at(page).height();
        const QVector<quint8> &ink = pageInk.value(page);
        const qreal scale = pageInkScale.value(page, 0.0);
        const bool hasInk = !ink.isEmpty() && scale > 0.0;
        if (hasInk) {
            inkMeasured = true;
            inkPad = qMax(inkPad, int(std::ceil(scale)));
        }
        for (int row = 0; row < height; ++row) {
            bool free = quiet.value((base + row) / kQuietBandRows, 255) <= kThinBlankTexture;
            if (hasInk) {
                const int analysisRow = qBound(0, int(qreal(row) / scale), int(ink.size()) - 1);
                free = ink.at(analysisRow) < kInkRowCount;
            }
            inkedBefore[base + row + 1] = inkedBefore.at(base + row) + (free ? 0 : 1);
        }
    }
    const auto clearAcrossInk = [&inkedBefore, total](int row, int pad) {
        if (row < 0 || row >= total) {
            return false;
        }
        const int lo = qMax(0, row - pad);
        const int hi = qMin(total, row + pad + 1);
        return inkedBefore.at(hi) == inkedBefore.at(lo);
    };

    // The dominant-colour profile of the whole strip, and the profile of the two
    // largest colours together. 0 is the initial value: a strip with no profile
    // at all must read as "not flat", never as dialogue.
    const int stripBands = (total + kQuietBandRows - 1) / kQuietBandRows;
    QVector<quint8> dominant(stripBands, 0);
    QVector<quint8> dominantPair(stripBands, 0);
    QVector<quint8> neutral(stripBands, 0);
    const auto mergeProfile = [&](const QVector<QVector<quint8>> &pages, QVector<quint8> *target) {
        for (int page = first; page <= last; ++page) {
            const QVector<quint8> &profile = pages.value(page);
            if (profile.isEmpty()) {
                continue;
            }
            const int offset = offsets.at(page - first);
            const int height = pageSizes.at(page).height();
            for (int band = 0; band < profile.size(); ++band) {
                const int top = qMin(height, band * kQuietBandRows);
                const int bottom = qMin(height, top + kQuietBandRows);
                for (int row = top; row < bottom; ++row) {
                    quint8 &cell = (*target)[(offset + row) / kQuietBandRows];
                    cell = qMax(cell, profile.at(band));
                }
            }
        }
    };
    mergeProfile(pageDominant, &dominant);
    mergeProfile(pageDominantPair, &dominantPair);
    mergeProfile(pageNeutral, &neutral);
    // The artwork carries the same two profiles per page (see `PageArtwork`), and a
    // caller may hand in only that copy. Merge it as well; taking the larger share
    // of the two sources is what makes the blank map independent of which one the
    // caller filled in.
    QVector<QVector<quint8>> artworkDominant(qMax(0, last + 1));
    QVector<QVector<quint8>> artworkNeutral(qMax(0, last + 1));
    for (int page = first; page <= last && page < artwork.size(); ++page) {
        artworkDominant[page] = artwork.at(page).dominant;
        artworkNeutral[page] = artwork.at(page).neutral;
    }
    mergeProfile(artworkDominant, &dominant);
    mergeProfile(artworkNeutral, &neutral);
    // The paper profile and the fill of each band, merged the same way: a page
    // carries them in its artwork (see `PageArtwork`), and the whole strip needs
    // them to know whether a page is blank.
    QVector<QVector<quint8>> pagePaper(qMax(0, last + 1));
    QVector<QVector<quint8>> pageFill(qMax(0, last + 1));
    for (int page = first; page <= last && page < artwork.size(); ++page) {
        pagePaper[page] = artwork.at(page).paper;
        pageFill[page] = artwork.at(page).fill;
    }
    QVector<quint8> paperShare(stripBands, 0);
    QVector<quint8> fillGrey(stripBands, 0);
    mergeProfile(pagePaper, &paperShare);
    mergeProfile(pageFill, &fillGrey);

    // What each band of the strip is made of. A band is *one tone* when it is the
    // paper of its page, one light neutral fill of its own (the off-white of an
    // export, the fill of a large balloon, the flat white inside a drawing), or
    // one dark neutral fill (a gutter on a black page). Only a one-tone band is
    // blank: a coloured sky, a gradient and a shaded drawing are not, however few
    // edges they carry. Paper texture and a scan's noise are one tone here even
    // when they are not one value: the tone is the page's own paper, measured
    // within tolerance, so a white band that a JPEG smeared still reads as blank
    // and its rows can be dropped.
    // Whether the run carries a paper or fill map at all. A caller that hands in
    // only the structure (the edge signature) or the quietness profile has no way
    // to say a band is one tone; the blank map falls back to the measured gaps and
    // the thin-blank hint then.
    bool colourProfiles = false;
    for (int page = first; page <= last && page < artwork.size(); ++page) {
        if (!artwork.at(page).paper.isEmpty() || !artwork.at(page).fill.isEmpty()) {
            colourProfiles = true;
            break;
        }
    }
    const auto bandIsOneTone = [&paperShare, &fillGrey, &dominant, &neutral](int band) {
        if (paperShare.value(band, 0) >= kPaperShare) {
            return true;
        }
        if (fillGrey.value(band, 0) >= kFillGrey && dominant.value(band, 0) >= kFillShare) {
            return true;
        }
        return fillGrey.value(band, 0) <= kInkFillGrey && dominant.value(band, 0) >= kFillShare &&
                neutral.value(band, 0) >= kInkFillNeutral;
    };
    // Whether the rows of a band may also be dropped once a page ends in it: the
    // blank must be the page's own paper *and* carry no edges. A band that is 95
    // percent paper but has a line drawn across it is not blank, however small the
    // line: it is the white of a drawing, and dropping it would erase part of the
    // picture. A flat fill that is not the page's paper (a navy shirt, a coloured
    // sky, a black coat) is part of the drawing as well, however few edges it
    // carries: only a measured empty band may drop such a tone, because there the
    // measurement, not the colour, is the evidence. The edge half of the rule is
    // asked per row, from the ink profile, where the blank map is built.

    // A measured gap is blank: the empty-band measurement found no edge in it, and
    // the reader's drift setting accepted it. The colour profiles are asked as well,
    // but only to *drop* its rows (see the blank map below): a tinted page whose
    // paper profile is empty still has a real gutter, and a band the measurement
    // called one colour is one tone whichever tone it is. A band the measurement
    // called textured (a gradient, a sky) is not blank unless its bands are one tone
    // of the page's paper or ink, which is how the paper texture of a scan is
    // promoted while a coloured fade is not.
    const bool oneToneMeasured = colourProfiles;
    for (Gap &gap : gaps) {
        gap.edges = false;
        if (!oneToneMeasured) {
            gap.oneTone = !gap.soft;
            continue;
        }
        const int firstBand = qMax(0, gap.top / kQuietBandRows);
        const int lastBand = qMin(stripBands - 1, (gap.bottom - 1) / kQuietBandRows);
        int blankRows = 0;
        int rows = 0;
        for (int band = firstBand; band <= lastBand; ++band) {
            const int from = qMax(gap.top, band * kQuietBandRows);
            const int to = qMin(gap.bottom, (band + 1) * kQuietBandRows);
            if (to <= from) {
                continue;
            }
            rows += to - from;
            if (bandIsOneTone(band)) {
                blankRows += to - from;
            }
        }
        const bool profileOneTone = rows > 0 && blankRows * 100 >= 80 * rows;
        gap.oneTone = !gap.soft || profileOneTone;
        gap.soft = !gap.oneTone;
    }

    // A band that is not one tone is not blank: a coloured sky, a gradient, a
    // shaded drawing. It does not end a block either, so the page rule never cuts
    // through a drawing there however few edges the measurement found.
    {
        QVector<Gap> solid;
        solid.reserve(gaps.size());
        for (const Gap &gap : std::as_const(gaps)) {
            if (gap.oneTone) {
                solid.append(gap);
            }
        }
        gaps = solid;
    }

    // The balloons of the run, merged in strip rows. A cut inside one leaves half
    // a line of dialogue on each page, so every rule below has to know where they
    // are; a decoration that was not found simply leaves the rule as it was. The
    // detector always runs with the measurement: there is no switch, because a cut
    // through a line of text is never the right page.
    QVector<TextRegion> balloons;
    {
        for (int page = first; page <= last; ++page) {
            if (page >= artwork.size()) {
                continue;
            }
            const int offset = offsets.at(page - first);
            const int height = pageSizes.at(page).height();
            // The rows a cut must stay out of: the glyphs the detector found, plus
            // a guard. The detector's box ends a row or two short of the halo a
            // downscaled line leaves, and a cut that touches it still shaves the
            // bottom of the letters. The halo is a few stored rows, not a share of
            // the page: half a percent of a 10000-row webtoon page is 50 rows, which
            // merged a whole column of balloons into one wall and forbade every cut
            // between them.
            const int guard = qMax(2, qRound(width * 0.005));
            for (const TextRegion &region : artwork.at(page).balloons) {
                const int top = offset + qMax(0, qBound(0, region.top, height) - guard);
                const int bottom = offset + qMin(height, qBound(0, region.bottom, height) + guard);
                if (bottom <= top) {
                    continue;
                }
                if (!balloons.isEmpty() && top <= balloons.last().bottom) {
                    balloons.last().bottom = qMax(balloons.last().bottom, bottom);
                } else {
                    balloons.append({ top, bottom });
                }
            }
        }
    }

    // The outer edge of each balloon, in strip rows: the fill the letters sit on,
    // which the detector grew out to the outline that closes it. A page may end
    // just outside one; a cut inside one is what shaves the frame of every balloon
    // the reader turns past, and compressing one squashes it. Not every region has
    // a frame (a caption written straight on the page's paper has no outline), and
    // the list is only as good as the detector, so it is never a hard guard on its
    // own: the letters' guard above is.
    QVector<TextRegion> frames;
    {
        QVector<TextRegion> collected;
        for (int page = first; page <= last; ++page) {
            if (page >= artwork.size()) {
                continue;
            }
            const int offset = offsets.at(page - first);
            const int height = pageSizes.at(page).height();
            for (const TextRegion &region : artwork.at(page).balloons) {
                if (!region.hasFrame()) {
                    continue;
                }
                const int top = offset + qBound(0, region.frameTop, height);
                const int bottom = offset + qBound(0, region.frameBottom, height);
                // A frame bigger than two pages wide is not a balloon: it is the
                // white panel a column of balloons sits on (a phone screen, a title
                // card). Treating it as a balloon guards half the page and leaves no
                // blank to end the page at, which is the page that grew to several
                // screens. A balloon is compact; the panel is blank paper to the
                // cutter, and the letters in it stay walls.
                if (bottom - top > 2 * width) {
                    continue;
                }
                if (bottom > top) {
                    collected.append({ top, bottom });
                }
            }
        }
        std::sort(collected.begin(), collected.end(), [](const TextRegion &first, const TextRegion &second) {
            return first.top < second.top;
        });
        for (const TextRegion &frame : std::as_const(collected)) {
            if (!frames.isEmpty() && frame.top <= frames.last().bottom) {
                frames.last().bottom = qMax(frames.last().bottom, frame.bottom);
            } else {
                frames.append(frame);
            }
        }
    }
    // A frame is a guess; a measured blank is evidence. When the detector grew a
    // frame over a whole measured band - a caption whose frame leaked up into the
    // white above it, a border that grew around a column of balloons - the band is
    // the stronger fact: the frame stops being the outline of a balloon. Dropping
    // it here is what keeps the band a page boundary, a row a page may end in and
    // a run the reader may compress; the letters keep their own guard, so no cut
    // reaches the words. A frame that merely touches a band is untouched: the band
    // is split around it and the balloon stays whole.
    if (!gaps.isEmpty()) {
        QVector<TextRegion> keptFrames;
        keptFrames.reserve(frames.size());
        for (const TextRegion &frame : std::as_const(frames)) {
            bool coversBlank = false;
            for (const Gap &gap : std::as_const(gaps)) {
                if (frame.top <= gap.top && frame.bottom >= gap.bottom) {
                    coversBlank = true;
                    break;
                }
            }
            if (!coversBlank) {
                keptFrames.append(frame);
            }
        }
        frames = keptFrames;
    }

    // The coarse edge layout of the run, on the same band grid as the profiles.
    // A band a page did not measure keeps the zeros, which read as "no evidence"
    // and never forbid a cut.
    const int structureBands = (total + kQuietBandRows - 1) / kQuietBandRows;
    QVector<quint8> structure;
    if (!artwork.isEmpty()) {
        structure.fill(0, structureBands * kStructureBins);
        for (int page = first; page <= last; ++page) {
            if (page >= artwork.size() || artwork.at(page).structure.isEmpty()) {
                continue;
            }
            const QVector<quint8> &profile = artwork.at(page).structure;
            const int offset = offsets.at(page - first);
            const int height = pageSizes.at(page).height();
            const int pageBands = (height + kQuietBandRows - 1) / kQuietBandRows;
            for (int band = 0; band < pageBands; ++band) {
                const int pageTop = band * kQuietBandRows;
                const int pageBottom = qMin(height, pageTop + kQuietBandRows);
                const int stripFirst = (offset + pageTop) / kQuietBandRows;
                const int stripLast = (offset + pageBottom - 1) / kQuietBandRows;
                for (int strip = qMax(0, stripFirst); strip <= stripLast && strip < structureBands; ++strip) {
                    for (int bin = 0; bin < kStructureBins; ++bin) {
                        const int value = profile.value(band * kStructureBins + bin, 0);
                        quint8 &cell = structure[strip * kStructureBins + bin];
                        cell = quint8(qMax(int(cell), value));
                    }
                }
            }
        }
    }

    // The second measurement of the run: the edge-free bands the reader's drift
    // setting threw away as gradients. Only a page that would otherwise be left
    // longer than the limit reads them, and only to end a page there: they are
    // never compressed, because a band that drifts may be a drawing's sky.
    QVector<Gap> audit;
    for (int page = first; page <= last; ++page) {
        const int offset = offsets.at(page - first);
        const int height = pageSizes.at(page).height();
        for (const Gap &pageGap : auditGaps.value(page)) {
            Gap gap { qBound(0, pageGap.top, height), qBound(0, pageGap.bottom, height), false, false, false };
            if (gap.bottom <= gap.top) {
                continue;
            }
            gap.top += offset;
            gap.bottom += offset;
            if (!audit.isEmpty() && gap.top <= audit.last().bottom) {
                audit.last().bottom = qMax(audit.last().bottom, gap.bottom);
            } else {
                audit.append(gap);
            }
        }
    }

    // The paper gutters and the blank runs of the run are read from the band map
    // below (`blankRuns`): the boundary a joined page has when the empty-band
    // measurement found nothing, because a balloon sitting in the gutter draws an
    // outline on it, is a run of one-tone bands that carries edges. It is one map
    // now, so a cut and a compression see the same blank.

    // Whether a row runs through a balloon. The list is sorted and disjoint.
    const auto inBalloon = [&balloons](int row) {
        int low = 0;
        int high = int(balloons.size()) - 1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            const TextRegion &region = balloons.at(middle);
            if (row < region.top) {
                high = middle - 1;
            } else if (row >= region.bottom) {
                low = middle + 1;
            } else {
                return true;
            }
        }
        return false;
    };
    // Whether a row runs through the fill of a balloon, its outline included. A
    // cut there shaves the frame; a compression there squashes it.
    const auto inFrame = [&frames](int row) {
        int low = 0;
        int high = int(frames.size()) - 1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            const TextRegion &frame = frames.at(middle);
            if (row < frame.top) {
                high = middle - 1;
            } else if (row >= frame.bottom) {
                low = middle + 1;
            } else {
                return true;
            }
        }
        return false;
    };
    // Whether `row` is an edge of a frame rather than a row inside one. A boundary
    // there leaves the balloon whole on one of the two pages - the page above ends
    // before the outline, or the page below starts after it - so it is the last
    // legal place a cut may use when the blank the balloon wants is not there.
    const auto onFrameEdge = [&frames](int row) {
        int low = 0;
        int high = int(frames.size()) - 1;
        int found = -1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            if (frames.at(middle).top <= row) {
                found = middle;
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        }
        if (found < 0) {
            return false;
        }
        return row == frames.at(found).top || row == frames.at(found).bottom;
    };
    // A cut row has to stay this far from a line of letters even outside its own
    // guard: a downscaled glyph leaves a halo, and a row just below the box still
    // touches the bottom of the words. The guard already carries a few rows; these
    // two are the final margin every rule below shares.
    constexpr int kTextCutMargin = 2;
    const auto touchesText = [&inBalloon](int row) {
        return inBalloon(row) || inBalloon(row - kTextCutMargin) || inBalloon(row + kTextCutMargin);
    };
    // The white a balloon keeps around its words. A cut a few rows under the last
    // line is a cut through the balloon even though those rows are blank: the fill
    // and the outline are still there. About two lines of dialogue on an 800 pixel
    // page, and never less than two bands. A blank shorter than this is not used as
    // a page break at all, and the page is left longer instead.
    const int textPadding = qMax(2 * kQuietBandRows, width / 10);
    // The outline itself needs the same room as the words: a page seam that runs
    // along it shows the balloon cut off at the edge of the page, and a margin of
    // one band is not visible on a phone. The frame is the outer edge of the
    // balloon, so this is the distance a cut keeps from it.
    const int frameMargin = textPadding;
    // Whether the row is inside the padding a line of text owns below itself.
    const auto inTextPadding = [&balloons, textPadding](int row) {
        for (const TextRegion &region : std::as_const(balloons)) {
            if (region.bottom <= row && row < region.bottom + textPadding) {
                return true;
            }
        }
        return false;
    };
    // Every row a cut must keep away from, text and balloon frames together. A
    // framed balloon is one region here (the frame contains the letters); an
    // unframed caption is the letters alone. The two lists are already sorted and
    // disjoint internally, so merging them by row is enough to answer "what is the
    // nearest protected row above/below this cut".
    QVector<TextRegion> protectedRegions;
    protectedRegions.reserve(balloons.size() + frames.size());
    protectedRegions += balloons;
    protectedRegions += frames;
    std::sort(protectedRegions.begin(), protectedRegions.end(),
              [](const TextRegion &first, const TextRegion &second) { return first.top < second.top; });
    {
        QVector<TextRegion> merged;
        merged.reserve(protectedRegions.size());
        for (const TextRegion &region : std::as_const(protectedRegions)) {
            if (!merged.isEmpty() && region.top <= merged.last().bottom) {
                merged.last().bottom = qMax(merged.last().bottom, region.bottom);
            } else {
                merged.append(region);
            }
        }
        protectedRegions = merged;
    }
    // The nearest protected region above `row` (its bottom is at or before the
    // row), or nullptr. Binary search: the list is sorted and disjoint, so the
    // bottoms rise with the tops.
    const auto protectedAbove = [&protectedRegions](int row) -> const TextRegion * {
        int low = 0;
        int high = int(protectedRegions.size()) - 1;
        int found = -1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            if (protectedRegions.at(middle).bottom <= row) {
                found = middle;
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        }
        return found < 0 ? nullptr : &protectedRegions.at(found);
    };
    // The nearest protected region below `row` (its top is at or after the row),
    // or nullptr. When the row is inside a region the caller has already rejected
    // the cut; this returns the region that starts after it.
    const auto protectedBelow = [&protectedRegions](int row) -> const TextRegion * {
        int low = 0;
        int high = int(protectedRegions.size()) - 1;
        int found = -1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            if (protectedRegions.at(middle).top >= row) {
                found = middle;
                high = middle - 1;
            } else {
                low = middle + 1;
            }
        }
        return found < 0 ? nullptr : &protectedRegions.at(found);
    };
    // The nearest line of words above/below `row`, without the frame grown around
    // it. The white between two lines of one frame is bounded by the lines: the
    // frame encloses both, so it is not an outline the turn can shave, and using
    // its edge would push the cut against the second balloon instead of keeping it
    // in the middle of the white.
    const auto textAbove = [&balloons](int row) -> const TextRegion * {
        int low = 0;
        int high = int(balloons.size()) - 1;
        int found = -1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            if (balloons.at(middle).bottom <= row) {
                found = middle;
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        }
        return found < 0 ? nullptr : &balloons.at(found);
    };
    const auto textBelow = [&balloons](int row) -> const TextRegion * {
        int low = 0;
        int high = int(balloons.size()) - 1;
        int found = -1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            if (balloons.at(middle).top >= row) {
                found = middle;
                high = middle - 1;
            } else {
                low = middle + 1;
            }
        }
        return found < 0 ? nullptr : &balloons.at(found);
    };
    // The white a page keeps between a cut and the nearest protected object. It is
    // the same unit as the balloon padding: a cut this close to a frame looks like
    // it shaved the balloon even when it is one row outside it.
    const int protectedMargin = qMax(textPadding, frameMargin);

    // How different the edge signatures of two bands are: 0..4080, -1 when one of
    // the bands is outside the run. Inside one figure the edges stay where they
    // are; the boundary between two pictures moves or removes them across the whole
    // width at once.
    const auto bandDistance = [&structure, structureBands](int firstBand, int secondBand) {
        if (structure.isEmpty() || firstBand < 0 || secondBand < 0 || firstBand >= structureBands ||
            secondBand >= structureBands) {
            return -1;
        }
        int sum = 0;
        for (int bin = 0; bin < kStructureBins; ++bin) {
            sum += qAbs(int(structure.at(firstBand * kStructureBins + bin)) -
                        int(structure.at(secondBand * kStructureBins + bin)));
        }
        return sum;
    };
    // The edge energy of one band, 0..4080: how much there is to compare at all.
    const auto bandTexture = [&structure, structureBands](int band) {
        if (structure.isEmpty() || band < 0 || band >= structureBands) {
            return 0;
        }
        int sum = 0;
        for (int bin = 0; bin < kStructureBins; ++bin) {
            sum += int(structure.at(band * kStructureBins + bin));
        }
        return sum;
    };
    // The share of a band's slices that carry an edge, in percent: a border line or
    // the top of a panel runs across the width, an object inside a drawing does not.
    const auto bandCoverage = [&structure, structureBands](int band) {
        if (structure.isEmpty() || band < 0 || band >= structureBands) {
            return 0;
        }
        int covered = 0;
        for (int bin = 0; bin < kStructureBins; ++bin) {
            if (structure.at(band * kStructureBins + bin) >= kStepBin) {
                ++covered;
            }
        }
        return covered * 100 / kStructureBins;
    };
    // Whether the same drawing continues between the band above a row and the band
    // below it. The two bands next to the row are the main evidence; the pairs one
    // and two bands further into each side are compared as well, and the median
    // decides, so a single noisy band (a highlight, a strand of hair) cannot decide
    // on its own: a genuine boundary shows the same difference in all of them. Only
    // two textured sides say anything: two flat fills agree about nothing, which
    // leaves the blank band or the step itself to decide.
    enum class Continuity { Same,
                            Different,
                            Unknown };
    const auto continuityBetween = [&bandDistance, &bandTexture, structureBands](int above, int below) {
        if (structureBands <= 1 || bandTexture(above) < kStructureTexture ||
            bandTexture(below) < kStructureTexture) {
            return Continuity::Unknown;
        }
        int distances[3];
        for (int shift = 0; shift < 3; ++shift) {
            const int distance = bandDistance(above - shift, below + shift);
            if (distance < 0) {
                return Continuity::Unknown;
            }
            distances[shift] = distance;
        }
        std::sort(distances, distances + 3);
        return distances[1] < kStructureSame ? Continuity::Same : Continuity::Different;
    };
    // Whether the same drawing continues across `row`. Used to keep a cut out of a
    // figure where it is smoothest, and to tell a step that is a page boundary from
    // a hard edge inside one drawing.
    const auto drawingContinues = [&continuityBetween](int row) {
        const int band = row / kQuietBandRows;
        return continuityBetween(band - 1, band) == Continuity::Same;
    };
    // Whether `row` is the seam between two pictures: an edge across the width that
    // the drawing does not continue across. This is the one place a cut may pass
    // through drawn rows, and only because the rows are the line where one picture
    // ends and the next starts. The line itself still carries ink, so a blade on it
    // is refused by `boundaryEvidence`; the cut lands on a blank row of the step
    // beside it.
    const auto isStep = [&bandCoverage, &continuityBetween](int row) {
        const int band = row / kQuietBandRows;
        return bandCoverage(band) >= kStepCoverage && continuityBetween(band - 1, band) == Continuity::Different;
    };
    // A band that reaches into a balloon is not blank: the glyphs, the frame and
    // their guard are rows a cut must not use. Any measured gap that touches one is
    // split around it, so the whole balloon stays on the page that shows it and the
    // blank above or below it can still end a page. The split uses the frame, not
    // the letters: a gap that runs up to the letters would leave the outline and the
    // white around it on the wrong side of the block boundary.
    if (!protectedRegions.isEmpty()) {
        const auto touchesProtectedAbove = [&protectedRegions](int row) {
            for (const TextRegion &region : std::as_const(protectedRegions)) {
                if (region.bottom == row) {
                    return true;
                }
            }
            return false;
        };
        const auto touchesProtectedBelow = [&protectedRegions](int row) {
            for (const TextRegion &region : std::as_const(protectedRegions)) {
                if (region.top == row) {
                    return true;
                }
            }
            return false;
        };
        QVector<Gap> trimmed;
        trimmed.reserve(gaps.size());
        for (const Gap &gap : std::as_const(gaps)) {
            int cursor = gap.top;
            for (const TextRegion &region : std::as_const(protectedRegions)) {
                if (region.bottom <= cursor || region.top >= gap.bottom) {
                    continue;
                }
                const int top = qMax(cursor, gap.top);
                const int bottom = qMin(gap.bottom, region.top);
                if (bottom - top >= kMinBackgroundRows &&
                    !(touchesProtectedAbove(top) && touchesProtectedBelow(bottom))) {
                    Gap piece = gap;
                    piece.top = top;
                    piece.bottom = bottom;
                    trimmed.append(piece);
                }
                cursor = qMax(cursor, region.bottom);
            }
            const int top = qMax(cursor, gap.top);
            if (gap.bottom - top >= kMinBackgroundRows &&
                !(touchesProtectedAbove(top) && touchesProtectedBelow(gap.bottom))) {
                Gap piece = gap;
                piece.top = top;
                piece.bottom = gap.bottom;
                trimmed.append(piece);
            }
        }
        gaps = trimmed;
    }

    // A white band inside one drawing is not a picture boundary: the edge signature
    // above and below it agrees, so the same figure on the same floor runs across
    // it. The band stops being a page boundary but it stays in the list: it is still
    // blank rows, so the page that holds the drawing compresses them away instead
    // of showing a block of white in the middle. A band at the top or bottom of the
    // run is left as the boundary it looks like, and so is one whose sides carry no
    // edges at all: two flat fills agree about nothing, and the band itself is the
    // only evidence left.
    if (!structure.isEmpty()) {
        for (Gap &gap : gaps) {
            if (gap.top <= 0 || gap.bottom >= total) {
                continue;
            }
            const int above = (gap.top - 1) / kQuietBandRows;
            const int below = gap.bottom / kQuietBandRows;
            gap.insideDrawing = continuityBetween(above, below) == Continuity::Same;
        }
    }
    // The rows a measured blank covers, for the two questions every later rule
    // asks about a row: may a page end here (I2'), and is the row empty enough to
    // drop. A measured blank is its own evidence - the measurement found no edge
    // in it - so it needs neither the quiet test nor the continuity test below.
    QVector<quint8> gapRows(total, 0);
    for (const Gap &gap : std::as_const(gaps)) {
        for (int row = qMax(0, gap.top); row < qMin(total, gap.bottom); ++row) {
            gapRows[row] = 1;
        }
    }

    // The blank map of the run, band by band, and the runs it makes. This is the
    // one answer to "what is blank": a band is blank when it is one tone of its
    // page (see `bandIsOneTone`). A *clean* blank carries no edges and is the one
    // a page may drop; a blank with edges is the paper a balloon outline or a
    // caption bar is drawn on, so a page may end there but the rows stay. The
    // text guard and the reader's kept colours are rows that stay too, and they
    // split a run as well, so no cut and no compression can fall inside them.
    struct BlankRun {
        int top = 0;
        int bottom = 0;
        bool clean = false;
        bool insideDrawing = false;

        int height() const { return bottom - top; }
    };
    // The one-tone rows without an edge: the paper a page may end in and drop.
    QVector<BlankRun> cleanBlanks;
    // The one-tone rows that still carry an edge: the paper a balloon outline or a
    // panel border is drawn on. They are blank, but not droppable.
    QVector<BlankRun> gutterBlanks;
    QVector<QPair<int, int>> compressRuns;
    // The thin-blank hint of a caller with no colour profiles: a short run of calm
    // rows between two textured sides. It is a place a page may end and never a
    // place its rows are dropped, so it is a weak valley, not a measured blank.
    QVector<QPair<int, int>> hintBlanks;
    {
        // Row by row, not band by band: a measured gap has exact bounds, and a run
        // that snapped to the 16-row grid would take a few rows of the drawing
        // beside it. The profiles are per band, so their rows are filled from the
        // band; the gaps overwrite theirs with the rows the measurement found.
        QVector<quint8> blankClass(total, 0); // 1 = one tone with edges, 2 = clean, 3 = clean but never dropped
        QVector<quint8> droppable(total, 0);
        QVector<quint8> guardRows(total, 0);
        QVector<quint8> keptRows(total, 0);
        QVector<quint8> insideRows(total, 0);
        if (colourProfiles) {
            for (int band = 0; band < stripBands; ++band) {
                if (!bandIsOneTone(band)) {
                    continue;
                }
                // The ink of the row, not the smallest ink of the band: a band of
                // a drawing with one blank row between two inked ones is not
                // clean, and dropping it would erase the strokes. The row may be
                // dropped only when the band is the page's own paper and the row
                // itself has no ink.
                const bool dropTone = paperShare.value(band, 0) >= kPaperShare;
                const int top = band * kQuietBandRows;
                const int bottom = qMin(total, top + kQuietBandRows);
                for (int row = top; row < bottom; ++row) {
                    const bool clean = clearAcrossInk(row, 0);
                    blankClass[row] = clean ? 2 : 1;
                    if (dropTone && clean) {
                        droppable[row] = 1;
                    }
                }
            }
        }
        for (const Gap &gap : std::as_const(gaps)) {
            for (int row = qMax(0, gap.top); row < qMin(total, gap.bottom); ++row) {
                if (gap.oneTone) {
                    blankClass[row] = 2;
                    // A gap the measurement called one colour may be dropped; a
                    // textured one only when its bands are one tone of the page's
                    // paper or ink, which is what promotes the paper texture of a
                    // scan while leaving a coloured fade on the page.
                    if (!gap.soft || droppable.at(row) != 0) {
                        droppable[row] = 1;
                    }
                }
                if (gap.kept) {
                    keptRows[row] = 1;
                }
                if (gap.insideDrawing) {
                    insideRows[row] = 1;
                }
            }
        }
        // A caller with no paper or fill map (one that only hands in the quiet and
        // colour profiles) still has the old thin-blank hint: a short run of calm
        // paper between two textured drawings. It is a cut point and never a
        // compression, because without the colour map it cannot be told from the
        // calm part of a drawing.
        if (!colourProfiles) {
            for (int band = 1; band + 1 < stripBands;) {
                if (quiet.value(band, 255) > kThinBlankQuiet) {
                    ++band;
                    continue;
                }
                int first = band;
                while (first > 1 && quiet.value(first - 1, 255) <= kThinBlankQuiet) {
                    --first;
                }
                int last = band;
                while (last + 2 < stripBands && quiet.value(last + 1, 255) <= kThinBlankQuiet) {
                    ++last;
                }
                band = last + 1;
                if (last - first + 1 > kThinBlankBands) {
                    continue;
                }
                if (quiet.value(first - 1, 255) < kThinBlankTexture ||
                    quiet.value(last + 1, 255) < kThinBlankTexture) {
                    continue;
                }
                int neutralSum = 0;
                for (int at = first; at <= last; ++at) {
                    neutralSum += neutral.value(at, 0);
                }
                if (neutralSum / (last - first + 1) < kThinBlankNeutral) {
                    continue;
                }
                const int top = first * kQuietBandRows;
                const int bottom = qMin(total, (last + 1) * kQuietBandRows);
                for (int row = top; row < bottom; ++row) {
                    if (blankClass.at(row) == 0) {
                        blankClass[row] = 3;
                    }
                }
            }
        }
        // The rows a cut must stay out of: the glyphs themselves. A line of words is
        // a wall - a cut through it is never the right page - and its guard also
        // splits a blank run, so a blank that runs up to the letters is not used.
        for (const TextRegion &region : std::as_const(balloons)) {
            for (int row = qMax(0, region.top); row < qMin(total, region.bottom); ++row) {
                guardRows[row] = 1;
            }
        }
        // The rows a compression must keep: the words plus the padding a balloon
        // owns around them. That padding is the balloon's own white, and dropping
        // it would leave the words against the outline; it is measured from the
        // words, not from the frame. The frame is the detector's guess at the
        // outline and it grows over the drawing whenever the white it stands on is
        // wide enough (77% of the frames of one book are more than four lines taller
        // than their words, the tallest 8948 rows), so guarding the frame is what
        // kept whole bands of a page from ever being compressed. The frame still
        // decides which line of words belongs to which balloon, and how far a cut
        // stays from the outline.
        QVector<quint8> keepRows(total, 0);
        for (const TextRegion &region : std::as_const(balloons)) {
            const int top = qMax(0, region.top - textPadding);
            const int bottom = qMin(total, region.bottom + textPadding);
            for (int row = top; row < bottom; ++row) {
                keepRows[row] = 1;
            }
        }

        // Whether this book's own background is dark. A black-paper page has a
        // paper share of 0 on every band, so the paper test above never calls its
        // blanks blank and a band of black paper is shown at full height between
        // two drawings. Which of the two a book uses is measurable: count the
        // quiet one-tone bands of each kind, the dark neutral fills and the light
        // ones, and the side that wins is the page. Text-guarded bands are left
        // out: the white of a balloon is not the paper of a black page.
        int darkBands = 0;
        int lightBands = 0;
        for (int band = 0; band < stripBands; ++band) {
            if (quiet.value(band, 255) > kThinBlankTexture) {
                continue;
            }
            const int from = band * kQuietBandRows;
            const int to = qMin(total, from + kQuietBandRows);
            bool guarded = false;
            for (int at = from; at < to && !guarded; ++at) {
                guarded = guardRows.at(at) != 0;
            }
            if (guarded) {
                continue;
            }
            if (fillGrey.value(band, 0) <= kInkFillGrey && dominant.value(band, 0) >= kFillShare &&
                neutral.value(band, 0) >= kInkFillNeutral) {
                ++darkBands;
            } else if (paperShare.value(band, 0) >= kPaperShare ||
                       (fillGrey.value(band, 0) >= kFillGrey && dominant.value(band, 0) >= kFillShare)) {
                ++lightBands;
            }
        }
        const bool darkPaper = darkBands >= 8 && darkBands > lightBands;
        const auto bandIsBackgroundTone = [&fillGrey, &dominant, &neutral, darkPaper](int band) {
            return darkPaper && fillGrey.value(band, 0) <= kInkFillGrey && dominant.value(band, 0) >= kFillShare &&
                    neutral.value(band, 0) >= kInkFillNeutral;
        };

        int row = 0;
        while (row < total) {
            if (blankClass.at(row) == 0) {
                ++row;
                continue;
            }
            const int first = row;
            const quint8 kind = blankClass.at(row);
            const bool guard = guardRows.at(row) != 0;
            const bool kept = keptRows.at(row) != 0;
            const bool inside = insideRows.at(row) != 0;
            while (row < total && blankClass.at(row) == kind && guardRows.at(row) == quint8(guard) &&
                   keptRows.at(row) == quint8(kept) && insideRows.at(row) == quint8(inside)) {
                ++row;
            }
            const int last = row - 1;
            const int top = first;
            const int bottom = row;
            if (bottom - top < kMinBackgroundRows || guard) {
                // Text may never be cut or dropped: the guard is a wall.
                continue;
            }
            if (kind == 1) {
                gutterBlanks.append({ top, bottom, false, inside });
                continue;
            }
            // The page's own background may be dropped whatever its colour: a
            // black-paper page has no paper share, and the band of black between
            // two drawings is exactly what the reader asked to compress. The run
            // has to be tall enough to be a blank and not a garment or a
            // silhouette, and its two ends have to be the background tone.
            if (!inside && bottom - top >= kMinCompressRows && bandIsBackgroundTone(top / kQuietBandRows) &&
                bandIsBackgroundTone((bottom - 1) / kQuietBandRows)) {
                for (int at = top; at < bottom; ++at) {
                    droppable[at] = 1;
                }
            }
            // A run the drawing continues across is the white inside one picture,
            // not a page blank: it stays a picture row in the layer map.
            if (!inside) {
                cleanBlanks.append({ top, bottom, true, false });
            }
        }

        // The rows the reader may drop, one run at a time: blank, one tone, no
        // edges, not text and not a colour the reader keeps. This is a different
        // question from "may a page end here", which is why it is a second scan:
        // a thin blank is a cut point but its rows stay, and a measured gap whose
        // bands are not one tone is blank to the eye that found no edge.
        int dropRow = 0;
        while (dropRow < total) {
            if (droppable.at(dropRow) == 0 || keepRows.at(dropRow) != 0 || keptRows.at(dropRow) != 0) {
                ++dropRow;
                continue;
            }
            const int first = dropRow;
            while (dropRow < total && droppable.at(dropRow) != 0 && keepRows.at(dropRow) == 0 &&
                   keptRows.at(dropRow) == 0) {
                ++dropRow;
            }
            if (dropRow - first < 2 * kQuietBandRows) {
                continue;
            }
            // The white between two lines of one balloon is already guarded: the
            // text guard and the frame cover it, so a run this scan sees is the
            // blank between two balloons or beside one, not the inside of a balloon.
            // Dropping it is what takes the white a page turn used to split in half
            // out of both pages.
            //
            // A run the measurement did *not* call blank is only dropped when it
            // is at least twice the padding a balloon owns: shorter, it is the white
            // a balloon keeps around its own words (or the margin under its tail),
            // and deleting it squeezes the balloon into a strip of its outline. The
            // measurement is the evidence for a blank; a paper-coloured fill is not.
            // This is what keeps a balloon whole when the text detector missed one
            // of its lines and the frame behind it was never marked.
            bool measured = false;
            for (const Gap &gap : std::as_const(gaps)) {
                if (gap.top < dropRow && gap.bottom > first) {
                    measured = true;
                    break;
                }
            }
            if (!measured && dropRow - first < 2 * textPadding) {
                continue;
            }
            compressRuns.append({ first, dropRow });
        }

        // The hint runs, for the weight map below: `blankClass` 3 is the calm run
        // that is a cut point but never a compression (see the branch above).
        for (int at = 0; at < total;) {
            if (blankClass.at(at) != 3) {
                ++at;
                continue;
            }
            const int first = at;
            while (at < total && blankClass.at(at) == 3) {
                ++at;
            }
            if (at - first >= kMinBackgroundRows) {
                hintBlanks.append({ first, at });
            }
        }
    }

    // A thin flat separator that is not the page's paper: a black gutter on a white
    // page, a coloured band between two pictures. It is a page boundary only when
    // the picture on one side is not the picture on the other; a coat, a belt or a
    // sky inside one drawing continues across it and is not a blank.
    const auto runIsPaper = [&paperShare](const BlankRun &run) {
        int rows = 0;
        int paperRows = 0;
        for (int band = run.top / kQuietBandRows; band <= (run.bottom - 1) / kQuietBandRows; ++band) {
            const int from = qMax(run.top, band * kQuietBandRows);
            const int to = qMin(run.bottom, (band + 1) * kQuietBandRows);
            if (to <= from) {
                continue;
            }
            rows += to - from;
            if (paperShare.value(band, 0) >= kPaperShare) {
                paperRows += to - from;
            }
        }
        return rows > 0 && paperRows * 100 >= 90 * rows;
    };
    const auto runIsSeparator = [&](const BlankRun &run) {
        if (run.height() > kThinBlankBands * kQuietBandRows) {
            return false;
        }
        const int above = (run.top - 1) / kQuietBandRows;
        const int below = run.bottom / kQuietBandRows;
        return continuityBetween(above, below) == Continuity::Different || isStep(run.top) ||
                isStep(run.bottom);
    };

    // ---------------------------------------------------------------------
    // The layers of the strip.
    //
    // A webtoon page is four layers drawn on top of each other: the paper, the
    // picture, the balloon (a frame around a line of words) and the words. They
    // overlap - a balloon sits in a blank band, its words sit inside its frame, a
    // white garment sits inside a drawing - so a row is judged by the most
    // expensive layer that covers it, never by the first one found. That is what
    // makes the placement come out right:
    //
    // - the white inside a balloon is not the page's paper, even when it has the
    //   same colour: the balloon layer outbids the paper layer;
    // - a white garment inside a drawing is not a blank: a row is a picture unless
    //   something proves it is blank, and the picture layer outbids the paper;
    // - the white between two balloons is a blank band, or the padding ring when
    //   it is narrower than the padding each balloon owns, so it is the cheapest
    //   row of the page - which is exactly where the page turn belongs.
    //
    // The price is asked before the distance: any blank beats a balloon however
    // far from the height the limit asks for it is, and among the rows of one price
    // the nearest that height wins. The padding around a balloon is the cheapest
    // row near one, the inside of a balloon is the last resort before a page turn
    // through a picture, and a border line between two pictures is the only drawn
    // row a cut may use at all.
    enum RowLayer : quint8 {
        kLayerBlank = 0, // measured empty, or the page's paper with nothing on it
        kLayerBlankSoft = 10, // blank only to the measurement: a fade
        kLayerRing = 50, // the padding a balloon owns around its frame
        kLayerDialogue = 70, // inside a balloon: its fill, its words, its tail
        kLayerBoundary = 85, // the border where one picture ends and the next starts
        kLayerPicture = 100, // a drawing, the white it encloses included
        kLayerText = 255 // a line of words: never
    };
    // The row that is still a place a page may end. Above it, a row is a wall.
    constexpr quint8 kLayerCutoff = 90;
    QVector<quint8> rowLayer(total, kLayerPicture);
    // A layer that makes a row cheaper: the proof that it is paper. A row already
    // cheaper than the proof (the audit inside a measured gap) keeps its price.
    const auto lowerRow = [&rowLayer, total](int top, int bottom, quint8 layer) {
        for (int row = qMax(0, top); row < qMin(total, bottom); ++row) {
            rowLayer[row] = qMin(rowLayer.at(row), layer);
        }
    };
    // A layer that makes a row more expensive: a balloon, its padding, its words.
    // A row already more expensive than the layer (a drawing under a balloon's
    // padding) keeps its price, which is the "the most expensive layer wins" rule.
    const auto raiseRow = [&rowLayer, total](int top, int bottom, quint8 layer) {
        for (int row = qMax(0, top); row < qMin(total, bottom); ++row) {
            if (rowLayer.at(row) != kLayerText) {
                rowLayer[row] = qMax(rowLayer.at(row), layer);
            }
        }
    };
    // The page a strip row belongs to, by the offsets of the run.
    const auto pageAtRow = [&offsets, first, last](int row) {
        int low = first;
        int high = last;
        int found = first;
        while (low <= high) {
            const int middle = (low + high) / 2;
            if (offsets.at(middle - first) <= row) {
                found = middle;
                low = middle + 1;
            } else {
                high = middle - 1;
            }
        }
        return found;
    };
    // Whether the only ink near `row` is the outline of a balloon: two narrow
    // groups of sixteenths, one on each side of its white. The row ink counts the
    // outline exactly like a stroke across the fill, so a row of that white would
    // never be clear; the bins say where the ink is. A stroke across the white, a
    // line of type or a drawing inside it adds a group, widens one, or fills the
    // middle (B15).
    const auto outlineOnly = [&artwork, &pageInkScale, &offsets, &pageAtRow, first](int row, int pad) {
        const int page = pageAtRow(row);
        if (page < 0 || page >= artwork.size()) {
            return false;
        }
        const QVector<quint16> &bins = artwork.at(page).inkBins;
        const qreal scale = pageInkScale.value(page, 0.0);
        if (bins.isEmpty() || scale <= 0.0) {
            return false;
        }
        const int local = row - offsets.at(page - first);
        const int from = qMax(0, int(std::floor((local - pad) / scale)));
        const int to = qMin(int(bins.size()) - 1, int(std::ceil((local + pad) / scale)));
        for (int at = from; at <= to; ++at) {
            const quint16 mask = bins.at(at);
            int groups = 0;
            int width = 0;
            int widest = 0;
            for (int bin = 0; bin < kStructureBins; ++bin) {
                if ((mask >> bin) & 1) {
                    ++width;
                    widest = qMax(widest, width);
                } else {
                    if (width > 0) {
                        ++groups;
                    }
                    width = 0;
                }
            }
            if (width > 0) {
                ++groups;
            }
            if (groups != 2 || widest > 2) {
                return false;
            }
        }
        return true;
    };
    // Whether `row` carries the evidence a page edge needs (I1' and I2'): the row
    // and the one analysis row around it carry no stroke, and then either a
    // measured blank, or a row whose two sides are not one drawing, or a balloon's
    // white, or the step between two pictures. The ink is asked first: a balloon's
    // ring, its fill, a soft gap the audit found and a step are all places a page
    // may end, but only on a row that has no ink of its own - except that a row of
    // a balloon's white may carry the balloon's own outline, which is ink on both
    // of its sides and nothing else. A frame that grew over a drawing, a letter
    // inside a balloon and a line of display type the text detector missed are
    // ink, and are not a page edge.
    //
    // The rest of the predicate matters because a smooth drawing (a leg, a face, a
    // sky) reports `Unknown`: the rows above and below carry edges but too alike to
    // call them two pictures, and treating "not Same" as "may cut" is what sliced a
    // figure in half. Two flat sides are the exception: they say nothing about
    // continuity, and the blank row is the only evidence left (a black band between
    // two flat fills).
    const auto boundaryEvidence = [&](int row) {
        if (row < 0 || row >= total) {
            return false;
        }
        if (inkMeasured && !clearAcrossInk(row, inkPad)) {
            return false;
        }
        const quint8 layer = rowLayer.value(row, 255);
        // A balloon's own white: the words inside it are guarded, so a row of its
        // fill or of its padding carries no ink of its own. Its band may be
        // textured by the drawing the balloon sits on, which is not the row.
        if (layer == kLayerRing || layer == kLayerDialogue) {
            return true;
        }
        if (gapRows.at(row) != 0) {
            return true;
        }
        for (const Gap &gap : std::as_const(audit)) {
            if (gap.top <= row && gap.bottom > row) {
                return true;
            }
        }
        // The step between two pictures. Only a row of the step that carries no ink
        // gets here, so the blade lands beside the line, not on it.
        if (isStep(row)) {
            return true;
        }
        // A page measured before the ink existed (or one the reader has not
        // re-measured) has only the quiet profile, and that was always asked after
        // the exemptions: a measured gap or a step could pass a noisy band.
        if (!inkMeasured && !clearAcrossInk(row, inkPad)) {
            return false;
        }
        // The row is quiet, but quiet alone is not blankness: a skin, a sky or a
        // white garment is smooth and is still a drawing. With the colour profiles
        // measured, the band also has to be one tone of its page (paper, or one
        // light or dark neutral fill) before a page may end in it. Only a page
        // without profiles - one measured before the map existed - is left to the
        // quiet profile alone.
        if (colourProfiles && !bandIsOneTone(row / kQuietBandRows)) {
            return false;
        }
        const int above = row / kQuietBandRows - 1;
        const int below = row / kQuietBandRows;
        if (bandTexture(above) < kStructureTexture || bandTexture(below) < kStructureTexture) {
            return true;
        }
        return continuityBetween(above, below) == Continuity::Different;
    };
    // Whether `row` can take a page edge without cutting a drawing: blank, a
    // balloon's padding, the inside of a balloon, or the line where one picture
    // ends. A row priced as a drawing is not a margin, however near a balloon it
    // is; moving a cut onto it is the defect this predicate prevents. The
    // evidence has the last word: a row without it is not a page edge whatever
    // its price.
    const auto isEdgeRow = [&rowLayer, &boundaryEvidence, total](int row) {
        return row >= 0 && row < total && rowLayer.value(row, 255) < kLayerPicture && boundaryEvidence(row);
    };
    // A band that is one flat ink tone: a black seam, a gutter on a page whose
    // paper is not white. The share of the dominant colour is not asked: the
    // white of a balloon on either side of a narrow black band takes it away, and
    // that is exactly the band the reader sees as a page turn. The tone has to be
    // neutral, though: the fill profile stores 0 both for black and for a tinted
    // dominant colour, and only the neutral share tells the two apart.
    const auto bandIsDarkFlat = [&fillGrey, &neutral, &quiet](int band) {
        return fillGrey.value(band, 255) <= kInkFillGrey && neutral.value(band, 0) >= kInkFillNeutral &&
                quiet.value(band, 255) <= kThinBlankTexture;
    };
    // Whether a page may end on `row` because the row itself carries evidence: a
    // blank, a balloon's padding or fill, a border between two pictures, or a flat
    // ink tone. A frame edge is evidence only when the row under it is blank: a
    // frame is where the detector thought a balloon ends, and it grows over the
    // drawing whenever the white it stands on is wide enough.
    const auto isLegalCutRow = [&isEdgeRow, &bandIsDarkFlat, total](int row) {
        return row >= 0 && row < total && (isEdgeRow(row) || bandIsDarkFlat(row / kQuietBandRows));
    };

    // The paper layer: what the empty-band measurement found, what the audit found
    // while the brightness drifts, the calm run a caller with no colour profiles
    // can still hint at, and the one-tone runs of the paper map. A run the picture
    // continues across is not a blank: the rows above and below it are one drawing
    // and the "blank" is the white inside it, so it is priced as the drawing it
    // belongs to and no page turn lands in it.
    for (const Gap &gap : std::as_const(gaps)) {
        if (gap.insideDrawing) {
            continue;
        }
        lowerRow(gap.top, gap.bottom, gap.soft ? kLayerBlankSoft : kLayerBlank);
    }
    for (const Gap &gap : std::as_const(audit)) {
        lowerRow(gap.top, gap.bottom, kLayerBlankSoft);
    }
    for (const QPair<int, int> &run : std::as_const(hintBlanks)) {
        lowerRow(run.first, run.second, kLayerBlankSoft);
    }
    for (const QVector<BlankRun> *runs : { &cleanBlanks, &gutterBlanks }) {
        for (const BlankRun &run : std::as_const(*runs)) {
            if (run.insideDrawing || run.top <= 0 || run.bottom >= total) {
                continue;
            }
            if (drawingContinues(run.top) && drawingContinues(run.bottom)) {
                continue;
            }
            bool measured = false;
            for (const Gap &gap : std::as_const(gaps)) {
                if (gap.top <= run.top && gap.bottom >= run.bottom) {
                    measured = true;
                    break;
                }
            }
            if (!measured && !runIsPaper(run) && !runIsSeparator(run)) {
                continue;
            }
            if (!measured && !run.clean && !runIsSeparator(run)) {
                continue;
            }
            lowerRow(run.top, run.bottom, kLayerBlank);
        }
    }
    // The border line between two pictures: a page may end there even when no blank
    // was measured, because the rows are the line where one picture ends and the
    // next begins. It is the dearest row a cut may still use.
    for (int row = 0; row < total; ++row) {
        if (rowLayer.at(row) != kLayerPicture || !isStep(row)) {
            continue;
        }
        // The padding a balloon owns is not a page end: a cut one band above its
        // outline puts the balloon against the edge of the page.
        const TextRegion *above = protectedAbove(row);
        const TextRegion *below = protectedBelow(row);
        if ((above != nullptr && row - above->bottom <= textPadding) ||
            (below != nullptr && below->top - row <= textPadding)) {
            continue;
        }
        rowLayer[row] = kLayerBoundary;
    }
    // The balloon layer: the fill, the words and the tail are one object. Its fill
    // is paint, not the paper behind it and not the drawing it covers, so it sets
    // the row rather than raising it: a balloon over a drawing is still a balloon,
    // and a page too tall to fit would rather end in its white than through the
    // picture. It is dearer than a blank - a cut there shaves the frame - but it is
    // the last resort before a drawing.
    //
    // Only the one-tone rows of the frame are the balloon's fill. A frame the
    // detector grew around a sign painted on a building, or around a caption on a
    // photograph, encloses the drawing itself: those rows are not paint, and
    // marking them cheap would let a page end in the middle of the artwork.
    for (const TextRegion &region : std::as_const(frames)) {
        for (int row = qMax(0, region.top); row < qMin(total, region.bottom); ++row) {
            if (rowLayer.at(row) != kLayerText && bandIsOneTone(row / kQuietBandRows)) {
                rowLayer[row] = kLayerDialogue;
            }
        }
    }
    // The white between two lines of one frame. A frame that grew around a
    // column of balloons encloses the gap between them, so the fill of the frame
    // covers it too: without this, that gap is priced as the inside of a balloon
    // and a page that must turn inside the frame prefers some padding outside it,
    // however far away. The gap is the padding the two balloons share, not the
    // inside of either: it is priced as the ring, so the turn lands in the middle
    // of the white and neither outline sits against the page edge.
    for (const TextRegion &frame : std::as_const(frames)) {
        int previousBottom = -1;
        for (const TextRegion &text : std::as_const(balloons)) {
            if (text.top < frame.top || text.bottom > frame.bottom) {
                continue;
            }
            if (previousBottom >= 0 && text.top > previousBottom) {
                for (int row = previousBottom; row < text.top; ++row) {
                    if (rowLayer.at(row) == kLayerDialogue && bandIsOneTone(row / kQuietBandRows)) {
                        rowLayer[row] = kLayerRing;
                    }
                }
            }
            previousBottom = qMax(previousBottom, text.bottom);
        }
    }
    // The padding a balloon owns: the white between the outline and the edge of the
    // page. It is still a blank, only a dearer one, so a blank further away wins and
    // a gap narrower than the padding still takes its middle.
    for (const TextRegion &region : std::as_const(protectedRegions)) {
        raiseRow(qMax(0, region.top - textPadding), region.top, kLayerRing);
        raiseRow(region.bottom, qMin(total, region.bottom + textPadding), kLayerRing);
    }
    // The words themselves: the one wall. A cut through a line of words is never
    // the right page, whatever the rest of the row is worth.
    for (const TextRegion &region : std::as_const(balloons)) {
        for (int row = qMax(0, region.top); row < qMin(total, region.bottom); ++row) {
            rowLayer[row] = kLayerText;
        }
    }

    // The rows a page may end at, in order: every maximal run of rows no layer
    // forbids. A run one row tall is a legal place for a page turn, so the narrowest
    // gutter is not lost to a grid any more.
    struct FreeRun {
        int top = 0;
        int bottom = 0;
    };
    QVector<FreeRun> freeRuns;
    for (int row = 0; row < total;) {
        if (rowLayer.at(row) >= kLayerCutoff || !boundaryEvidence(row)) {
            ++row;
            continue;
        }
        const int first = row;
        while (row < total && rowLayer.at(row) < kLayerCutoff && boundaryEvidence(row)) {
            ++row;
        }
        freeRuns.append({ first, row });
    }

    // Why a page ends where it does, for the diagnostic export.
    const auto ruleAt = [&gaps, &audit, &gutterBlanks, &rowLayer](int row) {
        for (const Gap &gap : std::as_const(gaps)) {
            if (gap.top <= row && gap.bottom > row) {
                return CutRule::Gap;
            }
        }
        for (const Gap &gap : std::as_const(audit)) {
            if (gap.top <= row && gap.bottom > row) {
                return CutRule::GapAudit;
            }
        }
        for (const BlankRun &run : std::as_const(gutterBlanks)) {
            if (run.top <= row && run.bottom > row) {
                return CutRule::Gutter;
            }
        }
        return rowLayer.value(row, 255) == kLayerBoundary ? CutRule::Step : CutRule::Aspect;
    };

    // How one free run is cut. The run's cheapest rows are the valley floor; where
    // the cut goes inside that floor depends on what bounds it, which is the
    // reader's rule:
    //
    // - a balloon's padding above and below: the middle of the white, so each page
    //   keeps half of it and neither outline sits against a page edge;
    // - the padding on one side: that side keeps its padding and the rest of the
    //   blank is dropped, so the page below starts at its drawing;
    // - two pictures: the blank is dropped whole, keeping the reader's hairline on
    //   each side.
    //
    // A run that has no paper left (a gap narrower than the padding, a balloon's
    // fill, a border line) is cut at the cheapest row nearest the height the page
    // wants, and nothing is dropped.
    struct Placement {
        int row = -1;
        int next = -1;
        quint8 price = 255;
        CutRule rule = CutRule::Aspect;

        bool ok() const { return row >= 0; }
    };
    const auto placeInRun = [&](int runTop, int runBottom, int wanted) {
        Placement place;
        if (runBottom <= runTop) {
            return place;
        }
        quint8 floorPrice = 255;
        for (int row = runTop; row < runBottom; ++row) {
            floorPrice = qMin(floorPrice, rowLayer.at(row));
        }
        if (floorPrice >= kLayerCutoff) {
            return place;
        }
        // The cheapest sub-run nearest the row the page wanted. A run that carries
        // two blanks (one either side of a balloon) picks the nearer one here.
        int coreTop = -1;
        int coreBottom = -1;
        int bestDistance = 0;
        for (int row = runTop; row < runBottom;) {
            if (rowLayer.at(row) != floorPrice) {
                ++row;
                continue;
            }
            const int first = row;
            while (row < runBottom && rowLayer.at(row) == floorPrice) {
                ++row;
            }
            const int distance = row < wanted ? wanted - row : (first > wanted ? first - wanted : 0);
            if (coreTop < 0 || distance < bestDistance) {
                coreTop = first;
                coreBottom = row;
                bestDistance = distance;
            }
        }
        if (coreTop < 0) {
            return place;
        }
        place.price = floorPrice;
        if (floorPrice == kLayerBlankSoft) {
            // A blank only the measurement stands behind: a fade, or the thin run a
            // caller with no colour profiles can hint at. The page above keeps it
            // whole; when it is narrow the middle is the only placement that leaves
            // the drawings on both sides intact.
            const bool narrow = coreBottom - coreTop <= 2 * kQuietBandRows;
            place.row = place.next = narrow
                    ? qBound(coreTop, (coreTop + coreBottom) / 2, coreBottom - 1)
                    : coreBottom;
            // The rule is asked of the run, not of the row: a blank the page keeps
            // whole ends one row past its last blank row.
            place.rule = ruleAt(qMin(place.row, coreBottom - 1));
            return place;
        }
        if (floorPrice >= kLayerRing) {
            // The padding a balloon owns, a balloon's own fill, or the border
            // between two pictures. A cut in the padding goes as far from the
            // balloon as the blank allows, so the outline is not pressed against the
            // page edge; inside a balloon or on a border the row nearest the height
            // it wants is the only rule left.
            int row = coreTop;
            if (floorPrice == kLayerRing) {
                int bestClearance = -1;
                for (int at = coreTop; at < coreBottom; ++at) {
                    int clearance = total;
                    // Inside a frame the lines of words are what the white lies
                    // between; outside it the outline of the frame is the edge the
                    // cut keeps away from.
                    const bool insideFrame = inFrame(at);
                    const TextRegion *above = insideFrame ? textAbove(at) : protectedAbove(at);
                    const TextRegion *below = insideFrame ? textBelow(at) : protectedBelow(at);
                    if (above != nullptr) {
                        clearance = qMin(clearance, at - above->bottom);
                    }
                    if (below != nullptr) {
                        clearance = qMin(clearance, below->top - at);
                    }
                    if (clearance > bestClearance ||
                        (clearance == bestClearance && qAbs(at - wanted) < qAbs(row - wanted))) {
                        row = at;
                        bestClearance = clearance;
                    }
                }
            } else {
                row = qBound(coreTop, wanted, coreBottom - 1);
            }
            place.row = place.next = row;
            place.rule = ruleAt(row);
            return place;
        }
        const bool ringAbove = coreTop > runTop && rowLayer.at(coreTop - 1) == kLayerRing;
        const bool ringBelow = coreBottom < runBottom && rowLayer.at(coreBottom) == kLayerRing;
        if (ringAbove && ringBelow) {
            // Two balloons: the page turn belongs in the middle of the white
            // between them, not on either outline.
            place.row = place.next = qBound(coreTop, (coreTop + coreBottom) / 2, coreBottom - 1);
        } else if (ringAbove) {
            // The balloon above owns the padding that ends at the floor: the page
            // ends where the padding does and the next one starts at its drawing.
            place.row = coreTop;
            place.next = coreBottom;
        } else if (ringBelow) {
            // The balloon below owns the padding: keep the hairline above this
            // page's drawing and let the next page start at the padding.
            place.row = qBound(coreTop, coreTop + gapMargin, coreBottom);
            place.next = coreBottom;
        } else {
            place.row = qBound(coreTop, coreTop + gapMargin, coreBottom);
            place.next = qBound(coreTop, coreBottom - gapMargin, coreBottom);
        }
        if (place.row > place.next) {
            place.row = place.next = qBound(coreTop, (coreTop + coreBottom) / 2, coreBottom - 1);
        }
        if (place.row >= coreBottom) {
            place.row = place.next = coreBottom - 1;
        }
        place.rule = ruleAt(place.row);
        return place;
    };

    // A narrow band of one flat ink tone: the black seam an export leaves between
    // two pictures of a page whose paper is not white. The empty-band measurement
    // does not see it (the JPEG noise around the fill is an edge, and its bands are
    // too short to survive the drift setting), so the blank map prices it as a
    // drawing and no rule above can end a page in it. It is the last place a page
    // still too tall for the limit may be cut, and only as a whole band: 3 to 12
    // bands of 16 rows is the thin strip between two drawings (48 to 192 rows), a
    // longer one is a dark part of a drawing.
    constexpr int kInkToneBandsMin = 3;
    constexpr int kInkToneBandsMax = 12;
    const auto bandIsInkTone = [&fillGrey, &dominant, &neutral, &quiet](int band) {
        return fillGrey.value(band, 255) <= kInkFillGrey && dominant.value(band, 0) >= kFillShare &&
                neutral.value(band, 0) >= kInkFillNeutral && quiet.value(band, 255) <= kThinBlankTexture;
    };
    // A band a fallback may end a page in: no line of words, no balloon and no
    // frame on any of its rows. The fallbacks live on bands the layers could not
    // price, so this is the only guard they share.
    const auto bandIsClearOfText = [&](int top, int bottom) {
        for (int row = top; row < bottom; ++row) {
            if (rowLayer.at(row) == kLayerText || inBalloon(row) || inFrame(row)) {
                return false;
            }
        }
        return true;
    };
    // The rows a generator offers, the one nearest the height the page wanted
    // first: the fallbacks are ranked by the rest of the order, so this is what
    // puts the nearest band in front of each pass.
    const auto nearestFirst = [](QVector<int> rows, int wanted) {
        std::sort(rows.begin(), rows.end(), [wanted](int first, int second) {
            return qAbs(first - wanted) < qAbs(second - wanted);
        });
        return rows;
    };
    // The rows the fallback may use, the one nearest the height the page wanted
    // first. A band that carries a balloon or a line of words is never one of them,
    // and neither is a band the piece cut in half: the cut belongs in the middle of
    // a whole band.
    const auto inkToneRows = [&](int runTop, int runBottom, int wanted) {
        QVector<int> rows;
        for (int band = 0; band < stripBands;) {
            if (!bandIsInkTone(band)) {
                ++band;
                continue;
            }
            const int open = band;
            while (band < stripBands && bandIsInkTone(band)) {
                ++band;
            }
            const int bands = band - open;
            if (bands < kInkToneBandsMin || bands > kInkToneBandsMax) {
                continue;
            }
            const int top = open * kQuietBandRows;
            const int bottom = qMin(total, band * kQuietBandRows);
            if (top < runTop || bottom > runBottom) {
                continue;
            }
            if (bandIsClearOfText(top, bottom)) {
                rows.append(qBound(top, (top + bottom) / 2, bottom - 1));
            }
        }
        return nearestFirst(rows, wanted);
    };
    // The narrow band of flat ink between two pictures, narrow enough that the ink
    // tone rule above does not see it (1 to 12 bands, not 3 to 12), and flat enough
    // that the white of a balloon beside it takes the dominant colour away. Only a
    // band the drawing does not continue across is a seam: a black coat, a shadow,
    // a dark floor inside one drawing carries the same edges on both sides.
    const auto darkFlatRows = [&](int runTop, int runBottom, int wanted) {
        QVector<int> rows;
        for (int band = 0; band < stripBands;) {
            if (!bandIsDarkFlat(band)) {
                ++band;
                continue;
            }
            const int open = band;
            bool strict = true;
            while (band < stripBands && bandIsDarkFlat(band)) {
                strict = strict && bandIsInkTone(band);
                ++band;
            }
            const int bands = band - open;
            // The strict ink tone was already offered, with its own length rule.
            if (strict || bands > kInkToneBandsMax) {
                continue;
            }
            if (continuityBetween(open - 1, band) != Continuity::Different) {
                continue;
            }
            const int top = open * kQuietBandRows;
            const int bottom = qMin(total, band * kQuietBandRows);
            if (top < runTop || bottom > runBottom) {
                continue;
            }
            if (bandIsClearOfText(top, bottom)) {
                rows.append(qBound(top, (top + bottom) / 2, bottom - 1));
            }
        }
        return nearestFirst(rows, wanted);
    };
    // The black seam an export leaves *between two balloons*: the gap between the
    // frame of one and the frame of the next is one flat ink tone, and no words sit
    // in it (a region would be there instead). This is not "the space between two
    // balloons is quiet": every row the gap fully covers has to be a flat ink tone.
    // A drawing's skin, a thigh, a sky or a shaded coat never is, which is what
    // keeps the rule out of the picture. The frames themselves may be cut; only
    // the words are protected.
    const auto darkBandBetweenBalloons = [&](int runTop, int runBottom, int wanted) {
        QVector<int> rows;
        for (int index = 0; index + 1 < protectedRegions.size(); ++index) {
            const int top = protectedRegions.at(index).bottom;
            const int bottom = protectedRegions.at(index + 1).top;
            const int height = bottom - top;
            if (height <= 0 || height > 2 * textPadding || top < runTop || bottom > runBottom) {
                continue;
            }
            const int firstBand = (top + kQuietBandRows - 1) / kQuietBandRows;
            const int lastBand = (bottom - 1) / kQuietBandRows;
            int covered = 0;
            bool flat = true;
            for (int band = firstBand; band <= lastBand; ++band) {
                // A band the gap covers only in part is not evidence: its tone may
                // belong to the balloon above or below it.
                const int bandTop = band * kQuietBandRows;
                const int bandBottom = qMin(total, bandTop + kQuietBandRows);
                if (bandTop < top || bandBottom > bottom) {
                    continue;
                }
                ++covered;
                flat = flat && bandIsDarkFlat(band);
            }
            if (!flat || covered == 0) {
                continue;
            }
            const int mid = (top + bottom) / 2;
            if (touchesText(mid)) {
                continue;
            }
            rows.append(mid);
        }
        return nearestFirst(rows, wanted);
    };

    // The empty bands as a sorted, disjoint list, and the test "how many of these
    // rows carry something" answered by a binary search instead of a walk over
    // every gap: the three range tests below ask it thousands of times per call,
    // and walking the whole list each time made a long run of joined pages cost
    // quadratic time in the length of the run.
    QVector<int> gapTops;
    QVector<int> gapBottoms;
    gapTops.reserve(gaps.size());
    gapBottoms.reserve(gaps.size());
    for (const Gap &gap : std::as_const(gaps)) {
        gapTops.append(gap.top);
        gapBottoms.append(gap.bottom);
    }
    const auto rowsInGaps = [&gapTops, &gapBottoms](int top, int bottom) {
        int rows = 0;
        int index = int(std::lower_bound(gapBottoms.cbegin(), gapBottoms.cend(), top + 1) - gapBottoms.cbegin());
        for (; index < gapTops.size() && gapTops.at(index) < bottom; ++index) {
            rows += qMin(bottom, gapBottoms.at(index)) - qMax(top, gapTops.at(index));
        }
        return rows;
    };
    const auto rowsOutsideGaps = [&rowsInGaps](int top, int bottom) {
        if (bottom <= top) {
            return 0;
        }
        return (bottom - top) - rowsInGaps(top, bottom);
    };

    // The mean share of a range of strip rows, in percent, as the slice profile
    // stores it. A dialogue frame is a balloon: one fill and a few glyphs, so a
    // high dominant share; a drawing is shaded or textured, so a low one. Rows
    // that fall in an empty band are not part of any drawing: a page that joins
    // two drawings across a compressed seam must be judged by the drawings, not
    // by the blank it dropped between them.
    const auto shareOf = [&rowsOutsideGaps](const QVector<quint8> &profile, int top, int bottom) {
        if (bottom <= top || profile.isEmpty()) {
            return 0;
        }
        const int firstBand = qMax(0, top / kQuietBandRows);
        const int lastBand = qMin(int(profile.size()) - 1, (bottom - 1) / kQuietBandRows);
        int sum = 0;
        int rows = 0;
        for (int band = firstBand; band <= lastBand; ++band) {
            const int rowTop = band * kQuietBandRows;
            const int rowBottom = rowTop + kQuietBandRows;
            const int from = qMax(top, rowTop);
            const int to = qMin(bottom, rowBottom);
            if (to <= from) {
                continue;
            }
            const int counted = rowsOutsideGaps(from, to);
            if (counted > 0) {
                sum += int(profile.at(band)) * counted;
                rows += counted;
            }
        }
        return rows > 0 ? sum / rows : 0;
    };
    const auto dominantShare = [&dominant, &shareOf](int top, int bottom) {
        return shareOf(dominant, top, bottom);
    };
    const auto pairShare = [&dominantPair, &shareOf](int top, int bottom) {
        return shareOf(dominantPair, top, bottom);
    };
    const auto neutralShare = [&neutral, &shareOf](int top, int bottom) {
        return shareOf(neutral, top, bottom);
    };
    // A drawing drawn as dialogue, judged band by band: a balloon is almost one
    // fill, while a burst around a balloon is two tones (the white of the balloon
    // and the black of the lines) that no single colour explains, or paper and ink
    // together (black speed lines over a white balloon, which the two-colour
    // histogram splits over several buckets). A shaded drawing has neither. The
    // two-colour pair is only trusted when one colour already covers a good part of
    // the frame, so a two-colour picture of a scene is not read as dialogue. This
    // is what a *side* of a cut is worth; whether a whole drawing is a frame is
    // decided by `isDialogueFrame` below, which also asks how flat it is.
    constexpr int kDialogueShare = 65;
    constexpr int kDialoguePairFloor = 40;
    constexpr int kDialogueNeutralShare = 70;
    // The text detector is the only thing that can say a flat band is a balloon;
    // when its measurement was not handed in (a caller that only has the colour
    // profiles), the colour shares decide on their own, which is the old rule.
    const bool textIsMeasured = !artwork.isEmpty();
    // Whether a range holds a line of text. A page of dialogue is a page with
    // letters in it: a white background, a flat colour or a burst of speed lines
    // without one is a drawing, however flat its colour profile looks. This is
    // what keeps a bright drawing from folding into its neighbour as if it were a
    // balloon (page 9 of the han book is one).
    const auto textRows = [&balloons](int top, int bottom) {
        int rows = 0;
        for (const TextRegion &region : std::as_const(balloons)) {
            const int from = qMax(top, region.top);
            const int to = qMin(bottom, region.bottom);
            if (to > from) {
                rows += to - from;
            }
        }
        return rows;
    };
    const auto hasText = [&textRows](int top, int bottom) {
        return textRows(top, bottom) > 0;
    };
    // The rows of a range that show a picture: the bands that are not empty and
    // that read as a drawing rather than as dialogue. A balloon, a caption bar or
    // a stretch of bare paper reads as dialogue band by band, so a side made only
    // of them shows nothing worth a page. Judged band by band, so a wide white
    // part of a drawing does not condemn the drawing beside it. A band without a
    // line of text in it is never dialogue when the detector ran.
    const auto bandIsDialogue = [&dominant, &dominantPair, &neutral, &hasText, textIsMeasured](int band) {
        const int top = band * kQuietBandRows;
        if (textIsMeasured && !hasText(top, top + kQuietBandRows)) {
            return false;
        }
        const int share = dominant.value(band, 0);
        return share >= kDialogueShare ||
                (share >= kDialoguePairFloor && dominantPair.value(band, 0) >= kDialogueShare) ||
                neutral.value(band, 0) >= kDialogueNeutralShare;
    };
    const auto pictureRows = [&rowsOutsideGaps, &bandIsDialogue](int top, int bottom) {
        if (bottom <= top) {
            return 0;
        }
        const int firstBand = qMax(0, top / kQuietBandRows);
        const int lastBand = (bottom - 1) / kQuietBandRows;
        int rows = 0;
        for (int band = firstBand; band <= lastBand; ++band) {
            if (bandIsDialogue(band)) {
                continue;
            }
            const int bandTop = band * kQuietBandRows;
            const int from = qMax(top, bandTop);
            const int to = qMin(bottom, bandTop + kQuietBandRows);
            if (to <= from) {
                continue;
            }
            rows += rowsOutsideGaps(from, to);
        }
        return rows;
    };

    // The rows of a range that carry something drawn: the bands that are neither
    // empty (a gap) nor blank. A band is blank when it is the paper of its page,
    // or when it is one light neutral fill of its own: the off-white of an export,
    // the fill of a large balloon, the flat white inside a drawing. This is what
    // tells a page of balloons on white paper from a picture, and the page rule
    // that follows folds a part without a picture into the nearest page that has
    // one. Text counts here: a page of dialogue has drawn rows, and it is the
    // frame test (`isDialogueFrame`) that decides whether they are artwork.
    //
    // The blank test has to be conservative the other way round: a bright drawing
    // is still a drawing even where most of its rows are white, so a band is only
    // blank when it is *one* tone (the dominant share) and that tone is light.
    constexpr int kBlankFillGrey = 200;
    constexpr int kBlankFillShare = 90;
    const auto blankBand = [&paperShare, &fillGrey, &dominant](int band) {
        if (paperShare.value(band, 0) >= kPaperShare) {
            return true;
        }
        return fillGrey.value(band, 0) >= kBlankFillGrey && dominant.value(band, 0) >= kBlankFillShare;
    };
    const auto drawnRows = [&rowsOutsideGaps, &gaps, &audit, &blankBand](int top, int bottom) {
        if (bottom <= top) {
            return 0;
        }
        const int firstBand = qMax(0, top / kQuietBandRows);
        const int lastBand = (bottom - 1) / kQuietBandRows;
        int rows = 0;
        for (int band = firstBand; band <= lastBand; ++band) {
            if (blankBand(band)) {
                continue;
            }
            const int bandTop = band * kQuietBandRows;
            const int from = qMax(top, bandTop);
            const int to = qMin(bottom, bandTop + kQuietBandRows);
            if (to <= from) {
                continue;
            }
            int counted = rowsOutsideGaps(from, to);
            // A band the audit measured as edge-free while its brightness drifts
            // (a gradient, a scan's paper texture) carries nothing drawn either:
            // it is a fade or a blank, not a picture. Only the rows the normal
            // gaps do not already exclude are taken away here.
            for (const Gap &gap : std::as_const(audit)) {
                int auditRows = qMax(0, qMin(to, gap.bottom) - qMax(from, gap.top));
                if (auditRows <= 0) {
                    continue;
                }
                for (const Gap &normal : std::as_const(gaps)) {
                    const int overlap = qMax(0, qMin(to, qMin(gap.bottom, normal.bottom)) - qMax(from, qMax(gap.top, normal.top)));
                    auditRows -= overlap;
                }
                counted -= qMax(0, auditRows);
            }
            rows += qMax(0, counted);
        }
        return rows;
    };
    // Whether one band carries something drawn: not blank, and not entirely a
    // gap the audit found.
    const auto bandDrawn = [&drawnRows](int band) {
        const int top = band * kQuietBandRows;
        return drawnRows(top, top + kQuietBandRows) > 0;
    };

    // What a drawing leaves behind decides whether it is a piece of artwork or
    // dialogue. A balloon, a caption bar or a burst is a fill with a few glyphs on
    // it, so its rows carry almost no texture and its pixels are paper and ink;
    // a drawing is textured even where it is calm, and a coloured scene is not
    // paper and ink. The flatness is measured on the quiet profile the scanner
    // already stores (the least ink found in a band of rows), so the evidence
    // costs nothing and is already in the state of every book.
    //
    // The old rule used only the colour shares, which reads a black background
    // with a white balloon as dialogue (wrong: it is one) and a shaded drawing
    // with a white balloon as dialogue too (also wrong, and that is what glued two
    // pictures of a book into one page 3266 rows tall).
    constexpr int kFrameQuiet = 12;
    constexpr int kFrameFlatFloor = 50;
    constexpr int kFrameNeutralFloor = 40;
    constexpr int kFrameFlatShare = 75;
    constexpr int kFrameNeutralShare = 60;
    constexpr int kFramePairShare = 85;
    constexpr int kFramePairFlat = 60;
    // The share of a range's rows that has to be text for the range to be a page
    // of dialogue. A line of dialogue on a 1300-row drawing covers a few percent,
    // and reading that drawing as dialogue is how two pictures got glued into one
    // page; a caption block or a column of balloons covers a large part of it.
    constexpr int kFrameTextShare = 15;
    const auto frameScore = [&](int top, int bottom) {
        struct Score {
            int flat = 0;
            int neutral = 0;
            int dominant = 0;
            int pair = 0;
        } score;
        if (bottom <= top) {
            return score;
        }
        score.neutral = neutralShare(top, bottom);
        score.dominant = dominantShare(top, bottom);
        score.pair = pairShare(top, bottom);
        int flatRows = 0;
        int rows = 0;
        const int firstBand = qMax(0, top / kQuietBandRows);
        const int lastBand = qMin(int(quiet.size()) - 1, (bottom - 1) / kQuietBandRows);
        for (int band = firstBand; band <= lastBand; ++band) {
            const int rowTop = band * kQuietBandRows;
            const int from = qMax(top, rowTop);
            const int to = qMin(bottom, rowTop + kQuietBandRows);
            if (to <= from) {
                continue;
            }
            const int counted = rowsOutsideGaps(from, to);
            if (counted <= 0) {
                continue;
            }
            rows += counted;
            if (quiet.value(band, 255) <= kFrameQuiet) {
                flatRows += counted;
            }
        }
        score.flat = rows > 0 ? flatRows * 100 / rows : 0;
        return score;
    };
    // A drawing drawn as dialogue. The floors are the side that says "this is a
    // drawing, however few colours it has": a textured range is never a frame, and
    // neither is one that is not mostly paper and ink (a flat colour fill of the
    // artwork, a tinted page). When the text detector ran, a range with no line of
    // text in it is a drawing too, whatever its colours.
    //
    // The detector now also hands in the balloon frames. They answer the question
    // the colours cannot: a block that is a balloon has nothing drawn outside its
    // frames, while a bright panel with a balloon on it has the panel's rows. That
    // is what keeps a shop scene from folding into its neighbour as if it were the
    // balloon drawn on it, which collapsed whole pages into one.
    const auto pictureOutsideFrames = [&drawnRows, &frames](int top, int bottom) {
        int rows = drawnRows(top, bottom);
        for (const TextRegion &frame : std::as_const(frames)) {
            const int from = qMax(top, frame.top);
            const int to = qMin(bottom, frame.bottom);
            if (to > from) {
                rows -= to - from;
            }
        }
        return qMax(0, rows);
    };
    const auto isDialogueFrame = [&frameScore, &textRows, &pictureOutsideFrames, &frames, textIsMeasured,
                                  minPanelAspect = settings.minPanelAspect, width](int top, int bottom) {
        if (textIsMeasured && textRows(top, bottom) * 100 < kFrameTextShare * (bottom - top)) {
            return false;
        }
        const int floor = minPanelAspect > 0.0 ? qMax(1, qRound(minPanelAspect * width)) : 1;
        bool hasFrame = false;
        for (const TextRegion &frame : std::as_const(frames)) {
            if (frame.bottom > top && frame.top < bottom) {
                hasFrame = true;
                break;
            }
        }
        if (hasFrame && pictureOutsideFrames(top, bottom) >= floor) {
            return false;
        }
        const auto score = frameScore(top, bottom);
        if (score.flat < kFrameFlatFloor || score.neutral < kFrameNeutralFloor) {
            return false;
        }
        return (score.flat >= kFrameFlatShare && score.neutral >= kFrameNeutralShare) ||
                (score.pair >= kFramePairShare && score.flat >= kFramePairFlat) ||
                (score.flat >= kFrameFlatShare && score.dominant >= kDialogueShare);
    };

    QVector<QPair<int, int>> blocks = contentBlocks(gaps, total);
    if (startRow > 0) {
        // The reader has already shown everything above the row. The bands stay
        // whole: the rules below look at a drawing as a whole, and the cuts above
        // the row are dropped after the fact, so a cut that is new is placed
        // exactly where the one-shot cut of the run would have placed it.
        QVector<QPair<int, int>> keptBlocks;
        keptBlocks.reserve(blocks.size());
        for (const QPair<int, int> &block : std::as_const(blocks)) {
            if (block.second > startRow) {
                keptBlocks.append(block);
            }
        }
        blocks = keptBlocks;
    }
    if (blocks.isEmpty()) {
        // Nothing but background rows: the run carries no drawing at all (a blank
        // page at the end of a book, or a chapter break of one flat colour). Each
        // file page is kept as its own page so the strip does not collapse into a
        // single band of nothing.
        for (int page = first; page <= last; ++page) {
            BandedSlice banded;
            const int top = page == first ? qMin(startRow, pageSizes.at(page).height() - 1) : 0;
            banded.bands.append({ page, top, pageSizes.at(page).height() });
            result.append(banded);
            if (origins != nullptr) {
                origins->append({ page == first ? CutRule::Start : CutRule::Seam, false,
                                  page == first ? top : 0, pageSizes.at(page).height() });
            }
        }
        return result;
    }

    // Rows that must end a page whatever the drawings say: a seam the reader
    // cannot join (the artwork breaks, or the two files are not the same width)
    // and a manual "cut here" mark.
    //
    // Which rule made a boundary is recorded here as it is made, in priority
    // order: a mark the reader placed or a file seam outranks a rule that only
    // looked at the drawings, and a rule that looked at the page as a whole
    // outranks nothing. Only the diagnostic export reads it.
    QHash<int, CutRule> cutRules;
    const auto noteRule = [&cutRules](int row, CutRule rule) {
        if (!cutRules.contains(row)) {
            cutRules.insert(row, rule);
        }
    };
    QVector<int> boundaries;
    // The boundaries the dialogue separator chose in the white above or below a
    // balloon's words. They may sit inside a frame the detector grew over the
    // drawing; the page and frame guards below let exactly these rows through,
    // because the separator already asked the row itself for evidence.
    QVector<int> separatorRows;
    for (int page = first; page < last; ++page) {
        if (!joinable(page)) {
            const int row = offsets.at(page - first + 1);
            boundaries.append(row);
            noteRule(row, CutRule::Seam);
        }
    }
    // The rows where two file pages join: the blank band around one is the
    // padding of the export, so a cut is allowed to span it and show both halves
    // as one page.
    QVector<int> joinRows;
    for (int page = first; page < last; ++page) {
        if (joinable(page)) {
            joinRows.append(offsets.at(page - first + 1));
        }
    }
    const auto joinsBetween = [&joinRows](int from, int to) {
        for (const int row : joinRows) {
            if (row >= from && row <= to) {
                return true;
            }
        }
        return false;
    };
    // Whether the blank between two drawings is one whose rows may be dropped.
    // The map above decided that band by band; here it is asked of the gap between
    // two blocks, which is the only place the page rule ends a page.
    const auto compressesAt = [&compressRuns, compressGaps](int row) {
        if (!compressGaps) {
            return false;
        }
        for (const QPair<int, int> &run : std::as_const(compressRuns)) {
            if (row >= run.first && row < run.second) {
                return true;
            }
        }
        return false;
    };
    const auto compressBetween = [&compressesAt, gapMargin](int gapStart, int gapEnd) {
        if (gapEnd - gapStart <= 2 * gapMargin) {
            return false;
        }
        // The middle of the blank is the row the page turn will use, and it is
        // the row the compression actually has to be able to drop. Asking the two
        // ends instead made a blank un-droppable as soon as its first or last row
        // fell inside the padding a balloon keeps: the page above then kept the
        // whole band, and a page turn moved from the blank to the drawing below.
        return compressesAt((gapStart + gapEnd) / 2);
    };
    // Where a page ends and the next one starts inside a blank. The blank has a
    // protected object above it, below it, both, or neither, and the reader's rule
    // is not the same for the three cases:
    //
    // - a balloon above and a balloon below: cut in the middle of the white between
    //   them, and keep that half on each page. The page turn belongs there, not on
    //   the outline of either balloon;
    // - one protected side: keep the padding on that side and drop the rest of the
    //   blank, so the balloon has room and the other page starts at its drawing;
    // - two drawings: drop the blank whole, keeping the reader's hairline margin on
    //   each side.
    //
    // A blank the reader cannot drop (a textured one) is never split: the page above
    // keeps it whole and the next page starts after it.
    const auto placeGap = [&](int gapStart, int gapEnd, bool droppable, int *end, int *next) {
        *end = gapEnd;
        *next = gapEnd;
        if (gapEnd <= gapStart || !droppable) {
            // A blank the reader cannot drop is never split into two half bands:
            // the page above keeps it whole and the next page starts after it.
            return;
        }
        // The same placement the page aspect rule uses, asked of the blank the page
        // rule ended at: the layers say where the cheapest row is, and what bounds
        // it (a balloon's padding on one side or two) decides whether the blank is
        // split in the middle or dropped with the padding kept.
        const Placement place = placeInRun(gapStart, gapEnd, (gapStart + gapEnd) / 2);
        if (!place.ok()) {
            return;
        }
        *end = place.row;
        *next = place.next;
    };
    QVector<int> forcedSplitRows;
    for (const QPoint &mark : forcedSplits) {
        if (mark.x() < first || mark.x() > last) {
            continue;
        }
        const int row = offsets.at(mark.x() - first) + qBound(1, mark.y(), pageSizes.at(mark.x()).height() - 1);
        boundaries.append(row);
        forcedSplitRows.append(row);
        noteRule(row, CutRule::Manual);
    }

    // The smallest drawing the reader allows a page of its own, in stored rows.
    const int minPanelHeight = qMax(1, qRound(qBound(0.0, settings.minPanelAspect, 2.0) * width));

    // The page the aspect limit allows, in stored rows, or zero when the rule is
    // off. The fold and the aspect rule both use this number, so the two cannot
    // disagree about what a page is.
    const int aspectLimit =
            settings.maxPageAspect > 0.0
            ? qMax(1, qRound(qBound(0.0, settings.maxPageAspect, 10.0) * qreal(width)))
            : 0;
    // A very tall block can still carry a page boundary inside it: some scenes are
    // separated by a caption bar or a burst instead of a blank band, and that
    // frame touches the drawings above and below it, so no empty band is measured
    // between them. The frame is one flat or two-tone piece of dialogue; the page
    // ends at its edge and the whole frame stays with the smaller of the two
    // pictures beside it. The distance is deliberately not used: the reader asked
    // for the picture height, and a tie keeps the frame on the lower page. It only
    // applies to a page that is much taller than it is wide, where a single page
    // would be several screens long.
    constexpr int kMinDialogueRows = 48;
    constexpr int kDialoguePairBand = 60;
    // The white inside a balloon: the row ink counts the balloon's own outline on
    // both sides, so the row is never clear. When the outline is all the ink on
    // it, the row is still a place a page may turn - it is the separator's own
    // white, not a drawing (B15, 0028). Only the dialogue separator reads this;
    // the aspect rule keeps the strict ink rule, or every balloon would become a
    // free page turn.
    const auto balloonWhite = [&rowLayer, &outlineOnly, inkMeasured, inkPad](int row) {
        if (!inkMeasured) {
            return false;
        }
        const quint8 layer = rowLayer.value(row, 255);
        return (layer == kLayerRing || layer == kLayerDialogue) && outlineOnly(row, inkPad);
    };
    const auto legalWhite = [&isLegalCutRow, &balloonWhite](int row) {
        return isLegalCutRow(row) || balloonWhite(row);
    };
    for (const QPair<int, int> &block : std::as_const(blocks)) {
        const int blockTop = block.first;
        const int blockBottom = block.second;
        if (blockBottom - blockTop < 2 * width) {
            continue;
        }
        const int firstBand = (blockTop + kQuietBandRows - 1) / kQuietBandRows;
        const int lastBand = (blockBottom - 1) / kQuietBandRows;
        const int bandCount = lastBand - firstBand + 1;
        QVector<bool> flat(bandCount, false);
        for (int at = 0; at < bandCount; ++at) {
            const int band = firstBand + at;
            // A band belongs to the frame when its two colours already cover most
            // of it. The rows that carry the glyphs drop below a single fill but
            // keep the two colours, so the whole frame becomes one run; the
            // shaded rows of a drawing spread over many colours and do not.
            const int top = qMax(blockTop, band * kQuietBandRows);
            const int bottom = qMin(blockBottom, top + kQuietBandRows);
            flat[at] = pairShare(top, bottom) >= kDialoguePairBand;
        }
        int at = 0;
        while (at < bandCount) {
            if (!flat.at(at)) {
                ++at;
                continue;
            }
            int start = at;
            while (at < bandCount && flat.at(at)) {
                ++at;
            }
            int end = at - 1;
            const int regionTop = (firstBand + start) * kQuietBandRows;
            const int regionBottom = qMin(blockBottom, (firstBand + end + 1) * kQuietBandRows);
            const int regionHeight = regionBottom - regionTop;
            // Too short to be a frame, or a whole dialogue page: that one is
            // folded into a picture by the page rule below, not cut here.
            if (regionHeight < kMinDialogueRows || regionHeight > minPanelHeight) {
                continue;
            }
            // The frame must also be one fill: a white area inside a drawing
            // keeps the two colours but not the fill, which is what tells a
            // caption bar from a bright part of the artwork.
            if (dominantShare(regionTop, regionBottom) < kDialogueShare) {
                continue;
            }
            const int above = regionTop - blockTop;
            const int below = blockBottom - regionBottom;
            // Both sides must carry a picture: a frame at the top or the bottom
            // of a block is part of the page rather than a separator.
            if (above < minPanelHeight || below < minPanelHeight) {
                continue;
            }
            // The words inside the run: the blade is placed around them. The
            // search for the white the turn may use starts just outside them.
            int textTop = 0;
            int textBottom = 0;
            for (const TextRegion &text : std::as_const(balloons)) {
                if (text.top < regionTop || text.bottom > regionBottom) {
                    continue;
                }
                textTop = textTop > 0 ? qMin(textTop, text.top) : text.top;
                textBottom = qMax(textBottom, text.bottom);
            }
            // The run stays with the smaller picture; a tie keeps it on the
            // lower page.
            const bool staysBelow = below <= above;
            // Where the page ends, in the order of the evidence: the margin
            // outside the run, when the rows there are blank; the white inside
            // the run nearest the words; the run's own edge, which leaves it
            // whole on one of the two pages. The frame is never a candidate: it
            // is a clustering hint that grows over the drawing (0001, 0027), so
            // its rows are a guess, not a measurement. When none of the three
            // is usable, the separator is dropped and the page is left long
            // rather than cutting through the picture.
            int row = -1;
            const int margin = staysBelow ? regionTop - protectedMargin : regionBottom + protectedMargin;
            if (isEdgeRow(margin)) {
                row = margin;
            }
            // The white inside the run: the middle of the longest legal stretch
            // nearest the words, so one row per side is not all that keeps the
            // blade off both the drawing and the letters. When that stretch
            // reaches the run's edge, the edge is the cut: the balloon begins
            // there, and the edge leaves it whole on one of the two pages.
            if (row < 0 && textTop > 0) {
                if (staysBelow) {
                    int at = qMin(regionBottom - 1, textTop - kTextCutMargin);
                    while (at > regionTop && !legalWhite(at)) {
                        --at;
                    }
                    if (legalWhite(at)) {
                        int top = at;
                        while (top - 1 >= regionTop && legalWhite(top - 1)) {
                            --top;
                        }
                        row = top == regionTop ? regionTop : (top + at) / 2;
                    }
                } else {
                    int at = qMax(regionTop, textBottom + kTextCutMargin);
                    while (at < regionBottom - 1 && !legalWhite(at)) {
                        ++at;
                    }
                    if (legalWhite(at)) {
                        int bottom = at;
                        while (bottom + 1 < regionBottom && legalWhite(bottom + 1)) {
                            ++bottom;
                        }
                        row = (at + bottom) / 2;
                    }
                }
            }
            if (row < 0 && isEdgeRow(staysBelow ? regionTop : regionBottom)) {
                row = staysBelow ? regionTop : regionBottom;
            }
            if (row < 0) {
                continue;
            }
            row = qBound(blockTop + 1, row, blockBottom - 1);
            if (!legalWhite(row) || touchesText(row)) {
                continue;
            }
            boundaries.append(row);
            noteRule(row, CutRule::Dialogue);
            separatorRows.append(row);
            // One separator per block: a page that is cut at every caption would
            // be cut into the drawings themselves on the next pass.
            break;
        }
    }
    std::sort(boundaries.begin(), boundaries.end());
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());
    splitAtBoundaries(&blocks, boundaries);

    QVector<StripSlice> cuts;
    // Why each cut ends where it does: the rule that produced the next page. It
    // follows `cuts` through the filter and merge passes below.
    QVector<CutRule> cutEnds;
    // Where a block ends when it fits a page, or when the page is left long
    // because no row was safe to cut: the middle of the blank after it, or a
    // margin past its last drawing at the end of the run. A balloon that reaches
    // the boundary stays whole: the cut moves to its outer edge.
    // The first strong gutter inside a block, when both sides carry a picture. A
    // block is the artwork between two empty bands, and a block that fits the
    // page limit is read as one page however many pictures it holds: a balloon
    // column, a caption that touches both drawings, or a fold that kept two
    // panels together. The gutter the reader sees between two panels is still a
    // page boundary there, and a short page is allowed; only a gutter with a
    // picture on each side is taken, so a white between a balloon and its own
    // panel stays inside the page.
    const int gutterSide = qMax(1, minPanelHeight / 2);
    // The strongest gutter inside a block, not the first one: a run of one-tone
    // paper at least three bands wide with a picture on each side. "Strongest" is
    // the widest run, because a highlight or a white garment of the drawing can be
    // 95 percent paper for a band or two, while the gutter the reader sees between
    // two panels is the wide one. A run the drawing continues across is a white
    // part of one figure, not a page boundary.
    const auto blockGutterRow = [&](int start, int bottom) {
        int best = -1;
        int bestHeight = 0;
        for (const BlankRun &run : std::as_const(gutterBlanks)) {
            if (run.top <= start || run.bottom >= bottom || run.height() < kPaperMinRows) {
                continue;
            }
            int row = (run.top + run.bottom) / 2;
            // Keep the padding from a balloon at either edge of the gutter: a cut
            // ten rows above a frame is the defect this rule used to have. The
            // shift stays inside the blank, and the run is rejected when there is
            // no room for the margin on the side that needs it.
            if (const TextRegion *below = protectedBelow(row);
                below != nullptr && below->top - row < protectedMargin) {
                const int shifted = below->top - protectedMargin;
                if (shifted > run.top && shifted < run.bottom) {
                    row = shifted;
                }
            }
            if (const TextRegion *above = protectedAbove(row);
                above != nullptr && row - above->bottom < protectedMargin) {
                const int shifted = above->bottom + protectedMargin;
                if (shifted > run.top && shifted < run.bottom) {
                    row = shifted;
                }
            }
            if (touchesText(row) || inFrame(row) || inTextPadding(row)) {
                continue;
            }
            // A paper run is not proof of a clear row: a hairline, a white
            // garment over the paper, or the edge of a picture can carry ink the
            // band profile smoothed away (H6, H9). Where the page's row ink is
            // measured, slide the blade to the nearest ink-clear row of the run,
            // and take none when the whole run carries ink: the page then stays
            // whole, as for a gutter that is not strong enough (G14). Without a
            // row ink the band profile is all the evidence there is, and the run
            // was already accepted above.
            int owner = first;
            for (int page = first; page <= last; ++page) {
                if (row >= offsets.at(page - first)) {
                    owner = page;
                }
            }
            if (!pageInk.value(owner).isEmpty() && pageInkScale.value(owner, 0.0) > 0.0) {
                int clear = -1;
                const int reach = qMax(row - run.top, run.bottom - row);
                for (int offset = 0; offset <= reach && clear < 0; ++offset) {
                    for (const int candidate : { row - offset, row + offset }) {
                        if (candidate > run.top && candidate < run.bottom && clearAcrossInk(candidate, inkPad)) {
                            clear = candidate;
                            break;
                        }
                    }
                }
                if (clear < 0) {
                    continue;
                }
                row = clear;
            }
            // A run of paper that still carries an edge is not blank on its own:
            // the edge is the border of the gutter (a full-width line, which
            // `isStep` sees) or ink inside it. A caption the text detector missed
            // is the second kind, and the page's own noise says which: the gutter
            // is as quiet as the bands around it, the line of display type is much
            // noisier than the paper it sits on. The old test here asked the
            // drawing continuity alone, and a line of type is not a drawing.
            const int band = row / kQuietBandRows;
            const int outside = qMax(quiet.value((run.top - 1) / kQuietBandRows, 0),
                                     quiet.value(run.bottom / kQuietBandRows, 0));
            if (gapRows.at(row) == 0 && !isStep(row) &&
                quiet.value(band, 255) > outside + kThinBlankTexture) {
                continue;
            }
            if (drawingContinues(row)) {
                continue;
            }
            if ((protectedBelow(row) != nullptr && protectedBelow(row)->top - row < protectedMargin) ||
                (protectedAbove(row) != nullptr && row - protectedAbove(row)->bottom < protectedMargin)) {
                continue;
            }
            if (row - start < gutterSide || bottom - row < gutterSide) {
                continue;
            }
            if (touchesText(row) || inFrame(row) || inTextPadding(row) || drawingContinues(row)) {
                continue;
            }
            if (drawnRows(start, run.top) < gutterSide || drawnRows(run.bottom, bottom) < gutterSide) {
                continue;
            }
            if (run.height() > bestHeight) {
                best = row;
                bestHeight = run.height();
            }
        }
        return best;
    };
    // Whether the dialogue separator chose `row` in the white above or below a
    // balloon's words (see `separatorRows`).
    const auto isSeparatorRow = [&separatorRows](int row) {
        return separatorRows.contains(row);
    };
    const auto endAtBlockEnd = [&](int blockIndex, int blockStart, int *end, int *next, CutRule *rule) {
        const int blockEnd = blocks.at(blockIndex).second;
        *end = blockEnd;
        *next = blockEnd;
        *rule = CutRule::Gap;
        if (blockIndex + 1 < blocks.size()) {
            const int gapStart = blockEnd;
            const int gapEnd = blocks.at(blockIndex + 1).first;
            // The next page starts where the block after the blank starts, so a
            // file seam or a mark that split the block there names the boundary,
            // not the blank around it.
            *rule = cutRules.value(gapEnd, CutRule::Gap);
            // Where the cut goes inside the blank: middle between two balloons,
            // padding beside one, hairline margins between two drawings. A blank
            // the reader cannot drop stays on the page above, whole.
            placeGap(gapStart, gapEnd, compressBetween(gapStart, gapEnd), end, next);
        } else {
            *end = qMin(total, blockEnd + gapMargin);
            *next = *end;
        }
        if (touchesText(*end) || (inFrame(*end) && !onFrameEdge(*end) && !isSeparatorRow(*end))) {
            // A cut may not cross a line of dialogue, and it may not shave the
            // frame of a balloon either: what the reader turns past is the outline
            // of the balloon, not the top of its letters. The balloon moves to the
            // page after the cut, and the cut goes just above its frame, which is
            // the page turn a reader expects when a balloon starts a scene. When
            // there is no room above it, the cut goes just below it instead and the
            // balloon stays on this page: the page is left long rather than taking
            // half a balloon or leaving a strip of blank.
            int frameTop = 0;
            int frameBottom = 0;
            for (const TextRegion &frame : std::as_const(frames)) {
                if (*end >= frame.top && *end < frame.bottom) {
                    frameTop = frame.top;
                    frameBottom = frame.bottom;
                    break;
                }
            }
            int regionTop = 0;
            int regionBottom = 0;
            for (const TextRegion &region : std::as_const(balloons)) {
                if (*end >= region.top && *end < region.bottom) {
                    regionTop = region.top;
                    regionBottom = region.bottom;
                    break;
                }
            }
            // Above the balloon first, when the blank after the block is wide
            // enough to hold the margin; then below it when the balloon is the
            // first thing in the blank (there is no room above it at all). The
            // margin may only come from blank rows: a row priced as a drawing is
            // not a margin, so the other side is tried before the page is left
            // long, and a frame sitting on a drawing no longer pushes the cut
            // into it.
            const int aboveBalloon = frameTop > 0 ? frameTop - protectedMargin : (regionTop > 0 ? regionTop - protectedMargin : -1);
            const int belowBalloon = frameBottom > 0 ? frameBottom + protectedMargin : (regionBottom > 0 ? regionBottom + protectedMargin : -1);
            // The outline itself: the last legal place, since it leaves the balloon
            // whole on one of the two pages. Used only when the wanted margin is a
            // drawing.
            const int aboveOutline = frameTop > 0 ? frameTop : regionTop;
            const int belowOutline = frameBottom > 0 ? frameBottom : regionBottom;
            const auto safeAt = [&](int candidate) {
                return candidate >= blockStart && candidate < total && !touchesText(candidate) &&
                        isEdgeRow(candidate) && (!inFrame(candidate) || onFrameEdge(candidate));
            };
            int safe = -1;
            if (aboveBalloon >= blockEnd && safeAt(aboveBalloon)) {
                safe = aboveBalloon;
            } else if (safeAt(belowBalloon)) {
                safe = belowBalloon;
            } else if (safeAt(aboveOutline)) {
                safe = aboveOutline;
            } else if (safeAt(belowOutline)) {
                safe = belowOutline;
            }
            if (safe >= blockStart) {
                // Never reach back into the drawing above the blank: the cut starts
                // at the blank, and the margin the frame wants is taken from it.
                *end = qMax(safe, blockEnd);
            } else if (regionBottom > 0 || frameBottom > 0) {
                // Nothing clear on either side: keep the whole balloon on this page
                // rather than cut it. The strip of blank that follows is compressed
                // with the page.
                *end = qMin(total, qMax(regionBottom, frameBottom));
            } else {
                *end = blockEnd;
            }
            *end = qBound(blockStart, *end, total);
        }
        // Whatever the block arithmetic said, a page never ends inside a line of
        // letters or on a balloon's outline: the balloon stays whole on the page
        // above and the page is left longer than its block. This is the last word
        // on the row, after the gap and the frame have had theirs. The margin after
        // the balloon is only taken when those rows are blank: when the drawing
        // starts right below the outline, the page ends at the outline and the next
        // one opens on the drawing rather than cutting through it.
        if (touchesText(*end) || (inFrame(*end) && !onFrameEdge(*end) && !isSeparatorRow(*end))) {
            int bottom = *end + 1;
            for (const TextRegion &region : std::as_const(balloons)) {
                if (*end >= region.top && *end < region.bottom) {
                    bottom = qMax(bottom, region.bottom);
                }
            }
            for (const TextRegion &region : std::as_const(frames)) {
                if (*end >= region.top && *end < region.bottom) {
                    bottom = qMax(bottom, region.bottom);
                }
            }
            *end = qBound(blockStart, isEdgeRow(bottom + protectedMargin) ? bottom + protectedMargin : bottom, total);
        }
        // A placement inside the blank may land above the row the block starts at
        // (the page before it already showed that far): the cut never reaches back
        // into the page above.
        *end = qBound(blockStart, *end, total);
        // The next page never starts above the cut the page above ends at: a gap
        // that the two placements split differently collapses to one boundary. A
        // next start that fell inside the balloon the cut just moved out of moves
        // with the cut, so the balloon is shown whole by one of the two pages.
        if (touchesText(*next) || (inFrame(*next) && !onFrameEdge(*next) && !isSeparatorRow(*next))) {
            *next = *end;
        }
        *next = qBound(*end, *next, total);
    };
    // The reader does not need the leading blank of the first page: keep a
    // margin, not the whole white (or black) band.
    int pos = qMax(0, blocks.first().first - gapMargin);
    for (int blockIndex = 0; blockIndex < blocks.size(); ++blockIndex) {
        const int blockEnd = blocks.at(blockIndex).second;
        int blockStart = qMax(blocks.at(blockIndex).first, pos);
        // A strong gutter inside the block ends the page even though the block
        // fits: two pictures the reader sees apart, kept together by a caption or
        // a balloon. A short page is allowed, and only a gutter with a picture on
        // each side is taken, so a white between a balloon and its own panel stays
        // inside the page.
        while (blockStart < blockEnd) {
            const int gutterRow = blockGutterRow(blockStart, blockEnd);
            if (gutterRow <= blockStart) {
                break;
            }
            cuts.append({ pos, gutterRow });
            cutEnds.append(CutRule::Gutter);
            pos = gutterRow;
            blockStart = gutterRow;
        }
        // The rest of the block is one page, up to the blank after it. A block
        // taller than the aspect limit is cut by the aspect pass below, which is
        // the pass that has the evidence (a gutter, a drifting band, a dialogue
        // frame, a step, and only as a last resort a thin blank): cutting it here
        // would chop artwork before those rules were even asked.
        int end = blockEnd;
        int next = blockEnd;
        CutRule endRule = CutRule::Gap;
        endAtBlockEnd(blockIndex, blockStart, &end, &next, &endRule);
        cuts.append({ pos, qMin(end, total) });
        cutEnds.append(endRule);
        pos = qMax(end, next);
    }

    // The rows above `startRow` were already published: drop the cuts that end
    // there, and never let a cut reach above the row. The rule of the cut that
    // ends at the row is kept: the first page after the row starts there, and a
    // resumed cut otherwise loses the rule that explains it (the page would read
    // as "start" instead of the blank band it was cut at).
    if (startRow > 0) {
        QVector<StripSlice> kept;
        QVector<CutRule> keptEnds;
        kept.reserve(cuts.size());
        keptEnds.reserve(cutEnds.size());
        CutRule aboveRule = CutRule::Start;
        for (int index = 0; index < cuts.size(); ++index) {
            StripSlice cut = cuts.at(index);
            if (cut.bottom <= startRow) {
                aboveRule = cutEnds.at(index);
                continue;
            }
            cut.top = qMax(cut.top, startRow);
            kept.append(cut);
            keptEnds.append(cutEnds.at(index));
        }
        cuts = kept;
        cutEnds = keptEnds;
        if (aboveRule == CutRule::Start && !blocks.isEmpty()) {
            // The page rule drops the block above the row before it makes the cuts,
            // so the cut that would have ended there is not in `cutEnds` at all: it
            // is the cut between that block and the next one, which is the rule the
            // blank between them carries (a gap, a gutter, a seam ...).
            aboveRule = cutRules.value(blocks.first().first, CutRule::Gap);
        }
        // The first page after the row is the one the dropped cut ended at: its
        // rule is the rule of that cut, whatever the compressed blank between the
        // two makes its top. Without this a resumed cut reads as "start".
        if (!cuts.isEmpty() && aboveRule != CutRule::Start && !cutRules.contains(cuts.first().top)) {
            cutRules.insert(cuts.first().top, aboveRule);
        }
    }

    // A page rule can still end a block inside a balloon when the block map did not
    // see the frame (a frame that touches the blank, a cut made from a seam or a
    // caption). The balloon is never cut: the boundary moves to the frame's outer
    // edge, preferring the side that still leaves a panel, and the frame stays whole
    // on one of the two pages.
    for (int index = 0; index < cuts.size(); ++index) {
        int row = cuts.at(index).bottom;
        for (int attempt = 0;
             attempt < 3 && (touchesText(row) || (inFrame(row) && !onFrameEdge(row) && !isSeparatorRow(row)));
             ++attempt) {
            int top = 0;
            int bottom = 0;
            for (const TextRegion &region : std::as_const(frames)) {
                if (row >= region.top && row < region.bottom) {
                    top = region.top;
                    bottom = region.bottom;
                    break;
                }
            }
            if (bottom <= top) {
                for (const TextRegion &region : std::as_const(balloons)) {
                    if (row >= region.top && row < region.bottom) {
                        top = region.top;
                        bottom = region.bottom;
                        break;
                    }
                }
            }
            if (bottom <= top) {
                break;
            }
            const int before = top - protectedMargin;
            const int after = bottom + protectedMargin;
            const auto atMargin = [&](int candidate) {
                return candidate >= 0 && candidate < total && isEdgeRow(candidate);
            };
            int chosen = -1;
            if (before > cuts.at(index).top + minPanelHeight && atMargin(before)) {
                chosen = before;
            } else if (after < total && atMargin(after)) {
                chosen = after;
            } else if (before > cuts.at(index).top && atMargin(before)) {
                chosen = before;
            } else if (before > cuts.at(index).top + minPanelHeight) {
                // No blank margin on either side: ending just outside the frame is
                // still better than ending inside it, so the old placement stands.
                chosen = before;
            } else if (after < total) {
                chosen = after;
            } else if (before > cuts.at(index).top) {
                chosen = before;
            }
            if (chosen < 0 || chosen == row) {
                break;
            }
            cuts[index].bottom = qMin(total, chosen);
            if (index + 1 < cuts.size()) {
                cuts[index + 1].top = qMax(cuts.at(index + 1).top, cuts.at(index).bottom);
            }
            row = cuts.at(index).bottom;
        }
    }

    // The bottom of one file page and the top of the next one are two halves of
    // one drawing when the seam says so. A cut that ends on one side of that seam
    // and the cut that starts on the other are therefore one page, as long as the
    // drawing still fits the page limit. This is what makes the result read as a
    // strip cut into pages rather than as two files.
    bool joinedCuts = true;
    while (joinedCuts && cuts.size() > 1) {
        joinedCuts = false;
        for (int index = 0; index + 1 < cuts.size(); ++index) {
            const int from = cuts.at(index).bottom;
            const int to = cuts.at(index + 1).top;
            if (!joinsBetween(from, to)) {
                continue;
            }
            // A manual mark is a page boundary the reader asked for: never undo it.
            bool manual = false;
            for (const int row : std::as_const(forcedSplitRows)) {
                if (row >= from && row <= to) {
                    manual = true;
                    break;
                }
            }
            if (manual) {
                continue;
            }
            cuts[index].bottom = cuts.at(index + 1).bottom;
            cuts.removeAt(index + 1);
            // The merged page ends where the second cut ended.
            cutEnds[index] = cutEnds.at(index + 1);
            cutEnds.removeAt(index + 1);
            joinedCuts = true;
            break;
        }
    }

    // The smallest drawing the reader allows a page of its own, in stored rows,
    // is computed above, before a dialogue frame is used as a separator.
    // A drawing smaller than half of it is a speck, not a panel: a music note, a
    // stray line, a decorative dot. Specks still end a drawing and still keep the
    // blank around them, but they do not count towards the height of the page
    // that would justify a page turn: two specks must not add up to a page.
    const int speckFloor = qMax(1, minPanelHeight / 2);

    // A page as it leaves the strip, plus the strip range it covers: the range is
    // what tells two neighbouring pages apart when a small one has to be folded.
    struct PagePart {
        StripSlice cut;
        BandedSlice page;
        // The rows of the cut that carry a drawing, in strip coordinates: what is
        // left of the cut without the empty bands it starts or ends in, and
        // without a blank band it spans when two drawings were folded together.
        // "Smallest drawing" measures this, not the page, so the margin the
        // compression leaves around a drawing does not count as artwork.
        int drawingTop = 0;
        int drawingBottom = 0;
        // Only the drawings that are panels count (see `speckFloor`): the height
        // of the artwork that justifies the page, not of every row that is not
        // blank. 0 when the cut carries nothing but specks.
        int drawingHeight = 0;
        // Rows of a dialogue frame this page rule folded into the page. The page
        // aspect never cuts one off again: the fold already decided the frame
        // belongs to the picture beside it, and a cut there would take that page
        // turn back.
        QVector<QPair<int, int>> foldedDialogueRows;
        // Whether the page aspect rule made this piece. Only such a piece is
        // folded into a neighbour when it turns out to be nothing but dialogue:
        // the pieces of the page rule are left exactly as that rule made them.
        bool fromAspect = false;
        // Why the page starts where it does, for the diagnostic export.
        SliceOrigin origin;
    };
    // The rows a cut shows: the whole cut, minus the middle of every blank run the
    // reader asked to compress. A run is dropped everywhere it falls inside the
    // page, not only where it touches the page edge: a page that joins two drawings
    // carries the blank between them, and leaving those rows in the middle is what
    // showed the reader a block of white in the middle of a page. Each side of each
    // blank keeps the margin the reader chose, so a page turn and a page edge show
    // the same hairline. The cut itself may land in the middle of the run (between
    // two balloons, or beside one): the page still owns only its margin, so the
    // half the page turn left here is compressed as well and the two pages do not
    // show the blank twice.
    const auto visibleRanges = [&](const StripSlice &cut) {
        QVector<QPair<int, int>> ranges;
        if (settings.gapMode != GapMode::Compress) {
            ranges.append({ cut.top, cut.bottom });
            return ranges;
        }
        int cursor = cut.top;
        for (const QPair<int, int> &run : std::as_const(compressRuns)) {
            if (run.second <= cut.top || run.first >= cut.bottom) {
                continue;
            }
            const int spanTop = qMax(cut.top, run.first);
            const int spanBottom = qMin(cut.bottom, run.second);
            // A run narrower than the two margins cannot be compressed without
            // cutting into a drawing: it is shown whole.
            if (spanBottom - spanTop <= 2 * gapMargin) {
                continue;
            }
            const int dropTop = run.first >= cut.top ? qMax(spanTop, run.first + gapMargin) : spanTop;
            const int dropBottom = run.second <= cut.bottom ? qMin(spanBottom, run.second - gapMargin) : spanBottom;
            if (dropBottom <= dropTop) {
                continue;
            }
            if (dropTop > cursor) {
                ranges.append({ cursor, dropTop });
            }
            cursor = qMax(cursor, dropBottom);
        }
        if (cursor < cut.bottom) {
            ranges.append({ cursor, cut.bottom });
        }
        return ranges;
    };
    // How tall the page is on screen, between two rows of the cut. The middle of
    // every blank run the reader asked to compress is not shown, so it is not part
    // of the height the limit is about: a page of 3800 rows whose middle is one
    // wide blank is a short page with a drawing at each end, and a page of two
    // drawings and two balloons with a band between them is a tall one. Asking the
    // raw rows instead is what let a page taller than the screen be left uncut.
    const auto visibleHeight = [&visibleRanges](const StripSlice &cut, int from, int to) {
        int height = 0;
        for (const QPair<int, int> &range : visibleRanges(cut)) {
            const int top = qMax(from, range.first);
            const int bottom = qMin(to, range.second);
            if (bottom > top) {
                height += bottom - top;
            }
        }
        return height;
    };
    // The bands a cut shows: each file page it covers, trimmed by the compressed
    // empty bands. The cuts the page rule makes and the cuts the page aspect makes
    // inside them both go through this, so the margin is applied once.
    const auto buildBands = [&](const StripSlice &cut, BandedSlice *banded) {
        for (const QPair<int, int> &range : visibleRanges(cut)) {
            for (int page = first; page <= last; ++page) {
                const int offset = offsets.at(page - first);
                const int height = pageSizes.at(page).height();
                const int top = qMax(range.first, offset) - offset;
                const int bottom = qMin(range.second, offset + height) - offset;
                if (bottom > top) {
                    banded->bands.append({ page, top, bottom });
                }
            }
        }
    };
    // The drawings of a cut, one per block between two empty bands: a cut starts
    // and ends inside a band, and a kept band inside a joined cut stays between
    // two drawings, so the blocks are walked instead of trusting the block the
    // cut was made from. `drawingTop`/`Bottom` are the outer rows of the artwork;
    // `drawingHeight` only adds the blocks that are big enough to count.
    const auto measureDrawings = [&](const StripSlice &cut, int *drawingTop, int *drawingBottom,
                                     int *drawingHeight) {
        *drawingTop = cut.top;
        *drawingBottom = cut.bottom;
        *drawingHeight = 0;
        int row = cut.top;
        for (const Gap &gap : std::as_const(gaps)) {
            if (gap.bottom <= cut.top) {
                continue;
            }
            if (gap.top >= cut.bottom) {
                break;
            }
            if (gap.top <= *drawingTop && gap.bottom > *drawingTop) {
                *drawingTop = gap.bottom;
            }
            if (gap.bottom >= *drawingBottom && gap.top < *drawingBottom) {
                *drawingBottom = gap.top;
            }
            const int blockTop = qMax(row, cut.top);
            const int blockBottom = qMin(cut.bottom, gap.top);
            if (blockBottom > blockTop && blockBottom - blockTop >= speckFloor) {
                *drawingHeight += blockBottom - blockTop;
            }
            row = qMax(row, gap.bottom);
            if (row >= cut.bottom) {
                break;
            }
        }
        if (row < cut.bottom && cut.bottom - row >= speckFloor) {
            *drawingHeight += cut.bottom - row;
        }
        // Old rule: every row that is not in an empty band counts, specks
        // included. A 96-row music note and a 388-row balloon then added up to
        // 484 and kept each other on a page of their own, which is why the
        // blocks are now counted one by one. Kept for reference.
        // int drawingHeight = cut.height();
        // for (const Gap &gap : std::as_const(gaps)) {
        //     const int top = qMax(cut.top, gap.top);
        //     const int bottom = qMin(cut.bottom, gap.bottom);
        //     if (bottom <= top) {
        //         continue;
        //     }
        //     drawingHeight -= bottom - top;
        // }
        *drawingHeight = qMax(0, *drawingHeight);
    };
    const auto makePart = [&](const StripSlice &cut, CutRule rule, PagePart *part) {
        if (cut.bottom <= cut.top) {
            return false;
        }
        BandedSlice banded;
        buildBands(cut, &banded);
        if (banded.bands.isEmpty()) {
            return false;
        }
        part->cut = cut;
        part->page = banded;
        measureDrawings(cut, &part->drawingTop, &part->drawingBottom, &part->drawingHeight);
        part->origin.rule = rule;
        part->origin.top = cut.top;
        part->origin.bottom = cut.bottom;
        return true;
    };
    // A page that starts just above a balloon is as wrong as one that ends on its
    // outline: the frame is at the top edge of the page, shaved by the page turn
    // even when no row of the frame was cut. The same holds for a page that ends
    // just below one. Move the boundary to the padding the frame owns, keeping both
    // pages non-empty; when the blank between two frames is too narrow for the full
    // padding, the middle of it is the best that is left.
    for (int index = 1; index < cuts.size(); ++index) {
        int start = cuts.at(index).top;
        int end = cuts.at(index - 1).bottom;
        const TextRegion *below = protectedBelow(start);
        const TextRegion *above = protectedAbove(end);
        const bool belowNear = below != nullptr && below->top - start < protectedMargin;
        const bool aboveNear = above != nullptr && end - above->bottom < protectedMargin;
        if (start == end) {
            if (!belowNear && !aboveNear) {
                continue;
            }
            int target = start;
            if (belowNear && aboveNear) {
                target = (above->bottom + below->top) / 2;
            } else if (belowNear) {
                target = below->top - protectedMargin;
            } else {
                target = above->bottom + protectedMargin;
            }
            // The padding is blank rows or it is not a padding: when the row the
            // frame asks for is a drawing, the boundary stays where the page rule
            // put it (which may be past the frame, on this side of the artwork).
            if (!isEdgeRow(target)) {
                continue;
            }
            target = qBound(cuts.at(index - 1).top + 1, target, cuts.at(index).bottom - 1);
            cuts[index - 1].bottom = target;
            cuts[index].top = target;
        } else {
            if (belowNear && isEdgeRow(below->top - protectedMargin)) {
                cuts[index].top = qMax(end, below->top - protectedMargin);
            }
            if (aboveNear && isEdgeRow(above->bottom + protectedMargin)) {
                cuts[index - 1].bottom = qMin(start, above->bottom + protectedMargin);
            }
            if (cuts.at(index).top < cuts.at(index - 1).bottom) {
                const int middle = (cuts.at(index).top + cuts.at(index - 1).bottom) / 2;
                cuts[index - 1].bottom = middle;
                cuts[index].top = middle;
            }
        }
    }

    QVector<PagePart> parts;
    for (int index = 0; index < cuts.size(); ++index) {
        PagePart part;
        const CutRule rule = index == 0 ? cutRules.value(cuts.at(0).top, CutRule::Start) : cutEnds.at(index - 1);
        if (makePart(cuts.at(index), rule, &part)) {
            parts.append(part);
        }
    }

    // A piece of a page that has already been made: the rows of the page the
    // piece still shows, in the band structure the part already has. A band that
    // crosses the cut is split, the rest is kept, so a blank the fold compressed
    // stays compressed. The aspect rule cuts pages into pieces, so every cut that
    // keeps a page it already made goes through this.
    const auto clippedPart = [&](const PagePart &part, int from, int to, CutRule rule) {
        PagePart piece;
        piece.cut = { from, to };
        piece.fromAspect = true;
        piece.foldedDialogueRows = part.foldedDialogueRows;
        piece.origin.folded = part.origin.folded;
        piece.origin.rule = rule;
        piece.origin.top = from;
        piece.origin.bottom = to;
        for (const Slice &band : part.page.bands) {
            const int offset = offsets.at(band.sourcePage - first);
            const int top = qMax(from, offset + band.top);
            const int bottom = qMin(to, offset + band.bottom);
            if (bottom > top) {
                piece.page.bands.append({ band.sourcePage, top - offset, bottom - offset });
            }
        }
        // The bands above are the only rows the page shows. A range of the cut
        // that has no band was dropped by the compression, and putting it back
        // would show the reader the middle of a blank the reader asked to
        // compress: on a page whose paper is black that is a wall of black, not
        // the white the old comment assumed. The margin each side of a dropped
        // band belongs to its own page, so both pages already show their hairline.
        measureDrawings(piece.cut, &piece.drawingTop, &piece.drawingBottom, &piece.drawingHeight);
        return piece;
    };

    // Whether a page carries a picture: enough of its rows are neither blank nor
    // a band of dialogue, counted the way a drawing is (a run shorter than a
    // speck does not count, so a column of balloon outlines cannot add up to a
    // picture). A white page with two balloons fails this however tall it is, and
    // a bright drawing passes it because the drawing's bands are not one light
    // tone. The reading order uses it twice: the aspect rule never leaves a page
    // of balloons on its own, and the last pass folds a page that has no picture
    // into the nearest page that has one.
    const auto drawnHeight = [&bandDrawn, speckFloor](int top, int bottom) {
        if (bottom <= top) {
            return 0;
        }
        const int firstBand = qMax(0, top / kQuietBandRows);
        const int lastBand = (bottom - 1) / kQuietBandRows;
        int total = 0;
        int runStart = -1;
        for (int band = firstBand; band <= lastBand + 1; ++band) {
            const bool drawn = band <= lastBand && bandDrawn(band);
            if (drawn && runStart < 0) {
                runStart = band;
            } else if (!drawn && runStart >= 0) {
                const int runTop = qMax(top, runStart * kQuietBandRows);
                const int runBottom = qMin(bottom, band * kQuietBandRows);
                if (runBottom - runTop >= speckFloor) {
                    total += runBottom - runTop;
                }
                runStart = -1;
            }
        }
        return total;
    };
    const auto partHasPicture = [&drawnHeight, &isDialogueFrame, minPanelHeight, settings](const PagePart &part) {
        // The floor is the smallest drawing the reader allows; a page whose drawn
        // rows do not add up to one is blank with a few lines on it (a fade, a
        // balloon outline, the edge of a panel), not a picture, and the lines are
        // still shown on the page it folds into. A reader who turned the smallest
        // drawing off keeps every strip: there is no floor then.
        const int floor = settings.minPanelAspect > 0.0 ? minPanelHeight : 1;
        return part.drawingHeight > 0 && !isDialogueFrame(part.drawingTop, part.drawingBottom) &&
                drawnHeight(part.drawingTop, part.drawingBottom) >= floor;
    };

    // A drawing flatter than the threshold never becomes a page of its own: it is
    // the edge of a panel, a stray line, or a line of dialogue that belongs with
    // the drawing next to it. Shown alone it takes a page turn for nothing.
    // The test is strict: a drawing exactly at the threshold still gets its page,
    // because the setting names the smallest drawing that is worth one.
    //
    // The test is the drawing, not the page: a speech balloon with a wide band of
    // black around it is a small drawing even when the band makes the page tall.
    //
    // What a page shows is the sum of the drawings that are panels: a speck (see
    // `speckFloor`) does not lift the page it sits on, so a 96-row music note and
    // a 388-row balloon cannot keep each other on a page of their own.
    //
    // Folding keeps the two drawings as two bands: the background between them is
    // dropped (compressed) or kept as each band's share of it, never re-glued into
    // one long page. Which neighbour takes it is decided by the drawing, not by a
    // fixed direction: the nearest picture wins, skipping the specks and dialogue
    // frames in between; a tie goes to the smaller picture, then the next page.
    //
    // A dialogue frame is a drawing drawn as dialogue: flat rows of paper and ink
    // (see `isDialogueFrame`). Four things change because of it: a frame exactly at
    // the smallest drawing still folds (the size rule is strict below it), a
    // dialogue frame is not a picture to fold into, a frame of any height folds
    // into the nearest picture on either side instead of taking a page turn of its
    // own, and the page a frame folds into may go a little past the page height
    // limit, because one line of dialogue at the bottom of a drawing reads with it
    // and not on its own.
    QVector<bool> dialogue(parts.size(), false);
    for (int index = 0; index < parts.size(); ++index) {
        dialogue[index] = parts.at(index).drawingHeight > 0 &&
                isDialogueFrame(parts.at(index).drawingTop, parts.at(index).drawingBottom);
    }
    const auto isPicture = [&parts, &dialogue, minPanelHeight](int index) {
        return parts.at(index).drawingHeight >= minPanelHeight && !dialogue.value(index, false);
    };
    // A run that carries no picture at all is a title page or a chapter break: its
    // frames are the page, so they are not glued to each other. Merging never turns
    // a picture into a frame, so this only has to be asked once.
    bool runHasPicture = false;
    for (int index = 0; index < parts.size() && !runHasPicture; ++index) {
        runHasPicture = isPicture(index);
    }
    const auto foldFits = [&parts, &settings, aspectLimit, minPanelHeight](int top, int bottom) {
        // The aspect limit fences a fold of parts that could each be a page of
        // their own: it keeps two drawings that were cut into separate pages from
        // being glued back into one page several screens long, which is exactly the
        // page the aspect rule exists for and cannot fix afterwards (the fold leaves
        // no blank inside the merged page to cut at).
        //
        // It does not fence a fold that puts a strip back where it belongs. When one
        // of the parts is a balloon, a caption bar or the edge of a panel, refusing
        // the fold would give the strip a page turn of its own, which is the case the
        // fold exists for.
        //
        // A quarter past the limit is allowed: a page "a screen and a bit" tall is
        // the price of not cutting artwork, and the aspect rule leaves those whole
        // too.
        bool joinsOnlyStrips = false;
        for (int at = top; at <= bottom; ++at) {
            // A part with no drawn rows is a blank tail, not a strip that the
            // fold puts back: folding it needs no exemption from the limit, or a
            // page of artwork next to it would escape the fence and fold into one.
            if (parts.at(at).drawingHeight > 0 && parts.at(at).drawingHeight < minPanelHeight) {
                joinsOnlyStrips = true;
                break;
            }
        }
        if (aspectLimit <= 0 || joinsOnlyStrips) {
            return true;
        }
        const qreal limit = qreal(aspectLimit) * (1.0 + qBound(0.0, settings.dialogueOvershoot, 0.5));
        int height = 0;
        for (int at = top; at <= bottom; ++at) {
            height += parts.at(at).page.height();
        }
        return height <= qRound(limit);
    };
    const auto foldFitsRange = [&foldFits](int top, int bottom) {
        return foldFits(top, bottom);
    };

    bool folded = true;
    while (folded && parts.size() > 1) {
        folded = false;
        for (int index = 0; index < parts.size(); ++index) {
            // Old rule: the height of the page band, which also counts the margin
            // the compression leaves around a drawing and the blank the reader
            // chose to keep. That is what let a 316-row balloon with a 22-row
            // margin on each side (a 360-row page at 0.4 x 800 = 320) stay alone.
            // Kept for reference; see `drawingHeight` above.
            // if (parts.at(index).page.height() >= minPanelHeight) {
            //     continue;
            // }

            // The nearest part this drawing can fold into, looking at most
            // `kFoldSkip` parts further on each side: a picture is the natural
            // target; a dialogue frame comes along but is never a target (the
            // balloon belongs to the picture it points at); a small drawing that
            // is not dialogue is a target as soon as the two together make a page,
            // so two 300-row panels still share one instead of being dragged into
            // the picture beyond them.
            constexpr int kFoldSkip = 2;
            int left = -1;
            {
                int accumulated = parts.at(index).drawingHeight;
                const int furthest = qMax(0, index - kFoldSkip - 1);
                for (int other = index - 1; other >= furthest; --other) {
                    if (isPicture(other)) {
                        left = other;
                        break;
                    }
                    if (dialogue.value(other, false)) {
                        continue;
                    }
                    accumulated += parts.at(other).drawingHeight;
                    if (accumulated >= minPanelHeight) {
                        left = other;
                        break;
                    }
                }
            }
            int right = -1;
            {
                int accumulated = parts.at(index).drawingHeight;
                const int furthest = qMin(int(parts.size()) - 1, index + kFoldSkip + 1);
                for (int other = index + 1; other <= furthest; ++other) {
                    if (isPicture(other)) {
                        right = other;
                        break;
                    }
                    if (dialogue.value(other, false)) {
                        continue;
                    }
                    accumulated += parts.at(other).drawingHeight;
                    if (accumulated >= minPanelHeight) {
                        right = other;
                        break;
                    }
                }
            }
            // A page drawn as dialogue is read with the picture beside it, not on
            // its own; a small drawing is only a page with its neighbours. See
            // above for the exceptions.
            const bool flatterThanTheSmallest = parts.at(index).drawingHeight < minPanelHeight;
            const bool dialogueAtTheSmallest = dialogue.value(index, false) && parts.at(index).drawingHeight == minPanelHeight;
            const bool smallerThanBothNeighbours = settings.minPanelAspect > 0.0 &&
                    index > 0 && index + 1 < parts.size() &&
                    parts.at(index).drawingHeight > 0 &&
                    parts.at(index).drawingHeight < kNeighbourPanelShare * qMin(parts.at(index - 1).drawingHeight, parts.at(index + 1).drawingHeight);
            const bool dialogueNeedsAPicture = dialogue.value(index, false) && (left >= 0 || right >= 0);
            if (!flatterThanTheSmallest && !dialogueAtTheSmallest && !smallerThanBothNeighbours &&
                !dialogueNeedsAPicture) {
                continue;
            }
            if (left < 0 && right < 0 && dialogue.value(index, false) && !runHasPicture) {
                // Every drawing of this run is a frame: a title page or a chapter
                // break. Its lines are the page, and gluing them together would
                // give the reader one long page of text.
                continue;
            }
            if (left < 0 && right < 0) {
                // No picture on either side: this is a run of small drawings and
                // specks. There is nothing to skip to, so fall back to the old
                // rule and fold the immediate neighbour; the merged part is
                // judged again and may keep folding.
                const bool hasPrevious = index > 0;
                const bool hasNext = index + 1 < parts.size();
                if (!hasPrevious && !hasNext) {
                    continue;
                }
                if (hasPrevious && hasNext) {
                    const int gapAbove = parts.at(index).drawingTop - parts.at(index - 1).drawingBottom;
                    const int gapBelow = parts.at(index + 1).drawingTop - parts.at(index).drawingBottom;
                    if (gapAbove < gapBelow) {
                        left = index - 1;
                    } else if (gapBelow < gapAbove) {
                        right = index + 1;
                    } else if (parts.at(index - 1).page.height() < parts.at(index + 1).page.height()) {
                        left = index - 1;
                    } else {
                        right = index + 1;
                    }
                } else if (hasPrevious) {
                    left = index - 1;
                } else {
                    right = index + 1;
                }
            }

            int side = 0;
            if (left >= 0 && right >= 0) {
                // The blank between the drawings, not the rows dropped between
                // two cuts: with the bands kept the cuts touch and a cut-to-cut
                // distance is always zero, which turned "the nearer side" into
                // "the smaller page" for every book.
                const int gapAbove = parts.at(index).drawingTop - parts.at(left).drawingBottom;
                const int gapBelow = parts.at(right).drawingTop - parts.at(index).drawingBottom;
                if (gapAbove < gapBelow) {
                    side = -1;
                } else if (gapBelow < gapAbove) {
                    side = 1;
                } else if (parts.at(left).drawingHeight < parts.at(right).drawingHeight) {
                    side = -1;
                } else if (parts.at(right).drawingHeight < parts.at(left).drawingHeight) {
                    side = 1;
                } else {
                    // Same distance and same picture: the next page takes it.
                    side = 1;
                }
            } else {
                side = left >= 0 ? -1 : 1;
            }

            // The fold runs from this part to the picture it joins, so every
            // skipped frame comes along; the picture itself is the far end.
            int top = qMin(index, side < 0 ? left : right);
            int bottom = qMax(index, side < 0 ? left : right);
            if (!foldFitsRange(top, bottom)) {
                // The page limit is a hard stop. Folding all the way to the
                // picture may be too tall, so fall back to the immediate
                // neighbour first (the rule before the pictures were looked up),
                // then to the other side.
                bool fits = false;
                const int immediate = index + side;
                if (immediate >= 0 && immediate < parts.size() &&
                    foldFitsRange(qMin(index, immediate), qMax(index, immediate))) {
                    top = qMin(index, immediate);
                    bottom = qMax(index, immediate);
                    fits = true;
                }
                const int other = side < 0 ? right : left;
                if (!fits && other >= 0 && foldFitsRange(qMin(index, other), qMax(index, other))) {
                    top = qMin(index, other);
                    bottom = qMax(index, other);
                    fits = true;
                }
                const int otherImmediate = index - side;
                if (!fits && otherImmediate >= 0 && otherImmediate < parts.size() &&
                    foldFitsRange(qMin(index, otherImmediate), qMax(index, otherImmediate))) {
                    top = qMin(index, otherImmediate);
                    bottom = qMax(index, otherImmediate);
                    fits = true;
                }
                if (!fits) {
                    continue;
                }
            }

            // Merge everything between the two ends into one page, in reading
            // order. The page carries all its drawings, not the blank between
            // them: the drawing height is added, never taken from the height of
            // the merged page.
            BandedSlice page;
            int drawingTop = parts.at(top).drawingTop;
            int drawingBottom = parts.at(top).drawingBottom;
            int drawingHeight = 0;
            QVector<QPair<int, int>> foldedDialogueRows;
            bool mergedIsDialogue = true;
            for (int at = top; at <= bottom; ++at) {
                page.bands += parts.at(at).page.bands;
                drawingTop = qMin(drawingTop, parts.at(at).drawingTop);
                drawingBottom = qMax(drawingBottom, parts.at(at).drawingBottom);
                drawingHeight += parts.at(at).drawingHeight;
                foldedDialogueRows += parts.at(at).foldedDialogueRows;
                mergedIsDialogue = mergedIsDialogue && dialogue.value(at, false);
                if (dialogue.value(at, false)) {
                    // The drawing itself, not the cut around it: the blank the
                    // compression keeps is where the page aspect rule is allowed to
                    // cut again, the frame's own rows are not.
                    foldedDialogueRows.append({ parts.at(at).drawingTop, parts.at(at).drawingBottom });
                }
            }
            parts[top].page = page;
            parts[top].cut.top = qMin(parts.at(top).cut.top, parts.at(bottom).cut.top);
            parts[top].cut.bottom = qMax(parts.at(top).cut.bottom, parts.at(bottom).cut.bottom);
            parts[top].drawingTop = drawingTop;
            parts[top].drawingBottom = drawingBottom;
            parts[top].drawingHeight = drawingHeight;
            parts[top].foldedDialogueRows = foldedDialogueRows;
            parts[top].origin.folded = true;
            for (int at = bottom; at > top; --at) {
                parts.removeAt(at);
                dialogue.removeAt(at);
            }
            // The frame identity survives the merge only while every drawing of
            // the page is a frame: a balloon that joined its picture is a page of
            // artwork now, and asking the merged rows again would read the paper
            // between two drawings as dialogue and fold the next picture in as
            // well, and the one after it.
            dialogue[top] = mergedIsDialogue && parts.at(top).drawingHeight > 0;
            folded = true;
            break;
        }
    }

    // A page that is much taller than it is wide is read in steps even when the
    // file, the seams and the page limit all left it whole: an export of one long
    // image per page would otherwise be one page per chapter. It runs after the
    // drawings are folded, so a balloon that the page rule already joined to its
    // picture is never separated from it again.
    if (settings.maxPageAspect > 0.0) {
        // The weight map below says where a page may end. The old rule chose between
        // tiers of measured blanks, a step between two panels and the row the limit
        // fell on, and it could leave one page twice as tall as the next one while
        // cutting the drawing it did not need to cut. A valley of the weight map is
        // the same evidence without the ladder: the page ends where the picture is
        // not, and the blank there is dropped from both pages.
        QVector<PagePart> splitParts;
        for (const PagePart &part : std::as_const(parts)) {
            int start = part.cut.top;
            // Why the piece that starts at `start` is there. The first piece of a
            // page keeps the rule of the page, the next ones the cut that made
            // them.
            CutRule pieceRule = part.origin.rule;
            while (true) {
                // A piece that fits the limit once its blanks are compressed is
                // one page: what the limit is about is the height the reader is
                // shown, not the raw rows, and a page carrying a wide blank must
                // not be cut just because the blank is counted. A page whose
                // drawing, balloons and bands still add up to more than the limit
                // is cut, even when its measured blanks make the raw count fit.
                if (visibleHeight(part.cut, start, part.cut.bottom) <= aspectLimit) {
                    // Nothing was cut: the page keeps the identity it had, so the
                    // text fold below can still tell a page of the run from a piece
                    // the limit cut off it.
                    PagePart piece = clippedPart(part, start, part.cut.bottom, pieceRule);
                    piece.fromAspect = part.fromAspect;
                    splitParts.append(piece);
                    break;
                }
                // A page taller than the limit is cut only where it leaves a
                // picture on both sides. A side that carries no picture is not a
                // page of its own: the post-pass below folds it into a picture,
                // so cutting a column of balloons off a drawing would take a page
                // turn and give nothing back. A cut that would separate a
                // dialogue frame the page rule folded into this page is never
                // taken either: the fold already decided that the frame belongs
                // to the picture beside it.
                const int wanted = start + aspectLimit;
                const int bottom = part.cut.bottom;
                // A frame the fold placed on this page stays whole: a cut inside
                // it would take that page turn back. A cut at its outer edge is
                // fine, and that is exactly the cut a page that is still too tall
                // needs after the fold.
                const auto cutSplitsAFold = [&part](int row) {
                    for (const QPair<int, int> &range : part.foldedDialogueRows) {
                        if (row > range.first && row < range.second) {
                            return true;
                        }
                    }
                    return false;
                };
                // Where the page may end: the cheapest free row of the page. The
                // layers already said what a row is worth (a blank, the padding
                // around a balloon, the inside of a balloon, the border between two
                // pictures); this picks the cheapest price, and among the rows of
                // that price the one nearest the height the limit asked for. A page
                // that carries no free row at all is left as tall as it is: a
                // continuous drawing is a page, not a place to guillotine.
                //
                // The price is asked before the height on purpose. A blank always
                // beats the inside of a balloon even when the balloon is nearer the
                // limit, which is the whole point of the layers: a page turn inside
                // a balloon's white reads as a cut, and one in the blank between the
                // balloons reads as a page.
                //
                // Among rows of one price, the page fills up to the limit first and
                // takes a row past the limit only when none before it is free. Both
                // are pages, but the one that ends before the limit is inside the
                // height the reader asked for; the one past it makes the reader
                // scroll and leaves a shorter page beside it.
                // A row is a page break only when it leaves a page worth reading
                // on both sides: a piece that would fold back into its neighbour
                // gives nothing back, and a column of balloons is not a picture.
                const auto accepts = [&](const Placement &place) {
                    if (!place.ok() || place.row <= start || place.next >= bottom) {
                        return false;
                    }
                    // The page above the blade has to be a page of its own: it is the
                    // page this cut exists for.
                    if (place.row - start < minPanelHeight) {
                        return false;
                    }
                    if (pictureRows(start, place.row) < minPanelHeight) {
                        return false;
                    }
                    // The piece below the cut: when it is tall enough to be a page
                    // of its own, it has to carry a picture, or the cut makes a page
                    // of nothing. When it is shorter than the smallest drawing it is
                    // not a page at all -- the blank pass at the end of this function
                    // folds it into the picture beside it -- so it does not veto a cut
                    // the height limit asked for. `place.row`, not `place.next`: a
                    // wide blank that stays on the page above makes the two differ by
                    // the whole blank.
                    if (bottom - place.row >= minPanelHeight &&
                        pictureRows(place.row, bottom) < minPanelHeight) {
                        return false;
                    }
                    // A frame the fold placed on this page stays whole: cutting
                    // inside it would take that page turn back.
                    return !cutSplitsAFold(place.row);
                };
                // One ranking for every candidate (`decisions/0008`): the widest
                // blank the candidate sits in first, then how the page fits the
                // limit (both sides, the page above, or neither), then whether the
                // page above ends before the limit, then a blank the measurement
                // stands behind over one the audit pass only guessed, then the
                // nearest row. `price` no longer ranks: a row's layer only says
                // whether it may be a page turn, and ranking by it let a narrow
                // balloon padding always outrank a wide blank because its tier was
                // lower. A candidate whose page above is more than twice the limit
                // is not a page at all: it is only used when nothing sane exists.
                struct RankedCut {
                    int runRows = 0;
                    int fitGroup = 0;
                    bool aboveFits = false;
                    bool measured = false;
                    int distance = 0;
                };
                const auto better = [](const RankedCut &candidate, const RankedCut &chosenRank) {
                    if (candidate.runRows != chosenRank.runRows) {
                        return candidate.runRows > chosenRank.runRows;
                    }
                    if (candidate.fitGroup != chosenRank.fitGroup) {
                        return candidate.fitGroup > chosenRank.fitGroup;
                    }
                    if (candidate.aboveFits != chosenRank.aboveFits) {
                        return candidate.aboveFits;
                    }
                    if (candidate.measured != chosenRank.measured) {
                        return candidate.measured;
                    }
                    return candidate.distance < chosenRank.distance;
                };
                // What a candidate is ranked by, in one place: a source cannot rank
                // its rows differently from any other source.
                const auto rankOf = [&](const Placement &place, int runRows, bool measured) {
                    RankedCut rank;
                    rank.runRows = runRows;
                    const int above = place.row - start;
                    rank.aboveFits = above <= aspectLimit;
                    rank.fitGroup = rank.aboveFits ? (bottom - place.next <= aspectLimit ? 2 : 1) : 0;
                    rank.measured = measured;
                    rank.distance = qAbs(place.row - wanted);
                    return rank;
                };
                Placement chosenSane;
                Placement chosenAny;
                RankedCut saneRank;
                RankedCut anyRank;
                // The evidence of a run, not of its placement row: an audit band's
                // cut may fall on its own last row, which `ruleAt` no longer calls
                // an audit row, and the band would then look measured.
                const auto runIsMeasured = [&ruleAt](int top, int bottom) {
                    for (int row = top; row < bottom; ++row) {
                        if (ruleAt(row) != CutRule::GapAudit) {
                            return true;
                        }
                    }
                    return false;
                };
                const auto consider = [&](const Placement &place, int runRows, bool measured) {
                    if (!accepts(place)) {
                        return;
                    }
                    const RankedCut rank = rankOf(place, runRows, measured);
                    if (!chosenAny.ok() || better(rank, anyRank)) {
                        chosenAny = place;
                        anyRank = rank;
                    }
                    // A page more than half again the limit is not a page the
                    // reader asked for: the width ranking may pass the limit, but
                    // not by that much.
                    if (place.row - start <= aspectLimit + aspectLimit / 2 &&
                        (!chosenSane.ok() || better(rank, saneRank))) {
                        chosenSane = place;
                        saneRank = rank;
                    }
                };
                for (const FreeRun &run : std::as_const(freeRuns)) {
                    if (run.bottom <= start || run.top >= bottom) {
                        continue;
                    }
                    const Placement place = placeInRun(run.top, run.bottom, wanted);
                    consider(place, qMin(run.bottom, bottom) - qMax(run.top, start),
                             runIsMeasured(run.top, run.bottom));
                }
                if (!chosenSane.ok()) {
                    // The fallbacks, in one path: three generators of rows the
                    // layers could not price - the black seam between two balloons,
                    // a narrow band of flat ink, then a whole ink-tone band. A row
                    // from any of them is a page turn of its own band, not a free
                    // run, so it is ranked with one row. The generators keep their
                    // order and each is asked only while no candidate ends the page
                    // within the limit, which is what the three passes did before
                    // they were one loop.
                    const auto considerFallbacks = [&](int top, int bottom, int wanted) {
                        const QVector<QVector<int>> sources { darkBandBetweenBalloons(top, bottom, wanted),
                                                              darkFlatRows(top, bottom, wanted),
                                                              inkToneRows(top, bottom, wanted) };
                        for (const QVector<int> &rows : sources) {
                            for (const int row : rows) {
                                // The fallback bands are flat, so they carry no
                                // stroke; a row the ink does carry is a line inside
                                // the drawing, not the gap between two pictures.
                                if (!clearAcrossInk(row, inkPad)) {
                                    continue;
                                }
                                Placement place;
                                place.row = place.next = row;
                                place.price = kLayerBoundary;
                                place.rule = CutRule::Gutter;
                                consider(place, 1, true);
                            }
                            if (chosenSane.ok()) {
                                return;
                            }
                        }
                    };
                    considerFallbacks(start, bottom, wanted);
                }
                const Placement chosen = chosenSane.ok() ? chosenSane : chosenAny;
                if (!chosen.ok()) {
                    // No row the layers allow: the page is left as tall as it is,
                    // and the export says what the limit asked for.
                    splitParts.append(clippedPart(part, start, bottom, pieceRule));
                    if (rejections != nullptr) {
                        rejections->append({ qMin(bottom, wanted), wanted, CutReject::NoGap });
                    }
                    break;
                }
                splitParts.append(clippedPart(part, start, chosen.row, pieceRule));
                // The cut row and the next page start may differ: a blank the
                // reader may drop is skipped between the two pages, a blank between
                // two balloons is split in the middle.
                start = chosen.next;
                pieceRule = chosen.rule;
            }
        }
        parts = splitParts;

        // A cut can leave a strip of dialogue between two pictures: the column of
        // balloons that sat inside one page is now a page of its own. It folds
        // into the picture it belongs to, by the rule the page rule uses: the
        // nearer picture, then the smaller page, then the next page. The evidence
        // is the same one the page rule uses, not the colour shares: a strip of
        // artwork that happens to be dark is not dialogue. A strip at the edge of
        // the run is not folded: that is a title page, not a balloon.
        const auto isFramePart = [&isDialogueFrame](const PagePart &part) {
            return part.drawingHeight > 0 && isDialogueFrame(part.drawingTop, part.drawingBottom);
        };
        bool mergedDialogue = true;
        while (mergedDialogue && parts.size() > 2) {
            mergedDialogue = false;
            for (int index = 1; index + 1 < parts.size(); ++index) {
                const PagePart &piece = parts.at(index);
                if (!piece.fromAspect) {
                    continue;
                }
                // The rows of the frame itself, before the merge widens the cut.
                const QPair<int, int> frameRows { piece.drawingTop, piece.drawingBottom };
                if (partHasPicture(piece)) {
                    // A piece with a picture keeps its page: the aspect rule cuts
                    // only between two pictures now, so this is a real page turn.
                    continue;
                }
                if (!isFramePart(piece)) {
                    // The blank pass below folds a piece that is not a picture at
                    // all; this fold is for a frame that is one, just flat.
                    continue;
                }
                if (isFramePart(parts.at(index - 1)) || isFramePart(parts.at(index + 1))) {
                    continue;
                }
                if (parts.at(index - 1).drawingHeight < minPanelHeight ||
                    parts.at(index + 1).drawingHeight < minPanelHeight) {
                    continue;
                }
                int target = 0;
                const int gapAbove = piece.drawingTop - parts.at(index - 1).drawingBottom;
                const int gapBelow = parts.at(index + 1).drawingTop - piece.drawingBottom;
                if (gapAbove < gapBelow) {
                    target = index - 1;
                } else if (gapBelow < gapAbove) {
                    target = index + 1;
                } else if (parts.at(index - 1).drawingHeight < parts.at(index + 1).drawingHeight) {
                    target = index - 1;
                } else {
                    target = index + 1;
                }
                if (!foldFits(qMin(index, target), qMax(index, target))) {
                    // The aspect limit is a hard stop; the other side may still fit.
                    target = target == index - 1 ? index + 1 : index - 1;
                    if (!foldFits(qMin(index, target), qMax(index, target))) {
                        continue;
                    }
                }
                const int mergeTop = qMin(index, target);
                const int mergeBottom = qMax(index, target);
                BandedSlice page;
                for (int at = mergeTop; at <= mergeBottom; ++at) {
                    page.bands += parts.at(at).page.bands;
                }
                parts[mergeTop].page = page;
                parts[mergeTop].cut.top = qMin(parts.at(mergeTop).cut.top, parts.at(mergeBottom).cut.top);
                parts[mergeTop].cut.bottom = qMax(parts.at(mergeTop).cut.bottom, parts.at(mergeBottom).cut.bottom);
                parts[mergeTop].origin.top = parts.at(mergeTop).cut.top;
                parts[mergeTop].origin.bottom = parts.at(mergeTop).cut.bottom;
                parts[mergeTop].drawingTop = qMin(parts.at(mergeTop).drawingTop, parts.at(mergeBottom).drawingTop);
                parts[mergeTop].drawingBottom =
                        qMax(parts.at(mergeTop).drawingBottom, parts.at(mergeBottom).drawingBottom);
                parts[mergeTop].drawingHeight =
                        parts.at(mergeTop).drawingHeight + parts.at(mergeBottom).drawingHeight;
                parts[mergeTop].foldedDialogueRows += parts.at(mergeBottom).foldedDialogueRows;
                // The piece itself is a frame, and it stays whole on the page it
                // just joined: a later cut inside it would give it the page turn
                // the merge took away.
                parts[mergeTop].foldedDialogueRows.append(frameRows);
                parts[mergeTop].fromAspect = parts.at(mergeTop).fromAspect || parts.at(mergeBottom).fromAspect;
                parts[mergeTop].origin.folded = true;
                parts.removeAt(mergeBottom);
                mergedDialogue = true;
                break;
            }
        }
    }

    // No page is made of blank alone. A page whose rows are empty, paper or one
    // light neutral fill, besides the lines of its balloons, is not a picture: a
    // caption bar, a column of balloons, or a white page with two balloons. It
    // joins the nearest page that has a picture, which is allowed to grow past
    // the limit: a page of three screens reads better than a page that is only a
    // balloon. The judgement is the measurement (see `partHasPicture`), not the
    // colour shares, so a bright drawing keeps its page. A run with no picture at
    // all (a cover) is left as it is, and so are the first and last page of a
    // run: a chapter title and a chapter end are pages, not balloons.
    if (runHasPicture && parts.size() > 1) {
        bool mergedText = true;
        while (mergedText) {
            mergedText = false;
            for (int index = 0; index < parts.size(); ++index) {
                const PagePart &part = parts.at(index);
                if (partHasPicture(part)) {
                    continue;
                }
                if (index == 0 || index + 1 == parts.size()) {
                    // The first and last page of a run are the chapter's own: a
                    // title page, a caption, the blank the author left at the end.
                    // They stay when they carry text; a page of nothing at all at
                    // the edge still folds, so the book does not end on a blank.
                    // A piece the aspect rule cut off is not one of those: the page
                    // it came from was not at the edge, and cutting a column of
                    // balloons off it must not turn them into the book's last page.
                    if (!part.fromAspect && textRows(part.drawingTop, part.drawingBottom) > 0) {
                        continue;
                    }
                }
                // The nearest page that has a picture, on either side. The blank
                // between the two is what decides, so a balloon that sits just
                // under a drawing goes with that drawing and not with the one
                // below it.
                int target = -1;
                int bestBlank = 0;
                for (int side = -1; side <= 1; side += 2) {
                    for (int at = index + side; at >= 0 && at < parts.size(); at += side) {
                        if (!partHasPicture(parts.at(at))) {
                            continue;
                        }
                        const int blank = side < 0
                                ? part.drawingTop - parts.at(at).drawingBottom
                                : parts.at(at).drawingTop - part.drawingBottom;
                        if (target < 0 || blank < bestBlank) {
                            target = at;
                            bestBlank = blank;
                        }
                        break;
                    }
                }
                if (target < 0) {
                    continue;
                }
                // A page of balloons is content: it is not glued to its neighbour
                // once the merged page would be more than the tolerance tall. The
                // cut that left it on its own was made at a blank, and undoing it
                // here would give back the page several screens long the weight map
                // just split. A piece with no text at all is still folded at any
                // height: it shows nothing.
                const int mergeTop = qMin(index, target);
                const int mergeBottom = qMax(index, target);
                const int mergedHeight = parts.at(mergeBottom).cut.bottom - parts.at(mergeTop).cut.top;
                if (aspectLimit > 0 && textRows(part.drawingTop, part.drawingBottom) > 0 &&
                    mergedHeight > qRound(1.5 * qreal(aspectLimit))) {
                    continue;
                }
                PagePart merged = parts.at(mergeTop);
                for (int at = mergeTop + 1; at <= mergeBottom; ++at) {
                    const PagePart &other = parts.at(at);
                    merged.page.bands += other.page.bands;
                    merged.cut.top = qMin(merged.cut.top, other.cut.top);
                    merged.cut.bottom = qMax(merged.cut.bottom, other.cut.bottom);
                    merged.drawingTop = qMin(merged.drawingTop, other.drawingTop);
                    merged.drawingBottom = qMax(merged.drawingBottom, other.drawingBottom);
                    merged.drawingHeight += other.drawingHeight;
                    merged.foldedDialogueRows += other.foldedDialogueRows;
                    merged.fromAspect = merged.fromAspect || other.fromAspect;
                    merged.origin.folded = true;
                }
                merged.origin.top = merged.cut.top;
                merged.origin.bottom = merged.cut.bottom;
                // Every part between the two ends was read into `merged`, so every
                // one of them goes, not just the last.
                for (int at = mergeBottom; at > mergeTop; --at) {
                    parts.removeAt(at);
                }
                parts[mergeTop] = merged;
                mergedText = true;
                break;
            }
        }
    }

    // A page of nothing at the end of a run is not a page. When the page rule
    // starts on the last drawing row before a blank it may drop (the row above
    // already ended there), the margin of that blank is left as the first piece
    // of the window; if every row below it is a blank the reader drops as well,
    // the piece would only show the margin between two pages that are already
    // gone. It is left out, and the caller finds no content below and ends the
    // run there. A segment that starts at its own first row keeps its page: a
    // blank cover is still a page.
    if (compressGaps && !parts.isEmpty() && parts.first().cut.top > 0 && parts.first().drawingHeight == 0 &&
        textRows(parts.first().drawingTop, parts.first().drawingBottom) == 0) {
        bool tailDroppable = true;
        for (int at = parts.first().cut.bottom; at < total && tailDroppable; ++at) {
            bool dropped = false;
            for (const QPair<int, int> &run : std::as_const(compressRuns)) {
                if (run.first <= at && at < run.second) {
                    dropped = true;
                    break;
                }
            }
            tailDroppable = dropped;
        }
        if (tailDroppable) {
            parts.clear();
        }
    }

    for (const PagePart &part : std::as_const(parts)) {
        result.append(part.page);
        if (origins != nullptr) {
            origins->append(part.origin);
        }
    }
    if (compressed != nullptr) {
        *compressed = compressRuns;
    }
    return result;
}

} // namespace

int sliceHeightForWidth(int width, qreal aspect)
{
    return qMax(1, qRound(width * aspect));
}

QVector<Slice> slicePage(const QSize &pageSize, qreal aspect)
{
    QVector<Slice> slices;
    const int width = pageSize.width();
    const int height = pageSize.height();
    if (width <= 0 || height <= 0) {
        return slices;
    }

    const int target = sliceHeightForWidth(width, aspect);

    // A page that fits in one and a half slices is left alone: splitting the
    // cover of a webtoon reader in two helps nobody.
    if (height <= qRound(target * 1.5)) {
        slices.append({ 0, 0, height });
        return slices;
    }

    // Two slices is the common case right after the cover, and the KCC rule
    // wants them to share the strip that the page would otherwise lose.
    if (height <= target * 2) {
        slices.append({ 0, 0, target });
        slices.append({ 0, height - target, height });
        return slices;
    }

    const int parts = (height + target - 1) / target;
    const int diff = height / parts;
    for (int index = 0; index < parts; ++index) {
        int top = 0;
        int bottom = 0;
        if (index == 0) {
            top = 0;
            bottom = target;
        } else if (index == parts - 1) {
            top = height - target;
            bottom = height;
        } else {
            top = index * diff;
            bottom = top + target;
        }
        top = qBound(0, top, height - 1);
        bottom = qBound(top + 1, bottom, height);
        slices.append({ 0, top, bottom });
    }
    return slices;
}

QVector<Slice> slicePages(const QVector<QSize> &pageSizes, qreal aspect)
{
    QVector<Slice> slices;
    for (int page = 0; page < pageSizes.size(); ++page) {
        for (Slice slice : slicePage(pageSizes.at(page), aspect)) {
            slice.sourcePage = page;
            slices.append(slice);
        }
    }
    return slices;
}

bool pageWindowReady(const QVector<int> &seams, const QVector<bool> &contentMeasured,
                     int runStart, int runLast, int page)
{
    if (page < runStart || page > runLast) {
        return false;
    }
    const int pageCount = contentMeasured.size();
    if (!contentMeasured.value(page, false)) {
        return false;
    }
    // The page below: where this page ends. Inside the run its fold has to be
    // measured; at the end of the run the seam still has to be known, because a
    // run that ends only because nothing was measured yet is not a boundary.
    if (page < runLast) {
        if (!contentMeasured.value(page + 1, false) || seams.value(page, -1) < 0) {
            return false;
        }
    } else if (page + 1 < pageCount && seams.value(page, -1) < 0) {
        return false;
    }
    // The page above: where this page starts. At the top of a run the page above
    // was cut with the run that owns it, so its content is not part of this window.
    if (page > 0) {
        if (seams.value(page - 1, -1) < 0) {
            return false;
        }
        if (page > runStart && !contentMeasured.value(page - 1, false)) {
            return false;
        }
    }
    return true;
}

bool textStraddlesSeam(const QVector<TextRegion> &above, int aboveHeight, const QVector<TextRegion> &below,
                       int belowHeight, int margin)
{
    if (aboveHeight <= 0 || belowHeight <= 0) {
        return false;
    }
    const int edge = qMax(1, margin);
    bool endsOnText = false;
    for (const TextRegion &region : above) {
        if (region.bottom > region.top && region.bottom > aboveHeight - edge && region.top < aboveHeight) {
            endsOnText = true;
            break;
        }
    }
    if (!endsOnText) {
        return false;
    }
    for (const TextRegion &region : below) {
        if (region.bottom > region.top && region.top < edge) {
            return true;
        }
    }
    return false;
}

QVector<int> changedSeams(const QVector<int> &published, const QVector<int> &effective)
{
    QVector<int> changed;
    const int pairs = qMin(published.size(), effective.size());
    for (int pair = 0; pair < pairs; ++pair) {
        const int was = published.at(pair);
        const int now = effective.at(pair);
        if (was >= 0 && now >= 0 && was != now && (was == 1 || now == 1)) {
            changed.append(pair);
        }
    }
    return changed;
}

QVector<int> cutOrder(const QVector<int> &runStarts, const QVector<bool> &pending, int focusPage)
{
    QVector<int> order;
    order.reserve(runStarts.size());
    for (int index = 0; index < runStarts.size(); ++index) {
        if (index < pending.size() && !pending.at(index)) {
            continue;
        }
        order.append(runStarts.at(index));
    }

    // Nearest to the page on screen first; a tie goes to the run above, so the
    // order is the same on every open of the same book.
    std::stable_sort(order.begin(), order.end(), [focusPage](int left, int right) {
        const int leftDistance = qAbs(left - focusPage);
        const int rightDistance = qAbs(right - focusPage);
        if (leftDistance != rightDistance) {
            return leftDistance < rightDistance;
        }
        return left < right;
    });
    return order;
}

int firstSliceOfPage(const QVector<Slice> &slices, int sourcePage)
{
    for (int index = 0; index < slices.size(); ++index) {
        if (slices.at(index).sourcePage == sourcePage) {
            return index;
        }
    }
    return -1;
}

int sliceForRow(const QVector<BandedSlice> &slices, int sourcePage, int row)
{
    int fallback = -1;
    for (int index = 0; index < slices.size(); ++index) {
        for (const Slice &band : slices.at(index).bands) {
            if (band.sourcePage != sourcePage) {
                continue;
            }
            // The row may be above this band (a dropped top) or inside it; the
            // band that reaches below it is the next one the view can show.
            fallback = index;
            if (row < band.bottom) {
                return index;
            }
        }
    }
    // Every band of the page ends above the row: the last one is the nearest
    // surviving cut. Keeping the first is the jump to the page's top (W82).
    return fallback;
}

} // namespace Webtoon

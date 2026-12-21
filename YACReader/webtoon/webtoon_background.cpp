#include "webtoon_background.h"

#include <QHash>
#include <QtGlobal>

#include <algorithm>

namespace Webtoon {
namespace {

// Colours are compared in coarse buckets first: a scan spreads one band over a
// few neighbouring values, and every one of them is the same paper.
constexpr int kBucketShift = 3;

quint32 bucketOf(int red, int green, int blue)
{
    return (quint32(red >> kBucketShift) << 10) | (quint32(green >> kBucketShift) << 5) |
            quint32(blue >> kBucketShift);
}

int channelDistance(int red, int green, int blue, const BackgroundColor &color)
{
    return qMax(qAbs(red - color.red), qMax(qAbs(green - color.green), qAbs(blue - color.blue)));
}

struct Bucket {
    qint64 red = 0;
    qint64 green = 0;
    qint64 blue = 0;
    int bands = 0;
    QHash<int, int> bandsPerPage;
    QVector<QPair<int, int>> examples;
    int toleranceSpread = 0;

    int centerRed() const { return bands > 0 ? int(red / bands) : 0; }
    int centerGreen() const { return bands > 0 ? int(green / bands) : 0; }
    int centerBlue() const { return bands > 0 ? int(blue / bands) : 0; }
};

BackgroundCandidate candidateOf(const Bucket &bucket, int maxExamples)
{
    BackgroundCandidate candidate;
    candidate.color.red = bucket.centerRed();
    candidate.color.green = bucket.centerGreen();
    candidate.color.blue = bucket.centerBlue();
    candidate.color.tolerance = qBound(10, 12 + bucket.toleranceSpread, 48);
    candidate.bands = bucket.bands;
    candidate.pages = bucket.bandsPerPage.size();

    QVector<QPair<int, int>> examples = bucket.examples;
    std::sort(examples.begin(), examples.end(), [](const QPair<int, int> &first, const QPair<int, int> &second) {
        return first.first > second.first;
    });
    // One page can contribute several bands of the same colour; the reader only
    // needs the page once.
    for (const QPair<int, int> &example : std::as_const(examples)) {
        if (candidate.examples.size() >= maxExamples) {
            break;
        }
        if (!candidate.examples.contains(example.second)) {
            candidate.examples.append(example.second);
        }
    }
    return candidate;
}

} // namespace

int compressionFloor(int storedHeight)
{
    return qMax(kMinCompressRows, qRound(qMax(0, storedHeight) * kMinCompressShare));
}

bool bandIsKept(const EmptyBand &band, const QVector<BackgroundColor> &keep)
{
    for (const BackgroundColor &color : keep) {
        if (color.matches(band.red, band.green, band.blue)) {
            return true;
        }
    }
    return false;
}

namespace {

// A flat end of a drifting band must be at least this long to be a break
// between two drawings: a shorter run is just the first rows of the gradient,
// and cutting there only shaves a sliver off the drawing above it. It is long
// enough to catch the black break of page 12 (160 rows) and short enough to let
// a gradient that starts climbing straight away stay a drawing.
constexpr int kMinFlatEndRows = kMinCompressRows / 2;

// The number of coarse profile bytes that stay within `maxDrift` grey levels of
// each other, walking from one end of the profile. A band that drifts as a whole
// (a black break fading into the drawing below it) still has a flat end; this is
// how long it is.
int flatProfileRun(const QVector<quint8> &profile, bool fromStart, int maxDrift)
{
    const int size = int(profile.size());
    if (size == 0) {
        return 0;
    }

    int lowest = 255;
    int highest = 0;
    int count = 0;
    for (int step = 0; step < size; ++step) {
        const quint8 value = profile.at(fromStart ? step : size - 1 - step);
        const int nextLow = qMin(lowest, int(value));
        const int nextHigh = qMax(highest, int(value));
        if (count > 0 && nextHigh - nextLow > maxDrift) {
            break;
        }
        lowest = nextLow;
        highest = nextHigh;
        ++count;
    }
    return count;
}

// Whether one end of a drifting band is flat long enough to be a page edge. A
// band whose profile climbs from the first byte to the last has none: it is the
// ramp of a shadow, not a break between two pictures.
bool hasFlatEnd(const EmptyBand &band, int maxDrift)
{
    const int size = int(band.profile.size());
    if (size == 0) {
        return false;
    }
    const int head = flatProfileRun(band.profile, true, maxDrift);
    if (head > 0 && head < size && head * kQuietBandRows >= kMinFlatEndRows) {
        return true;
    }
    const int tail = flatProfileRun(band.profile, false, maxDrift);
    return tail > 0 && tail < size && tail * kQuietBandRows >= kMinFlatEndRows;
}

} // namespace

QVector<Gap> gapsOf(const QVector<EmptyBand> &bands, int storedHeight, const QVector<BackgroundColor> &keep,
                    int maxDrift)
{
    QVector<Gap> gaps;
    if (bands.isEmpty() || storedHeight <= 0) {
        return gaps;
    }

    const int floor = compressionFloor(storedHeight);
    gaps.reserve(bands.size());
    const auto appendGap = [&gaps, storedHeight, floor, &keep](int top, int bottom, const EmptyBand &band) {
        Gap gap;
        gap.top = qBound(0, top, storedHeight);
        gap.bottom = qBound(0, bottom, storedHeight);
        if (gap.bottom - gap.top < kMinBackgroundRows) {
            return;
        }
        // The colour of a flat end is approximated by the colour of the whole
        // band. The colour exception is a range, so the approximation is enough
        // to keep the rows of a colour the reader excluded.
        gap.kept = bandIsKept(band, keep);
        // A band with no edges is a cut point whatever its colour. Only a band
        // that is one colour as well may be dropped from the page: a soft gap is
        // paper texture or a gradient, and compressing it would throw away rows
        // of a drawing rather than rows of blank.
        gap.soft = band.uniform < kUniformBandShare;
        gap.compressible = !gap.soft && gap.height() >= floor && !gap.kept;
        if (!gaps.isEmpty() && gap.top <= gaps.last().bottom) {
            gaps.last().bottom = qMax(gaps.last().bottom, gap.bottom);
            gaps.last().compressible = gaps.last().compressible || gap.compressible;
            gaps.last().kept = gaps.last().kept || gap.kept;
            gaps.last().soft = gaps.last().soft && gap.soft;
            if (gaps.last().soft) {
                gaps.last().compressible = false;
            }
        } else {
            gaps.append(gap);
        }
    };

    for (const EmptyBand &band : bands) {
        // A band that drifts in brightness is a gradient, not a blank: it is not
        // a cut point as a whole. The measurement keeps it so this test can
        // change without reading the book again.
        if (band.drift <= maxDrift) {
            appendGap(band.top, band.bottom, band);
            continue;
        }
        // Unless it is still one neutral tone all the way: the white fog of a
        // scan and a soft black edge drift by far more than any tolerated paper,
        // yet there is nothing drawn in them. Only the larger of the two tones
        // counts, so a band split between black and white stays a picture. A band
        // that drifts through the whole of itself is a shadow on a drawing, not a
        // break between two drawings: it is a blank only when one end is flat
        // enough to hold a page edge, or when it is long enough that a page could
        // not skip it.
        if (band.neutral >= kEmptyNeutralShare &&
            (band.height() >= floor || hasFlatEnd(band, maxDrift))) {
            appendGap(band.top, band.bottom, band);
            continue;
        }
        // A flat head or tail of a drifting band is still a break between two
        // drawings: page 12 of one book has a black break that fades into the
        // gradient below it. Only a proper part of the band is taken, so a pure
        // gradient (which has no flat end) and a band whose whole profile is
        // flat stay drawings, as before.
        if (band.profile.isEmpty()) {
            continue;
        }
        const int profileSize = int(band.profile.size());
        // A flat end of a drifting band is one colour by construction, whatever
        // the band as a whole measures: it is blank rows, not texture.
        EmptyBand flat = band;
        flat.uniform = 100;
        const int headCount = flatProfileRun(band.profile, true, maxDrift);
        if (headCount > 0 && headCount < profileSize) {
            const int headBottom = qMin(band.bottom, band.top + headCount * kQuietBandRows);
            if (headBottom - band.top >= kMinFlatEndRows) {
                appendGap(band.top, headBottom, flat);
            }
        }
        const int tailCount = flatProfileRun(band.profile, false, maxDrift);
        if (tailCount > 0 && tailCount < profileSize) {
            // A profile byte covers a whole kQuietBandRows slice from `band.top`,
            // so the first byte of the flat tail is where the tail begins; the
            // last one may be shorter than a slice.
            const int tailTop = qMin(band.bottom, band.top + (profileSize - tailCount) * kQuietBandRows);
            if (band.bottom - tailTop >= kMinFlatEndRows) {
                appendGap(tailTop, band.bottom, flat);
            }
        }
    }
    return gaps;
}

QVector<Gap> longPageGapsOf(const QVector<EmptyBand> &bands, int storedHeight,
                            const QVector<BackgroundColor> &keep)
{
    QVector<Gap> gaps;
    if (bands.isEmpty() || storedHeight <= 0) {
        return gaps;
    }
    for (const EmptyBand &band : bands) {
        if (band.height() < kMinBackgroundRows || band.drift > kAuditDrift) {
            continue;
        }
        // Paper or ink, not a colour: a sky drifts as well, and a cut through it
        // would cut a drawing.
        const int highest = qMax(band.red, qMax(band.green, band.blue));
        const int lowest = qMin(band.red, qMin(band.green, band.blue));
        const bool paper = lowest >= 190 && highest - lowest <= 24;
        const bool ink = highest <= 70 && highest - lowest <= 24;
        if (band.neutral < kEmptyNeutralShare && !paper && !ink) {
            continue;
        }
        Gap gap;
        gap.top = qBound(0, band.top, storedHeight);
        gap.bottom = qBound(0, band.bottom, storedHeight);
        if (gap.bottom - gap.top < kMinBackgroundRows) {
            continue;
        }
        gap.kept = bandIsKept(band, keep);
        gap.soft = band.uniform < kUniformBandShare;
        // The audit may end a page in these rows; it never drops them, because a
        // band that drifts may be part of the drawing.
        gap.compressible = false;
        if (!gaps.isEmpty() && gap.top <= gaps.last().bottom) {
            gaps.last().bottom = qMax(gaps.last().bottom, gap.bottom);
            gaps.last().kept = gaps.last().kept || gap.kept;
            gaps.last().soft = gaps.last().soft && gap.soft;
        } else {
            gaps.append(gap);
        }
    }
    return gaps;
}

QVector<Gap> paperGapsOf(const QVector<quint8> &paper, const QVector<quint8> &fill,
                         const QVector<quint8> &dominant, const QVector<quint8> &neutral, int storedHeight,
                         int minRows)
{
    QVector<Gap> gaps;
    if (paper.isEmpty() || storedHeight <= 0 || minRows <= 0) {
        return gaps;
    }
    const int bands = int(paper.size());
    // A band is blank when it is the paper of the page, or when it is one neutral
    // colour of its own: a large balloon's fill, the off-white of an export, the
    // flat white inside a drawing, and the same on a page drawn on black. The
    // paper profile only knows the brightest tone of the whole page, so a gutter
    // made of a slightly greyer white measured 40 to 80 percent there and was
    // never a gutter; a dark page has no paper at all, so its gutters are found
    // here alone.
    const auto blank = [&paper, &fill, &dominant, &neutral](int band) {
        if (paper.at(band) >= kPaperShare) {
            return true;
        }
        if (dominant.value(band, 0) < kFillShare) {
            return false;
        }
        const int tone = fill.value(band, 0);
        if (tone >= kFillGrey) {
            return true;
        }
        // A dark band: the fill profile has its grey whenever the colour is one
        // neutral tone, but it stores 0 both for black and for "the dominant
        // colour is tinted", so the neutral share says which one this is.
        return tone <= kInkFillGrey && neutral.value(band, 0) >= kInkFillNeutral;
    };
    int band = 0;
    while (band < bands) {
        if (!blank(band)) {
            ++band;
            continue;
        }
        const int first = band;
        while (band < bands && blank(band)) {
            ++band;
        }
        const int top = qBound(0, first * kQuietBandRows, storedHeight);
        const int bottom = qBound(0, band * kQuietBandRows, storedHeight);
        if (bottom - top < minRows) {
            continue;
        }
        Gap gap;
        gap.top = top;
        gap.bottom = bottom;
        // A cut taken here ends a page and keeps every row: a balloon may be
        // sitting in the gutter, and its rows are not blank.
        gap.compressible = false;
        if (!gaps.isEmpty() && gap.top <= gaps.last().bottom) {
            gaps.last().bottom = qMax(gaps.last().bottom, gap.bottom);
        } else {
            gaps.append(gap);
        }
    }
    return gaps;
}

QVector<BackgroundCandidate> collectBackgroundCandidates(const QVector<QVector<EmptyBand>> &pages, int maxDrift,
                                                         int maxExamples)
{
    QHash<quint32, Bucket> buckets;
    for (int page = 0; page < pages.size(); ++page) {
        for (const EmptyBand &band : pages.at(page)) {
            // A soft band is texture or a gradient, not the colour of the paper:
            // offering it would ask the reader to keep a colour the book does not
            // use as background.
            if (band.height() < kMinBackgroundRows || band.drift > maxDrift ||
                band.uniform < kUniformBandShare) {
                continue;
            }
            Bucket &bucket = buckets[bucketOf(band.red, band.green, band.blue)];
            bucket.red += band.red;
            bucket.green += band.green;
            bucket.blue += band.blue;
            ++bucket.bands;
            const auto known = bucket.bandsPerPage.constFind(page);
            const int count = known == bucket.bandsPerPage.constEnd() ? 0 : known.value();
            bucket.bandsPerPage.insert(page, count + 1);
            bucket.examples.append({ count + 1, page + 1 });
        }
    }

    QVector<BackgroundCandidate> candidates;
    candidates.reserve(buckets.size());
    for (const Bucket &bucket : std::as_const(buckets)) {
        candidates.append(candidateOf(bucket, maxExamples));
    }
    std::sort(candidates.begin(), candidates.end(), [](const BackgroundCandidate &first, const BackgroundCandidate &second) {
        return first.score() > second.score();
    });

    // A scan spreads one paper over a few buckets: fold the near ones into the
    // strongest, so the reader is not asked to choose between two whites.
    QVector<BackgroundCandidate> merged;
    QVector<bool> used(candidates.size(), false);
    for (int index = 0; index < candidates.size(); ++index) {
        if (used.at(index)) {
            continue;
        }
        used[index] = true;
        BackgroundCandidate combined = candidates.at(index);
        qint64 red = qint64(combined.color.red) * combined.bands;
        qint64 green = qint64(combined.color.green) * combined.bands;
        qint64 blue = qint64(combined.color.blue) * combined.bands;
        int bands = combined.bands;
        int pages = combined.pages;
        int spread = 0;
        for (int other = index + 1; other < candidates.size(); ++other) {
            if (used.at(other)) {
                continue;
            }
            const BackgroundCandidate &candidate = candidates.at(other);
            if (channelDistance(candidate.color.red, candidate.color.green, candidate.color.blue,
                                combined.color) > combined.color.tolerance) {
                continue;
            }
            used[other] = true;
            red += qint64(candidate.color.red) * candidate.bands;
            green += qint64(candidate.color.green) * candidate.bands;
            blue += qint64(candidate.color.blue) * candidate.bands;
            bands += candidate.bands;
            pages = qMax(pages, candidate.pages);
            spread = qMax(spread, qMax(qAbs(candidate.color.red - combined.color.red), qMax(qAbs(candidate.color.green - combined.color.green), qAbs(candidate.color.blue - combined.color.blue))));
            for (const int example : candidate.examples) {
                if (!combined.examples.contains(example)) {
                    combined.examples.append(example);
                }
            }
        }
        if (bands > 0) {
            combined.color.red = int(red / bands);
            combined.color.green = int(green / bands);
            combined.color.blue = int(blue / bands);
            combined.color.tolerance = qBound(10, 12 + spread, 48);
        }
        combined.bands = bands;
        combined.pages = pages;
        if (combined.examples.size() > maxExamples) {
            combined.examples.resize(maxExamples);
        }
        merged.append(combined);
    }
    std::sort(merged.begin(), merged.end(), [](const BackgroundCandidate &first, const BackgroundCandidate &second) {
        return first.score() > second.score();
    });
    return merged;
}

} // namespace Webtoon

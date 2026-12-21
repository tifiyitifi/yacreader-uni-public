#include "webtoon_gate.h"

#include <cstdarg>

namespace Webtoon {

const char *gateRuleName(CutRule rule)
{
    switch (rule) {
    case CutRule::Start:
        return "start";
    case CutRule::Gap:
        return "gap";
    case CutRule::Height:
        return "height";
    case CutRule::Seam:
        return "seam";
    case CutRule::Manual:
        return "manual";
    case CutRule::Dialogue:
        return "dialogue";
    case CutRule::Balloon:
        return "balloon";
    case CutRule::Aspect:
        return "aspect";
    case CutRule::HardBlank:
        return "hard-blank";
    case CutRule::Grid:
        return "grid";
    case CutRule::GapAudit:
        return "gap-audit";
    case CutRule::Gutter:
        return "gutter";
    case CutRule::Step:
        return "step";
    }
    return "?";
}

const char *gateRejectName(CutReject reason)
{
    switch (reason) {
    case CutReject::Fold:
        return "fold";
    case CutReject::Dialogue:
        return "dialogue";
    case CutReject::Thin:
        return "thin";
    case CutReject::Text:
        return "text";
    case CutReject::Artwork:
        return "artwork";
    case CutReject::NoGap:
        return "no-gap";
    }
    return "?";
}

static void dumpf(std::FILE *out, const char *format, ...)
{
    if (out == nullptr) {
        return;
    }
    va_list args;
    va_start(args, format);
    std::vfprintf(out, format, args);
    va_end(args);
}

static int stripDistance(int row, const QVector<TextRegion> &regions)
{
    int best = -1;
    for (const TextRegion &region : regions) {
        int distance = 0;
        if (row < region.top) {
            distance = region.top - row;
        } else if (row >= region.bottom) {
            distance = row - (region.bottom - 1);
        }
        if (best < 0 || distance < best) {
            best = distance;
        }
    }
    return best;
}

GateCounts measureGate(const State &state, const GateOptions &options, std::FILE *dump)
{
    const int pageCount = int(state.sizes.size());
    const SliceSettings &settings = options.settings;
    const int drift = options.drift;
    // The A/B switch for S3c: the same measurement, cut with the row ink or with
    // the band profile it replaced.
    const bool probeNoInk = options.noInk;

    QVector<QVector<Gap>> gaps(pageCount);
    QVector<QVector<Gap>> auditGaps(pageCount);
    for (int page = 0; page < pageCount; ++page) {
        const int height = state.sizes.at(page).height();
        if (height > 0) {
            gaps[page] = gapsOf(state.bands.value(page), height, state.background, drift);
            auditGaps[page] = longPageGapsOf(state.bands.value(page), height, state.background);
        }
    }
    QVector<int> seams;
    seams.reserve(state.joins.size());
    for (const qint8 join : std::as_const(state.joins)) {
        seams.append(join);
    }
    for (int pair = 0; pair < seams.size() && pair < state.seamOverrides.size(); ++pair) {
        if (state.seamOverrides.at(pair) >= 0) {
            seams[pair] = state.seamOverrides.at(pair);
        }
    }
    // `PROBE_JOIN=<pair>`: cut this seam as if the pages continued, to test a join
    // rule before it exists. Pairs are 0-based. `PROBE_TEXT_JOIN=1` applies the
    // rule the reader uses: a seam that cut a line of letters in two joins.
    if (options.joinPair >= 0 && options.joinPair < seams.size()) {
        seams[options.joinPair] = 1;
    }
    if (options.textJoin) {
        for (int pair = 0; pair + 1 < state.sizes.size() && pair < seams.size(); ++pair) {
            if (seams.at(pair) != 1 &&
                textStraddlesSeam(state.balloons.value(pair), state.sizes.at(pair).height(),
                                  state.balloons.value(pair + 1), state.sizes.at(pair + 1).height(),
                                  kSeamTextRows)) {
                dumpf(dump, "# text join at seam %d->%d\n", pair + 1, pair + 2);
                seams[pair] = 1;
            }
        }
    }
    const auto joined = [&](int page) {
        if (page < 0 || page + 1 >= pageCount) {
            return false;
        }
        if (state.cutAnchors.contains(page + 1) || seams.value(page, -1) != 1) {
            return false;
        }
        const QSize first = state.sizes.at(page);
        const QSize next = state.sizes.at(page + 1);
        if (!first.isValid() || !next.isValid()) {
            return false;
        }
        const qreal allowed = qMax(0.0, settings.widthTolerance);
        return qAbs(first.width() - next.width()) <= qRound(qMax(first.width(), next.width()) * allowed);
    };
    const auto rowOfPage = [&](int runStart, int page) {
        int row = 0;
        for (int at = runStart; at < page; ++at) {
            row += state.sizes.at(at).height();
        }
        return row;
    };
    const auto pageAtRow = [&](int runStart, int runEnd, int at) {
        int page = runStart;
        int top = 0;
        for (; page <= runEnd; ++page) {
            const int height = state.sizes.at(page).height();
            if (height > 0 && top + height > at) {
                return page;
            }
            top += height;
        }
        return runEnd;
    };
    // The reader stops when the rows left in the window are entirely inside a
    // measured blank (render.cpp, `hasContentBelow`): there is nothing left to
    // show, so the run does not spend a page on it. The gate must ask the same
    // question or it counts fewer pages than the reader.
    const auto hasContentBelow = [&](int runStart, int fromPage, int toPage, int at) {
        int top = rowOfPage(runStart, fromPage);
        for (int page = fromPage; page <= toPage; ++page) {
            const int height = state.sizes.at(page).height();
            const int from = qMax(at, top);
            const int to = top + height;
            if (to > from) {
                int outside = to - from;
                for (const Gap &gap : gaps.value(page)) {
                    outside -= qMax(0, qMin(to, top + gap.bottom) - qMax(from, top + gap.top));
                }
                if (outside > 0) {
                    return true;
                }
            }
            top = to;
        }
        return false;
    };

    GateCounts counts;
    for (int runStart = 0; runStart < pageCount;) {
        int runEnd = runStart;
        if (state.sizes.at(runStart).isValid()) {
            while (joined(runEnd)) {
                ++runEnd;
            }
        }
        const int runRows = rowOfPage(runStart, runEnd + 1) - rowOfPage(runStart, runStart);
        if (runRows <= 0) {
            runStart = runEnd + 1;
            continue;
        }
        ++counts.runs;
        // The same two numbers the slicer derives from the settings (see
        // `sliceRun`: `minPanelHeight` and `aspectLimit`), plus the page height
        // limit it actually enforces (slicer.cpp:3426). The gate must not invent
        // a different page height than the reader's own.
        const int width = state.sizes.at(runStart).width();
        const int minPanelHeight = qMax(1, qRound(qBound(0.0, settings.minPanelAspect, 2.0) * width));
        const int aspectLimit = settings.maxPageAspect > 0.0
                ? qMax(1, qRound(qBound(0.0, settings.maxPageAspect, 10.0) * qreal(width)))
                : 0;
        const qreal pageLimit = aspectLimit > 0
                ? qreal(aspectLimit) * (1.0 + qBound(0.0, settings.dialogueOvershoot, 0.5))
                : 0.0;
        const bool dumpRun = options.dumpPage >= runStart && options.dumpPage <= runEnd;
        const int stripBands = (runRows + kQuietBandRows - 1) / kQuietBandRows;
        QVector<quint8> stripQuiet(stripBands, 0);
        QVector<quint8> stripFree(runRows, 0);
        QVector<quint8> stripPaper(stripBands, 0);
        QVector<quint8> stripFill(stripBands, 0);
        QVector<quint8> stripDominant(stripBands, 0);
        QVector<quint8> stripNeutral(stripBands, 0);
        QVector<quint8> stripStructure(stripBands * kStructureBins, 0);
        QVector<Gap> stripGaps;
        QVector<TextRegion> texts;
        QVector<TextRegion> frames;
        for (int page = runStart; page <= runEnd; ++page) {
            const int offset = rowOfPage(runStart, page);
            const int height = state.sizes.at(page).height();
            const int width = state.sizes.at(page).width();
            const auto mergeBand = [&](const QVector<quint8> &profile, QVector<quint8> *target) {
                for (int band = 0; band < profile.size(); ++band) {
                    const int top = qMin(height, band * kQuietBandRows);
                    const int bottom = qMin(height, top + kQuietBandRows);
                    for (int row = top; row < bottom; ++row) {
                        quint8 &cell = (*target)[(offset + row) / kQuietBandRows];
                        cell = qMax(cell, profile.at(band));
                    }
                }
            };
            mergeBand(state.quiet.value(page), &stripQuiet);
            mergeBand(state.paper.value(page), &stripPaper);
            mergeBand(state.fill.value(page), &stripFill);
            mergeBand(state.dominant.value(page), &stripDominant);
            mergeBand(state.neutral.value(page), &stripNeutral);
            // The row ink of the run, as the gate sees it: 1 where the row
            // carries no stroke. A page measured without an ink profile falls
            // back to its quiet band, the rule the slicer uses.
            const QVector<quint8> &pageQuietProfile = state.quiet.value(page);
            const QVector<quint8> &pageInkProfile = state.ink.value(page);
            const qreal pageInkScale = state.inkScale.value(page, 0.0);
            const bool pageHasInk = !pageInkProfile.isEmpty() && pageInkScale > 0.0;
            for (int row = 0; row < height; ++row) {
                bool free = pageQuietProfile.value(row / kQuietBandRows, 255) <= 15;
                if (pageHasInk) {
                    const int analysisRow = qBound(0, int(qreal(row) / pageInkScale), int(pageInkProfile.size()) - 1);
                    free = pageInkProfile.at(analysisRow) < 2;
                }
                stripFree[offset + row] = free ? 1 : 0;
            }
            const QVector<quint8> &pageStructure = state.structure.value(page);
            const int pageBands = (height + kQuietBandRows - 1) / kQuietBandRows;
            for (int band = 0; band < pageBands; ++band) {
                const int strip = (offset + band * kQuietBandRows) / kQuietBandRows;
                if (strip >= stripBands) {
                    break;
                }
                for (int bin = 0; bin < kStructureBins; ++bin) {
                    quint8 &cell = stripStructure[strip * kStructureBins + bin];
                    cell = quint8(qMax(int(cell), int(pageStructure.value(band * kStructureBins + bin, 0))));
                }
            }
            for (const Gap &gap : gaps.value(page)) {
                Gap moved = gap;
                moved.top += offset;
                moved.bottom += offset;
                stripGaps.append(moved);
            }
            const int guard = qMax(2, qRound(width * 0.005));
            for (const TextRegion &region : state.balloons.value(page)) {
                TextRegion moved;
                moved.top = offset + qMax(0, qBound(0, region.top, height) - guard);
                moved.bottom = offset + qMin(height, qBound(0, region.bottom, height) + guard);
                if (moved.bottom > moved.top) {
                    if (!texts.isEmpty() && moved.top <= texts.last().bottom) {
                        texts.last().bottom = qMax(texts.last().bottom, moved.bottom);
                    } else {
                        texts.append(moved);
                    }
                }
                // The frame the letters sit on, when the detector closed it: the
                // slicer prices those rows as the inside of a balloon, which is a
                // page edge with evidence of its own (see `boundaryEvidence`).
                if (region.hasFrame()) {
                    TextRegion frame;
                    frame.top = offset + qMax(0, qBound(0, region.frameTop, height));
                    frame.bottom = offset + qMin(height, qBound(0, region.frameBottom, height));
                    if (frame.bottom > frame.top) {
                        frames.append(frame);
                    }
                }
            }
        }
        std::sort(stripGaps.begin(), stripGaps.end(), [](const Gap &a, const Gap &b) { return a.top < b.top; });

        if (dumpRun) {
            const int height = state.sizes.at(options.dumpPage).height();
            dumpf(dump, "# dump: file page %d, run %d..%d, %dx%d, minPanelHeight %d, aspectLimit %d, "
                        "pageLimit %.1f (dialogueOvershoot %.2f)\n",
                  options.dumpPage + 1, runStart + 1, runEnd + 1, width, height, minPanelHeight, aspectLimit,
                  pageLimit, settings.dialogueOvershoot);
            dumpf(dump, "# gaps of the page:\n");
            for (const Gap &gap : gaps.value(options.dumpPage)) {
                dumpf(dump, "#   rows %d..%d h %d compressible %d kept %d soft %d\n", gap.top, gap.bottom,
                      gap.height(), gap.compressible ? 1 : 0, gap.kept ? 1 : 0, gap.soft ? 1 : 0);
            }
            dumpf(dump, "# bands of the page (one line per %d stored rows):\n", kQuietBandRows);
            const int bands = (height + kQuietBandRows - 1) / kQuietBandRows;
            for (int band = 0; band < bands; ++band) {
                const int top = band * kQuietBandRows;
                const int bottom = qMin(height, top + kQuietBandRows);
                const EmptyBand *empty = nullptr;
                for (const EmptyBand &candidate : state.bands.value(options.dumpPage)) {
                    if (candidate.top < bottom && candidate.bottom > top) {
                        empty = &candidate;
                        break;
                    }
                }
                bool text = false;
                for (const TextRegion &region : state.balloons.value(options.dumpPage)) {
                    if (region.top < bottom + 2 && region.bottom > top - 2) {
                        text = true;
                        break;
                    }
                }
                const QVector<quint8> &quiet = state.quiet.value(options.dumpPage);
                const QVector<quint8> &paper = state.paper.value(options.dumpPage);
                const QVector<quint8> &fill = state.fill.value(options.dumpPage);
                const QVector<quint8> &dominant = state.dominant.value(options.dumpPage);
                const QVector<quint8> &dominantPair = state.dominantPair.value(options.dumpPage);
                const QVector<quint8> &neutral = state.neutral.value(options.dumpPage);
                bool inGap = false;
                for (const Gap &gap : gaps.value(options.dumpPage)) {
                    if (gap.top < bottom && gap.bottom > top) {
                        inGap = true;
                        break;
                    }
                }
                dumpf(dump, "#   band %4d rows %5d..%-5d quiet %3d paper %3d fill %3d dom %3d pair %3d neutral %3d "
                            "text %d gap %d",
                      band, top, bottom, int(quiet.value(band, 0)), int(paper.value(band, 0)),
                      int(fill.value(band, 0)), int(dominant.value(band, 0)), int(dominantPair.value(band, 0)),
                      int(neutral.value(band, 0)), text ? 1 : 0, inGap ? 1 : 0);
                if (empty) {
                    dumpf(dump, "  empty rows %d..%d drift %d neutral %d uniform %d rgb %d/%d/%d", empty->top,
                          empty->bottom, empty->drift, int(empty->neutral), int(empty->uniform),
                          int(empty->red), int(empty->green), int(empty->blue));
                }
                dumpf(dump, "\n");
            }
            dumpf(dump, "# balloons:");
            for (const TextRegion &region : state.balloons.value(options.dumpPage)) {
                dumpf(dump, " %d..%d f%d..%d", region.top, region.bottom, region.frameTop, region.frameBottom);
            }
            dumpf(dump, "\n");
        }

        const auto bandDistance = [&stripStructure, stripBands](int firstBand, int secondBand) {
            if (firstBand < 0 || secondBand < 0 || firstBand >= stripBands || secondBand >= stripBands) {
                return -1;
            }
            int sum = 0;
            for (int bin = 0; bin < kStructureBins; ++bin) {
                sum += qAbs(int(stripStructure.at(firstBand * kStructureBins + bin)) -
                            int(stripStructure.at(secondBand * kStructureBins + bin)));
            }
            return sum;
        };
        const auto bandTexture = [&stripStructure, stripBands](int band) {
            if (band < 0 || band >= stripBands) {
                return 0;
            }
            int sum = 0;
            for (int bin = 0; bin < kStructureBins; ++bin) {
                sum += int(stripStructure.at(band * kStructureBins + bin));
            }
            return sum;
        };
        // Same / Different / Unknown, the slicer's own rule. `kStructureSame`
        // and `kStructureTexture` live in the slicer's anonymous namespace; the
        // gate repeats their values (512 and 64) so it can ask the same question.
        constexpr int kSame = 512;
        constexpr int kTexture = 64;
        const auto sameBetween = [&](int above, int below) {
            if (bandTexture(above) < kTexture || bandTexture(below) < kTexture) {
                return false; // Unknown: not provably one drawing, but no evidence either
            }
            int distances[3];
            for (int shift = 0; shift < 3; ++shift) {
                const int distance = bandDistance(above - shift, below + shift);
                if (distance < 0) {
                    return false;
                }
                distances[shift] = distance;
            }
            std::sort(distances, distances + 3);
            return distances[1] < kSame;
        };
        const auto sameDrawing = [&](int row) {
            return sameBetween(row / kQuietBandRows - 1, row / kQuietBandRows);
        };
        if (dumpRun) {
            // The slicer's own `insideDrawing`: the rows above and below a measured
            // blank carry the same edge signature, so it may be the white inside one
            // drawing rather than the gap between two. The gate does not see that
            // flag (the slicer marks its own copy), so it is asked here from the
            // strip's structure profile.
            const int offset = rowOfPage(runStart, options.dumpPage);
            for (const Gap &gap : gaps.value(options.dumpPage)) {
                const int above = (offset + gap.top - 1) / kQuietBandRows;
                const int below = (offset + gap.bottom) / kQuietBandRows;
                dumpf(dump, "# gap %d..%d h %d soft %d insideDrawing %d texture %d/%d distance %d\n", gap.top,
                      gap.bottom, gap.height(), gap.soft ? 1 : 0, sameBetween(above, below) ? 1 : 0,
                      bandTexture(above), bandTexture(below), bandDistance(above, below));
            }
        }
        const auto inGap = [&stripGaps](int row) {
            for (const Gap &gap : stripGaps) {
                if (gap.top <= row && gap.bottom > row) {
                    return true;
                }
            }
            return false;
        };

        // The reader's own loop: one window of three pages per virtual page.
        QVector<QPair<SliceOrigin, BandedSlice>> pages;
        QVector<QVector<QPair<int, int>>> pagesCompressed;
        int row = 0;
        int cutPage = pageAtRow(runStart, runEnd, row);
        int guardCount = 0;
        while (cutPage <= runEnd && guardCount++ < 20000) {
            if (!state.contentMeasured.value(cutPage, false)) {
                break;
            }
            if (row > 0 && !hasContentBelow(runStart, cutPage, qMin(runEnd, cutPage + 1), row)) {
                break;
            }
            const bool hasContext = cutPage > runStart && state.contentMeasured.value(cutPage - 1, false);
            const int first = hasContext ? cutPage - 1 : cutPage;
            const int last = qMin(runEnd, cutPage + 1);
            QVector<PageArtwork> artwork(qMax(0, last + 1));
            for (int page = first; page <= last; ++page) {
                artwork[page].balloons = state.balloons.value(page);
                artwork[page].structure = state.structure.value(page);
                artwork[page].paper = state.paper.value(page);
                artwork[page].fill = state.fill.value(page);
                artwork[page].dominant = state.dominant.value(page);
                artwork[page].neutral = state.neutral.value(page);
                artwork[page].inkBins = state.inkBins.value(page);
            }
            QVector<SliceOrigin> origins;
            QVector<RejectedCut> rejections;
            QVector<QPair<int, int>> compressed;
            const int base = rowOfPage(runStart, first);
            const int startRow = qMax(0, row - base);
            const QVector<BandedSlice> slices =
                    sliceRun(state.sizes, gaps, state.quiet, state.dominant, state.dominantPair, state.neutral, seams,
                             state.forcedSplits, first, last, startRow, settings, &origins, &rejections, artwork,
                             auditGaps, &compressed, probeNoInk ? QVector<QVector<quint8>>() : state.ink,
                             probeNoInk ? QVector<qreal>() : state.inkScale);
            if (slices.isEmpty()) {
                break;
            }
            SliceOrigin origin = origins.isEmpty() ? SliceOrigin() : origins.first();
            origin.top += base;
            origin.bottom += base;
            for (QPair<int, int> &run : compressed) {
                run.first += base;
                run.second += base;
            }
            if (dumpRun && options.dumpPage >= first && options.dumpPage <= last) {
                for (const RejectedCut &rejected : rejections) {
                    dumpf(dump, "# reject rule %s row %d wanted %d (window %d..%d, start %d)\n",
                          gateRejectName(rejected.reason), rejected.row + base, rejected.wanted + base, first + 1,
                          last + 1, startRow);
                }
            }
            pages.append({ origin, slices.first() });
            pagesCompressed.append(compressed);
            const BandedSlice &page = slices.first();
            int bottom = 0;
            for (const Slice &band : page.bands) {
                bottom = qMax(bottom, rowOfPage(runStart, band.sourcePage) + band.bottom);
            }
            if (bottom <= row) {
                break;
            }
            row = bottom;
            cutPage = pageAtRow(runStart, runEnd, row);
        }

        QVector<GatePage> gatePages;
        for (int index = 0; index < pages.size(); ++index) {
            const SliceOrigin &origin = pages.at(index).first;
            const BandedSlice &page = pages.at(index).second;
            ++counts.pages;
            int height = 0;
            for (const Slice &band : page.bands) {
                height += band.height();
            }
            counts.visibleRows += height;
            if (settings.maxPageAspect > 0 && height > qRound(width * settings.maxPageAspect)) {
                ++counts.m3;
            }
            if (index > 0 && height < 48) {
                ++counts.strip;
            }
            GatePage gatePage;
            gatePage.origin = origin;
            gatePage.top = origin.top;
            gatePage.bottom = origin.bottom;
            gatePage.height = height;
            for (const Slice &slice : page.bands) {
                const int offset = rowOfPage(runStart, slice.sourcePage);
                gatePage.shown.append({ offset + slice.top, offset + slice.bottom });
                gatePage.bands.append({ slice.sourcePage, slice.top, slice.bottom });
            }
            gatePage.compressed = pagesCompressed.value(index);
            gatePages.append(gatePage);
            if (dumpRun) {
                bool touches = false;
                for (const QPair<int, int> &range : gatePage.shown) {
                    if (pageAtRow(runStart, runEnd, range.first) == options.dumpPage ||
                        pageAtRow(runStart, runEnd, qMax(range.first, range.second - 1)) == options.dumpPage) {
                        touches = true;
                        break;
                    }
                }
                if (touches || (gatePage.top >= rowOfPage(runStart, options.dumpPage) && gatePage.top < rowOfPage(runStart, options.dumpPage) + state.sizes.at(options.dumpPage).height())) {
                    dumpf(dump, "# page %d: rule %s cut %d..%d h %d (limit %.1f)", index, gateRuleName(origin.rule),
                          gatePage.top, gatePage.bottom, height, pageLimit);
                    dumpf(dump, " shown:");
                    for (const QPair<int, int> &range : gatePage.shown) {
                        dumpf(dump, " %d..%d", range.first, range.second);
                    }
                    dumpf(dump, " compressed:");
                    for (const QPair<int, int> &range : pagesCompressed.value(index)) {
                        dumpf(dump, " %d..%d", range.first, range.second);
                    }
                    dumpf(dump, " fold %d\n", origin.folded ? 1 : 0);
                }
            }
            if (index == 0) {
                continue;
            }
            ++counts.boundaries;
            // The blade falls at the bottom of the page above. `origin.top` of
            // this page may be a few rows later (the blank between two balloons
            // is skipped between the pages), so the bottom is the row to judge.
            const int previousBottom = pages.at(index - 1).first.bottom;
            const int boundary = previousBottom > 0 ? previousBottom : origin.top;
            // The page above is `[top, bottom)`: the last row it shows is the one
            // before the blade, and the blade itself is the first row of the page
            // below (or the drawing it starts at, when the blank was compressed).
            // The evidence therefore belongs to the row above the blade.
            const int lastRow = qMax(0, boundary - 1);
            const int band = lastRow / kQuietBandRows;
            const int bandQuiet = stripQuiet.value(band, 255);
            // A compressed blank is dropped, so the blade sits on one of the two
            // edges of the measured gap: the last row above it or the first row
            // below it. Either is the blank's own evidence.
            const bool measuredBlank = inGap(lastRow) || inGap(boundary);
            // The paper gutter: a one-tone band of the page (paper, a light
            // neutral fill, or a dark neutral one) with an outline or a balloon
            // sitting in it. The rows are blank, so a page may end there even
            // though the line on them carries ink. This is the slicer's
            // `bandIsOneTone`.
            const bool paperRow = stripPaper.value(band, 0) >= kPaperShare;
            const bool lightFillRow =
                    stripFill.value(band, 0) >= kFillGrey && stripDominant.value(band, 0) >= kFillShare;
            const bool darkFillRow = stripFill.value(band, 0) <= kInkFillGrey &&
                    stripDominant.value(band, 0) >= kFillShare && stripNeutral.value(band, 0) >= kInkFillNeutral;
            const bool oneToneRow = paperRow || lightFillRow || darkFillRow;
            GateSample sample;
            sample.page = page.bands.isEmpty() ? 0 : page.bands.first().sourcePage + 1;
            sample.row = boundary;
            sample.rule = origin.rule;
            sample.quiet = bandQuiet;
            sample.distance = stripDistance(boundary, texts);
            // The rows the rules accept without the quiet test: a measured blank,
            // and the white a balloon owns (its words are guarded, so the row
            // carries no ink of its own whatever the band around it reads).
            const int textPadding = qMax(32, width / 10);
            const bool balloonWhite = sample.distance >= 0 && sample.distance <= textPadding;
            bool inFrame = false;
            bool onFrameEdge = false;
            for (const TextRegion &frame : std::as_const(frames)) {
                if (frame.top <= lastRow && frame.bottom > lastRow) {
                    inFrame = true;
                }
                if (frame.top == lastRow || frame.bottom == lastRow) {
                    onFrameEdge = true;
                }
            }
            const bool evidence = measuredBlank || balloonWhite || inFrame || onFrameEdge || oneToneRow;
            Q_UNUSED(evidence);
            // The blade row itself, from the row ink the slicer reads. M1a is the
            // row the evidence belongs to carrying ink: that is the leak. M1b is a
            // free blade with ink inside the pad the slicer keeps around it: still a
            // shave, one analysis row out. M12 names the separators (a frame, a
            // gutter, a step, a seam) that admitted a row with ink.
            const int boundaryPage = pageAtRow(runStart, runEnd, lastRow);
            const int pad = qMax(1, int(std::ceil(state.inkScale.value(boundaryPage, 1.0))));
            const auto rowFree = [&](int row) { return stripFree.value(qBound(0, row, runRows - 1), 1) != 0; };
            const bool bladeFree = probeNoInk ? bandQuiet <= 15 : rowFree(lastRow);
            bool padInk = false;
            for (int at = qMax(0, lastRow - pad); at <= qMin(runRows - 1, lastRow + pad); ++at) {
                if (!rowFree(at)) {
                    padInk = true;
                    break;
                }
            }
            const auto inkRowOf = [&](int row) {
                const int at = qBound(0, row, runRows - 1);
                const int atPage = pageAtRow(runStart, runEnd, at);
                const qreal scale = state.inkScale.value(atPage, 0.0);
                if (scale <= 0.0) {
                    return -1;
                }
                return int(qreal(at - rowOfPage(runStart, atPage)) / scale);
            };
            bool frameEdge = inFrame || onFrameEdge;
            for (const TextRegion &frame : std::as_const(frames)) {
                if (frame.top == boundary || frame.bottom == boundary) {
                    frameEdge = true;
                    break;
                }
            }
            // The one case where the blade can split a stroke: the row above it and
            // the row below it are the same analysis row, and that row carries ink.
            // Two different analysis rows mean the stroke ends at the row above.
            const bool straddle = !bladeFree && inkRowOf(lastRow) == inkRowOf(boundary);
            if (straddle && !frameEdge) {
                ++counts.m1a;
                if (counts.m1a <= 5) {
                    const int atPage = pageAtRow(runStart, runEnd, boundary);
                    const int local = boundary - rowOfPage(runStart, atPage);
                    dumpf(dump, "# m1a page %d boundary %d rule %s inkrow %d filepage %d local %d\n",
                          sample.page, boundary, gateRuleName(sample.rule), inkRowOf(lastRow), atPage + 1, local);
                }
                if (counts.m1Samples.size() < 40) {
                    counts.m1Samples.append(sample);
                }
            } else if (straddle || (!bladeFree && frameEdge)) {
                // A blade on a balloon's outline is a page turn at the edge of a
                // drawn frame: the line stays whole on one side. Counted apart.
                ++counts.m12;
                if (counts.m12Samples.size() < 40) {
                    counts.m12Samples.append(sample);
                }
            } else if (padInk) {
                ++counts.m1b;
            }
            if (sample.distance >= 0 && sample.distance <= 2) {
                ++counts.m5;
                if (counts.m5Samples.size() < 40) {
                    counts.m5Samples.append(sample);
                }
            }
            if (!evidence && sample.distance >= 0 && sample.distance <= textPadding) {
                ++counts.m5b;
            }
            if (sameDrawing(lastRow) && !evidence) {
                ++counts.m9;
                if (counts.m9Samples.size() < 40) {
                    counts.m9Samples.append(sample);
                }
            }
            // Rows of a blank still shown in its middle: the compression failed.
            const QVector<QPair<int, int>> &shown = gatePage.shown;
            if (settings.gapMode == GapMode::Compress) {
                const auto shownInside = [&shown](int top, int bottom) {
                    int rows = 0;
                    for (const QPair<int, int> &range : shown) {
                        rows += qMax(0, qMin(bottom, range.second) - qMax(top, range.first));
                    }
                    return rows;
                };
                // A run the slicer itself asked to compress: any row of the
                // middle it meant to drop still on the page is the black wall.
                // The formula is the slicer's `visibleRanges`, including its
                // "a span narrower than two margins is shown whole" rule.
                for (const QPair<int, int> &run : pagesCompressed.value(index)) {
                    if (run.second <= origin.top || run.first >= origin.bottom) {
                        continue;
                    }
                    const int spanTop = qMax(origin.top, run.first);
                    const int spanBottom = qMin(origin.bottom, run.second);
                    if (spanBottom - spanTop <= 2 * settings.gapMarginPixels) {
                        continue;
                    }
                    const int dropTop = run.first >= origin.top ? qMax(spanTop, run.first + settings.gapMarginPixels)
                                                                : spanTop;
                    const int dropBottom = run.second <= origin.bottom
                            ? qMin(spanBottom, run.second - settings.gapMarginPixels)
                            : spanBottom;
                    if (dropBottom <= dropTop) {
                        continue;
                    }
                    const int shownRows = shownInside(dropTop, dropBottom);
                    if (shownRows >= kQuietBandRows) {
                        ++counts.m2;
                        if (counts.m2Samples.size() < 40) {
                            GateSample gapSample = sample;
                            gapSample.row = dropTop;
                            counts.m2Samples.append(gapSample);
                        }
                    }
                }
                // Bands that are blank by the measurement (a measured gap) or by
                // the paper map, shown in their middle with no text near them: the
                // compression either missed them or a guard that is not text
                // stopped it.
                QVector<QPair<int, int>> flatRuns;
                int runFirstBand = -1;
                for (int at = 0; at <= stripBands; ++at) {
                    bool background = false;
                    if (at < stripBands) {
                        const int row = at * kQuietBandRows;
                        background = stripQuiet.value(at, 255) <= 15 &&
                                (inGap(row) || inGap(qMin(runRows - 1, row + kQuietBandRows - 1)) ||
                                 stripPaper.value(at, 0) >= kPaperShare);
                    }
                    if (background && runFirstBand < 0) {
                        runFirstBand = at;
                    } else if (!background && runFirstBand >= 0) {
                        flatRuns.append({ runFirstBand * kQuietBandRows,
                                          qMin(runRows, at * kQuietBandRows) });
                        runFirstBand = -1;
                    }
                }
                for (const QPair<int, int> &flat : flatRuns) {
                    if (flat.second - flat.first < 2 * kQuietBandRows) {
                        continue;
                    }
                    bool nearText = false;
                    for (const TextRegion &text : texts) {
                        if (text.top < flat.second + 2 && text.bottom > flat.first - 2) {
                            nearText = true;
                            break;
                        }
                    }
                    if (nearText) {
                        continue;
                    }
                    const int shownRows = shownInside(flat.first + settings.gapMarginPixels,
                                                      flat.second - settings.gapMarginPixels);
                    if (shownRows >= kQuietBandRows) {
                        ++counts.m2b;
                        if (counts.m2Samples.size() < 40) {
                            GateSample gapSample = sample;
                            gapSample.row = flat.first;
                            counts.m2Samples.append(gapSample);
                        }
                    }
                }
            }
            // M10: a measured blank left inside a page that is still over the
            // reader's limit. Conditions are the ones a cut would need: the blank
            // is strictly inside the page (not on a page edge), both sides keep
            // `minPanelHeight`, and the rows are still shown (a blank the
            // compression dropped was not a missed cut). `PROBE_M10_MIN_ROWS`
            // raises the height a blank needs to count: a whole book carries
            // thousands of measured gutters, and a "missed cut" only means
            // something when the blank is big enough to be one.
            const int m10MinRows = options.m10MinRows;
            for (const Gap &gap : stripGaps) {
                // A soft gap is paper texture or a slow gradient: there is no
                // edge there, but its rows may still be part of a drawing.
                if (gap.soft || gap.height() < m10MinRows) {
                    continue;
                }
                for (const GatePage &page : gatePages) {
                    if (gap.top <= page.top || gap.bottom >= page.bottom) {
                        continue;
                    }
                    if (page.height <= qRound(pageLimit)) {
                        continue;
                    }
                    if (gap.top - page.top < minPanelHeight || page.bottom - gap.bottom < minPanelHeight) {
                        continue;
                    }
                    int shownRows = 0;
                    for (const QPair<int, int> &range : page.shown) {
                        shownRows += qMax(0, qMin(gap.bottom, range.second) - qMax(gap.top, range.first));
                    }
                    if (shownRows <= 0) {
                        continue;
                    }
                    ++counts.m10;
                    if (counts.m10Samples.size() < 40) {
                        GateMiss miss;
                        miss.page = pageAtRow(runStart, runEnd, gap.top) + 1;
                        miss.sourceRow = gap.top - rowOfPage(runStart, miss.page - 1);
                        miss.runRow = gap.top;
                        miss.rows = gap.height();
                        miss.height = page.height;
                        counts.m10Samples.append(miss);
                    }
                    break;
                }
            }
            // M10b and M11: the same question for a run the measurement never
            // called a gap (the EmptyBand test needs almost every pixel flat,
            // `kMaxEdgeShare`; a band of blank with a hairline of ink in it fails
            // that and never becomes a gap). M10b asks it of the band profile,
            // M11 of the row ink: the band profile keeps the smallest change of a
            // 16-row slice, so it calls a slice of a drawing quiet; the ink of the
            // row is where the strokes are. N starts at three bands, 48 stored
            // rows: one band alone is every hairline in the book.
            const int quietRunRows = options.m10bRows;
            const auto countFreeRunMiss = [&](const QVector<quint8> &free, int minRows, int *counter,
                                              QVector<GateMiss> *samples) {
                for (int first = 0; first < runRows;) {
                    if (free.value(first, 0) == 0) {
                        ++first;
                        continue;
                    }
                    int last = first;
                    while (last + 1 < runRows && free.value(last + 1, 0) != 0) {
                        ++last;
                    }
                    const int top = first;
                    const int bottom = last + 1;
                    first = bottom;
                    if (bottom - top < minRows) {
                        continue;
                    }
                    bool measured = false;
                    for (const Gap &gap : stripGaps) {
                        if (gap.top < bottom && gap.bottom > top) {
                            measured = true;
                            break;
                        }
                    }
                    if (measured) {
                        continue;
                    }
                    for (const GatePage &page : gatePages) {
                        if (top <= page.top || bottom >= page.bottom) {
                            continue;
                        }
                        if (page.height <= qRound(pageLimit)) {
                            continue;
                        }
                        if (top - page.top < minPanelHeight || page.bottom - bottom < minPanelHeight) {
                            continue;
                        }
                        ++(*counter);
                        if (samples->size() < 40) {
                            GateMiss miss;
                            miss.page = pageAtRow(runStart, runEnd, top) + 1;
                            miss.sourceRow = top - rowOfPage(runStart, miss.page - 1);
                            miss.runRow = top;
                            miss.rows = bottom - top;
                            miss.height = page.height;
                            samples->append(miss);
                        }
                        break;
                    }
                }
            };
            QVector<quint8> quietRows(runRows, 0);
            for (int row = 0; row < runRows; ++row) {
                quietRows[row] = stripQuiet.value(row / kQuietBandRows, 255) <= 15 ? 1 : 0;
            }
            countFreeRunMiss(quietRows, quietRunRows, &counts.m10b, &counts.m10bSamples);
            countFreeRunMiss(stripFree, quietRunRows, &counts.m11, &counts.m11Samples);
        }
        counts.runTables.append(GateRun { runStart, runEnd, gatePages });
        runStart = runEnd + 1;
    }

    return counts;
}

} // namespace Webtoon

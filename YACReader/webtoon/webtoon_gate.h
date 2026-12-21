#ifndef WEBTOON_GATE_H
#define WEBTOON_GATE_H

#include "webtoon_slicer.h"
#include "webtoon_state.h"

#include <QPair>
#include <QVector>

#include <cstdio>

namespace Webtoon {

// The offline gate for webtoon slicing: cut a measured book with the reader's
// own rules and count the boundaries that carry no evidence, plus the rows a
// page should not have kept. It is not a per-page verdict; it is what a rule
// change is judged by.
//
// The counters are the ones the local probe has been reporting since the first
// round. They live here so a repository test sees the same numbers a real-book
// run does, instead of two implementations that can drift (H12). The meaning of
// each counter is the table in `docs/features/webtoon-slicing/testing.md` §3.

struct GateSample {
    int page = 0;
    int row = 0;
    CutRule rule = CutRule::Start;
    int quiet = 255;
    int distance = -1;
};

// M10/M10b/M11: a place the rules could have cut and did not. `height` is the
// visible height of the page that holds it, so the sample says how far past the
// reader's limit that page was.
struct GateMiss {
    int page = 0; // file page, 1-based
    int sourceRow = 0;
    int runRow = 0;
    int rows = 0; // the gap or the quiet run
    int height = 0;
};

// One band of a virtual page, in the stored coordinates of its file page.
struct GateBand {
    int sourcePage = 0;
    int top = 0;
    int bottom = 0;
};

// One virtual page of a run, as the gate measured it: the strip rows the cut
// asked for, the bands the reader actually shows, and how tall that is.
struct GatePage {
    SliceOrigin origin;
    int top = 0;
    int bottom = 0;
    int height = 0;
    QVector<GateBand> bands;
    QVector<QPair<int, int>> shown;
    QVector<QPair<int, int>> compressed;
};

struct GateRun {
    int firstPage = 0; // 0-based file pages, inclusive
    int lastPage = 0;
    QVector<GatePage> pages;
};

struct GateCounts {
    int runs = 0;
    int pages = 0;
    int boundaries = 0;
    int m1a = 0;
    int m1b = 0;
    int m12 = 0;
    int m2 = 0;
    int m2b = 0;
    int m3 = 0;
    int m5 = 0;
    int m5b = 0;
    int m9 = 0;
    int m10 = 0;
    int m10b = 0;
    int m11 = 0;
    int strip = 0;
    long long visibleRows = 0;
    QVector<GateRun> runTables;
    QVector<GateSample> m1Samples;
    QVector<GateSample> m12Samples;
    QVector<GateSample> m5Samples;
    QVector<GateSample> m5bSamples;
    QVector<GateSample> m2Samples;
    QVector<GateSample> m9Samples;
    QVector<GateMiss> m10Samples;
    QVector<GateMiss> m10bSamples;
    QVector<GateMiss> m11Samples;

    int averageHeight() const { return pages > 0 ? int(visibleRows / pages) : 0; }
};

struct GateOptions {
    SliceSettings settings;
    int drift = 3;
    // The A/B switch for the row-ink layer: cut with the band profile instead.
    bool noInk = false;
    // The reader's seam-text rule: a seam that cut a line of letters in two joins.
    bool textJoin = false;
    // `PROBE_JOIN`: cut this 0-based pair as if the pages continued.
    int joinPair = -1;
    // A 0-based file page to describe on `dump`; -1 for none.
    int dumpPage = -1;
    int m10MinRows = 200;
    int m10bRows = 3 * kQuietBandRows;
};

// Cuts every run of `state` and counts the gate metrics. `dump` receives the
// same diagnostics the probe prints for `dump`; pass null to count silently.
GateCounts measureGate(const State &state, const GateOptions &options, std::FILE *dump = nullptr);

// The name of a cut rule or a rejection reason, as the probe prints them.
const char *gateRuleName(CutRule rule);
const char *gateRejectName(CutReject reason);

} // namespace Webtoon

#endif // WEBTOON_GATE_H

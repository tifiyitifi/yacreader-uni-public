#include "webtoon/webtoon_detector.h"
#include "webtoon/webtoon_gate.h"

#include <QTest>

using namespace Webtoon;

namespace {

// A book a page at a time: a drawing, a measured blank, a drawing. The pages
// are joined by their seams, so the book is one run and the gate has boundaries
// to judge. Every blank is clean and there is no text, so the clean book is the
// zero of every leak counter.
State aCleanBook(int pages, bool blackPaper)
{
    State state;
    state.decided = true;
    state.webtoon = true;
    state.complete = true;
    state.analysisVersion = kAnalysisVersion;

    const int width = 800;
    const int height = 1200;
    const int gapTop = 500;
    const int gapBottom = 700;
    const int bandCount = (height + kQuietBandRows - 1) / kQuietBandRows;
    const int inkRows = height / 4;

    for (int page = 0; page < pages; ++page) {
        state.sizes.append(QSize(width, height));

        EmptyBand gap;
        gap.top = gapTop;
        gap.bottom = gapBottom;
        gap.red = gap.green = gap.blue = blackPaper ? 0 : 255;
        gap.drift = 0;
        gap.neutral = 100;
        gap.uniform = 100;
        state.bands.append({ gap });

        QVector<quint8> quiet(bandCount, 60);
        QVector<quint8> paper(bandCount, 0);
        QVector<quint8> fill(bandCount, 0);
        QVector<quint8> dominant(bandCount, 0);
        QVector<quint8> dominantPair(bandCount, 0);
        QVector<quint8> neutral(bandCount, 100);
        QVector<quint8> structure(bandCount * kStructureBins, 0);
        QVector<quint8> toneShare(bandCount, 20);
        for (int band = gapTop / kQuietBandRows; band <= (gapBottom - 1) / kQuietBandRows; ++band) {
            quiet[band] = 0;
            paper[band] = 100;
            fill[band] = 255;
            dominant[band] = 100;
            dominantPair[band] = 100;
            toneShare[band] = 100;
        }
        state.quiet.append(quiet);
        state.paper.append(paper);
        state.fill.append(fill);
        state.dominant.append(dominant);
        state.dominantPair.append(dominantPair);
        state.neutral.append(neutral);
        state.structure.append(structure);
        state.tone.append(blackPaper ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
        state.toneShare.append(toneShare);

        QVector<quint8> ink(inkRows, 40);
        for (int row = gapTop; row < gapBottom; ++row) {
            ink[row / 4] = 0;
        }
        state.ink.append(ink);
        QVector<quint16> inkBins;
        inkBins.reserve(ink.size());
        for (const quint8 value : std::as_const(ink)) {
            // A drawing that spans the page carries its ink at both margins.
            inkBins.append(value > 0 ? quint16(0x8001) : quint16(0));
        }
        state.inkBins.append(inkBins);
        state.frameInk.append(QVector<quint8>(ink.size(), 0));
        state.borderRows.append(QVector<int>());
        state.inkScale.append(4.0);
        state.contentMeasured.append(true);
    }

    // The drawings continue across every seam: the book is one run.
    state.joins = QVector<qint8>(qMax(0, pages - 1), 1);
    return state;
}

// A book with no measured blank at all: the slicer has nowhere to cut, so every
// virtual page is the whole run and the over-limit counter has to see it.
State aBookWithNoBlank(int pages)
{
    State state;
    state.decided = true;
    state.webtoon = true;
    state.complete = true;
    state.analysisVersion = kAnalysisVersion;
    const int height = 3000;
    const int bandCount = (height + kQuietBandRows - 1) / kQuietBandRows;
    for (int page = 0; page < pages; ++page) {
        state.sizes.append(QSize(800, height));
        state.bands.append(QVector<EmptyBand>());
        state.quiet.append(QVector<quint8>(bandCount, 60));
        state.paper.append(QVector<quint8>(bandCount, 0));
        state.fill.append(QVector<quint8>(bandCount, 0));
        state.dominant.append(QVector<quint8>(bandCount, 0));
        state.dominantPair.append(QVector<quint8>(bandCount, 0));
        state.neutral.append(QVector<quint8>(bandCount, 100));
        state.structure.append(QVector<quint8>(bandCount * kStructureBins, 0));
        state.tone.append(qRgb(255, 255, 255));
        state.toneShare.append(QVector<quint8>(bandCount, 20));
        state.ink.append(QVector<quint8>(height / 4, 40));
        state.frameInk.append(QVector<quint8>(height / 4, 0));
        state.borderRows.append(QVector<int>());
        state.inkScale.append(4.0);
        state.contentMeasured.append(true);
    }
    state.joins = QVector<qint8>(qMax(0, pages - 1), 1);
    return state;
}

GateOptions readerOptions()
{
    GateOptions options;
    options.settings.minPanelAspect = 0.45;
    options.settings.widthTolerance = 0.01;
    options.settings.gapMode = GapMode::Compress;
    options.settings.gapMarginMode = GapMarginMode::Fixed;
    options.settings.gapMarginPixels = 5;
    options.settings.gapMarginPercent = 2.0;
    options.settings.maxPageAspect = 1.9;
    return options;
}

QString countersOf(const GateCounts &counts)
{
    return QStringLiteral("runs %1 pages %2 boundaries %3 m1a %4 m1b %5 m12 %6 m2 %7 m2b %8 m3 %9 m5 %10 m5b %11 "
                          "m9 %12 m10 %13 m10b %14 m11 %15 strip %16 visible %17")
            .arg(counts.runs)
            .arg(counts.pages)
            .arg(counts.boundaries)
            .arg(counts.m1a)
            .arg(counts.m1b)
            .arg(counts.m12)
            .arg(counts.m2)
            .arg(counts.m2b)
            .arg(counts.m3)
            .arg(counts.m5)
            .arg(counts.m5b)
            .arg(counts.m9)
            .arg(counts.m10)
            .arg(counts.m10b)
            .arg(counts.m11)
            .arg(counts.strip)
            .arg(counts.visibleRows);
}

} // namespace

class WebtoonCorpusTest : public QObject
{
    Q_OBJECT

private slots:
    void aCleanBookHasNoBoundaryLeaks();
    void theSameBookCountsTheSameTwice();
    void theTableAndTheGateCountTheSamePages();
    void blackPaperDoesNotChangeTheCounters();
    void aPageWithNoBlankIsOverTheLimit();
    void theGeneratedCorpusKeepsItsInvariants();
};

void WebtoonCorpusTest::aCleanBookHasNoBoundaryLeaks()
{
    const State state = aCleanBook(6, false);
    const GateCounts counts = measureGate(state, readerOptions());

    // The book was actually cut at its blanks: a clean corpus that never takes a
    // boundary would pass every leak counter by doing nothing.
    QVERIFY(counts.runs == 1);
    QVERIFY(counts.boundaries > 0);
    QVERIFY(counts.pages > counts.runs);
    QCOMPARE(counts.m1a, 0);
    QCOMPARE(counts.m1b, 0);
    QCOMPARE(counts.m12, 0);
    QCOMPARE(counts.m2, 0);
    QCOMPARE(counts.m2b, 0);
    QCOMPARE(counts.m3, 0);
    QCOMPARE(counts.m5, 0);
    QCOMPARE(counts.m5b, 0);
    QCOMPARE(counts.m9, 0);
    QCOMPARE(counts.strip, 0);
}

void WebtoonCorpusTest::theSameBookCountsTheSameTwice()
{
    const State state = aCleanBook(6, false);
    const GateOptions options = readerOptions();
    const GateCounts first = measureGate(state, options);
    const GateCounts second = measureGate(state, options);
    QCOMPARE(countersOf(second), countersOf(first));
    QCOMPARE(second.runTables.size(), first.runTables.size());
    for (int run = 0; run < first.runTables.size(); ++run) {
        QCOMPARE(second.runTables.at(run).pages.size(), first.runTables.at(run).pages.size());
        for (int page = 0; page < first.runTables.at(run).pages.size(); ++page) {
            const GatePage &a = first.runTables.at(run).pages.at(page);
            const GatePage &b = second.runTables.at(run).pages.at(page);
            QCOMPARE(b.top, a.top);
            QCOMPARE(b.bottom, a.bottom);
            QCOMPARE(b.height, a.height);
            QCOMPARE(b.bands.size(), a.bands.size());
        }
    }
}

void WebtoonCorpusTest::theTableAndTheGateCountTheSamePages()
{
    // H12: the gate summary and the page table have to be one count. Every page
    // belongs to exactly one run, and every page after the first of a run is a
    // boundary, so the three numbers are the same statement.
    const State state = aCleanBook(6, false);
    const GateCounts counts = measureGate(state, readerOptions());
    QVERIFY(counts.boundaries > 0);

    int pagesInTables = 0;
    for (const GateRun &run : counts.runTables) {
        pagesInTables += run.pages.size();
        QVERIFY(!run.pages.isEmpty());
    }
    QCOMPARE(pagesInTables, counts.pages);
    QCOMPARE(counts.runTables.size(), counts.runs);
    QCOMPARE(counts.pages - counts.runs, counts.boundaries);
}

void WebtoonCorpusTest::blackPaperDoesNotChangeTheCounters()
{
    // The gate is blind to paper colour: the same drawings on black paper take
    // the same boundaries and leak the same counters.
    const GateCounts white = measureGate(aCleanBook(6, false), readerOptions());
    const GateCounts black = measureGate(aCleanBook(6, true), readerOptions());
    QCOMPARE(countersOf(black), countersOf(white));
}

void WebtoonCorpusTest::aPageWithNoBlankIsOverTheLimit()
{
    const GateCounts counts = measureGate(aBookWithNoBlank(4), readerOptions());
    QVERIFY(counts.pages > 0);
    QVERIFY(counts.m3 > 0);
}

// A deterministic corpus: the same seed builds the same book on every platform.
// The pages are joined or kept apart by the seed, the blanks range from a narrow
// separator to a wide one, and the paper is white, black or coloured. The
// drawings carry ink and a balloon, so a blade that missed its blank would show
// up in a counter instead of passing because the page was empty.
struct CorpusRandom {
    quint32 state = 0;
    quint32 next()
    {
        state = state * 1664525u + 1013904223u;
        return state;
    }
    int range(int lo, int hi) { return lo + int(next() % quint32(hi - lo + 1)); }
};

State aGeneratedBook(quint32 seed)
{
    CorpusRandom random { seed };
    State state;
    state.decided = true;
    state.webtoon = true;
    state.complete = true;
    state.analysisVersion = kAnalysisVersion;

    const int pages = random.range(3, 7);
    const int width = random.range(0, 1) == 0 ? 720 : 800;
    const int height = 1200;
    const int tone = random.range(0, 2);
    const int bandCount = (height + kQuietBandRows - 1) / kQuietBandRows;
    const int inkRows = height / 4;

    for (int page = 0; page < pages; ++page) {
        state.sizes.append(QSize(width, height));

        const int gapTop = random.range(420, 620);
        const int gapHeight = random.range(0, 1) == 0 ? random.range(8, 40) : random.range(200, 360);
        const int gapBottom = qMin(height - 120, gapTop + gapHeight);

        EmptyBand gap;
        gap.top = gapTop;
        gap.bottom = gapBottom;
        if (tone == 0) {
            gap.red = gap.green = gap.blue = 255;
        } else if (tone == 1) {
            gap.red = gap.green = gap.blue = 0;
        } else {
            gap.red = 180;
            gap.green = 120;
            gap.blue = 90;
        }
        gap.drift = 0;
        gap.neutral = 100;
        gap.uniform = 100;
        state.bands.append({ gap });

        QVector<quint8> quiet(bandCount, 60);
        QVector<quint8> paper(bandCount, 0);
        QVector<quint8> fill(bandCount, 0);
        QVector<quint8> dominant(bandCount, 0);
        QVector<quint8> dominantPair(bandCount, 0);
        QVector<quint8> neutral(bandCount, 100);
        QVector<quint8> structure(bandCount * kStructureBins, 0);
        QVector<quint8> toneShare(bandCount, 20);
        for (int band = gapTop / kQuietBandRows; band <= (gapBottom - 1) / kQuietBandRows; ++band) {
            quiet[band] = 0;
            paper[band] = 100;
            fill[band] = 255;
            dominant[band] = 100;
            dominantPair[band] = 100;
            toneShare[band] = 100;
        }
        state.quiet.append(quiet);
        state.paper.append(paper);
        state.fill.append(fill);
        state.dominant.append(dominant);
        state.dominantPair.append(dominantPair);
        state.neutral.append(neutral);
        state.structure.append(structure);
        state.tone.append(tone == 0 ? qRgb(255, 255, 255) : (tone == 1 ? qRgb(0, 0, 0) : qRgb(180, 120, 90)));
        state.toneShare.append(toneShare);

        QVector<quint8> ink(inkRows, 40);
        for (int row = qMax(0, gapTop - 16); row < qMin(height, gapBottom + 16); ++row) {
            ink[row / 4] = 0;
        }
        state.ink.append(ink);
        QVector<quint16> inkBins;
        inkBins.reserve(ink.size());
        for (const quint8 value : std::as_const(ink)) {
            // A drawing that spans the page carries its ink at both margins.
            inkBins.append(value > 0 ? quint16(0x8001) : quint16(0));
        }
        state.inkBins.append(inkBins);
        state.frameInk.append(QVector<quint8>(ink.size(), 0));
        state.borderRows.append(QVector<int>());
        state.inkScale.append(4.0);

        // One line of type inside the drawing, well away from the blank: a cut
        // at the blank must not be counted as a cut through the words.
        TextRegion balloon;
        balloon.top = random.range(120, qMax(140, gapTop - 160));
        balloon.bottom = balloon.top + 40;
        balloon.fill = qRgb(255, 255, 255);
        state.balloons.append({ balloon });
        // The line of type the balloon was measured from, and the white it sits
        // on. The gate reads neither, so they must not move a counter; they are
        // here so a rule that does read them sees a measured page, not an empty
        // one.
        TextRegion line;
        line.top = balloon.top;
        line.bottom = balloon.bottom;
        line.fill = qRgb(255, 255, 255);
        state.textLines.append({ line });
        state.contentMeasured.append(true);
    }

    // Each page is its own run: the generated corpus is about the blank and the
    // paper, while the joined run is the fixed clean book above. An aspect cut
    // inside a random splice would be a different rule under test.
    state.joins = QVector<qint8>(qMax(0, pages - 1), 0);
    return state;
}

void WebtoonCorpusTest::theGeneratedCorpusKeepsItsInvariants()
{
    for (quint32 seed = 1; seed <= 24; ++seed) {
        const State state = aGeneratedBook(seed);
        const GateOptions options = readerOptions();
        const GateCounts first = measureGate(state, options);
        const GateCounts second = measureGate(state, options);

        QVERIFY2(first.boundaries > 0, qPrintable(QStringLiteral("seed %1 cut nothing").arg(seed)));
        QVERIFY2(first.m1a == 0, qPrintable(QStringLiteral("seed %1 m1a %2").arg(seed).arg(first.m1a)));
        QVERIFY2(first.m1b == 0, qPrintable(QStringLiteral("seed %1 m1b %2").arg(seed).arg(first.m1b)));
        QVERIFY2(first.m12 == 0, qPrintable(QStringLiteral("seed %1 m12 %2").arg(seed).arg(first.m12)));
        QVERIFY2(first.m2 == 0, qPrintable(QStringLiteral("seed %1 m2 %2").arg(seed).arg(first.m2)));
        QVERIFY2(first.m2b == 0, qPrintable(QStringLiteral("seed %1 m2b %2").arg(seed).arg(first.m2b)));
        QVERIFY2(first.m5 == 0, qPrintable(QStringLiteral("seed %1 m5 %2").arg(seed).arg(first.m5)));
        QVERIFY2(first.m5b == 0, qPrintable(QStringLiteral("seed %1 m5b %2").arg(seed).arg(first.m5b)));
        QVERIFY2(first.m9 == 0, qPrintable(QStringLiteral("seed %1 m9 %2").arg(seed).arg(first.m9)));
        QVERIFY2(first.strip == 0, qPrintable(QStringLiteral("seed %1 strip %2").arg(seed).arg(first.strip)));
        QCOMPARE(countersOf(second), countersOf(first));
        QCOMPARE(first.pages - first.runs, first.boundaries);
    }
}

QTEST_APPLESS_MAIN(WebtoonCorpusTest)

#include "main.moc"

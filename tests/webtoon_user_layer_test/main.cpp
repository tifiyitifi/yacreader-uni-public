#include "webtoon/webtoon_user_layer.h"

#include <QDataStream>
#include <QtTest>

using namespace Webtoon;

namespace {

BandedSlice pageOf(int sourcePage, int top, int bottom)
{
    BandedSlice slice;
    slice.bands.append(Slice { sourcePage, top, bottom });
    return slice;
}

QVector<QVector<Slice>> shapeOf(const QVector<BandedSlice> &slices)
{
    QVector<QVector<Slice>> shape;
    shape.reserve(slices.size());
    for (const BandedSlice &slice : slices) {
        shape.append(slice.bands);
    }
    return shape;
}

QString shapeText(const QVector<QVector<Slice>> &shape)
{
    QStringList pages;
    for (const QVector<Slice> &slice : shape) {
        QStringList bands;
        for (const Slice &band : slice) {
            bands.append(QStringLiteral("%1:%2-%3").arg(band.sourcePage).arg(band.top).arg(band.bottom));
        }
        pages.append(QStringLiteral("[%1]").arg(bands.join(QLatin1Char(','))));
    }
    return pages.join(QStringLiteral(" "));
}

// Compares the pieces of a page with the bands the reader should see. The
// message names both shapes, so a failure says which band moved.
void verifyShape(const QVector<BandedSlice> &actual, const QVector<QVector<Slice>> &expected)
{
    const QVector<QVector<Slice>> shape = shapeOf(actual);
    QVERIFY2(shape == expected, qPrintable(QStringLiteral("got %1, expected %2").arg(shapeText(shape), shapeText(expected))));
}

} // namespace

class WebtoonUserLayerTest : public QObject
{
    Q_OBJECT
private slots:
    void emptyLayerLeavesTheAutomaticTableAlone();
    void marksRoundTripThroughTheBlob();
    void normalizingSortsAndMerges();
    void nearDuplicateCutsAreMerged();
    void aChainOfLinesIsAnchoredOnTheFirstOne();
    void aLineReportedAFewRowsOffIsStillTheSameLine();
    void anotherVersionIsNotRead();
    void versionOneIsStillRead();
    void invalidEntriesAreSkipped();
    void aLineSplitsThePage();
    void aRangeRemovesItsRowsAndSplitsThePage();
    void aRangeAtTheEndDoesNotRepeatThePage();
    void aRangeThatTakesTheWholePageDropsIt();
    void aLineInABlankBetweenBandsStartsANewPage();
    void aLineAtTheFirstRowOfABandStartsANewPage();
    void anUnfoldSplitsAFoldedSlice();
    void anUnfoldTakesEveryGapOfAFoldedSlice();
    void aJoinClearsTheLineThatCutTheBoundary();
    void aLineAtAnEdgeDoesNothing();
    void aDisabledCutJoinsTwoPages();
    void aDisabledCutSurvivesAMovedBoundary();
    void aDisabledCutDoesNotReachAFarBoundary();
    void aDisabledCutAcrossAFileSeamJoinsBothPages();
    void aKeepFillsTheBlankBetweenTwoBands();
    void aKeepAtThePageEdgeGivesTheRowsBack();
    void aKeepBetweenTwoAutomaticPagesDoesNotStretchBoth();
    void compressedRangesOfAPageIncludeItsEdges();
    void compressedRangesYieldToUserMarks();
    void aCutInASecondBandJoinsThePartAbove();
    void aRangeInASecondBandSplitsTheJoin();
    void bandsKeepTheirOrder();
    void aTopEdgeMoveKeepsOneLine();
    void aTopEdgeMoveTakesTheRowsBack();
    void aTopEdgeMoveDisablesTheMachineCutItTakesBack();
    void aTopEdgeMoveToThePageStartRemovesTheLine();
};

void WebtoonUserLayerTest::emptyLayerLeavesTheAutomaticTableAlone()
{
    const QVector<BandedSlice> automatic { pageOf(0, 0, 1000), pageOf(1, 0, 500) };
    const QVector<BandedSlice> result = applyUserLayer(automatic, UserMarks());
    verifyShape(result, shapeOf(automatic));
}

void WebtoonUserLayerTest::marksRoundTripThroughTheBlob()
{
    UserMarks marks;
    marks.cuts.append(UserCut { 1, 500 });
    marks.cuts.append(UserCut { 0, 900 });
    marks.cuts.append(UserCut { 1, 200 });
    marks.cuts.append(UserCut { 1, 500 }); // duplicate
    marks.discards.append(UserDiscard { 1, 300, 400 });
    marks.discards.append(UserDiscard { 1, 350, 500 }); // overlaps the one above
    marks.discards.append(UserDiscard { 2, 0, 10 });
    marks.disabledCuts.append(DisabledCut { 1, 100 });
    marks.disabledCuts.append(DisabledCut { 1, 0 });
    marks.disabledCuts.append(DisabledCut { 1, 100 }); // duplicate
    marks.keeps.append(UserKeep { 0, 1200, 1400 });
    marks.keeps.append(UserKeep { 0, 1300, 1500 }); // overlaps the one above
    marks.unfolds.append(UserUnfold { 0, 2000 });
    marks.unfolds.append(UserUnfold { 1, 500 });
    marks.unfolds.append(UserUnfold { 0, 2000 }); // duplicate

    const UserMarksDecode decoded = decodeUserMarks(encodeUserMarks(marks));
    QVERIFY(!decoded.corrupt);
    QVERIFY(!decoded.versionMismatch);
    QCOMPARE(decoded.droppedEntries, 0);
    QCOMPARE(decoded.marks.cuts.size(), 3);
    QVERIFY(decoded.marks.cuts.at(0) == (UserCut { 0, 900 }));
    QVERIFY(decoded.marks.cuts.at(1) == (UserCut { 1, 200 }));
    QVERIFY(decoded.marks.cuts.at(2) == (UserCut { 1, 500 }));
    QCOMPARE(decoded.marks.discards.size(), 2);
    QVERIFY(decoded.marks.discards.at(0) == (UserDiscard { 1, 300, 500 }));
    QVERIFY(decoded.marks.discards.at(1) == (UserDiscard { 2, 0, 10 }));
    QCOMPARE(decoded.marks.disabledCuts.size(), 2);
    QVERIFY(decoded.marks.disabledCuts.at(0) == (DisabledCut { 1, 0 }));
    QVERIFY(decoded.marks.disabledCuts.at(1) == (DisabledCut { 1, 100 }));
    QCOMPARE(decoded.marks.keeps.size(), 1);
    QVERIFY(decoded.marks.keeps.at(0) == (UserKeep { 0, 1200, 1500 }));
    QCOMPARE(decoded.marks.unfolds.size(), 2);
    QVERIFY(decoded.marks.unfolds.at(0) == (UserUnfold { 0, 2000 }));
    QVERIFY(decoded.marks.unfolds.at(1) == (UserUnfold { 1, 500 }));
}

void WebtoonUserLayerTest::normalizingSortsAndMerges()
{
    UserMarks marks;
    marks.cuts.append(UserCut { 2, 10 });
    marks.cuts.append(UserCut { 1, 20 });
    marks.cuts.append(UserCut { -1, 30 }); // no page
    marks.cuts.append(UserCut { 0, 0 }); // the top edge is not a line
    marks.discards.append(UserDiscard { 0, 50, 60 });
    marks.discards.append(UserDiscard { 0, 40, 50 });
    marks.discards.append(UserDiscard { 0, 55, 70 });
    marks.discards.append(UserDiscard { 0, 70, 70 }); // empty
    marks.disabledCuts.append(DisabledCut { 2, 40 });
    marks.disabledCuts.append(DisabledCut { 1, 30 });
    marks.disabledCuts.append(DisabledCut { 1, 30 }); // duplicate
    marks.disabledCuts.append(DisabledCut { -1, 20 }); // no page
    marks.keeps.append(UserKeep { 0, 50, 60 });
    marks.keeps.append(UserKeep { 0, 60, 80 });
    marks.keeps.append(UserKeep { 0, 55, 70 }); // overlaps both
    marks.unfolds.append(UserUnfold { 2, 40 });
    marks.unfolds.append(UserUnfold { 1, 30 });
    marks.unfolds.append(UserUnfold { 1, 30 }); // duplicate
    marks.unfolds.append(UserUnfold { -1, 20 }); // no page

    const UserMarks canonical = normalizeUserMarks(marks);
    QCOMPARE(canonical.cuts.size(), 2);
    QVERIFY(canonical.cuts.at(0) == (UserCut { 1, 20 }));
    QVERIFY(canonical.cuts.at(1) == (UserCut { 2, 10 }));
    QCOMPARE(canonical.discards.size(), 1);
    QVERIFY(canonical.discards.at(0) == (UserDiscard { 0, 40, 70 }));
    QCOMPARE(canonical.disabledCuts.size(), 2);
    QVERIFY(canonical.disabledCuts.at(0) == (DisabledCut { 1, 30 }));
    QVERIFY(canonical.disabledCuts.at(1) == (DisabledCut { 2, 40 }));
    QCOMPARE(canonical.keeps.size(), 1);
    QVERIFY(canonical.keeps.at(0) == (UserKeep { 0, 50, 80 }));
    QCOMPARE(canonical.unfolds.size(), 2);
    QVERIFY(canonical.unfolds.at(0) == (UserUnfold { 1, 30 }));
    QVERIFY(canonical.unfolds.at(1) == (UserUnfold { 2, 40 }));
}

void WebtoonUserLayerTest::nearDuplicateCutsAreMerged()
{
    // Given a page whose layer collected one line per drag, all within a quiet
    // band of each other, when the marks are normalized, then they are one line at
    // the lowest row, and a line a whole band away is another line.
    UserMarks marks;
    marks.cuts.append(UserCut { 3, 1000 });
    marks.cuts.append(UserCut { 3, 1007 }); // the same drag, a band edge off
    marks.cuts.append(UserCut { 3, 1015 });
    marks.cuts.append(UserCut { 3, 1000 + kQuietBandRows + 4 }); // the next line
    marks.cuts.append(UserCut { 4, 1000 }); // another page keeps its own

    const UserMarks canonical = normalizeUserMarks(marks);
    QCOMPARE(canonical.cuts.size(), 3);
    QVERIFY(canonical.cuts.at(0) == (UserCut { 3, 1000 }));
    QVERIFY(canonical.cuts.at(1) == (UserCut { 3, 1000 + kQuietBandRows + 4 }));
    QVERIFY(canonical.cuts.at(2) == (UserCut { 4, 1000 }));
}

void WebtoonUserLayerTest::aChainOfLinesIsAnchoredOnTheFirstOne()
{
    // Given three lines of one page where each is within a quiet band of the
    // one before, when the marks are normalized, then the third is not folded
    // into the first through the second: a group is anchored on the line the
    // reader drew first, and a line a band away from that one is another line.
    UserMarks marks;
    marks.cuts.append(UserCut { 2, 1000 });
    marks.cuts.append(UserCut { 2, 1000 + kQuietBandRows - 1 });
    marks.cuts.append(UserCut { 2, 1000 + 2 * kQuietBandRows - 2 });

    const UserMarks canonical = normalizeUserMarks(marks);
    QCOMPARE(canonical.cuts.size(), 2);
    QVERIFY(canonical.cuts.at(0) == (UserCut { 2, 1000 }));
    QVERIFY(canonical.cuts.at(1) == (UserCut { 2, 1000 + 2 * kQuietBandRows - 2 }));
}

void WebtoonUserLayerTest::aLineReportedAFewRowsOffIsStillTheSameLine()
{
    // Given a stored line, when the editor asks for the line at the edge of the
    // band on screen, then it is found within a quiet band and not a band further.
    UserMarks marks;
    marks.cuts.append(UserCut { 2, 1500 });
    marks.cuts.append(UserCut { 3, 800 });

    QCOMPARE(nearestUserCut(marks, 2, 1506), 1500);
    QCOMPARE(nearestUserCut(marks, 2, 1490), 1500);
    QCOMPARE(nearestUserCut(marks, 2, 1500 + kQuietBandRows), 1500);
    QCOMPARE(nearestUserCut(marks, 2, 1500 + kQuietBandRows + 1), -1);
    QCOMPARE(nearestUserCut(marks, 3, 800), 800);
    QCOMPARE(nearestUserCut(marks, 4, 800), -1);
}

void WebtoonUserLayerTest::anotherVersionIsNotRead()
{
    UserMarks marks;
    marks.cuts.append(UserCut { 0, 10 });
    QByteArray blob = encodeUserMarks(marks);
    QVERIFY(blob.size() >= 8);
    // The magic is the first four bytes and the version the next four, big
    // endian: a layer without unfolds is version 2, and making it 4 is a layer
    // this build does not know.
    blob[7] = char(4);

    const UserMarksDecode decoded = decodeUserMarks(blob);
    QVERIFY(decoded.versionMismatch);
    QVERIFY(!decoded.corrupt);
    QVERIFY(decoded.marks.isEmpty());

    const UserMarksDecode broken = decodeUserMarks(QByteArray("not a layer"));
    QVERIFY(broken.corrupt);
    QVERIFY(broken.marks.isEmpty());
}

void WebtoonUserLayerTest::versionOneIsStillRead()
{
    // A layer written before the disabled cuts and the kept bands existed: the
    // two old lists are read, the two new ones stay empty.
    QByteArray blob;
    QDataStream stream(&blob, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << quint32(0x57554c31) << quint32(1) << quint32(1);
    stream << qint32(0) << qint32(100);
    stream << quint32(1);
    stream << qint32(0) << qint32(200) << qint32(300);

    const UserMarksDecode decoded = decodeUserMarks(blob);
    QVERIFY(!decoded.corrupt);
    QVERIFY(!decoded.versionMismatch);
    QCOMPARE(decoded.marks.cuts.size(), 1);
    QCOMPARE(decoded.marks.discards.size(), 1);
    QVERIFY(decoded.marks.disabledCuts.isEmpty());
    QVERIFY(decoded.marks.keeps.isEmpty());
}

void WebtoonUserLayerTest::invalidEntriesAreSkipped()
{
    QByteArray blob;
    QDataStream stream(&blob, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << quint32(0x57554c31) << quint32(1) << quint32(3);
    stream << qint32(0) << qint32(100); // valid
    stream << qint32(0) << qint32(0); // the top edge is not a line
    stream << qint32(0) << qint32(-5); // no such row
    stream << quint32(2);
    stream << qint32(0) << qint32(10) << qint32(10); // empty range
    stream << qint32(0) << qint32(5) << qint32(6); // valid

    const UserMarksDecode decoded = decodeUserMarks(blob);
    QVERIFY(!decoded.corrupt);
    QVERIFY(!decoded.versionMismatch);
    QCOMPARE(decoded.droppedEntries, 3);
    QCOMPARE(decoded.marks.cuts.size(), 1);
    QVERIFY(decoded.marks.cuts.at(0) == (UserCut { 0, 100 }));
    QCOMPARE(decoded.marks.discards.size(), 1);
    QVERIFY(decoded.marks.discards.at(0) == (UserDiscard { 0, 5, 6 }));
}

void WebtoonUserLayerTest::aLineSplitsThePage()
{
    const QVector<BandedSlice> automatic { pageOf(0, 0, 1000) };
    UserMarks marks;
    marks.cuts.append(UserCut { 0, 400 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, { { Slice { 0, 0, 400 } }, { Slice { 0, 400, 1000 } } });
}

void WebtoonUserLayerTest::aRangeRemovesItsRowsAndSplitsThePage()
{
    const QVector<BandedSlice> automatic { pageOf(0, 0, 1000) };
    UserMarks marks;
    marks.discards.append(UserDiscard { 0, 300, 500 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, { { Slice { 0, 0, 300 } }, { Slice { 0, 500, 1000 } } });
}

void WebtoonUserLayerTest::aRangeAtTheEndDoesNotRepeatThePage()
{
    const QVector<BandedSlice> automatic { pageOf(0, 0, 1000) };
    UserMarks marks;
    marks.discards.append(UserDiscard { 0, 800, 1000 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, { { Slice { 0, 0, 800 } } });
}

void WebtoonUserLayerTest::aRangeThatTakesTheWholePageDropsIt()
{
    const QVector<BandedSlice> automatic { pageOf(0, 0, 1000), pageOf(1, 0, 500) };
    UserMarks marks;
    marks.discards.append(UserDiscard { 0, 0, 1000 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, { { Slice { 1, 0, 500 } } });
}

void WebtoonUserLayerTest::aLineInABlankBetweenBandsStartsANewPage()
{
    // Given two drawings of one file page that the page rule folded into one
    // slice, with the blank between them dropped, When the reader draws a line
    // in that blank, Then the drawing below starts a page of its own: the rows
    // are not shown, so the line names the boundary rather than splitting a band
    // (I26).
    BandedSlice joined;
    joined.bands.append(Slice { 0, 0, 1000 });
    joined.bands.append(Slice { 0, 2000, 3000 }); // a compressed blank between them

    UserMarks marks;
    marks.cuts.append(UserCut { 0, 1500 });
    const QVector<BandedSlice> result = applyUserLayer({ joined }, marks);
    verifyShape(result, { { Slice { 0, 0, 1000 } }, { Slice { 0, 2000, 3000 } } });
}

void WebtoonUserLayerTest::aLineAtTheFirstRowOfABandStartsANewPage()
{
    // A line drawn on the first visible row of the drawing below the blank is the
    // same boundary as one drawn inside the blank: the row is the band's own top,
    // which the cut loop used to consume without splitting anything.
    BandedSlice joined;
    joined.bands.append(Slice { 0, 0, 1000 });
    joined.bands.append(Slice { 0, 2000, 3000 });

    UserMarks marks;
    marks.cuts.append(UserCut { 0, 2000 });
    const QVector<BandedSlice> result = applyUserLayer({ joined }, marks);
    verifyShape(result, { { Slice { 0, 0, 1000 } }, { Slice { 0, 2000, 3000 } } });
}

void WebtoonUserLayerTest::anUnfoldSplitsAFoldedSlice()
{
    // Given the page rule folded two drawings of one file page into one slice,
    // When the reader dismantles that fold,
    // Then each drawing is a page of its own and the blank between them stays
    // compressed: no row is shown and no band is lost.
    BandedSlice joined;
    joined.bands.append(Slice { 0, 0, 1000 });
    joined.bands.append(Slice { 0, 2000, 3000 });

    UserMarks marks;
    marks.unfolds.append(UserUnfold { 0, 1000 });
    const QVector<BandedSlice> result = applyUserLayer({ joined }, marks);
    verifyShape(result, { { Slice { 0, 0, 1000 } }, { Slice { 0, 2000, 3000 } } });
}

void WebtoonUserLayerTest::anUnfoldTakesEveryGapOfAFoldedSlice()
{
    // A page of three drawings offers one button that takes all its folds apart:
    // every gap the machine compressed becomes a page boundary.
    BandedSlice joined;
    joined.bands.append(Slice { 0, 0, 500 });
    joined.bands.append(Slice { 0, 900, 1400 });
    joined.bands.append(Slice { 0, 1900, 2400 });

    UserMarks marks;
    marks.unfolds.append(UserUnfold { 0, 500 });
    marks.unfolds.append(UserUnfold { 0, 1400 });
    const QVector<BandedSlice> result = applyUserLayer({ joined }, marks);
    verifyShape(result, { { Slice { 0, 0, 500 } }, { Slice { 0, 900, 1400 } }, { Slice { 0, 1900, 2400 } } });
}

void WebtoonUserLayerTest::aJoinClearsTheLineThatCutTheBoundary()
{
    // Given the reader's own marks holding two boundaries apart,
    // When a join is written at each boundary,
    // Then only the marks naming those boundaries go, and marks elsewhere stay.
    UserMarks marks;
    marks.unfolds.append(UserUnfold { 0, 1000 }); // the blank the machine folded away
    marks.cuts.append(UserCut { 0, 2000 }); // a line inside a band of the same page
    marks.cuts.append(UserCut { 1, 300 }); // a line on another file page

    QVERIFY(clearBoundaryMarks(&marks, 0, 1000, 1500));
    QVERIFY(marks.unfolds.isEmpty());
    QCOMPARE(marks.cuts.size(), 2);

    QVERIFY(clearBoundaryMarks(&marks, 0, 2000, 2000));
    QCOMPARE(marks.cuts.size(), 1);
    QVERIFY(marks.cuts.first() == (UserCut { 1, 300 }));

    QVERIFY(!clearBoundaryMarks(&marks, 0, 3000, 4000));
    QCOMPARE(marks.cuts.size(), 1);
}

void WebtoonUserLayerTest::aLineAtAnEdgeDoesNothing()
{
    const QVector<BandedSlice> automatic { pageOf(0, 0, 1000) };
    UserMarks marks;
    marks.cuts.append(UserCut { 0, 0 });
    marks.cuts.append(UserCut { 0, 1000 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, shapeOf(automatic));
}

void WebtoonUserLayerTest::aDisabledCutJoinsTwoPages()
{
    const QVector<BandedSlice> automatic { pageOf(0, 0, 1000), pageOf(0, 1000, 2000) };
    UserMarks marks;
    marks.disabledCuts.append(DisabledCut { 0, 1000 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, { { Slice { 0, 0, 2000 } } });
}

void WebtoonUserLayerTest::aDisabledCutSurvivesAMovedBoundary()
{
    // A re-cut moved the machine's boundary eight rows down. The reader turned the
    // cut off on the drawing, not on the row, so the two pages are one page again.
    // The rows between the two boundaries stay compressed, so the page keeps two
    // bands: the merge is what the mark asked for, not a redrawn page.
    const QVector<BandedSlice> automatic { pageOf(0, 0, 100), pageOf(0, 116, 300) };
    UserMarks marks;
    marks.disabledCuts.append(DisabledCut { 0, 108 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, { { Slice { 0, 0, 100 }, Slice { 0, 116, 300 } } });
}

void WebtoonUserLayerTest::aDisabledCutDoesNotReachAFarBoundary()
{
    // The boundary is 36 rows away, more than one edge distance: that is another
    // cut, and the reader did not turn it off. The pages stay apart.
    const QVector<BandedSlice> automatic { pageOf(0, 0, 100), pageOf(0, 116, 300) };
    UserMarks marks;
    marks.disabledCuts.append(DisabledCut { 0, 80 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, shapeOf(automatic));
}

void WebtoonUserLayerTest::aDisabledCutAcrossAFileSeamJoinsBothPages()
{
    const QVector<BandedSlice> automatic { pageOf(0, 0, 1000), pageOf(1, 0, 500) };
    UserMarks marks;
    marks.disabledCuts.append(DisabledCut { 1, 0 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks);
    verifyShape(result, { { Slice { 0, 0, 1000 }, Slice { 1, 0, 500 } } });
}

void WebtoonUserLayerTest::aKeepFillsTheBlankBetweenTwoBands()
{
    BandedSlice joined;
    joined.bands.append(Slice { 0, 0, 1000 });
    joined.bands.append(Slice { 0, 1200, 1400 });

    UserMarks marks;
    marks.keeps.append(UserKeep { 0, 1000, 1200 });

    const QVector<BandedSlice> result = applyUserLayer({ joined }, marks);
    verifyShape(result, { { Slice { 0, 0, 1400 } } });
}

void WebtoonUserLayerTest::aKeepAtThePageEdgeGivesTheRowsBack()
{
    // The machine compressed the blank at the top of the page: the piece starts
    // at row 300, and the reader asks for the rows above it. A keep at the edge
    // has no second piece to join, so the piece itself grows.
    const QVector<QSize> sizes { QSize(800, 1000) };
    BandedSlice piece;
    piece.bands.append(Slice { 0, 300, 900 });
    UserMarks marks;
    marks.keeps.append(UserKeep { 0, 0, 300 });
    verifyShape(applyUserLayer({ piece }, marks, sizes), { { Slice { 0, 0, 900 } } });

    // And the same at the bottom.
    BandedSlice lower;
    lower.bands.append(Slice { 0, 100, 700 });
    UserMarks bottom;
    bottom.keeps.append(UserKeep { 0, 700, 1000 });
    verifyShape(applyUserLayer({ lower }, bottom, sizes), { { Slice { 0, 100, 1000 } } });

    // A keep that names rows inside the page is not an edge keep: it leaves the
    // piece where it is.
    BandedSlice whole;
    whole.bands.append(Slice { 0, 0, 1000 });
    UserMarks inside;
    inside.keeps.append(UserKeep { 0, 200, 400 });
    verifyShape(applyUserLayer({ whole }, inside, sizes), { { Slice { 0, 0, 1000 } } });
}

void WebtoonUserLayerTest::aKeepBetweenTwoAutomaticPagesDoesNotStretchBoth()
{
    // Given two automatic pages of one file page with the compressed blank
    // between them shown by a keep, When the layer is applied to either page,
    // Then neither page grows into the blank: only the table joins them across
    // it. Growing both made the two pages overlap.
    const QVector<QSize> sizes { QSize(800, 2000) };
    const QVector<BandedSlice> automatic { pageOf(0, 0, 900), pageOf(0, 1100, 2000) };
    UserMarks marks;
    marks.keeps.append(UserKeep { 0, 900, 1100 });

    const QVector<BandedSlice> result = applyUserLayer(automatic, marks, sizes);
    verifyShape(result, { { Slice { 0, 0, 900 } }, { Slice { 0, 1100, 2000 } } });
}

void WebtoonUserLayerTest::compressedRangesOfAPageIncludeItsEdges()
{
    BandedSlice first;
    first.bands.append(Slice { 0, 300, 800 });
    BandedSlice second;
    second.bands.append(Slice { 0, 1000, 1200 });
    second.bands.append(Slice { 1, 0, 400 });
    const QVector<BandedSlice> table { first, second };

    // Page 0 is 1400 rows: the rows above the first piece, between the two
    // pieces and below the last one are the blanks the cut compressed.
    const QVector<QPair<int, int>> expected { qMakePair(0, 300), qMakePair(800, 1000), qMakePair(1200, 1400) };
    QCOMPARE(compressedRangesOfPage(table, 0, 1400), expected);

    // Page 1 has one piece at its top: nothing is hidden.
    QVERIFY(compressedRangesOfPage(table, 1, 400).isEmpty());

    // A page no piece shows is entirely compressed.
    const QVector<QPair<int, int>> whole { qMakePair(0, 500) };
    QCOMPARE(compressedRangesOfPage(table, 2, 500), whole);

    // Without a page or a height there is nothing to name.
    QVERIFY(compressedRangesOfPage(table, 0, 0).isEmpty());
    QVERIFY(compressedRangesOfPage(table, -1, 500).isEmpty());
}

void WebtoonUserLayerTest::compressedRangesYieldToUserMarks()
{
    const QVector<QPair<int, int>> ranges { qMakePair(400, 700), qMakePair(900, 1100) };

    // Nothing decided: both bands are still the machine's.
    QCOMPARE(remainingCompressedRanges(ranges, 0, UserMarks()), ranges);

    // A keep shows its band again, so the grey reminder for that one is done.
    UserMarks marks;
    marks.keeps.append(UserKeep { 0, 400, 700 });
    const QVector<QPair<int, int>> afterKeep { qMakePair(900, 1100) };
    QCOMPARE(remainingCompressedRanges(ranges, 0, marks), afterKeep);

    // A discard hides its band and is painted red instead.
    UserMarks discarded;
    discarded.discards.append(UserDiscard { 0, 900, 1100 });
    const QVector<QPair<int, int>> afterDiscard { qMakePair(400, 700) };
    QCOMPARE(remainingCompressedRanges(ranges, 0, discarded), afterDiscard);

    // Both: nothing of the machine's is left on this page.
    discarded.keeps.append(UserKeep { 0, 400, 700 });
    QVERIFY(remainingCompressedRanges(ranges, 0, discarded).isEmpty());

    // A mark of another page does not touch this page's bands.
    UserMarks otherPage;
    otherPage.discards.append(UserDiscard { 1, 400, 700 });
    QCOMPARE(remainingCompressedRanges(ranges, 0, otherPage), ranges);

    // The whole list goes back when the layer is discarded: the automatic table
    // was never touched.
    QCOMPARE(remainingCompressedRanges(ranges, 0, UserMarks()), ranges);
}

void WebtoonUserLayerTest::aCutInASecondBandJoinsThePartAbove()
{
    BandedSlice joined;
    joined.bands.append(Slice { 0, 0, 1000 });
    joined.bands.append(Slice { 1, 0, 500 });

    UserMarks marks;
    marks.cuts.append(UserCut { 1, 200 });
    const QVector<BandedSlice> result = applyUserLayer({ joined }, marks);
    verifyShape(result, { { Slice { 0, 0, 1000 }, Slice { 1, 0, 200 } }, { Slice { 1, 200, 500 } } });
}

void WebtoonUserLayerTest::aRangeInASecondBandSplitsTheJoin()
{
    BandedSlice joined;
    joined.bands.append(Slice { 0, 0, 1000 });
    joined.bands.append(Slice { 1, 0, 500 });

    UserMarks marks;
    marks.discards.append(UserDiscard { 1, 100, 200 });
    const QVector<BandedSlice> result = applyUserLayer({ joined }, marks);
    verifyShape(result, { { Slice { 0, 0, 1000 }, Slice { 1, 0, 100 } }, { Slice { 1, 200, 500 } } });
}

void WebtoonUserLayerTest::bandsKeepTheirOrder()
{
    BandedSlice joined;
    joined.bands.append(Slice { 0, 0, 1000 });
    joined.bands.append(Slice { 1, 0, 500 });

    UserMarks marks;
    marks.cuts.append(UserCut { 0, 100 });
    marks.discards.append(UserDiscard { 0, 500, 600 });
    marks.cuts.append(UserCut { 1, 250 });

    const QVector<BandedSlice> result = applyUserLayer({ joined }, marks);
    int bandCount = 0;
    for (const BandedSlice &slice : result) {
        QVERIFY(!slice.bands.isEmpty());
        int lastPage = -1;
        for (const Slice &band : slice.bands) {
            QVERIFY(band.top < band.bottom);
            QVERIFY(band.sourcePage >= lastPage);
            lastPage = band.sourcePage;
            ++bandCount;
        }
    }
    // The lines only move the boundaries and the dropped range only removes its
    // rows: page 0 keeps three bands, page 1 keeps two.
    QCOMPARE(bandCount, 5);
}

void WebtoonUserLayerTest::aTopEdgeMoveKeepsOneLine()
{
    // The top edge is one boundary: dragging it again moves that line instead of
    // adding one, and the rows it takes off stay dropped until it comes back.
    UserMarks marks;
    moveTopSliceBoundary(&marks, 0, 1000, 1100, { });
    marks = normalizeUserMarks(marks);
    QCOMPARE(marks.cuts.size(), 1);
    QCOMPARE(int(marks.cuts.first().row), 1100);
    QCOMPARE(marks.discards.size(), 1);
    QCOMPARE(int(marks.discards.first().top), 1000);
    QCOMPARE(int(marks.discards.first().bottom), 1100);

    moveTopSliceBoundary(&marks, 0, 1100, 1200, { });
    marks = normalizeUserMarks(marks);
    QCOMPARE(marks.cuts.size(), 1);
    QCOMPARE(int(marks.cuts.first().row), 1200);
    QCOMPARE(marks.discards.size(), 1);
    QCOMPARE(int(marks.discards.first().bottom), 1200);

    moveTopSliceBoundary(&marks, 0, 1200, 1050, { });
    marks = normalizeUserMarks(marks);
    QCOMPARE(marks.cuts.size(), 1);
    QCOMPARE(int(marks.cuts.first().row), 1050);
    QCOMPARE(marks.discards.size(), 1);
    QCOMPARE(int(marks.discards.first().bottom), 1050);

    moveTopSliceBoundary(&marks, 0, 1050, 1000, { });
    marks = normalizeUserMarks(marks);
    QCOMPARE(marks.cuts.size(), 1);
    QCOMPARE(int(marks.cuts.first().row), 1000);
    QVERIFY(marks.discards.isEmpty());
}

void WebtoonUserLayerTest::aTopEdgeMoveTakesTheRowsBack()
{
    // Up: the rows between the two rows come back to the slice below instead of
    // staying dropped.
    const QVector<BandedSlice> automatic { pageOf(0, 0, 2000) };
    UserMarks marks;
    marks.cuts.append(UserCut { 0, 1000 });
    marks = normalizeUserMarks(marks);

    moveTopSliceBoundary(&marks, 0, 1000, 900, { });
    marks = normalizeUserMarks(marks);
    QCOMPARE(marks.cuts.size(), 1);
    QCOMPARE(int(marks.cuts.first().row), 900);
    QVERIFY(marks.discards.isEmpty());
    verifyShape(applyUserLayer(automatic, marks), { { Slice { 0, 0, 900 } }, { Slice { 0, 900, 2000 } } });
}

void WebtoonUserLayerTest::aTopEdgeMoveDisablesTheMachineCutItTakesBack()
{
    // The machine's cut at the old edge would split the rows coming back, so the
    // move turns it off in the same edit.
    UserMarks marks;
    marks.cuts.append(UserCut { 0, 1000 });
    marks = normalizeUserMarks(marks);

    moveTopSliceBoundary(&marks, 0, 1000, 900, { qMakePair(0, 1000) });
    marks = normalizeUserMarks(marks);
    QCOMPARE(marks.cuts.size(), 1);
    QCOMPARE(int(marks.cuts.first().row), 900);
    QCOMPARE(marks.disabledCuts.size(), 1);
    QCOMPARE(int(marks.disabledCuts.first().page), 0);
    QCOMPARE(int(marks.disabledCuts.first().row), 1000);
}

void WebtoonUserLayerTest::aTopEdgeMoveToThePageStartRemovesTheLine()
{
    // Row 0 is the start of the file page: a boundary there has no line of its
    // own, so moving the edge back to it removes the reader's line.
    UserMarks marks;
    marks.cuts.append(UserCut { 0, 300 });
    marks.discards.append(UserDiscard { 0, 0, 300 });
    marks = normalizeUserMarks(marks);

    moveTopSliceBoundary(&marks, 0, 300, 0, { });
    marks = normalizeUserMarks(marks);
    QVERIFY(marks.cuts.isEmpty());
    QVERIFY(marks.discards.isEmpty());
}

QTEST_APPLESS_MAIN(WebtoonUserLayerTest)

#include "main.moc"

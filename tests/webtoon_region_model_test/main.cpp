#include "webtoon/webtoon_region_model.h"

#include <QtTest>

using namespace Webtoon;

namespace {

QString textOf(const PageRegions &page)
{
    QStringList parts;
    for (const CutRegion &region : page.regions) {
        QString part = QStringLiteral("%1-%2%3%4")
                               .arg(region.top)
                               .arg(region.bottom)
                               .arg(region.discarded ? QStringLiteral("d") : QString())
                               .arg(region.topIsUserLine ? QStringLiteral("u") : QString());
        parts.append(part);
    }
    return parts.join(QLatin1Char(' '));
}

UserMarks withCut(int page, int row)
{
    UserMarks marks;
    marks.cuts.append(UserCut { page, row });
    return marks;
}

UserMarks withDiscard(int page, int top, int bottom)
{
    UserMarks marks;
    marks.discards.append(UserDiscard { page, top, bottom });
    return marks;
}

} // namespace

class WebtoonRegionModelTest : public QObject
{
    Q_OBJECT
private slots:
    void regionsAreTheRowsBetweenBoundaries();
    void theRegionsTileThePage();
    void userLinesAndAutoLinesShareTheOrder();
    void anEmptyRegionIsNotAChoice();
    void theEdgesClampThePage();
    void regionAtRowPicksTheRegionBelowTheLine();
    void userLineNearFindsTheDrawnLine();
    void aDiscardTogglesOneRegion();
    void aDiscardInsideAWiderRangeKeepsTheRest();
    void aStaleDiscardFlagDoesNotInvertTheToggle();
    void anotherPageKeepsItsOwnRegions();
};

void WebtoonRegionModelTest::regionsAreTheRowsBetweenBoundaries()
{
    const PageRegions page = buildPageRegions(0, 1000, { 0, 400, 1000 }, UserMarks());
    QCOMPARE(textOf(page), QStringLiteral("0-400 400-1000"));
    QCOMPARE(page.height, 1000);
    QCOMPARE(page.page, 0);
}

void WebtoonRegionModelTest::theRegionsTileThePage()
{
    // Every row of the page is in exactly one region, and no region is empty.
    const PageRegions page = buildPageRegions(0, 1000, { 300, 0, 700, 1000 }, UserMarks());
    int next = 0;
    for (const CutRegion &region : page.regions) {
        QCOMPARE(region.top, next);
        QVERIFY(region.bottom > region.top);
        next = region.bottom;
    }
    QCOMPARE(next, 1000);
}

void WebtoonRegionModelTest::userLinesAndAutoLinesShareTheOrder()
{
    const PageRegions page = buildPageRegions(0, 1000, { 0, 600, 1000 }, withCut(0, 300));
    QCOMPARE(textOf(page), QStringLiteral("0-300 300-600u 600-1000"));

    UserMarks marks = withCut(0, 300);
    marks.cuts.append(UserCut { 0, 800 });
    const PageRegions both = buildPageRegions(0, 1000, { 0, 600, 1000 }, marks);
    QCOMPARE(textOf(both), QStringLiteral("0-300 300-600u 600-800 800-1000u"));
}

void WebtoonRegionModelTest::anEmptyRegionIsNotAChoice()
{
    const PageRegions repeated = buildPageRegions(0, 1000, { 0, 0, 500, 500, 1000 }, UserMarks());
    QCOMPARE(textOf(repeated), QStringLiteral("0-500 500-1000"));

    const PageRegions noHeight = buildPageRegions(0, 0, { 0, 100 }, withCut(0, 50));
    QVERIFY(noHeight.isEmpty());

    const PageRegions noBoundaries = buildPageRegions(0, 700, { }, UserMarks());
    QCOMPARE(textOf(noBoundaries), QStringLiteral("0-700"));
}

void WebtoonRegionModelTest::theEdgesClampThePage()
{
    // A mark above the page and one below it do not invent rows.
    UserMarks marks = withCut(0, 0);
    marks.cuts.append(UserCut { 0, 1200 });
    marks.discards.append(UserDiscard { 0, 0, 5000 });

    const PageRegions page = buildPageRegions(0, 1000, { -200, 250, 1600 }, marks);
    QCOMPARE(textOf(page), QStringLiteral("0-250d 250-1000d"));
}

void WebtoonRegionModelTest::regionAtRowPicksTheRegionBelowTheLine()
{
    const PageRegions page = buildPageRegions(0, 1000, { 0, 400, 1000 }, UserMarks());
    QCOMPARE(regionAtRow(page, 0), 0);
    QCOMPARE(regionAtRow(page, 399), 0);
    QCOMPARE(regionAtRow(page, 400), 1);
    QCOMPARE(regionAtRow(page, 999), 1);
    QCOMPARE(regionAtRow(page, 1000), -1);
    QCOMPARE(regionAtRow(page, -1), -1);
}

void WebtoonRegionModelTest::userLineNearFindsTheDrawnLine()
{
    UserMarks marks;
    marks.cuts.append(UserCut { 0, 200 });
    marks.cuts.append(UserCut { 1, 100 });
    marks.cuts.append(UserCut { 0, 208 });

    QCOMPARE(userLineNear(marks, 0, 203, 4), 0);
    QCOMPARE(userLineNear(marks, 0, 203, 2), -1);
    QCOMPARE(userLineNear(marks, 1, 100, 0), 1);
    QCOMPARE(userLineNear(marks, 2, 100, 4), -1);
}

void WebtoonRegionModelTest::aDiscardTogglesOneRegion()
{
    const UserMarks empty;
    const PageRegions page = buildPageRegions(0, 1000, { }, empty);
    QCOMPARE(page.regions.size(), 1);

    const UserMarks dropped = toggleRegionDiscard(empty, page.regions.at(0));
    QCOMPARE(dropped.discards.size(), 1);
    QVERIFY(dropped.discards.at(0) == (UserDiscard { 0, 0, 1000 }));

    const PageRegions afterDrop = buildPageRegions(0, 1000, { }, dropped);
    QCOMPARE(textOf(afterDrop), QStringLiteral("0-1000d"));
    QVERIFY(toggleRegionDiscard(dropped, afterDrop.regions.at(0)).isEmpty());
}

void WebtoonRegionModelTest::aDiscardInsideAWiderRangeKeepsTheRest()
{
    const UserMarks dropped = withDiscard(0, 200, 800);
    const PageRegions page = buildPageRegions(0, 1000, { 300 }, dropped);
    QCOMPARE(textOf(page), QStringLiteral("0-200 200-300d 300-800d 800-1000"));

    // Switching the middle region back leaves the rest of the wider range
    // dropped: only its own rows are cut out.
    const UserMarks kept = toggleRegionDiscard(dropped, page.regions.at(2));
    QCOMPARE(kept.discards.size(), 1);
    QVERIFY(kept.discards.at(0) == (UserDiscard { 0, 200, 300 }));
}

void WebtoonRegionModelTest::aStaleDiscardFlagDoesNotInvertTheToggle()
{
    // A region built before an edit can still carry `discarded`: the switch is
    // taken from the layer, so a stale flag cannot bring a dropped range back.
    const UserMarks empty;
    const PageRegions page = buildPageRegions(0, 1000, { }, empty);
    CutRegion stale = page.regions.at(0);
    stale.discarded = true;

    const UserMarks dropped = toggleRegionDiscard(empty, stale);
    QCOMPARE(dropped.discards.size(), 1);
    QVERIFY(dropped.discards.at(0) == (UserDiscard { 0, 0, 1000 }));
}

void WebtoonRegionModelTest::anotherPageKeepsItsOwnRegions()
{
    UserMarks marks = withCut(1, 500);
    marks.discards.append(UserDiscard { 0, 100, 200 });

    const PageRegions first = buildPageRegions(0, 1000, { }, marks);
    QCOMPARE(textOf(first), QStringLiteral("0-100 100-200d 200-1000"));

    const PageRegions second = buildPageRegions(1, 1000, { }, marks);
    QCOMPARE(textOf(second), QStringLiteral("0-500 500-1000u"));
}

QTEST_APPLESS_MAIN(WebtoonRegionModelTest)

#include "main.moc"

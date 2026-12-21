#include "continuous_view_model.h"

#include <QObject>
#include <QSize>
#include <QTest>

#include <limits>

class ContinuousViewModelTest : public QObject
{
    Q_OBJECT

private slots:
    void usesCenterPageForNormalProgress();
    void doesNotReportLastPageWhenLessThanHalfIsVisible();
    void reportsLastPageWhenAtLeastHalfIsVisible();
    void joinedPairCollapsesItsHiddenHalf();
    void readingProgressNeverStopsOnAHiddenHalf();
    void currentPageOnAHiddenHalfScrollsToThePairStart();
    void filteredPagesCollapseAndSnap();
    void theFitModeScalesEachPageBeforeZoom();
};

void ContinuousViewModelTest::usesCenterPageForNormalProgress()
{
    ContinuousViewModel model(std::numeric_limits<int>::max());
    model.setNumPages(4);
    model.setViewportSize(100, 250);
    model.setPageNaturalSize(0, QSize(100, 100));
    model.setPageNaturalSize(1, QSize(100, 100));
    model.setPageNaturalSize(2, QSize(100, 100));
    model.setPageNaturalSize(3, QSize(100, 25));

    model.setScrollYFromUser(49);

    QCOMPARE(model.centerPage(), 1);
    QCOMPARE(model.readingProgressPage(), 1);
}

// Layout: pages 0-2 at y=0,100,200 (100px each), page 3 at y=300 (25px).
// lastPageMidY = 300 + 12 = 312. viewportBottomY = scrollY + 249.
// Threshold scroll: 312 - 249 = 63.

void ContinuousViewModelTest::doesNotReportLastPageWhenLessThanHalfIsVisible()
{
    ContinuousViewModel model(std::numeric_limits<int>::max());
    model.setNumPages(4);
    model.setViewportSize(100, 250);
    model.setPageNaturalSize(0, QSize(100, 100));
    model.setPageNaturalSize(1, QSize(100, 100));
    model.setPageNaturalSize(2, QSize(100, 100));
    model.setPageNaturalSize(3, QSize(100, 25));

    model.setScrollYFromUser(62); // viewportBottomY=311, one pixel short of midpoint

    QCOMPARE(model.readingProgressPage(), model.centerPage());
}

void ContinuousViewModelTest::reportsLastPageWhenAtLeastHalfIsVisible()
{
    ContinuousViewModel model(std::numeric_limits<int>::max());
    model.setNumPages(4);
    model.setViewportSize(100, 250);
    model.setPageNaturalSize(0, QSize(100, 100));
    model.setPageNaturalSize(1, QSize(100, 100));
    model.setPageNaturalSize(2, QSize(100, 100));
    model.setPageNaturalSize(3, QSize(100, 25));

    model.setScrollYFromUser(63); // viewportBottomY=312, exactly at midpoint

    QCOMPARE(model.readingProgressPage(), 3);
}

// spread-join: pages 1 and 2 are two halves of one picture, so the pair takes the
// height of its composed image and the hidden half has no slot of its own.
void ContinuousViewModelTest::joinedPairCollapsesItsHiddenHalf()
{
    ContinuousViewModel model(std::numeric_limits<int>::max());
    model.setNumPages(3);
    model.setViewportSize(100, 250);
    model.setPageNaturalSize(0, QSize(100, 100));
    model.setPageNaturalSize(1, QSize(100, 100));

    model.setJoinedPairs({ false, true, false });

    QVERIFY(model.pageIsHidden(2));
    QCOMPARE(model.slotStartFor(2), 1);
    QVERIFY(model.scaledPageSize(2).isEmpty());
    QCOMPARE(model.yPositionForPage(2), model.yPositionForPage(1) + model.scaledPageSize(1).height());
    QCOMPARE(model.totalHeight(), 200);

    // A hidden page never wins the hit test, so scrolling cannot stop on it.
    QCOMPARE(model.pageAtY(model.yPositionForPage(2)), 1);
    QCOMPARE(model.pageAtY(model.totalHeight() - 1), 1);

    // The composed picture of the pair sets the size of its slot.
    model.setPageNaturalSize(1, QSize(200, 100));
    QCOMPARE(model.scaledPageSize(1).height(), 50);
    QCOMPARE(model.totalHeight(), 150);
}

void ContinuousViewModelTest::readingProgressNeverStopsOnAHiddenHalf()
{
    ContinuousViewModel model(std::numeric_limits<int>::max());
    model.setNumPages(2);
    model.setViewportSize(100, 250);
    model.setPageNaturalSize(0, QSize(100, 100));

    model.setJoinedPairs({ true, false });
    QVERIFY(model.pageIsHidden(1));

    // The viewport is past the bottom, so the progress would normally report the
    // last page - which is the hidden half here.
    model.setScrollYFromUser(0);
    QCOMPARE(model.readingProgressPage(), 0);
}

void ContinuousViewModelTest::currentPageOnAHiddenHalfScrollsToThePairStart()
{
    ContinuousViewModel model(std::numeric_limits<int>::max());
    model.setNumPages(6);
    model.setViewportSize(100, 250);
    for (int page = 0; page < 6; ++page) {
        model.setPageNaturalSize(page, QSize(100, 100));
    }

    model.setJoinedPairs({ false, false, true, false, false, false });
    model.setCurrentPage(3);

    // Page 2 is where the composed pair starts.
    QCOMPARE(model.scrollY(), 200);
}

void ContinuousViewModelTest::filteredPagesCollapseAndSnap()
{
    ContinuousViewModel model(std::numeric_limits<int>::max());
    model.setNumPages(6);
    model.setViewportSize(100, 100);
    for (int page = 0; page < 6; ++page) {
        model.setPageNaturalSize(page, QSize(100, 100));
    }

    // Keep pages 1, 3 and 5; the others take no height, like a hidden half of a
    // joined spread.
    QVector<bool> visible(6, false);
    visible[1] = true;
    visible[3] = true;
    visible[5] = true;
    model.setFilteredPages(visible);

    QVERIFY(model.hasFilteredPages());
    QVERIFY(model.pageIsHidden(0));
    QVERIFY(!model.pageIsHidden(1));
    QVERIFY(model.pageIsHidden(2));
    QCOMPARE(model.totalHeight(), 300);
    QCOMPARE(model.pageAtY(0), 1);
    QCOMPARE(model.pageAtY(150), 3);
    QCOMPARE(model.pageAtY(250), 5);

    // A jump to a filtered page lands on the nearest kept one.
    model.setCurrentPage(2);
    QCOMPARE(model.centerPage(), 1);
    model.setCurrentPage(4);
    QCOMPARE(model.centerPage(), 3);

    // Turning the filter off restores the six pages.
    model.setFilteredPages(QVector<bool>());
    QVERIFY(!model.hasFilteredPages());
    QCOMPARE(model.totalHeight(), 600);
}

// The original-page strip gives each page its own fit before the zoom: width
// keeps the reader's continuous scroll, the other three match the paged fit
// keys for each page's shape. A fixed scale still wins over every fit.
void ContinuousViewModelTest::theFitModeScalesEachPageBeforeZoom()
{
    ContinuousViewModel model(std::numeric_limits<int>::max());
    model.setNumPages(2);
    model.setViewportSize(200, 400);
    model.setPageNaturalSize(0, QSize(200, 1000));
    model.setPageNaturalSize(1, QSize(100, 100));

    // Width (the default) scales each page to the viewport width.
    QCOMPARE(model.fitMode(), ContinuousViewModel::FitMode::Width);
    QCOMPARE(model.scaledPageSize(0), QSize(200, 1000));
    QCOMPARE(model.scaledPageSize(1), QSize(200, 200));

    model.setZoomFactor(150);
    QCOMPARE(model.scaledPageSize(0), QSize(300, 1500));

    // Page fits each page inside both sides of the viewport.
    model.setZoomFactor(100);
    model.setFitMode(ContinuousViewModel::FitMode::Page);
    QCOMPARE(model.scaledPageSize(0), QSize(80, 400));
    QCOMPARE(model.scaledPageSize(1), QSize(200, 200));

    // Height fits the viewport height; it may be wider than the viewport.
    model.setFitMode(ContinuousViewModel::FitMode::Height);
    QCOMPARE(model.scaledPageSize(0), QSize(80, 400));
    QCOMPARE(model.scaledPageSize(1), QSize(400, 400));

    // Full size belongs to the page's own pixels.
    model.setFitMode(ContinuousViewModel::FitMode::FullSize);
    QCOMPARE(model.scaledPageSize(0), QSize(200, 1000));
    QCOMPARE(model.scaledPageSize(1), QSize(100, 100));

    // Zoom multiplies the chosen fit; a height change re-measures height fit.
    model.setFitMode(ContinuousViewModel::FitMode::Height);
    model.setZoomFactor(150);
    QCOMPARE(model.scaledPageSize(1), QSize(600, 600));
    model.setViewportSize(200, 200);
    QCOMPARE(model.scaledPageSize(0), QSize(60, 300));

    // A caller-measured scale from the manual cut overrides any fit.
    model.setFixedScale(0.5);
    QCOMPARE(model.scaledPageSize(0), QSize(100, 500));
    model.setFixedScale(0.0);
    QCOMPARE(model.scaledPageSize(0), QSize(60, 300));
}

QTEST_GUILESS_MAIN(ContinuousViewModelTest)

#include "main.moc"

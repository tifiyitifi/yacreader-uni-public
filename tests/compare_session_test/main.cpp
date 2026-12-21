#include "compare_session.h"

#include <QTest>

using YACReader::Compare::CompareMode;
using YACReader::Compare::CompareSession;
using YACReader::Compare::Side;

class CompareSessionTest : public QObject
{
    Q_OBJECT
private slots:
    void otherSide();
    void clampsToPageCount();
    void linkedFollowsTheSamePage();
    void linkedKeepsThePageDifference();
    void linkedKeepsTheDifferenceAtTheEnd();
    void alignToAnchorKeepsTheDifference();
    void swapNegatesTheDifference();
    void linkedStopsAtTheShorterComic();
    void unlinkedLeavesTheOtherPane();
    void relinkingLeavesThePagesAlone();
    void modeTransitions();
    void toggleActive();
    void swapMovesTheControlWithTheComic();
};

void CompareSessionTest::otherSide()
{
    QCOMPARE(static_cast<int>(CompareSession::other(Side::Left)), static_cast<int>(Side::Right));
    QCOMPARE(static_cast<int>(CompareSession::other(Side::Right)), static_cast<int>(Side::Left));
}

void CompareSessionTest::clampsToPageCount()
{
    CompareSession session;
    session.setPageCounts(10, 4);

    session.setPage(Side::Left, 99);
    session.setPage(Side::Right, 99);

    QCOMPARE(session.page(Side::Left), 9);
    QCOMPARE(session.page(Side::Right), 3);

    session.setPage(Side::Left, -5);
    QCOMPARE(session.page(Side::Left), 0);
}

void CompareSessionTest::linkedFollowsTheSamePage()
{
    CompareSession session;
    session.setPageCounts(10, 10);
    session.setLinked(true);
    QVERIFY(session.isLinked());

    const auto sync = session.applyUserPageChange(Side::Left, 3);

    QCOMPARE(session.page(Side::Left), 3);
    QCOMPARE(session.page(Side::Right), 3);
    QVERIFY(sync.rightChanged);
    QCOMPARE(sync.rightPage, 3);
    QVERIFY(!sync.leftChanged);

    // The other direction behaves the same.
    const auto back = session.applyUserPageChange(Side::Right, 1);
    QCOMPARE(session.page(Side::Left), 1);
    QVERIFY(back.leftChanged);
    QCOMPARE(back.leftPage, 1);
}

void CompareSessionTest::linkedKeepsThePageDifference()
{
    CompareSession session;
    session.setPageCounts(30, 30);
    session.setPage(Side::Left, 5);
    session.setPage(Side::Right, 12);

    // Linking remembers how far apart the pages are; it does not move them.
    session.setLinked(true);
    QCOMPARE(session.pageDifference(), -7);
    QCOMPARE(session.page(Side::Left), 5);
    QCOMPARE(session.page(Side::Right), 12);

    // A page turn moves the other pane by the same amount, so the pair stays composed.
    auto sync = session.applyUserPageChange(Side::Left, 6);
    QCOMPARE(session.page(Side::Left), 6);
    QCOMPARE(session.page(Side::Right), 13);
    QVERIFY(sync.rightChanged);
    QCOMPARE(sync.rightPage, 13);

    sync = session.applyUserPageChange(Side::Right, 20);
    QCOMPARE(session.page(Side::Left), 13);
    QCOMPARE(session.page(Side::Right), 20);
    QVERIFY(sync.leftChanged);
    QCOMPARE(sync.leftPage, 13);

    // Unlinking leaves the pages where they are and forgets the difference.
    session.setLinked(false);
    QCOMPARE(session.pageDifference(), 0);
    QCOMPARE(session.page(Side::Left), 13);
    QCOMPARE(session.page(Side::Right), 20);
    session.applyUserPageChange(Side::Left, 14);
    QCOMPARE(session.page(Side::Right), 20);
}

void CompareSessionTest::linkedKeepsTheDifferenceAtTheEnd()
{
    CompareSession session;
    session.setPageCounts(30, 15);
    session.setPage(Side::Left, 5);
    session.setPage(Side::Right, 12);
    session.setLinked(true);
    QCOMPARE(session.pageDifference(), -7);

    // The shorter comic stops at its last page, the difference is not rewritten.
    session.applyUserPageChange(Side::Left, 10);
    QCOMPARE(session.page(Side::Left), 10);
    QCOMPARE(session.page(Side::Right), 14);
    QCOMPARE(session.pageDifference(), -7);

    session.applyUserPageChange(Side::Left, 12);
    QCOMPARE(session.page(Side::Left), 12);
    QCOMPARE(session.page(Side::Right), 14);
    QCOMPARE(session.pageDifference(), -7);

    // Coming back into the range of the shorter comic restores the pairing: the difference
    // itself was never rewritten.
    session.applyUserPageChange(Side::Left, 6);
    QCOMPARE(session.page(Side::Left), 6);
    QCOMPARE(session.page(Side::Right), 13);
}

void CompareSessionTest::alignToAnchorKeepsTheDifference()
{
    CompareSession session;
    session.setPageCounts(30, 30);
    session.setPage(Side::Left, 5);
    session.setPage(Side::Right, 12);
    session.setLinked(true);

    // The anchor keeps its page; the other one moves so the difference holds again.
    session.setPage(Side::Right, 20);
    const auto sync = session.alignToAnchor(Side::Left);
    QCOMPARE(session.page(Side::Left), 5);
    QCOMPARE(session.page(Side::Right), 12);
    QVERIFY(sync.rightChanged);
    QVERIFY(!sync.leftChanged);

    const auto back = session.alignToAnchor(Side::Right);
    QCOMPARE(session.page(Side::Left), 5);
    QCOMPARE(session.page(Side::Right), 12);
    QVERIFY(!back.rightChanged);
    QVERIFY(!back.leftChanged);
}

void CompareSessionTest::swapNegatesTheDifference()
{
    CompareSession session;
    session.begin();
    session.setPageCounts(30, 30);
    session.setPage(Side::Left, 5);
    session.setPage(Side::Right, 12);
    session.setLinked(true);
    QCOMPARE(session.pageDifference(), -7);

    session.swap();

    // The pages travel with their comic, and the left pane is now ahead by the same amount.
    QCOMPARE(session.page(Side::Left), 12);
    QCOMPARE(session.page(Side::Right), 5);
    QCOMPARE(session.pageDifference(), 7);

    // The pair keeps holding after the swap.
    session.applyUserPageChange(Side::Left, 13);
    QCOMPARE(session.page(Side::Right), 6);
}

void CompareSessionTest::linkedStopsAtTheShorterComic()
{
    CompareSession session;
    session.setPageCounts(10, 5);
    session.setLinked(true);
    session.applyUserPageChange(Side::Left, 8);

    // The left one keeps its page, the right one stays on its last one.
    QCOMPARE(session.page(Side::Left), 8);
    QCOMPARE(session.page(Side::Right), 4);
}

void CompareSessionTest::unlinkedLeavesTheOtherPane()
{
    CompareSession session;
    session.setPageCounts(10, 10);
    session.setLinked(false);

    const auto sync = session.applyUserPageChange(Side::Left, 6);

    QCOMPARE(session.page(Side::Left), 6);
    QCOMPARE(session.page(Side::Right), 0);
    QVERIFY(!sync.rightChanged);
}

void CompareSessionTest::relinkingLeavesThePagesAlone()
{
    CompareSession session;
    session.setPageCounts(10, 10);
    session.setLinked(false);

    session.setActiveSide(Side::Right);
    session.applyUserPageChange(Side::Right, 6);
    session.setPage(Side::Left, 2);

    // Turning the link on is a choice about the next page turn, not about the page that is on
    // screen: the two panes may be compared on different pages on purpose.
    const auto sync = session.setLinked(true);

    QVERIFY(session.isLinked());
    QCOMPARE(session.page(Side::Left), 2);
    QCOMPARE(session.page(Side::Right), 6);
    QVERIFY(!sync.leftChanged);
    QVERIFY(!sync.rightChanged);

    // Aligning is a separate operation, used when a comparison opens linked.
    const auto aligned = session.alignToSide(Side::Right);
    QCOMPARE(session.page(Side::Left), 6);
    QCOMPARE(session.page(Side::Right), 6);
    QVERIFY(aligned.leftChanged);
    QVERIFY(aligned.rightChanged);
}

void CompareSessionTest::modeTransitions()
{
    CompareSession session;
    QCOMPARE(static_cast<int>(session.mode()), static_cast<int>(CompareMode::Off));

    // The Shift+P entry composes the comparison, so it starts unlinked; the library entry
    // already knows both comics and starts linked.
    session.begin();
    QCOMPARE(static_cast<int>(session.mode()), static_cast<int>(CompareMode::Comparing));
    QVERIFY(!session.isLinked());
    // The reader was already showing the left comic, so the other pane starts with the keys.
    QCOMPARE(static_cast<int>(session.activeSide()), static_cast<int>(Side::Right));

    session.leave();
    QCOMPARE(static_cast<int>(session.mode()), static_cast<int>(CompareMode::Off));
    QCOMPARE(session.pageCount(Side::Left), 0);
    QVERIFY(!session.isLinked());

    session.begin(true);
    QVERIFY(session.isLinked());
    session.leave();
}

void CompareSessionTest::toggleActive()
{
    CompareSession session;
    session.begin();
    QCOMPARE(static_cast<int>(session.activeSide()), static_cast<int>(Side::Right));

    session.toggleActive();
    QCOMPARE(static_cast<int>(session.activeSide()), static_cast<int>(Side::Left));

    session.toggleActive();
    QCOMPARE(static_cast<int>(session.activeSide()), static_cast<int>(Side::Right));
}

void CompareSessionTest::swapMovesTheControlWithTheComic()
{
    CompareSession session;
    session.begin();
    session.setPageCounts(10, 5);
    session.setPage(Side::Left, 8);
    session.setPage(Side::Right, 2);
    session.setActiveSide(Side::Left);

    session.swap();

    // The pages travel with their comic.
    QCOMPARE(session.pageCount(Side::Left), 5);
    QCOMPARE(session.page(Side::Left), 2);
    QCOMPARE(session.pageCount(Side::Right), 10);
    QCOMPARE(session.page(Side::Right), 8);
    // The active comic moved to the other pane, so the control moves with it.
    QCOMPARE(static_cast<int>(session.activeSide()), static_cast<int>(Side::Right));

    session.swap();
    QCOMPARE(static_cast<int>(session.activeSide()), static_cast<int>(Side::Left));
    QCOMPARE(session.pageCount(Side::Left), 10);
    QCOMPARE(session.page(Side::Left), 8);
}

QTEST_GUILESS_MAIN(CompareSessionTest)
#include "main.moc"

#include "webtoon/webtoon_edit_history.h"

#include <QtTest>

using namespace Webtoon;

namespace {

UserLayerSnapshot withCut(int row)
{
    UserLayerSnapshot state;
    state.marks.cuts.append(UserCut { 0, row });
    return state;
}

} // namespace

class WebtoonEditHistoryTest : public QObject
{
    Q_OBJECT
private slots:
    void historyStartsAtTheOpenedMarks();
    void undoAndRedoWalkTheSteps();
    void anEditAfterUndoTruncatesTheTail();
    void identicalStateIsNotRecorded();
    void theOldestStepIsDroppedAtTheLimit();
    void jumpToReachesAnyStep();
    void anotherBookStartsFresh();
};

void WebtoonEditHistoryTest::historyStartsAtTheOpenedMarks()
{
    WebtoonEditHistory history;
    QVERIFY(!history.canUndo());
    QVERIFY(!history.canRedo());
    QCOMPARE(history.count(), 0);

    history.reset(UserLayerSnapshot());
    QCOMPARE(history.count(), 1);
    QCOMPARE(history.currentIndex(), 0);
    QVERIFY(!history.canUndo());
    QVERIFY(history.names().at(0).isEmpty());
}

void WebtoonEditHistoryTest::undoAndRedoWalkTheSteps()
{
    WebtoonEditHistory history;
    history.reset(UserLayerSnapshot());
    QVERIFY(history.record(QStringLiteral("Cut at row 100"), withCut(100)));
    QVERIFY(history.record(QStringLiteral("Cut at row 200"), withCut(200)));
    QCOMPARE(history.count(), 3);
    QCOMPARE(history.currentIndex(), 2);
    QCOMPARE(history.current().marks.cuts.size(), 1);

    QVERIFY(history.canUndo());
    QVERIFY(history.undo());
    QCOMPARE(history.currentIndex(), 1);
    QCOMPARE(history.current().marks.cuts.at(0).row, 100);
    QVERIFY(history.canRedo());
    QVERIFY(history.redo());
    QCOMPARE(history.currentIndex(), 2);
    QCOMPARE(history.current().marks.cuts.at(0).row, 200);
    QVERIFY(!history.redo());
    QVERIFY(!history.canRedo());
}

void WebtoonEditHistoryTest::anEditAfterUndoTruncatesTheTail()
{
    WebtoonEditHistory history;
    history.reset(UserLayerSnapshot());
    QVERIFY(history.record(QStringLiteral("a"), withCut(100)));
    QVERIFY(history.record(QStringLiteral("b"), withCut(200)));
    QVERIFY(history.undo());
    QCOMPARE(history.count(), 3);

    QVERIFY(history.record(QStringLiteral("c"), withCut(300)));
    QCOMPARE(history.count(), 3);
    QCOMPARE(history.currentIndex(), 2);
    QCOMPARE(history.nameAt(2), QStringLiteral("c"));
    QVERIFY(!history.canRedo());
}

void WebtoonEditHistoryTest::identicalStateIsNotRecorded()
{
    WebtoonEditHistory history;
    history.reset(UserLayerSnapshot());
    QVERIFY(!history.record(QStringLiteral("nothing"), UserLayerSnapshot()));
    QCOMPARE(history.count(), 1);
    QVERIFY(history.record(QStringLiteral("a"), withCut(100)));
    QVERIFY(!history.record(QStringLiteral("same again"), withCut(100)));
    QCOMPARE(history.count(), 2);
}

void WebtoonEditHistoryTest::theOldestStepIsDroppedAtTheLimit()
{
    WebtoonEditHistory history;
    history.reset(UserLayerSnapshot());
    for (int step = 1; step <= WebtoonEditHistory::Limit + 10; ++step) {
        QVERIFY(history.record(QStringLiteral("step %1").arg(step), withCut(step)));
    }
    // The opened state is the oldest and has fallen off; the stack keeps the
    // last 100 steps.
    QCOMPARE(history.count(), WebtoonEditHistory::Limit);
    QCOMPARE(history.currentIndex(), WebtoonEditHistory::Limit - 1);
    QCOMPARE(history.nameAt(0), QStringLiteral("step 11"));
    QCOMPARE(history.current().marks.cuts.at(0).row, WebtoonEditHistory::Limit + 10);
}

void WebtoonEditHistoryTest::jumpToReachesAnyStep()
{
    WebtoonEditHistory history;
    history.reset(UserLayerSnapshot());
    QVERIFY(history.record(QStringLiteral("a"), withCut(100)));
    QVERIFY(history.record(QStringLiteral("b"), withCut(200)));

    QVERIFY(history.jumpTo(0));
    QCOMPARE(history.currentIndex(), 0);
    QVERIFY(history.current().marks.cuts.isEmpty());
    QVERIFY(!history.jumpTo(0));
    QVERIFY(!history.jumpTo(5));
    QVERIFY(history.jumpTo(2));
    QCOMPARE(history.current().marks.cuts.at(0).row, 200);
}

void WebtoonEditHistoryTest::anotherBookStartsFresh()
{
    WebtoonEditHistory history;
    history.reset(UserLayerSnapshot());
    QVERIFY(history.record(QStringLiteral("a"), withCut(100)));

    // Opening another book resets the stack, names and all.
    history.reset(withCut(50));
    QCOMPARE(history.count(), 1);
    QCOMPARE(history.currentIndex(), 0);
    QVERIFY(!history.canUndo());
    QVERIFY(!history.canRedo());
    QVERIFY(history.names().at(0).isEmpty());
    QCOMPARE(history.current().marks.cuts.at(0).row, 50);
}

QTEST_APPLESS_MAIN(WebtoonEditHistoryTest)

#include "main.moc"

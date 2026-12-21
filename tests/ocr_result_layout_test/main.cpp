#include "ocr_result_layout.h"
#include "ocr_tiling.h"

#include <QTest>

using namespace Ocr;

namespace {

Block makeBlock(qreal x, qreal y, qreal width, qreal height, const QString &text, double score = 0.9)
{
    Block block;
    block.box = {
        QPointF(x, y),
        QPointF(x + width, y),
        QPointF(x + width, y + height),
        QPointF(x, y + height),
    };
    block.text = text;
    block.score = score;
    return block;
}

QStringList texts(const QVector<Block> &blocks)
{
    QStringList result;
    for (const Block &block : blocks) {
        result.append(block.text);
    }
    return result;
}

} // namespace

class OcrResultLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void horizontalOrdersRowsTopToBottom();
    void verticalOrdersColumnsRightToLeft();
    void autoPicksVerticalForTallBlocks();
    void wideSoundEffectDoesNotFlipAVerticalPage();
    void squareGlyphsStillFormColumns();
    void stackedLinesKeepTheirOrderBesideBigSoundEffects();
    void mixedKeepsDominantGroupOrder();
    void dedupeKeepsTheHigherScore();
    void tilingLeavesAFittingImageWhole();
    void tilingCapsTheLongSideAndCoversTheImage();
    void tilingSplitsBothAxesForALargeSelection();
};

void OcrResultLayoutTest::horizontalOrdersRowsTopToBottom()
{
    const QVector<Block> blocks = {
        makeBlock(100, 100, 80, 20, QStringLiteral("bottom-right")),
        makeBlock(10, 10, 80, 20, QStringLiteral("top-left")),
        makeBlock(100, 10, 80, 20, QStringLiteral("top-right")),
        makeBlock(10, 100, 80, 20, QStringLiteral("bottom-left")),
    };

    const QStringList ordered = texts(sortBlocks(blocks, Direction::Horizontal));
    QCOMPARE(ordered, (QStringList { QStringLiteral("top-left"), QStringLiteral("top-right"), QStringLiteral("bottom-left"), QStringLiteral("bottom-right") }));
}

void OcrResultLayoutTest::verticalOrdersColumnsRightToLeft()
{
    const QVector<Block> blocks = {
        makeBlock(100, 100, 40, 80, QStringLiteral("left-bottom")),
        makeBlock(300, 10, 40, 80, QStringLiteral("right-top")),
        makeBlock(100, 10, 40, 80, QStringLiteral("left-top")),
        makeBlock(300, 100, 40, 80, QStringLiteral("right-bottom")),
    };

    const QStringList ordered = texts(sortBlocks(blocks, Direction::Vertical));
    QCOMPARE(ordered, (QStringList { QStringLiteral("right-top"), QStringLiteral("right-bottom"), QStringLiteral("left-top"), QStringLiteral("left-bottom") }));
}

void OcrResultLayoutTest::autoPicksVerticalForTallBlocks()
{
    const QVector<Block> blocks = {
        makeBlock(100, 10, 40, 200, QStringLiteral("left")),
        makeBlock(300, 10, 40, 200, QStringLiteral("right")),
    };

    QCOMPARE(dominantDirection(blocks), Direction::Vertical);
    QCOMPARE(texts(sortBlocks(blocks)), (QStringList { QStringLiteral("right"), QStringLiteral("left") }));
}

void OcrResultLayoutTest::wideSoundEffectDoesNotFlipAVerticalPage()
{
    const QVector<Block> blocks = {
        makeBlock(300, 100, 40, 80, QStringLiteral("right-bottom")),
        makeBlock(95, 190, 40, 40, QStringLiteral("left-square")),
        makeBlock(100, 10, 40, 80, QStringLiteral("left-top")),
        makeBlock(0, 50, 500, 40, QStringLiteral("sfx")),
        makeBlock(300, 10, 40, 80, QStringLiteral("right-top")),
        makeBlock(100, 100, 40, 80, QStringLiteral("left-bottom")),
    };

    // The wide sound-effect box is the only strong horizontal block: it must
    // not make the whole page horizontal, and it must not bridge the columns.
    QCOMPARE(dominantDirection(blocks), Direction::Vertical);
    QCOMPARE(texts(sortBlocks(blocks)),
             (QStringList { QStringLiteral("right-top"), QStringLiteral("right-bottom"),
                            QStringLiteral("left-top"), QStringLiteral("left-bottom"),
                            QStringLiteral("left-square"), QStringLiteral("sfx") }));
}

void OcrResultLayoutTest::squareGlyphsStillFormColumns()
{
    // One tall block on the right and four square glyphs: clustering only on
    // the tall block would collapse every square into a single column.
    const QVector<Block> blocks = {
        makeBlock(677, 80, 86, 156, QStringLiteral("today")),
        makeBlock(530, 85, 81, 84, QStringLiteral("sky")),
        makeBlock(530, 134, 81, 97, QStringLiteral("air")),
        makeBlock(382, 84, 82, 76, QStringLiteral("really")),
        makeBlock(382, 149, 75, 80, QStringLiteral("good")),
        makeBlock(227, 80, 182, 82, QStringLiteral("sfx")),
    };

    QCOMPARE(texts(sortBlocks(blocks)),
             (QStringList { QStringLiteral("today"), QStringLiteral("sky"),
                            QStringLiteral("air"), QStringLiteral("really"),
                            QStringLiteral("good"), QStringLiteral("sfx") }));
}

void OcrResultLayoutTest::stackedLinesKeepTheirOrderBesideBigSoundEffects()
{
    // Given three centred dialogue lines stacked closely, with big square sound
    // effects whose heights sit between them,
    // When the reading order is chosen automatically,
    // Then the lines are still read top to bottom: a sound effect is not a line
    // of dialogue and must not merge the lines into one row.
    const QVector<Block> blocks = {
        makeBlock(300, 90, 200, 20, QStringLiteral("line 1")),
        makeBlock(0, 75, 80, 80, QStringLiteral("sfx 1")),
        makeBlock(270, 120, 260, 20, QStringLiteral("line 2")),
        makeBlock(700, 105, 80, 80, QStringLiteral("sfx 2")),
        makeBlock(240, 150, 320, 20, QStringLiteral("line 3")),
        makeBlock(0, 160, 80, 80, QStringLiteral("sfx 3")),
        makeBlock(700, 200, 80, 80, QStringLiteral("sfx 4")),
        makeBlock(0, 240, 80, 80, QStringLiteral("sfx 5")),
    };

    QStringList lines;
    for (const Block &block : sortBlocks(blocks)) {
        if (block.text.startsWith(QStringLiteral("line"))) {
            lines.append(block.text);
        }
    }
    QCOMPARE(lines, (QStringList { QStringLiteral("line 1"), QStringLiteral("line 2"), QStringLiteral("line 3") }));
}

void OcrResultLayoutTest::mixedKeepsDominantGroupOrder()
{
    const QVector<Block> blocks = {
        makeBlock(10, 100, 80, 20, QStringLiteral("caption")),
        makeBlock(100, 10, 40, 200, QStringLiteral("left-column")),
        makeBlock(300, 10, 40, 200, QStringLiteral("right-column")),
    };

    // The tall columns cover more area, so vertical order comes first and the
    // horizontal caption is appended.
    QCOMPARE(texts(sortBlocks(blocks)),
             (QStringList { QStringLiteral("right-column"), QStringLiteral("left-column"),
                            QStringLiteral("caption") }));
}

void OcrResultLayoutTest::dedupeKeepsTheHigherScore()
{
    QVector<Block> blocks = {
        makeBlock(10, 10, 80, 20, QStringLiteral("重复"), 0.80),
        makeBlock(12, 11, 80, 20, QStringLiteral("重复"), 0.95),
    };

    dedupeBlocks(&blocks);
    QCOMPARE(blocks.size(), 1);
    QCOMPARE(blocks.first().score, 0.95);
}

void OcrResultLayoutTest::tilingLeavesAFittingImageWhole()
{
    const QVector<QRect> tiles = tileRects(QSize(1280, 1780), 2000, 100);
    QCOMPARE(tiles.size(), 1);
    QCOMPARE(tiles.first(), QRect(0, 0, 1280, 1780));
}

void OcrResultLayoutTest::tilingCapsTheLongSideAndCoversTheImage()
{
    const QSize size(740, 17533);
    const QVector<QRect> tiles = tileRects(size, 2000, 100);
    QVERIFY(tiles.size() > 1);

    int coveredBottom = 0;
    for (const QRect &tile : tiles) {
        QCOMPARE(tile.width(), size.width());
        QVERIFY(tile.height() <= 2000);
        QVERIFY(tile.top() <= coveredBottom);
        QVERIFY(tile.height() >= 100);
        coveredBottom = qMax(coveredBottom, tile.bottom() + 1);
    }
    QCOMPARE(coveredBottom, size.height());
}

void OcrResultLayoutTest::tilingSplitsBothAxesForALargeSelection()
{
    const QSize size(3000, 2500);
    const QVector<QRect> tiles = tileRects(size, 2000, 100);
    QVERIFY(tiles.size() >= 4);

    bool coversLastPixel = false;
    for (const QRect &tile : tiles) {
        QVERIFY(tile.width() <= 2000);
        QVERIFY(tile.height() <= 2000);
        if (tile.contains(QPoint(size.width() - 1, size.height() - 1))) {
            coversLastPixel = true;
        }
    }
    QVERIFY(coversLastPixel);
}

QTEST_GUILESS_MAIN(OcrResultLayoutTest)

#include "main.moc"
